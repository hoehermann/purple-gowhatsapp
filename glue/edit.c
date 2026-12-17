#include "gowhatsapp.h"
#include "constants.h"
#include "pidgin_edit.h"
#include "log_wipe.h"

// The name a message's author goes by in the conversation
static char *sender_name(PurpleAccount *account, const char *senderJid, const char *pushName) {
    if (purple_strequal(purple_account_get_username(account), senderJid)) {
        // ours: as the account's alias has it, or else the name we go by on WhatsApp, not our number
        const char *alias = purple_account_get_alias(account);
        PurpleConnection *connection = purple_account_get_connection(account);
        const char *display_name = connection != NULL ? purple_connection_get_display_name(connection) : NULL;
        if (alias != NULL && alias[0]) {
            return g_strdup(alias);
        }
        if (pushName != NULL && pushName[0]) {
            return g_strdup(pushName);
        }
        return g_strdup(display_name != NULL && display_name[0] ? display_name : purple_account_get_username(account));
    }
    PurpleBuddy *buddy = purple_find_buddy(account, senderJid);
    if (buddy != NULL) {
        return g_strdup(purple_buddy_get_alias(buddy));
    }
    return g_strdup(pushName != NULL && pushName[0] ? pushName : senderJid);
}

// When the message was sent, as Pidgin's header of a message shows it
static char *sent_at(time_t timestamp) {
    // copied: localtime() keeps its result in one place for all its calls
    struct tm sent = *localtime(&timestamp);
    // with the date, unless sent today
    time_t now = time(NULL);
    struct tm today = *localtime(&now);
    gboolean same_day = sent.tm_year == today.tm_year && sent.tm_yday == today.tm_yday;
    return g_strdup(same_day ? purple_time_format(&sent) : purple_date_format_long(&sent));
}

/*
 * The line of a message's reactions, under it in Pidgin's window: in a conversation open already
 * only, as reactions open none. Elsewhere, the reactions are told as messages only.
 */
void gowhatsapp_show_reactions(gowhatsapp_message_t *gwamsg) {
    PurpleConversation *conv = purple_find_conversation_with_account(gwamsg->isGroup ? PURPLE_CONV_TYPE_CHAT : PURPLE_CONV_TYPE_IM, gwamsg->remoteJid, gwamsg->account);
    if (conv != NULL) {
        gowhatsapp_pidgin_show_reactions(conv, gwamsg->messageId, gwamsg->text);
    }
}

/*
 * A message was deleted for everyone: Pidgin's window strikes it out, or takes it out, as set for
 * the account. The notice of the deletion is a message of its own. Wiped (subtype), it is blanked
 * in the logs, from when it was sent (original_timestamp, 0 if not known) on, and in the window.
 */
void gowhatsapp_show_deletion(gowhatsapp_message_t *gwamsg) {
    PurpleConversationType type = gwamsg->isGroup ? PURPLE_CONV_TYPE_CHAT : PURPLE_CONV_TYPE_IM;
    PurpleConversation *conv = purple_find_conversation_with_account(type, gwamsg->remoteJid, gwamsg->account);
    gboolean wipe = gwamsg->subtype != 0;
    if (conv != NULL) {
        gboolean keep = gowhatsapp_keeps_deleted(gwamsg->account, gwamsg->remoteJid, gwamsg->isGroup);
        if (keep && wipe) {
            gowhatsapp_pidgin_blank_message(conv, gwamsg->messageId);
        } else {
            gowhatsapp_pidgin_delete_message(conv, gwamsg->messageId, keep);
        }
    }
    if (wipe) {
        // a minute before, as the log may have been begun by the clock of another
        wipeLoggedMessage(gwamsg->account, type, conv != NULL ? purple_conversation_get_name(conv) : gwamsg->remoteJid, gwamsg->original_timestamp > 60 ? gwamsg->original_timestamp - 60 : 0, gwamsg->messageId);
    }
}

enum { DELETED_AS_ACCOUNT = 0, DELETED_KEPT = 1, DELETED_REMOVED = 2 };

