#include "log_wipe.h"
#include "gowhatsapp.h"
#include "log_time.h"
#include "pidgin_edit.h"
#include <glib/gstdio.h>
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

#ifndef O_BINARY
#define O_BINARY 0 // POSIX has no text mode
#endif

#define HEADER_END "</b></span> "

// The text from start to end, if found in it
static const char *find_in(const char *start, const char *end, const char *needle) {
    gsize length = strlen(needle);
    for (const char *at = start; at + length <= end; at++) {
        if (memcmp(at, needle, length) == 0) {
            return at;
        }
    }
    return NULL;
}

// Where a logged line's time ends, if it starts with one, as libpurple writes it (after the colour of a message's header)
static const char *time_end_of(const char *line, const char *end) {
    const char *time_start = find_in(line, MIN(end, line + 40 + strlen(LOG_TIME_START)), LOG_TIME_START);
    const char *time_end = time_start != NULL ? find_in(time_start, end, LOG_TIME_END) : NULL;
    return time_end != NULL ? time_end + strlen(LOG_TIME_END) : NULL;
}

static gboolean ends_document(const char *line, const char *end) {
    gsize length = end - line;
    return (length == 4 && memcmp(line, "</p>", 4) == 0) || (length == 7 && memcmp(line, "</body>", 7) == 0) || (length == 7 && memcmp(line, "</html>", 7) == 0);
}

// All of it blanks, but the markers, which are comments, and the line breaks; the pictures' names
static void blank_range(char *start, char *end, GPtrArray *pictures) {
    for (const char *img = find_in(start, end, "<img src="); img != NULL; img = find_in(img + 1, end, "<img src=")) {
        const char *name = img + strlen("<img src=");
        char quote = name < end ? *name : '\0';
        const char *name_end = quote == '\'' || quote == '"' ? memchr(name + 1, quote, end - name - 1) : NULL;
        if (name_end != NULL) {
            g_ptr_array_add(pictures, g_strndup(name + 1, name_end - name - 1));
        }
    }
    for (char *at = start; at < end;) {
        if (end - at >= 4 && memcmp(at, "<!--", 4) == 0) {
            const char *close = find_in(at, end, "-->");
            if (close != NULL) {
                at = (char *)close + 3;
                continue;
            }
        }
        if (*at != '\n') {
            *at = ' ';
        }
        at++;
    }
}

// The message in a logged line (from line to end), if marked as it: blanked after its sender's name
static gboolean blank_message(char *line, char *end, const char *marker, GPtrArray *pictures) {
    char *at = (char *)find_in(line, end, marker);
    const char *time_end = at != NULL ? time_end_of(line, end) : NULL;
    const char *body = time_end != NULL ? find_in(time_end, at, HEADER_END) : NULL;
    if (body == NULL) {
        return FALSE;
    }
    blank_range((char *)body + strlen(HEADER_END), at, pictures);
    return TRUE;
}

// An edit's notice of it, a notice of libpurple's ("(time)</span><b> text</b>"): the new text it gives blanked
static gboolean blank_edit(char *line, char *end, const char *edit_marker, GPtrArray *pictures) {
    const char *time_end = time_end_of(line, end);
    char *edit = (char *)find_in(line, end, edit_marker);
    if (time_end == NULL || edit == NULL || end - time_end < 4 || memcmp(time_end, "<b> ", 4) != 0) {
        return FALSE;
    }
    // the text marker last before it
    const char *text = NULL;
    for (const char *t = find_in(time_end, edit, GOWHATSAPP_TEXT_MARKER); t != NULL; t = find_in(t + 1, edit, GOWHATSAPP_TEXT_MARKER)) {
        text = t;
    }
    if (text == NULL) {
        return FALSE;
    }
    blank_range((char *)text + strlen(GOWHATSAPP_TEXT_MARKER), edit, pictures);
    return TRUE;
}

