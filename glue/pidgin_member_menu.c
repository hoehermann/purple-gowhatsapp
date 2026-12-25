#include "pidgin_member_menu.h"
#include "gowhatsapp.h"
#include "member_mute.h"

#ifdef GOWHATSAPP_PIDGIN_UI

#include <gmodule.h>
#include <gtkconv.h>
#include <gtkconvwin.h>

/*
 * Pidgin makes a member's menu as the right button is pressed on the member, just after telling
 * of it (chat-nick-clicked), or as the menu key is pressed on the member selected (untold: caught
 * as the list's popup-menu comes, before Pidgin's handler), and shows it: the member so found is
 * kept until then, and the menu shown next, a popup of its own (not a submenu), gets the submenu
 * at its end. Forgotten once Pidgin is done with the press, in case no menu came.
 */

static void *(*p_pidgin_conversations_get_handle)(void);
static PurpleConversationUiOps *(*p_pidgin_conversations_get_conv_ui_ops)(void);
static PidginConversation *(*p_pidgin_conv_window_get_active_gtkconv)(const PidginWindow *win);
static GType (*p_gtk_widget_get_type)(void);
static GType (*p_gtk_menu_get_type)(void);
static GtkWidget *(*p_gtk_menu_get_attach_widget)(GtkMenu *menu);
static GtkWidget *(*p_gtk_menu_new)(void);
static GtkWidget *(*p_gtk_menu_item_new_with_label)(const gchar *label);
static GtkWidget *(*p_gtk_check_menu_item_new_with_label)(const gchar *label);
static void (*p_gtk_check_menu_item_set_active)(GtkCheckMenuItem *item, gboolean is_active);
static gboolean (*p_gtk_check_menu_item_get_active)(GtkCheckMenuItem *item);
static GtkWidget *(*p_gtk_separator_menu_item_new)(void);
static void (*p_gtk_menu_item_set_submenu)(GtkMenuItem *menu_item, GtkWidget *submenu);
static void (*p_gtk_menu_shell_append)(GtkMenuShell *menu_shell, GtkWidget *child);
static void (*p_gtk_widget_show_all)(GtkWidget *widget);
static GtkTreeSelection *(*p_gtk_tree_view_get_selection)(GtkTreeView *tree_view);
static gboolean (*p_gtk_tree_selection_get_selected)(GtkTreeSelection *selection, GtkTreeModel **model, GtkTreeIter *iter);
static void (*p_gtk_tree_model_get)(GtkTreeModel *tree_model, GtkTreeIter *iter, ...);

#define LOOK_UP(module, name) g_module_symbol(module, #name, (gpointer *)&p_##name)

static void *menu_handle = NULL;
static guint connect_source = 0;
static guint show_signal = 0;
static gulong show_hook = 0;
static guint popup_signal = 0;
static gulong popup_hook = 0;

// the member whose menu is being made
static struct {
    PurpleAccount *account;
    char *chat;
    char *who;
    char *alias;
    guint forget;
} pending = {NULL, NULL, NULL, NULL, 0};

static void forget_pending(void) {
    g_free(pending.chat);
    g_free(pending.who);
    g_free(pending.alias);
    pending.account = NULL;
    pending.chat = pending.who = pending.alias = NULL;
}

static gboolean forget_pending_later(gpointer data) {
    pending.forget = 0;
    forget_pending();
    return FALSE;
}

// a switch: whose, and which
typedef struct {
    PurpleAccount *account;
    char *chat;
    char *who;
    member_mute mute;
} mute_switch;

static void mute_switch_free(gpointer data, GClosure *closure) {
    mute_switch *sw = data;
    g_free(sw->chat);
    g_free(sw->who);
    g_free(sw);
}

static void mute_toggled(GtkCheckMenuItem *item, gpointer data) {
    mute_switch *sw = data;
    gowhatsapp_member_mute_set(sw->account, sw->chat, sw->who, sw->mute, p_gtk_check_menu_item_get_active(item));
}

// whether added: only if the setting can be kept
static gboolean add_switch(GtkWidget *submenu, member_mute mute, const char *format) {
    if (!gowhatsapp_member_mute_possible(pending.account, pending.chat, pending.who, mute)) {
        return FALSE;
    }
    char *label = g_strdup_printf(format, pending.alias);
    GtkWidget *item = p_gtk_check_menu_item_new_with_label(label);
    g_free(label);
    p_gtk_check_menu_item_set_active((GtkCheckMenuItem *)item, gowhatsapp_member_mute_get(pending.account, pending.chat, pending.who, mute));
    mute_switch *sw = g_new0(mute_switch, 1);
    sw->account = pending.account;
    sw->chat = g_strdup(pending.chat);
    sw->who = g_strdup(pending.who);
    sw->mute = mute;
    g_signal_connect_data(item, "toggled", G_CALLBACK(mute_toggled), sw, mute_switch_free, 0);
    p_gtk_menu_shell_append((GtkMenuShell *)submenu, item);
    return TRUE;
}

