#include "gowhatsapp.h"
#include "constants.h"
#include "pidgin_edit.h"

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
 * the account. The notice of the deletion is a message of its own.
 */
void gowhatsapp_show_deletion(gowhatsapp_message_t *gwamsg) {
    PurpleConversation *conv = purple_find_conversation_with_account(gwamsg->isGroup ? PURPLE_CONV_TYPE_CHAT : PURPLE_CONV_TYPE_IM, gwamsg->remoteJid, gwamsg->account);
    if (conv != NULL) {
        gowhatsapp_pidgin_delete_message(conv, gwamsg->messageId, purple_account_get_bool(gwamsg->account, GOWHATSAPP_KEEP_DELETED_MESSAGES_OPTION, TRUE));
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
    char *notice = g_strdup_printf("%s: %s", edited, gwamsg->text);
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