static PurpleBlistNode *chat_node(PurpleAccount *account, const char *chat, gboolean isGroup) {
    if (isGroup) {
        PurpleChat *blist_chat = gowhatsapp_find_blist_chat(account, chat);
        return blist_chat != NULL ? &blist_chat->node : NULL;
    }
    PurpleBuddy *buddy = purple_find_buddy(account, chat);
    return buddy != NULL ? &buddy->node : NULL;
}

static int node_keeps_deleted(PurpleBlistNode *node) {
    return node != NULL ? purple_blist_node_get_int(node, GOWHATSAPP_KEEP_DELETED_NODE_KEY) : DELETED_AS_ACCOUNT;
}

/*
 * Whether messages deleted for everyone are struck out (else taken out): as set for the contact or
 * the group chat in the buddy list, else as set for the account.
 */
gboolean gowhatsapp_keeps_deleted(PurpleAccount *account, const char *chat, gboolean isGroup) {
    switch (node_keeps_deleted(chat_node(account, chat, isGroup))) {
    case DELETED_KEPT:
        return TRUE;
    case DELETED_REMOVED:
        return FALSE;
    }
    return purple_account_get_bool(account, GOWHATSAPP_KEEP_DELETED_MESSAGES_OPTION, TRUE);
}

/*
 * The node a chat's choice is kept on, for a node of it in the buddy list: the one found by its
 * name, as it is when read, should a contact be in several groups; NULL if not of this plug-in
 */
static PurpleBlistNode *choice_node(PurpleBlistNode *node, PurpleAccount **account, const char **chat, gboolean *isGroup) {
    *account = NULL;
    *chat = NULL;
    *isGroup = FALSE;
    if (PURPLE_BLIST_NODE_IS_BUDDY(node)) {
        *account = purple_buddy_get_account((PurpleBuddy *)node);
        *chat = purple_buddy_get_name((PurpleBuddy *)node);
    } else if (PURPLE_BLIST_NODE_IS_CHAT(node)) {
        *account = purple_chat_get_account((PurpleChat *)node);
        *chat = g_hash_table_lookup(purple_chat_get_components((PurpleChat *)node), "name");
        *isGroup = TRUE;
    }
    if (*account == NULL || *chat == NULL || !purple_strequal(purple_account_get_protocol_id(*account), GOWHATSAPP_PRPL_ID)) {
        return NULL;
    }
    PurpleBlistNode *found = chat_node(*account, *chat, *isGroup);
    return found != NULL ? found : node;
}

/*
 * Whether messages deleted for everyone, one's own or others', are wiped from the logs: as set for
 * the contact or the group chat (node, if any), else as set for the account
 */
gboolean wipesDeletedMessages(PurpleAccount *account, PurpleBlistNode *node, gboolean own) {
    const char *set = node != NULL ? purple_blist_node_get_string(node, own ? GOWHATSAPP_WIPE_OWN_DELETED_NODE_KEY : GOWHATSAPP_WIPE_OTHERS_DELETED_NODE_KEY) : NULL;
    if (purple_strequal(set, "wipe")) {
        return TRUE;
    }
    if (purple_strequal(set, "keep")) {
        return FALSE;
    }
    return purple_account_get_bool(account, own ? GOWHATSAPP_WIPE_OWN_DELETED_OPTION : GOWHATSAPP_WIPE_OTHERS_DELETED_OPTION, own);
}

void setWipesDeletedMessages(PurpleBlistNode *node, gboolean own, gboolean wipe) {
    purple_blist_node_set_string(node, own ? GOWHATSAPP_WIPE_OWN_DELETED_NODE_KEY : GOWHATSAPP_WIPE_OTHERS_DELETED_NODE_KEY, wipe ? "wipe" : "keep");
}

gboolean gowhatsapp_wipes_deleted(PurpleAccount *account, const char *chat, gboolean isGroup, gboolean own) {
    return wipesDeletedMessages(account, chat_node(account, chat, isGroup), own);
}

