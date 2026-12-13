#include "pidgin_tray.h"
#include "gowhatsapp.h"
#include "libwhatsmeow.h"
#include "member_mute.h"

#ifdef GOWHATSAPP_PIDGIN_UI

#include <gmodule.h>
#include <gtkconv.h>
#include <gtkconvwin.h>

/*
 * Pidgin's tray icon (the docklet) blinks for, and a click on it opens, the conversations whose
 * unseen state is "text" for a buddy, but only "nick" (the user named) for a chat. A group's tab
 * newly marked "text" is raised to "nick" so, if its sounds are on: its tab is then coloured as
 * one naming the user is. One mentioning the user is "nick" already, its sounds on or off. Told again as updated, so the docklet, listening, looks anew. Seeing
 * the tab clears it.
 *
 * A group's sounds are Pidgin's own switch (Conversation > Options > Enable Sounds), kept in its
 * tab and on the chat in the buddy list ("gtk-mute-sound"). Set here as the group is muted on the
 * phone, as its tab opens and as each of its messages comes, before Pidgin's sound for it: unless
 * the user turned it in Pidgin, found as differing from what was set here last. Then it stays so
 * until "Sounds as on the phone" in the chat's menu, which also has "Sounds off" or "Sounds on".
 */

static PurpleConversationUiOps *(*p_pidgin_conversations_get_conv_ui_ops)(void);
static PidginConversation *(*p_pidgin_conv_window_get_active_gtkconv)(const PidginWindow *win);
static void (*p_gtk_check_menu_item_set_active)(GtkCheckMenuItem *item, gboolean is_active);
static gboolean (*p_gtk_check_menu_item_get_active)(GtkCheckMenuItem *item);

#define LOOK_UP(module, name) g_module_symbol(module, #name, (gpointer *)&p_##name)

static void *tray_handle = NULL;
static guint connect_source = 0;

// what was set here last: 0 nothing, else MUTE_OFF or MUTE_ON; and whether the user set it since
#define MUTE_SET_KEY "gowhatsapp-mute-set"
#define MUTE_LOCAL_KEY "gowhatsapp-mute-local"
#define MUTE_OFF 1
#define MUTE_ON 2

static gboolean is_ours(PurpleAccount *account) {
    return account != NULL && purple_strequal(purple_account_get_protocol_id(account), GOWHATSAPP_PRPL_ID);
}

static PidginConversation *pidgin_chat(PurpleConversation *conv) {
    if (conv == NULL ||
        purple_conversation_get_type(conv) != PURPLE_CONV_TYPE_CHAT ||
        purple_conversation_get_ui_ops(conv) != p_pidgin_conversations_get_conv_ui_ops()) {
        return NULL;
    }
    return PIDGIN_CONVERSATION(conv);
}

// kept on the chat in the buddy list, if it is there, else in its conversation only
static int get_mark(PurpleBlistNode *node, PurpleConversation *conv, const char *key) {
    if (node != NULL) {
        return purple_blist_node_get_int(node, key);
    }
    return conv != NULL ? GPOINTER_TO_INT(purple_conversation_get_data(conv, key)) : 0;
}

static void set_mark(PurpleBlistNode *node, PurpleConversation *conv, const char *key, int value) {
    if (node != NULL) {
        purple_blist_node_set_int(node, key, value);
    } else if (conv != NULL) {
        purple_conversation_set_data(conv, key, GINT_TO_POINTER(value));
    }
}

// whether the user set the sounds in Pidgin: so marked, or turned from what was set here last
static gboolean is_set_in_pidgin(PurpleBlistNode *node, PurpleConversation *conv, gboolean muted) {
    int set = get_mark(node, conv, MUTE_SET_KEY);
    return get_mark(node, conv, MUTE_LOCAL_KEY) || (set != 0 && muted != (set == MUTE_ON));
}

// the group's sounds put off for one message of a muted member (see below)
#define SOUNDS_HELD_KEY "gowhatsapp-sounds-held"