static gboolean menu_shown(GSignalInvocationHint *hint, guint count, const GValue *params, gpointer data) {
    GObject *widget = count > 0 ? g_value_get_object(&params[0]) : NULL;
    if (pending.who == NULL || widget == NULL ||
        !g_type_check_instance_is_a((GTypeInstance *)widget, p_gtk_menu_get_type()) ||
        p_gtk_menu_get_attach_widget((GtkMenu *)widget) != NULL) {
        return TRUE;
    }
    GtkWidget *menu = (GtkWidget *)widget;
    GtkWidget *submenu = p_gtk_menu_new();
    gboolean any = add_switch(submenu, MEMBER_MUTED, "Mute %s");
    any |= add_switch(submenu, MEMBER_MUTED_HERE, "Mute %s in this group");
    any |= add_switch(submenu, MEMBER_MENTIONS_MUTED, "Mute mentions by %s");
    any |= add_switch(submenu, MEMBER_MENTIONS_MUTED_HERE, "Mute mentions by %s in this group");
    forget_pending();
    if (!any) {
        g_object_ref_sink(submenu);
        g_object_unref(submenu);
        return TRUE;
    }
    GtkWidget *separator = p_gtk_separator_menu_item_new();
    GtkWidget *item = p_gtk_menu_item_new_with_label("Mute");
    p_gtk_menu_item_set_submenu((GtkMenuItem *)item, submenu);
    p_gtk_menu_shell_append((GtkMenuShell *)menu, separator);
    p_gtk_menu_shell_append((GtkMenuShell *)menu, item);
    p_gtk_widget_show_all(separator);
    p_gtk_widget_show_all(item);
    return TRUE;
}

// the member whose menu comes next, unless it is the user
static void member_picked(PurpleConversation *conv, const char *who) {
    PurpleAccount *account = conv != NULL ? purple_conversation_get_account(conv) : NULL;
    if (who == NULL || account == NULL ||
        !purple_strequal(purple_account_get_protocol_id(account), GOWHATSAPP_PRPL_ID) ||
        purple_conversation_get_type(conv) != PURPLE_CONV_TYPE_CHAT) {
        return;
    }
    PurpleConvChat *chat = PURPLE_CONV_CHAT(conv);
    if (purple_strequal(purple_conv_chat_get_nick(chat), who)) {
        return;
    }
    forget_pending();
    pending.account = account;
    pending.chat = g_strdup(purple_conversation_get_name(conv));
    pending.who = g_strdup(who);
    PurpleBuddy *buddy = gowhatsapp_member_buddy(account, who);
    PurpleConvChatBuddy *member = purple_conv_chat_cb_find(chat, who);
    const char *alias = buddy != NULL ? purple_buddy_get_contact_alias(buddy) : member != NULL ? member->alias : NULL;
    pending.alias = g_strdup(alias != NULL && *alias != '\0' ? alias : who);
    if (pending.forget == 0) {
        pending.forget = g_idle_add(forget_pending_later, NULL);
    }
}

static gboolean nick_clicked(PurpleConversation *conv, const char *who, guint button, gpointer data) {
    if (button == 3) {
        member_picked(conv, who);
    }
    return FALSE;
}

// the menu key on a group's list of members: the member selected there
static gboolean popup_asked(GSignalInvocationHint *hint, guint count, const GValue *params, gpointer data) {
    GObject *widget = count > 0 ? g_value_get_object(&params[0]) : NULL;
    if (widget == NULL) {
        return TRUE;
    }
    for (GList *c = purple_get_chats(); c != NULL; c = c->next) {
        PurpleConversation *conv = c->data;
        if (purple_conversation_get_ui_ops(conv) != p_pidgin_conversations_get_conv_ui_ops()) {
            continue;
        }
        PidginConversation *gtkconv = PIDGIN_CONVERSATION(conv);
        if (gtkconv == NULL || gtkconv->u.chat == NULL || (GObject *)gtkconv->u.chat->list != widget) {
            continue;
        }
        GtkTreeModel *model = NULL;
        GtkTreeIter iter;
        if (p_gtk_tree_selection_get_selected(p_gtk_tree_view_get_selection((GtkTreeView *)widget), &model, &iter)) {
            gchar *who = NULL;
            p_gtk_tree_model_get(model, &iter, CHAT_USERS_NAME_COLUMN, &who, -1);
            member_picked(conv, who);
            g_free(who);
        }
        break;
    }
    return TRUE;
}

// an open conversation's sounds, as Pidgin's switch there has them
static void conv_sounds(PurpleConversation *conv, gboolean on) {
    if (conv == NULL || purple_conversation_get_ui_ops(conv) != p_pidgin_conversations_get_conv_ui_ops()) {
        return;
    }
    PidginConversation *gtkconv = PIDGIN_CONVERSATION(conv);
    if (gtkconv->make_sound != on) {
        gtkconv->make_sound = on;
        PidginWindow *win = gtkconv->win;
        if (win != NULL && win->menu.sounds != NULL && p_pidgin_conv_window_get_active_gtkconv(win) == gtkconv) {
            p_gtk_check_menu_item_set_active((GtkCheckMenuItem *)win->menu.sounds, on);
        }
    }
}