// The data of a menu item choosing to wipe or to keep
#define WIPE_CHOICE(own, wipe) GINT_TO_POINTER(((own) ? 2 : 0) | ((wipe) ? 1 : 0))

static void wipe_picked(PurpleBlistNode *node, gpointer data) {
    PurpleAccount *account;
    const char *chat;
    gboolean isGroup;
    PurpleBlistNode *chosen = choice_node(node, &account, &chat, &isGroup);
    if (chosen != NULL) {
        setWipesDeletedMessages(chosen, (GPOINTER_TO_INT(data) & 2) != 0, (GPOINTER_TO_INT(data) & 1) != 0);
    }
}

static void deleted_picked(PurpleBlistNode *node, gpointer data) {
    PurpleAccount *account;
    const char *chat;
    gboolean isGroup;
    PurpleBlistNode *chosen = choice_node(node, &account, &chat, &isGroup);
    if (chosen != NULL) {
        purple_blist_node_set_int(chosen, GOWHATSAPP_KEEP_DELETED_NODE_KEY, GPOINTER_TO_INT(data));
    }
}

/*
 * In a contact's or a group chat's menu (and so in its conversation's): its messages deleted for
 * everyone struck out or taken out, otherwise than the account has it, or as the account has it again.
 */
static void deleted_menu(PurpleBlistNode *node, GList **menu, gpointer data) {
    PurpleAccount *account;
    const char *chat;
    gboolean isGroup;
    PurpleBlistNode *chosen = choice_node(node, &account, &chat, &isGroup);
    if (chosen == NULL) {
        return;
    }
    if (gowhatsapp_keeps_deleted(account, chat, isGroup)) {
        *menu = g_list_append(*menu, purple_menu_action_new("Take Out Messages Deleted for Everyone", PURPLE_CALLBACK(deleted_picked), GINT_TO_POINTER(DELETED_REMOVED), NULL));
    } else {
        *menu = g_list_append(*menu, purple_menu_action_new("Strike Out Messages Deleted for Everyone", PURPLE_CALLBACK(deleted_picked), GINT_TO_POINTER(DELETED_KEPT), NULL));
    }
    if (node_keeps_deleted(chosen) != DELETED_AS_ACCOUNT) {
        *menu = g_list_append(*menu, purple_menu_action_new("Messages Deleted for Everyone as for the Account", PURPLE_CALLBACK(deleted_picked), GINT_TO_POINTER(DELETED_AS_ACCOUNT), NULL));
    }
    // and whether they are wiped from the logs
    if (wipesDeletedMessages(account, chosen, TRUE)) {
        *menu = g_list_append(*menu, purple_menu_action_new("Keep My Deleted Messages in the Log", PURPLE_CALLBACK(wipe_picked), WIPE_CHOICE(TRUE, FALSE), NULL));
    } else {
        *menu = g_list_append(*menu, purple_menu_action_new("Wipe My Deleted Messages from the Log", PURPLE_CALLBACK(wipe_picked), WIPE_CHOICE(TRUE, TRUE), NULL));
    }
    if (wipesDeletedMessages(account, chosen, FALSE)) {
        *menu = g_list_append(*menu, purple_menu_action_new("Keep Others' Deleted Messages in the Log", PURPLE_CALLBACK(wipe_picked), WIPE_CHOICE(FALSE, FALSE), NULL));
    } else {
        *menu = g_list_append(*menu, purple_menu_action_new("Wipe Others' Deleted Messages from the Log", PURPLE_CALLBACK(wipe_picked), WIPE_CHOICE(FALSE, TRUE), NULL));
    }
}

static guint connect_source = 0;

/*
 * Connected once the core is up: a protocol plug-in is loaded before purple's buddy list is, and
 * connecting to its signals then fails.
 */
static gboolean connect_signals(gpointer plugin) {
    connect_source = 0;
    purple_signal_connect(purple_blist_get_handle(), "blist-node-extended-menu", plugin, PURPLE_CALLBACK(deleted_menu), NULL);
    return FALSE;
}

