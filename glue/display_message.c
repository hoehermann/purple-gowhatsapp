#include "gowhatsapp.h"
#include "constants.h"
#include "pidgin_edit.h"

void gowhatsapp_display_text_message(
    PurpleAccount *account, 
    const gchar * senderJid,
    const gchar * remoteJid,
    const gchar * text,
    const time_t timestamp,
    const gboolean isGroup,
    const gboolean isOutgoing,
    const gchar * name,
    PurpleMessageFlags flags,
    const gchar * messageId
) {
    g_return_if_fail(account != NULL);
    
    PurpleConnection * connection = purple_account_get_connection(account);
    
    if (flags & PURPLE_MESSAGE_SYSTEM) {
        if (senderJid == NULL) {
            senderJid = "system";
        }
        gboolean bridge = purple_account_get_bool(account, GOWHATSAPP_BRIDGE_COMPATIBILITY_OPTION, FALSE);
        if (bridge) {
            // spectrum ignores system messages: strip the system flag
            flags &= ~PURPLE_MESSAGE_SYSTEM;
        } else {
            // normal Procedure: keep system flag, do not log message
            flags |= PURPLE_MESSAGE_NO_LOG;
        }
    }

    if (purple_strequal(purple_account_get_username(account), senderJid)) {
        flags |= PURPLE_MESSAGE_SEND;
        // Note: For outgoing messages (no matter if local echo or sent by other device),
        // PURPLE_MESSAGE_SEND must be set due to how purple_conversation_write is implemented
        if (!isOutgoing) {
            // special handling of messages sent by self incoming from remote, addressing issue #32
            // adjusted for Spectrum, see issue #130
            flags |= PURPLE_MESSAGE_REMOTE_SEND;
        }
    } else {
        flags |= PURPLE_MESSAGE_RECV;
    }

    // add message ID to visible text
    // for https://github.com/Juliaria08 in https://github.com/hoehermann/purple-gowhatsapp/issues/206
    gchar * text_with_id = NULL;
    if (purple_account_get_bool(account, GOWHATSAPP_DISPLAY_MESSAGE_ID_OPTION, FALSE) && messageId != NULL) {
        text_with_id = g_strdup_printf("%s <span lang=\"id\">%s</span>", text, messageId); // MEMCHECK: released here (see below)
    } else {
        text_with_id = g_strdup(text); // MEMCHECK: released here (see below)
    }
    
    // In Pidgin, the log keeps which message a line is, as a comment after it, which the conversation
    // takes out again, so that the line read back from the log can be edited and reacted to too.
    // Not where the message may go on to others, as through a bridge.
    if (messageId != NULL && !(flags & PURPLE_MESSAGE_SYSTEM) && purple_strequal(purple_core_get_ui(), "gtk-gaim") &&
        !purple_account_get_bool(account, GOWHATSAPP_BRIDGE_COMPATIBILITY_OPTION, FALSE)) {
        char *marked = g_strdup_printf("%s" GOWHATSAPP_LOG_MARKER_START "%s" GOWHATSAPP_LOG_MARKER_END, text_with_id, messageId);
        g_free(text_with_id);
        text_with_id = marked;
    }

    // Pidgin's window marks where the message is, so that an edit can be written over it; not a notice about it
    gowhatsapp_pidgin_writing_message(flags & PURPLE_MESSAGE_SYSTEM ? NULL : messageId);
    if (isGroup) {
        gowhatsapp_enter_group_chat(connection, remoteJid, NULL);
        purple_serv_got_chat_in(connection, g_str_hash(remoteJid), senderJid, flags, text_with_id, timestamp);
    } else {
        if (flags & PURPLE_MESSAGE_SEND) {
            // display message sent from own account (other device as well as local echo)
            // cannot use purple_serv_got_im since it sets the flag PURPLE_MESSAGE_RECV
            PurpleConversation *conv = purple_find_conversation_with_account(PURPLE_CONV_TYPE_IM, remoteJid, account);
            if (conv == NULL) {
                conv = purple_conversation_new(PURPLE_CONV_TYPE_IM, account, remoteJid); // MEMCHECK: caller takes ownership
            }
            purple_conv_im_write(purple_conversation_get_im_data(conv), remoteJid, text_with_id, flags, timestamp);
        } else {
            if (purple_account_get_bool(account, GOWHATSAPP_UPDATE_BUDDY_ON_MESSAGE_OPTION, TRUE)) {
                gowhatsapp_ensure_buddy_in_blist(account, remoteJid, name);
            }
            purple_serv_got_im(connection, remoteJid, text_with_id, flags, timestamp);
        }
    }
    gowhatsapp_pidgin_writing_message(NULL);
    
    g_free(text_with_id);
}