// the buddy muted everywhere: the open conversations of its contact, whose switch it is
static void mute_changed(PurpleAccount *account, const char *chat, const char *who, member_mute mute) {
    if (mute != MEMBER_MUTED) {
        return;
    }
    gboolean on = !gowhatsapp_member_mute_get(account, chat, who, MEMBER_MUTED);
    PurpleBuddy *buddy = gowhatsapp_member_buddy(account, who);
    PurpleContact *contact = buddy != NULL ? purple_buddy_get_contact(buddy) : NULL;
    if (contact == NULL) {
        conv_sounds(purple_find_conversation_with_account(PURPLE_CONV_TYPE_IM, who, account), on);
        return;
    }
    for (PurpleBlistNode *n = purple_blist_node_get_first_child(&contact->node); n != NULL; n = purple_blist_node_get_sibling_next(n)) {
        if (PURPLE_BLIST_NODE_IS_BUDDY(n)) {
            PurpleBuddy *b = (PurpleBuddy *)n;
            conv_sounds(purple_find_conversation_with_account(PURPLE_CONV_TYPE_IM, purple_buddy_get_name(b), purple_buddy_get_account(b)), on);
        }
    }
}

/*
 * Connected once the core is up: a protocol plug-in is loaded before Pidgin's conversations are,
 * and connecting to their signals then fails.
 */
static gboolean connect_signals(gpointer plugin) {
    connect_source = 0;
    purple_signal_connect(p_pidgin_conversations_get_handle(), "chat-nick-clicked", plugin, PURPLE_CALLBACK(nick_clicked), NULL);
    // GTK's widgets may not have their signals yet as the plug-in loads, either
    show_signal = g_signal_lookup("show", p_gtk_widget_get_type());
    show_hook = show_signal ? g_signal_add_emission_hook(show_signal, 0, menu_shown, NULL, NULL) : 0;
    if (show_hook == 0) {
        purple_debug_warning(GOWHATSAPP_NAME, "Cannot add to the menus of groups' members: GTK's \"show\" is not found\n");
    }
    popup_signal = g_signal_lookup("popup-menu", p_gtk_widget_get_type());
    popup_hook = popup_signal ? g_signal_add_emission_hook(popup_signal, 0, popup_asked, NULL, NULL) : 0;
    return FALSE;
}

void gowhatsapp_pidgin_member_menu_init(PurplePlugin *plugin) {
    if (!purple_strequal(purple_core_get_ui(), "gtk-gaim") || menu_handle != NULL) {
        return;
    }
    GModule *self = g_module_open(NULL, 0);
    if (self == NULL) {
        return;
    }
    gboolean found =
        LOOK_UP(self, pidgin_conversations_get_handle) &&
        LOOK_UP(self, pidgin_conversations_get_conv_ui_ops) &&
        LOOK_UP(self, pidgin_conv_window_get_active_gtkconv) &&
        LOOK_UP(self, gtk_widget_get_type) &&
        LOOK_UP(self, gtk_menu_get_type) &&
        LOOK_UP(self, gtk_menu_get_attach_widget) &&
        LOOK_UP(self, gtk_menu_new) &&
        LOOK_UP(self, gtk_menu_item_new_with_label) &&
        LOOK_UP(self, gtk_check_menu_item_new_with_label) &&
        LOOK_UP(self, gtk_check_menu_item_set_active) &&
        LOOK_UP(self, gtk_check_menu_item_get_active) &&
        LOOK_UP(self, gtk_separator_menu_item_new) &&
        LOOK_UP(self, gtk_menu_item_set_submenu) &&
        LOOK_UP(self, gtk_menu_shell_append) &&
        LOOK_UP(self, gtk_widget_show_all) &&
        LOOK_UP(self, gtk_tree_view_get_selection) &&
        LOOK_UP(self, gtk_tree_selection_get_selected) &&
        LOOK_UP(self, gtk_tree_model_get);
    g_module_close(self);
    if (!found) {
        purple_debug_warning(GOWHATSAPP_NAME, "Cannot add to the menus of groups' members: some of Pidgin or GTK is not found\n");
        return;
    }
    menu_handle = plugin;
    connect_source = g_idle_add(connect_signals, plugin);
    gowhatsapp_member_mute_changed = mute_changed;
}

// its signals are disconnected as the plug-in unloads, all at once
void gowhatsapp_pidgin_member_menu_uninit(void) {
    if (connect_source != 0) {
        g_source_remove(connect_source);
        connect_source = 0;
    }
    if (show_hook != 0) {
        g_signal_remove_emission_hook(show_signal, show_hook);
        show_hook = 0;
    }
    if (popup_hook != 0) {
        g_signal_remove_emission_hook(popup_signal, popup_hook);
        popup_hook = 0;
    }
    if (pending.forget != 0) {
        g_source_remove(pending.forget);
        pending.forget = 0;
    }
    forget_pending();
    gowhatsapp_member_mute_changed = NULL;
    menu_handle = NULL;
}

#else

void gowhatsapp_pidgin_member_menu_init(PurplePlugin *plugin) {
}

void gowhatsapp_pidgin_member_menu_uninit(void) {
}

#endif