void gowhatsapp_deletions_init(PurplePlugin *plugin) {
    if (connect_source == 0) {
        connect_source = g_idle_add(connect_signals, plugin);
    }
}

void gowhatsapp_deletions_uninit(void) {
    if (connect_source != 0) {
        g_source_remove(connect_source);
        connect_source = 0;
    }
}

/*
 * A message was edited. Pidgin's window writes the new text over the earlier one, its changes
 * marked, and a line after it in the conversation says it was edited; the log has that line with
 * the new text, after the message as it was. Elsewhere, the line with the new text is all.
 */
void gowhatsapp_show_edit(gowhatsapp_message_t *gwamsg) {
    PurpleAccount *account = gwamsg->account;
    if (purple_account_get_bool(account, GOWHATSAPP_BRIDGE_COMPATIBILITY_OPTION, FALSE)) {
        // a bridge passes on messages only: the new text, said to be an edit
        char *text = g_strdup_printf("[EDIT] %s", gwamsg->text);
        gowhatsapp_display_text_message(account, gwamsg->senderJid, gwamsg->remoteJid, text, gwamsg->timestamp, gwamsg->isGroup, FALSE, gwamsg->name, 0, NULL);
        g_free(text);
        return;
    }
    PurpleConnection *connection = purple_account_get_connection(account);
    PurpleConversation *conv = NULL;
    if (gwamsg->isGroup) {
        conv = gowhatsapp_enter_group_chat(connection, gwamsg->remoteJid, NULL);
    } else {
        conv = purple_find_conversation_with_account(PURPLE_CONV_TYPE_IM, gwamsg->remoteJid, account);
        if (conv == NULL) {
            conv = purple_conversation_new(PURPLE_CONV_TYPE_IM, account, gwamsg->remoteJid);
        }
    }
    if (conv == NULL) {
        return;
    }
    char *name = sender_name(account, gwamsg->senderJid, gwamsg->name);
    char *escaped_name = g_markup_escape_text(name, -1);
    char *when = gwamsg->original_timestamp ? sent_at(gwamsg->original_timestamp) : NULL;
    char *edited = when != NULL ? g_strdup_printf("%s edited the message from %s", escaped_name, when) : g_strdup_printf("%s edited a message", escaped_name);
    // in Pidgin, marked so that the new text, and the message it is of, are found in the log
    char *notice = purple_strequal(purple_core_get_ui(), "gtk-gaim")
        ? g_strdup_printf("%s: " GOWHATSAPP_TEXT_MARKER "%s" GOWHATSAPP_EDIT_MARKER_START "%s" GOWHATSAPP_LOG_MARKER_END, edited, gwamsg->text, gwamsg->messageId)
        : g_strdup_printf("%s: %s", edited, gwamsg->text);
    // as the message itself was written
    char *html = NULL;
    if (purple_account_get_bool(account, GOWHATSAPP_DISPLAY_MESSAGE_ID_OPTION, FALSE)) {
        html = g_strdup_printf("%s <span lang=\"id\">%s</span>", gwamsg->text, gwamsg->messageId);
    } else {
        html = g_strdup(gwamsg->text);
    }
    if (gowhatsapp_pidgin_write_edit(conv, gwamsg->messageId, html)) {
        // the new text is where the message is: the conversation only says it was edited, the log has the new text too
        gboolean logging = conv->logging;
        conv->logging = FALSE;
        purple_conversation_write(conv, NULL, edited, PURPLE_MESSAGE_SYSTEM, gwamsg->timestamp);
        conv->logging = logging;
        gowhatsapp_pidgin_log_only(TRUE);
        purple_conversation_write(conv, NULL, notice, PURPLE_MESSAGE_SYSTEM, gwamsg->timestamp);
        gowhatsapp_pidgin_log_only(FALSE);
    } else {
        purple_conversation_write(conv, NULL, notice, PURPLE_MESSAGE_SYSTEM, gwamsg->timestamp);
    }
    g_free(html);
    g_free(notice);
    g_free(edited);
    g_free(when);
    g_free(escaped_name);
    g_free(name);
}
