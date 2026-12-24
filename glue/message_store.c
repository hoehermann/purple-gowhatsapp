#include "gowhatsapp.h"
#include "libwhatsmeow.h"
#include "pidgin_edit.h"
#include <glib/gstdio.h>

/*
 * Where a message's line is in Pidgin's log, for the store of messages (message_store.go), which
 * keeps it instead of the message's text: the log's file, and where the line ends in it, as the
 * line was just written. An edit's notice, with the new text, takes the place of its message's.
 * Only for libpurple's own loggers, which write a file.
 */
/*
 * The file a log of Pidgin's HTML logger is written to, open: NULL if none. The writer
 * (purple_log_common_writer) keeps the file open, but not its name: made again as it makes it,
 * kept where the logger's finalize frees it with the log. Only the HTML logger keeps the marks a
 * line is found by; its plain-text one drops them.
 */
static const char *log_path(PurpleLog *log) {
    PurpleLogCommonLoggerData *data = log != NULL ? log->logger_data : NULL;
    if (data == NULL || data->file == NULL || log->logger == NULL || !purple_strequal(log->logger->id, "html")) {
        return NULL;
    }
    if (data->path == NULL) {
        char *dir = purple_log_get_log_dir(log->type, log->name, log->account);
        if (dir == NULL) {
            return NULL;
        }
        struct tm *tm = localtime(&log->time);
        char *tz = g_strdup(purple_escape_filename(purple_utf8_strftime("%Z", tm)));
        char *date = g_strdup(purple_utf8_strftime("%Y-%m-%d.%H%M%S%z", tm));
        char *filename = g_strdup_printf("%s%s.%s", date, tz, log->logger->id);
        data->path = g_build_filename(dir, filename, NULL);
        g_free(filename);
        g_free(date);
        g_free(tz);
        g_free(dir);
    }
    return data->path;
}

// where the log's file ends, the line just written with it, and its path: 0 if it is not one lines are found in
long gowhatsapp_log_place(PurpleLog *log, const char **path) {
    *path = log_path(log);
    if (*path == NULL) {
        return 0;
    }
    PurpleLogCommonLoggerData *data = log->logger_data;
    if (fflush(data->file) != 0 || ferror(data->file)) {
        // not written, or not all of it
        return 0;
    }
    long end = ftell(data->file);
    return end > 0 ? end : 0;
}

void gowhatsapp_store_logged(PurpleLog *log, PurpleAccount *account, const char *id, gboolean edit) {
    const char *path = NULL;
    long end = id != NULL && id[0] != '\0' ? gowhatsapp_log_place(log, &path) : 0;
    if (end > 0) {
        gowhatsapp_go_message_logged(account, (char *)id, (char *)path, end, edit); // cgo does not support const
    }
}

void gowhatsapp_store_logged_conv(PurpleConversation *conv, const char *id, gboolean edit) {
    GList *logs = conv != NULL ? conv->logs : NULL;
    if (logs != NULL) {
        gowhatsapp_store_logged(g_list_last(logs)->data, purple_conversation_get_account(conv), id, edit);
    }
}

// Where the conversation's HTML log file ends now: -1 with none open (not so logged, or it failed)
// The conversation's log being written, by the HTML logger: NULL if none is open
static PurpleLog *html_log(PurpleConversation *conv) {
    GList *logs = conv->logs;
    PurpleLog *log = logs != NULL ? g_list_last(logs)->data : NULL;
    return log_path(log) != NULL ? log : NULL;
}

// Where the conversation's log ends now: -1 if there is none open yet
static long log_end(PurpleConversation *conv) {
    PurpleLog *log = html_log(conv);
    if (log == NULL) {
        return -1;
    }
    PurpleLogCommonLoggerData *data = log->logger_data;
    fflush(data->file);
    return ftell(data->file);
}

/*
 * Whether what the log was given since it ended there has the marker whole, as the conversation
 * filled anew needs it (see gowhatsapp_pidgin_history_cleared): a write failing part way grows
 * the log all the same. Read back from the file.
 */
static gboolean logged_marker(PurpleConversation *conv, long before) {
    PurpleLog *log = html_log(conv);
    PurpleLogCommonLoggerData *data = log != NULL ? log->logger_data : NULL;
    if (data == NULL || fflush(data->file) != 0 || ferror(data->file)) {
        return FALSE;
    }
    long start = MAX(before, 0);
    long end = ftell(data->file);
    if (end <= start) {
        return FALSE;
    }
    FILE *file = g_fopen(data->path, "rb");
    if (file == NULL) {
        return FALSE;
    }
    gsize size = end - start;
    char *written = g_malloc(size + 1);
    gsize got = fseek(file, start, SEEK_SET) == 0 ? fread(written, 1, size, file) : 0;
    written[got] = '\0';
    fclose(file);
    gboolean found = g_strstr_len(written, got, GOWHATSAPP_CLEARED_MARKER) != NULL;
    g_free(written);
    return found;
}

