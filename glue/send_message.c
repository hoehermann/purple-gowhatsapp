#include "gowhatsapp.h"
#include "libwhatsmeow.h"
#include "pidgin_edit.h"
#include "pidgin_reply.h"

static int
send_message(PurpleConnection *pc, const gchar *who, const gchar *message, gboolean is_group) {
    PurpleAccount *account = purple_connection_get_account(pc);
    char *w = (char *)who; // cgo does not suport const
    char *m = (char *)message; // cgo does not suport const
    return gowhatsapp_go_send_message(account, w, m, is_group);
}

/*
 * A message sent while the conversation's reply bar is up answers the message it names, as the
 * "?reply" command does.
 */
static int
send_text(PurpleConnection *pc, PurpleConversation *conv, const gchar *who, const gchar *message, gboolean is_group) {
    char *reply_to = conv != NULL ? pidgin_ui_reply_take(conv) : NULL;
    if (reply_to == NULL) {
        return send_message(pc, who, message, is_group);
    }
    char *command = g_strdup_printf("?reply %s %s", reply_to, message);
    int sent = send_message(pc, who, command, is_group);
    g_free(command);
    g_free(reply_to);
    return sent;
}

/*
 * A message sent while one of ours is edited in Pidgin's input field is that message's new text.
 * Nothing is echoed: the edit is shown in the message's place.
 */
static gboolean
send_edit(PurpleConnection *pc, PurpleConversation *conv, const gchar *who, const gchar *message, gboolean is_group) {
    char *id = conv != NULL ? gowhatsapp_pidgin_take_edit(conv) : NULL;
    if (id == NULL) {
        return FALSE;
    }
    char *command = g_strdup_printf("?edit %s %s", id, message);
    send_message(pc, who, command, is_group);
    g_free(command);
    g_free(id);
    return TRUE;
}

int
gowhatsapp_send_im(PurpleConnection *pc, const gchar *who, const gchar *message, PurpleMessageFlags flags) {
    PurpleConversation *conv = purple_find_conversation_with_account(PURPLE_CONV_TYPE_IM, who, purple_connection_get_account(pc));
    if (send_edit(pc, conv, who, message, FALSE)) {
        return 0;
    }
    if (is_command(message)) {
        return execute_command(pc, message, who, NULL);
    } else {
        int sent = send_text(pc, conv, who, message, FALSE);
        if (sent > 0) {
            // libpurple writes the echo once this returns: marked as the message sent
            char *id = gowhatsapp_go_last_sent_id(purple_connection_get_account(pc));
            gowhatsapp_pidgin_echo_message(id);
            free(id);
        }
        return sent;
    }
}

int
gowhatsapp_send_chat(
    PurpleConnection *pc, int id, const gchar *message, PurpleMessageFlags flags
) {
    PurpleConversation *conv = purple_find_chat(pc, id);
    if (conv != NULL) {
        gchar *who = (gchar *)purple_conversation_get_data(conv, "name");
        if (who != NULL) {
            if (send_edit(pc, conv, who, message, TRUE)) {
                return 0;
            }
            if (is_command(message)) {
                return execute_command(pc, message, who, conv);
            } else {
                int ret = send_text(pc, conv, who, message, TRUE);
                if (ret > 0) {
                    // Group chats need an explicit local echo since the implicit echo is implemented for direct messages only.
                    // See https://keep.imfreedom.org/pidgin/pidgin/file/v2.14.12/libpurple/conversation.c#l191.
                    PurpleConvChat *conv_chat = purple_conversation_get_chat_data(conv);
                    PurpleAccount *account = purple_conversation_get_account(conv);
                    // marked as the message sent, where its ID is known by now
                    char *id = gowhatsapp_go_last_sent_id(account);
                    gowhatsapp_pidgin_writing_message(id);
                    purple_conv_chat_write(conv_chat, purple_account_get_username(account), message, flags, time(NULL));
                    gowhatsapp_pidgin_writing_message(NULL);
                    free(id);
                }
                return ret;
            }
        }
    }
    return -6; // a negative value to indicate failure. chose ENXIO "no such address"
}