// what to do with a group's sounds
typedef enum {
    SOUNDS_KEEP,  // as on the phone, unless set in Pidgin
    SOUNDS_PHONE, // as on the phone, even if set in Pidgin
    SOUNDS_OFF,   // off, set in Pidgin
    SOUNDS_ON,    // on, set in Pidgin
} sounds_choice;

// sets a group's sounds as chosen
static void set_sounds(PurpleAccount *account, const char *name, sounds_choice choice) {
    PurpleConversation *conv = purple_find_conversation_with_account(PURPLE_CONV_TYPE_CHAT, name, account);
    PidginConversation *gtkconv = pidgin_chat(conv);
    PurpleChat *chat = purple_blist_find_chat(account, name);
    PurpleBlistNode *node = chat != NULL ? &chat->node : NULL;
    if (node == NULL && gtkconv == NULL) {
        return;
    }
    // held for a muted member's message, they are set anew here: as last set, not as held
    gboolean held = gtkconv != NULL && purple_conversation_get_data(conv, SOUNDS_HELD_KEY) != NULL;
    if (held) {
        purple_conversation_set_data(conv, SOUNDS_HELD_KEY, NULL);
    }
    gboolean muted = node != NULL ? purple_blist_node_get_bool(node, "gtk-mute-sound")
                     : held      ? get_mark(NULL, conv, MUTE_SET_KEY) == MUTE_ON
                                 : !gtkconv->make_sound;
    gboolean local = choice != SOUNDS_PHONE && is_set_in_pidgin(node, conv, muted);
    if (choice == SOUNDS_OFF || choice == SOUNDS_ON) {
        local = TRUE;
        muted = choice == SOUNDS_OFF;
    } else if (!local) {
        muted = gowhatsapp_go_chat_muted(account, (char *)name) != 0;
    }
    set_mark(node, conv, MUTE_SET_KEY, muted ? MUTE_ON : MUTE_OFF);
    set_mark(node, conv, MUTE_LOCAL_KEY, local);
    if (node != NULL && purple_blist_node_get_bool(node, "gtk-mute-sound") != muted) {
        purple_blist_node_set_bool(node, "gtk-mute-sound", muted);
    }
    if (gtkconv != NULL) {
        gtkconv->make_sound = !muted;
        // the window's menu shows the switch of its tab in front
        PidginWindow *win = gtkconv->win;
        if (win != NULL && win->menu.sounds != NULL && p_pidgin_conv_window_get_active_gtkconv(win) == gtkconv &&
            p_gtk_check_menu_item_get_active((GtkCheckMenuItem *)win->menu.sounds) != !muted) {
            p_gtk_check_menu_item_set_active((GtkCheckMenuItem *)win->menu.sounds, !muted);
        }
    }
}

static void conversation_created(PurpleConversation *conv, gpointer data) {
    if (pidgin_chat(conv) != NULL && is_ours(purple_conversation_get_account(conv))) {
        set_sounds(purple_conversation_get_account(conv), purple_conversation_get_name(conv), SOUNDS_KEEP);
    }
}

/*
 * The group's sounds put off for one message of a muted member, and put back once it is shown: in
 * an idle, as libpurple tells of a chat's message received before writing it, so before its sound
 * and the tab's unseen state; and so also for a message another plug-in cancels.
 */
static guint sounds_back_source = 0;