/*
 * Done to a chat on another device (the phone): a message deleted for us is taken out of the
 * conversation; a chat cleared or deleted is emptied, but left open: its logs are still here. Each
 * with a notice in the log, which the log's own lines are never taken out of: a cleared chat's
 * notice is marked, so that the conversation is filled from the logs after it only (see
 * take_older).
 */
void gowhatsapp_chat_action(gowhatsapp_message_t *gwamsg) {
    PurpleAccount *account = gwamsg->account;
    PurpleConversation *conv = purple_find_conversation_with_account(gwamsg->isGroup ? PURPLE_CONV_TYPE_CHAT : PURPLE_CONV_TYPE_IM, gwamsg->remoteJid, account);
    if (gwamsg->subtype == gowhatsapp_chat_action_delete_for_me) {
        const char *deleted_notice = "A message was deleted for you on another device.";
        if (conv != NULL && gwamsg->messageId != NULL) {
            gowhatsapp_pidgin_delete_message(conv, gwamsg->messageId, FALSE);
            purple_conversation_write(conv, NULL, deleted_notice, PURPLE_MESSAGE_SYSTEM, time(NULL));
        } else if (conv == NULL) {
            // in a log of its own, where the chat's logs are
            PurpleLog *log = purple_log_new(gwamsg->isGroup ? PURPLE_LOG_CHAT : PURPLE_LOG_IM, gwamsg->remoteJid, account, NULL, time(NULL), NULL);
            purple_log_write(log, PURPLE_MESSAGE_SYSTEM, "", time(NULL), deleted_notice);
            purple_log_free(log);
        }
        return;
    }
    gboolean deleted = gwamsg->subtype == gowhatsapp_chat_action_delete;
    const char *notice = deleted ? "The chat was deleted on another device." : "The chat was cleared on another device.";
    char *marked = purple_strequal(purple_core_get_ui(), "gtk-gaim") ? g_strconcat(notice, GOWHATSAPP_CLEARED_MARKER, NULL) : g_strdup(notice);
    // a group left, its window still open, is written to by libpurple neither there nor in its log
    PurpleConnection *gc = purple_account_get_connection(account);
    gboolean left = conv != NULL && purple_conversation_get_type(conv) == PURPLE_CONV_TYPE_CHAT && gc != NULL && g_slist_find(gc->buddy_chats, conv) == NULL;
    if (conv != NULL && !left) {
        purple_conversation_clear_message_history(conv);
        // logged as HTML, marked: the conversation is filled anew from the logs, after it only;
        // another format leaves no boundary there, so it is done as for an unlogged one
        if (purple_conversation_is_logging(conv) && purple_strequal(purple_prefs_get_string("/purple/logging/format"), "html")) {
            long before = log_end(conv);
            purple_conversation_write(conv, NULL, marked, PURPLE_MESSAGE_SYSTEM, time(NULL));
            // libpurple tells no failure to log: known by the marker read back from it
            gboolean logged = logged_marker(conv, before);
            // filled anew only from after the notice, if logged (see gowhatsapp_pidgin_history_cleared)
            gowhatsapp_pidgin_history_cleared(conv);
            if (!logged) {
                // left empty, and said again, not tried in the log again
                purple_conversation_write(conv, NULL, marked, PURPLE_MESSAGE_SYSTEM | PURPLE_MESSAGE_NO_LOG, time(NULL));
            }
        } else {
            // not logged, it would not stop the older logs being shown again: emptied, then said
            gowhatsapp_pidgin_history_cleared(conv);
            purple_conversation_write(conv, NULL, marked, PURPLE_MESSAGE_SYSTEM, time(NULL));
        }
    } else {
        // in a log of its own, where the chat's logs are
        PurpleLog *log = purple_log_new(gwamsg->isGroup ? PURPLE_LOG_CHAT : PURPLE_LOG_IM, gwamsg->remoteJid, account, NULL, time(NULL), NULL);
        purple_log_write(log, PURPLE_MESSAGE_SYSTEM, "", time(NULL), marked);
        purple_log_free(log);
        if (left) {
            // the window emptied, and filled anew from that log, which has the notice then
            purple_conversation_clear_message_history(conv);
            gowhatsapp_pidgin_history_cleared(conv);
        }
    }
    g_free(marked);
}