gboolean blankLoggedMessage(char *content, gsize length, const char *messageId, GPtrArray *pictures) {
    char *marker = g_strconcat(GOWHATSAPP_LOG_MARKER_START, messageId, GOWHATSAPP_LOG_MARKER_END, NULL);
    char *edit_marker = g_strconcat(GOWHATSAPP_EDIT_MARKER_START, messageId, GOWHATSAPP_LOG_MARKER_END, NULL);
    gboolean blanked = FALSE;
    char *content_end = content + length;
    // each logged line: a message of several lines goes on, with no time, until the next that has one
    char *entry = NULL;
    for (char *line = content; ; ) {
        char *line_end = line < content_end ? memchr(line, '\n', content_end - line) : NULL;
        if (line_end == NULL) {
            line_end = content_end;
        }
        gboolean timed = line < content_end && time_end_of(line, line_end) != NULL;
        gboolean last = line >= content_end;
        if (entry != NULL && (timed || last || ends_document(line, line_end))) {
            // the entry before ends where this line starts
            char *entry_end = last ? content_end : line - 1;
            blanked |= blank_message(entry, entry_end, marker, pictures) || blank_edit(entry, entry_end, edit_marker, pictures);
            entry = NULL;
        }
        if (last) {
            break;
        }
        if (timed) {
            entry = line;
        }
        line = line_end + 1;
    }
    g_free(edit_marker);
    g_free(marker);
    return blanked;
}

// A picture of the log's folder, unless another log there still shows it, or may: kept if one could not be read
static void delete_logged_picture(const char *directory, const char *name) {
    if (name[0] == '\0' || strchr(name, '/') != NULL || strchr(name, '\\') != NULL) {
        return;
    }
    char *single = g_strdup_printf("src='%s'", name);
    char *double_quoted = g_strdup_printf("src=\"%s\"", name);
    GDir *dir = g_dir_open(directory, 0, NULL);
    gboolean used = dir == NULL;
    for (const char *entry; !used && dir != NULL && (entry = g_dir_read_name(dir)) != NULL;) {
        if (!g_str_has_suffix(entry, ".html")) {
            continue;
        }
        char *path = g_build_filename(directory, entry, NULL);
        char *text = NULL;
        if (g_file_get_contents(path, &text, NULL, NULL)) {
            used = strstr(text, single) != NULL || strstr(text, double_quoted) != NULL;
        } else {
            used = TRUE;
        }
        g_free(text);
        g_free(path);
    }
    if (dir != NULL) {
        g_dir_close(dir);
    }
    if (!used) {
        char *path = g_build_filename(directory, name, NULL);
        g_unlink(path);
        g_free(path);
    }
    g_free(double_quoted);
    g_free(single);
}

// The text written over the file from its start, its size as it was: what Pidgin appended meanwhile stays
static gboolean write_in_place(const char *path, const char *content, gsize length) {
    // binary: in Windows' text mode, each line break written would grow by a byte
    int fd = g_open(path, O_WRONLY | O_BINARY, 0);
    if (fd < 0) {
        return FALSE;
    }
    gsize written = 0;
    while (written < length) {
        ssize_t n = write(fd, content + written, length - written);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n <= 0) {
            break;
        }
        written += n;
    }
    gboolean whole = written == length;
    return close(fd) == 0 && whole;
}

guint wipeLoggedMessage(PurpleAccount *account, PurpleConversationType type, const char *name, time_t since, const char *messageId) {
    GList *logs = purple_log_get_logs(type == PURPLE_CONV_TYPE_CHAT ? PURPLE_LOG_CHAT : PURPLE_LOG_IM, name, account);
    guint wiped = 0;
    for (GList *item = logs; item != NULL; item = item->next) {
        PurpleLog *log = item->data;
        PurpleLogCommonLoggerData *data = log->logger_data;
        if (log->logger != NULL && purple_strequal(log->logger->id, "html") && data != NULL && data->path != NULL) {
            char *text = NULL;
            gsize length = 0;
            GPtrArray *pictures = g_ptr_array_new_with_free_func(g_free);
            if (g_file_get_contents(data->path, &text, &length, NULL) && blankLoggedMessage(text, length, messageId, pictures)) {
                // in place, every byte where it was: Pidgin may be writing at the end meanwhile
                if (write_in_place(data->path, text, length)) {
                    wiped++;
                } else {
                    purple_debug_warning(GOWHATSAPP_NAME, "Could not wipe message %s from a log of %s\n", messageId, name);
                }
                char *directory = g_path_get_dirname(data->path);
                for (guint i = 0; i < pictures->len; i++) {
                    delete_logged_picture(directory, g_ptr_array_index(pictures, i));
                }
                g_free(directory);
            }
            g_ptr_array_free(pictures, TRUE);
            g_free(text);
        }
        // newest first: the one begun before then may go on past it
        if (log->time < since) {
            break;
        }
    }
    g_list_foreach(logs, (GFunc)purple_log_free, NULL);
    g_list_free(logs);
    purple_debug_misc(GOWHATSAPP_NAME, "Message %s wiped from %u logs of %s\n", messageId, wiped, name);
    return wiped;
}
