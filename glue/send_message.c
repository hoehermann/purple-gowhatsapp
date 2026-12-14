#include "gowhatsapp.h"
#include "constants.h"
#include "libwhatsmeow.h"
#include "pidgin_edit.h"
#include "pidgin_reply.h"

// what Pidgin takes for where a message's body starts, after a header of its own
#define WORD_JOINER "\xe2\x81\xa0"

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
send_text(PurpleConnection *pc, PurpleConversation *conv, const gchar *who, const gchar *message, gboolean is_group, char **quote) {
    *quote = NULL;
    char *reply_to = conv != NULL ? pidgin_ui_reply_take(conv) : NULL;
    if (reply_to == NULL) {
        return send_message(pc, who, message, is_group);
    }
    // echoed before it is sent, with no ID to take its quote by: the quote of what it answers,
    // taken before the sending may put it out of the cache
    PurpleAccount *account = purple_connection_get_account(pc);
    if (purple_strequal(purple_account_get_string(account, GOWHATSAPP_ECHO_OPTION, GOWHATSAPP_ECHO_CHOICE_ON_SUCCESS), GOWHATSAPP_ECHO_CHOICE_IMMEDIATELY)) {
        *quote = gowhatsapp_go_reply_quote(account, (char *)who, reply_to); // cgo does not suport const
    }
    char *command = g_strdup_printf("?reply %s %s", reply_to, message);
    int sent = send_message(pc, who, command, is_group);
    g_free(command);
    g_free(reply_to);
    if (sent <= 0) {
        free(*quote); // from Go's C.CString
        *quote = NULL;
    }
    return sent;
}

gboolean
gowhatsapp_reply_with_file(PurpleAccount *account, const char *who) {
    PurpleConversation *conv = who != NULL ? purple_find_conversation_with_account(PURPLE_CONV_TYPE_ANY, who, account) : NULL;
    char *reply_to = conv != NULL ? pidgin_ui_reply_take(conv) : NULL;
    if (reply_to == NULL) {
        return TRUE;
    }
    char *error = gowhatsapp_go_reply_with_next_file(account, (char *)who, reply_to); // cgo does not suport const
    g_free(reply_to);
    if (error != NULL) {
        purple_xfer_error(PURPLE_XFER_SEND, account, who, error);
        free(error); // from Go's C.CString
        return FALSE;
    }
    return TRUE;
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

// the quote the echo written next starts with, if it is a reply's
static char *echo_quote = NULL;

// the quote, from Go, for the echo written next; freed here
static void
keep_echo_quote(char *quote) {
    g_free(echo_quote);
    echo_quote = NULL;
    if (quote != NULL) {
        echo_quote = g_strdup(quote);
        free(quote);
    }
}

void
gowhatsapp_echo_quote(const char *id) {
    keep_echo_quote(id != NULL ? gowhatsapp_go_take_sent_quote((char *)id) : NULL); // cgo does not suport const
}

// the echo's quote: the one taken as it was sent, if echoed at once, else the one of its ID
static void
echo_quote_of(const char *id, char *quote) {
    if (quote != NULL) {
        keep_echo_quote(quote);
    } else {
        gowhatsapp_echo_quote(id);
    }
}

/*
 * One's own message sent from here, as libpurple is about to log and show it: a reply's starts
 * with the quote of what it answers, as a reply received does, the quote's word joiner marking
 * where its body starts. One typed in it marks nothing, and is taken out.
 */
static gboolean
writing_sent(PurpleAccount *account, const char *who, char **message, PurpleConversation *conv, PurpleMessageFlags flags) {
    if (!purple_strequal(purple_account_get_protocol_id(account), GOWHATSAPP_PRPL_ID)
        || !(flags & PURPLE_MESSAGE_SEND) || (flags & PURPLE_MESSAGE_REMOTE_SEND)) {
        return FALSE;
    }
    char **parts = g_strsplit(*message, WORD_JOINER, -1);
    char *text = g_strjoinv("", parts);
    g_strfreev(parts);
    g_free(*message);
    *message = echo_quote != NULL ? g_strconcat(echo_quote, text, NULL) : g_strdup(text);
    g_free(text);
    gowhatsapp_echo_quote(NULL);
    return FALSE;
}

static guint connect_source = 0;

// libpurple loads protocol plug-ins before it registers its conversations' signals
static gboolean
connect_signals(gpointer plugin) {
    connect_source = 0;
    purple_signal_connect(purple_conversations_get_handle(), "writing-im-msg", plugin, PURPLE_CALLBACK(writing_sent), NULL);
    purple_signal_connect(purple_conversations_get_handle(), "writing-chat-msg", plugin, PURPLE_CALLBACK(writing_sent), NULL);
    return FALSE;
}

void
gowhatsapp_send_init(PurplePlugin *plugin) {
    connect_source = g_idle_add(connect_signals, plugin);
}

void
gowhatsapp_send_uninit(void) {
    gowhatsapp_echo_quote(NULL);
    if (connect_source != 0) {
        g_source_remove(connect_source);
        connect_source = 0;
    }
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
        char *quote;
        int sent = send_text(pc, conv, who, message, FALSE, &quote);
        if (sent > 0) {
            // libpurple writes the echo once this returns: marked as the message sent
            char *id = gowhatsapp_go_last_sent_id(purple_connection_get_account(pc));
            gowhatsapp_pidgin_echo_message(id);
            echo_quote_of(id, quote);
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
                char *quote;
                int ret = send_text(pc, conv, who, message, TRUE, &quote);
                if (ret > 0) {
                    // Group chats need an explicit local echo since the implicit echo is implemented for direct messages only.
                    // See https://keep.imfreedom.org/pidgin/pidgin/file/v2.14.12/libpurple/conversation.c#l191.
                    PurpleConvChat *conv_chat = purple_conversation_get_chat_data(conv);
                    PurpleAccount *account = purple_conversation_get_account(conv);
                    // marked as the message sent, where its ID is known by now
                    char *id = gowhatsapp_go_last_sent_id(account);
                    gowhatsapp_pidgin_writing_message(id);
                    echo_quote_of(id, quote);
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