static void conv_sounds_back(PurpleConversation *conv) {
    PidginConversation *gtkconv = pidgin_chat(conv);
    if (gtkconv != NULL && purple_conversation_get_data(conv, SOUNDS_HELD_KEY) != NULL) {
        purple_conversation_set_data(conv, SOUNDS_HELD_KEY, NULL);
        // as the group's switch has them now, turned meanwhile or not: on already, turned so in
        // Pidgin; else as its window's menu shows them for the tab in front, which the hold leaves
        // alone; else as kept on the chat in the buddy list, or as set here last
        PidginWindow *win = gtkconv->win;
        if (!gtkconv->make_sound && win != NULL && win->menu.sounds != NULL && p_pidgin_conv_window_get_active_gtkconv(win) == gtkconv) {
            gtkconv->make_sound = p_gtk_check_menu_item_get_active((GtkCheckMenuItem *)win->menu.sounds);
        } else if (!gtkconv->make_sound) {
            PurpleChat *chat = purple_blist_find_chat(purple_conversation_get_account(conv), purple_conversation_get_name(conv));
            gtkconv->make_sound = chat != NULL ? !purple_blist_node_get_bool(&chat->node, "gtk-mute-sound")
                                               : get_mark(NULL, conv, MUTE_SET_KEY) != MUTE_ON;
        }
    }
}

static gboolean sounds_back(gpointer data) {
    sounds_back_source = 0;
    for (GList *c = purple_get_chats(); c != NULL; c = c->next) {
        conv_sounds_back(c->data);
    }
    return FALSE;
}

/*
 * A message mentioning the user, or answering one of the user's, sounds even in a group whose sounds
 * are off, as the phone alerts of one in a muted group: Pidgin's own sound for it keeps to the
 * group's switch, so it is played here, as Pidgin would, but for the tab being looked at.
 */
static gboolean receiving_chat_msg(PurpleAccount *account, char **sender, char **message, PurpleConversation *conv, PurpleMessageFlags *flags, gpointer data) {
    PidginConversation *gtkconv = pidgin_chat(conv);
    if (gtkconv == NULL || !is_ours(account)) {
        return FALSE;
    }
    // the next message, come before the idle, finds them as they were
    conv_sounds_back(conv);
    const char *name = purple_conversation_get_name(conv);
    set_sounds(account, name, SOUNDS_KEEP);
    // a muted member's message neither sounds nor alerts the tray, as a muted group's: but for one
    // mentioning the user, as there, unless the member's mentions are muted too
    if (*sender != NULL && gowhatsapp_member_mentions_muted(account, name, *sender)) {
        *flags &= ~PURPLE_MESSAGE_NICK;
    }
    if (*sender != NULL && gtkconv->make_sound && gowhatsapp_member_muted(account, name, *sender)) {
        gtkconv->make_sound = FALSE;
        purple_conversation_set_data(conv, SOUNDS_HELD_KEY, GINT_TO_POINTER(1));
        if (sounds_back_source == 0) {
            sounds_back_source = g_idle_add(sounds_back, NULL);
        }
    }
    // not for one fetched afterwards, as Pidgin plays none for those either
    if ((*flags & PURPLE_MESSAGE_NICK) && !(*flags & (PURPLE_MESSAGE_DELAYED | PURPLE_MESSAGE_NOTIFY)) && !gtkconv->make_sound &&
        !(purple_conversation_has_focus(conv) && !purple_prefs_get_bool(PIDGIN_PREFS_ROOT "/sound/conv_focus"))) {
        purple_sound_play_event(PURPLE_SOUND_CHAT_NICK, account);
    }
    return FALSE;
}

static void conversation_updated(PurpleConversation *conv, PurpleConvUpdateType type, gpointer data) {
    if (type != PURPLE_CONV_UPDATE_UNSEEN) {
        return;
    }
    PidginConversation *gtkconv = pidgin_chat(conv);
    if (gtkconv == NULL || !is_ours(purple_conversation_get_account(conv)) ||
        gtkconv->unseen_state != PIDGIN_UNSEEN_TEXT || !gtkconv->make_sound) {
        return;
    }
    gtkconv->unseen_state = PIDGIN_UNSEEN_NICK;
    purple_conversation_update(conv, PURPLE_CONV_UPDATE_UNSEEN);
}

static void sounds_picked(PurpleBlistNode *node, gpointer data) {
    if (PURPLE_BLIST_NODE_IS_CHAT(node)) {
        PurpleChat *chat = (PurpleChat *)node;
        const char *name = g_hash_table_lookup(purple_chat_get_components(chat), "name");
        if (name != NULL) {
            set_sounds(purple_chat_get_account(chat), name, GPOINTER_TO_INT(data));
        }
    }
}

/*
 * In a group's menu: its sounds turned off or on, as Pidgin's own switch does, and once so, handed
 * back to the phone.
 */
static void extended_menu(PurpleBlistNode *node, GList **menu, gpointer data) {
    if (!PURPLE_BLIST_NODE_IS_CHAT(node) || !is_ours(purple_chat_get_account((PurpleChat *)node))) {
        return;
    }
    if (purple_blist_node_get_bool(node, "gtk-mute-sound")) {
        *menu = g_list_append(*menu, purple_menu_action_new("Sounds on", PURPLE_CALLBACK(sounds_picked), GINT_TO_POINTER(SOUNDS_ON), NULL));
    } else {
        *menu = g_list_append(*menu, purple_menu_action_new("Sounds off", PURPLE_CALLBACK(sounds_picked), GINT_TO_POINTER(SOUNDS_OFF), NULL));
    }
    if (is_set_in_pidgin(node, NULL, purple_blist_node_get_bool(node, "gtk-mute-sound"))) {
        *menu = g_list_append(*menu, purple_menu_action_new("Sounds as on the phone", PURPLE_CALLBACK(sounds_picked), GINT_TO_POINTER(SOUNDS_PHONE), NULL));
    }
}

/*
 * Connected once the core is up: a protocol plug-in is loaded before purple's conversations are,
 * and connecting to their signals then fails.
 */
static gboolean connect_signals(gpointer plugin) {
    connect_source = 0;
    void *conversations = purple_conversations_get_handle();
    purple_signal_connect(conversations, "conversation-created", plugin, PURPLE_CALLBACK(conversation_created), NULL);
    purple_signal_connect(conversations, "receiving-chat-msg", plugin, PURPLE_CALLBACK(receiving_chat_msg), NULL);
    purple_signal_connect(conversations, "conversation-updated", plugin, PURPLE_CALLBACK(conversation_updated), NULL);
    purple_signal_connect(purple_blist_get_handle(), "blist-node-extended-menu", plugin, PURPLE_CALLBACK(extended_menu), NULL);
    return FALSE;
}

void gowhatsapp_pidgin_tray_init(PurplePlugin *plugin) {
    if (!purple_strequal(purple_core_get_ui(), "gtk-gaim") || tray_handle != NULL) {
        return;
    }
    GModule *self = g_module_open(NULL, 0);
    if (self == NULL) {
        return;
    }
    gboolean found =
        LOOK_UP(self, pidgin_conversations_get_conv_ui_ops) &&
        LOOK_UP(self, pidgin_conv_window_get_active_gtkconv) &&
        LOOK_UP(self, gtk_check_menu_item_set_active) &&
        LOOK_UP(self, gtk_check_menu_item_get_active);
    g_module_close(self);
    if (!found) {
        purple_debug_warning(GOWHATSAPP_NAME, "Cannot alert the tray of groups' messages: some of Pidgin or GTK is not found\n");
        return;
    }
    tray_handle = plugin;
    connect_source = g_idle_add(connect_signals, plugin);
}

// its signals are disconnected as the plug-in unloads, all at once
void gowhatsapp_pidgin_tray_uninit(void) {
    if (connect_source != 0) {
        g_source_remove(connect_source);
        connect_source = 0;
    }
    if (sounds_back_source != 0) {
        g_source_remove(sounds_back_source);
        sounds_back(NULL);
    }
    tray_handle = NULL;
}

#else

void gowhatsapp_pidgin_tray_init(PurplePlugin *plugin) {
}

void gowhatsapp_pidgin_tray_uninit(void) {
}

#endif
