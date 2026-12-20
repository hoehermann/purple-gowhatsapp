#include "pidgin_paste.h"
#include "gowhatsapp.h"
#include "libwhatsmeow.h"

#ifdef GOWHATSAPP_PIDGIN_UI
#include <gmodule.h>
#include <glib/gstdio.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <sys/stat.h>
#ifndef _WIN32
#include <signal.h>
#endif
// Pidgin 2 is built on GTK 2, whose headers use what GLib has deprecated since
G_GNUC_BEGIN_IGNORE_DEPRECATIONS
#include <gtkconv.h>
#include <gtkimhtml.h>
G_GNUC_END_IGNORE_DEPRECATIONS

static void *(*p_pidgin_conversations_get_handle)(void);
static GType (*p_gtk_text_view_get_type)(void);
static GType (*p_gtk_widget_get_type)(void);
static GtkClipboard *(*p_gtk_widget_get_clipboard)(GtkWidget *widget, GdkAtom selection);
static gchar **(*p_gtk_clipboard_wait_for_uris)(GtkClipboard *clipboard);
static GdkPixbuf *(*p_gtk_clipboard_wait_for_image)(GtkClipboard *clipboard);
static void (*p_gtk_text_buffer_insert_at_cursor)(GtkTextBuffer *buffer, const gchar *text, gint len);
static void (*p_gtk_drag_finish)(GdkDragContext *context, gboolean success, gboolean del, guint32 time_);
static GdkAtom (*p_gdk_atom_intern)(const gchar *atom_name, gboolean only_if_exists);
static void (*p_gtk_widget_grab_focus)(GtkWidget *widget);
static gboolean (*p_gdk_pixbuf_save)(GdkPixbuf *pixbuf, const char *filename, const char *type, GError **error, ...);
static GdkPixbuf *(*p_gdk_pixbuf_new_from_file_at_scale)(const char *filename, int width, int height, gboolean preserve_aspect_ratio, GError **error);
static GtkTextChildAnchor *(*p_gtk_text_buffer_create_child_anchor)(GtkTextBuffer *buffer, GtkTextIter *iter);
static void (*p_gtk_text_buffer_get_iter_at_mark)(GtkTextBuffer *buffer, GtkTextIter *iter, GtkTextMark *mark);
static GtkTextMark *(*p_gtk_text_buffer_get_insert)(GtkTextBuffer *buffer);
static void (*p_gtk_text_buffer_insert)(GtkTextBuffer *buffer, GtkTextIter *iter, const gchar *text, gint len);
static void (*p_gtk_text_buffer_get_bounds)(GtkTextBuffer *buffer, GtkTextIter *start, GtkTextIter *end);
static void (*p_gtk_text_buffer_delete)(GtkTextBuffer *buffer, GtkTextIter *start, GtkTextIter *end);
static gboolean (*p_gtk_text_iter_forward_search)(const GtkTextIter *iter, const gchar *str, GtkTextSearchFlags flags, GtkTextIter *match_start, GtkTextIter *match_end, const GtkTextIter *limit);
static gboolean (*p_gtk_text_iter_backward_char)(GtkTextIter *iter);
static GtkTextChildAnchor *(*p_gtk_text_iter_get_child_anchor)(const GtkTextIter *iter);
static void (*p_gtk_text_view_add_child_at_anchor)(GtkTextView *text_view, GtkWidget *child, GtkTextChildAnchor *anchor);
static GtkWidget *(*p_gtk_image_new_from_pixbuf)(GdkPixbuf *pixbuf);
static GtkWidget *(*p_gtk_event_box_new)(void);
static void (*p_gtk_container_add)(GtkContainer *container, GtkWidget *widget);
static void (*p_gtk_widget_show_all)(GtkWidget *widget);
static void (*p_gtk_widget_set_tooltip_text)(GtkWidget *widget, const gchar *text);
static PangoLayout *(*p_gtk_widget_create_pango_layout)(GtkWidget *widget, const gchar *text);
static void (*p_pango_layout_get_pixel_size)(PangoLayout *layout, int *width, int *height);
// GIO's, as Pidgin has it loaded: the type of a file's content, for its thumbnailer
static char *(*p_g_content_type_guess)(const char *filename, const guchar *data, gsize data_size, gboolean *result_uncertain);
static char *(*p_g_content_type_get_mime_type)(const char *type);

#define LOOK_UP(module, name) g_module_symbol(module, #name, (gpointer *)&p_##name)

static gboolean ui_available = FALSE;
static guint connect_source = 0;
static guint paste_signal = 0, drop_signal = 0, backspace_signal = 0;
static gulong paste_hook = 0, drop_hook = 0, backspace_hook = 0;
static char *picture_directory = NULL; // pictures of the clipboard's, saved to be sent

static gboolean is_ours(PurpleConversation *conv) {
    // a deleted account's conversations stay open, with no account
    PurpleAccount *account = conv != NULL ? purple_conversation_get_account(conv) : NULL;
    return account != NULL && purple_strequal(purple_account_get_protocol_id(account), GOWHATSAPP_PRPL_ID);
}

// The conversation whose input field the widget is
static PurpleConversation *entry_conversation(GtkWidget *widget) {
    for (GList *c = purple_get_conversations(); widget != NULL && c != NULL; c = c->next) {
        PidginConversation *gtkconv = is_ours(c->data) ? PIDGIN_CONVERSATION((PurpleConversation *)c->data) : NULL;
        if (gtkconv != NULL && gtkconv->entry == widget) {
            // the one shown: conversations put together in one tab share its field
            return gtkconv->active_conv != NULL ? gtkconv->active_conv : c->data;
        }
    }
    return NULL;
}

// The chat a conversation is with, as Go knows it
static const char *chat_of(PurpleConversation *conv) {
    if (purple_conversation_get_type(conv) == PURPLE_CONV_TYPE_CHAT) {
        return purple_conversation_get_data(conv, "name");
    }
    return purple_conversation_get_name(conv);
}

/*
 * Pidgin's own handlers of a signal run before any connected later, and its paste stops the
 * signal: the plug-in's emission hook, which runs before them all, takes such an emission over by
 * blocking them, and its own handler, connected last, unblocks them and stops the emission. As
 * tdlib-purple does.
 */
typedef struct {
    GtkWidget *widget;
    guint signal;
    const char *name;
    gulong own_handler;
    GArray *blocked;
} takeover;

static void taken_over(takeover *taken) {
    if (taken->blocked->len == 0) {
        return;
    }
    for (guint i = 0; i < taken->blocked->len; i++) {
        g_signal_handler_unblock(taken->widget, g_array_index(taken->blocked, gulong, i));
    }
    g_array_set_size(taken->blocked, 0);
    g_signal_stop_emission_by_name(taken->widget, taken->name);
}

static void takeover_free(gpointer data) {
    takeover *taken = data;
    g_array_free(taken->blocked, TRUE);
    g_free(taken);
}

static char *takeover_key(const char *name) {
    return g_strconcat("gowhatsapp-takeover-", name, NULL);
}

static void watch_signal(GtkWidget *widget, guint signal, const char *name) {
    char *key = takeover_key(name);
    if (signal != 0 && g_object_get_data(G_OBJECT(widget), key) == NULL) {
        takeover *taken = g_new0(takeover, 1);
        taken->widget = widget;
        taken->signal = signal;
        taken->name = name;
        taken->blocked = g_array_new(FALSE, FALSE, sizeof(gulong));
        taken->own_handler = g_signal_connect_swapped(widget, name, G_CALLBACK(taken_over), taken);
        g_object_set_data_full(G_OBJECT(widget), key, taken, takeover_free);
    }
    g_free(key);
}

static void unwatch_signal(GtkWidget *widget, const char *name) {
    char *key = takeover_key(name);
    takeover *taken = g_object_get_data(G_OBJECT(widget), key);
    if (taken != NULL) {
        for (guint i = 0; i < taken->blocked->len; i++) {
            g_signal_handler_unblock(widget, g_array_index(taken->blocked, gulong, i));
        }
        g_signal_handler_disconnect(widget, taken->own_handler);
        g_object_set_data(G_OBJECT(widget), key, NULL);
    }
    g_free(key);
}

// The emission under way is the plug-in's from here on; FALSE if the widget is not watched for it
static gboolean take_over(GtkWidget *widget, const char *name) {
    char *key = takeover_key(name);
    takeover *taken = g_object_get_data(G_OBJECT(widget), key);
    g_free(key);
    if (taken == NULL) {
        return FALSE;
    }
    g_signal_handler_block(widget, taken->own_handler);
    gulong handler;
    while ((handler = g_signal_handler_find(widget, G_SIGNAL_MATCH_ID | G_SIGNAL_MATCH_UNBLOCKED, taken->signal, 0, NULL, NULL, NULL)) != 0) {
        g_signal_handler_block(widget, handler);
        g_array_append_val(taken->blocked, handler);
    }
    g_signal_handler_unblock(widget, taken->own_handler);
    return TRUE;
}

// The local paths among the URIs
static GPtrArray *local_paths(gchar **uris) {
    GPtrArray *paths = g_ptr_array_new_with_free_func(g_free);
    for (gchar **uri = uris; uri != NULL && *uri != NULL; uri++) {
        char *path = g_filename_from_uri(*uri, NULL, NULL);
        if (path != NULL && g_file_test(path, G_FILE_TEST_IS_REGULAR)) {
            g_ptr_array_add(paths, path);
        } else {
            g_free(path);
        }
    }
    return paths;
}

/*
 * A thumbnail in the input field stands for its placeholder, which Pidgin takes as its HTML and
 * its text, as it takes those of its own pictures and smileys: as tall as so many lines of the
 * field's font, or so many pixels without it. As tdlib-purple has them.
 */
#define THUMBNAIL_LINES 5
#define THUMBNAIL_SIZE 96
#define THUMBNAIL_KEY "gowhatsapp-thumbnail"
// a thumbnailer taking longer is given up on
#define THUMBNAILER_SECONDS 10

static int thumbnail_size(GtkWidget *entry) {
    PangoLayout *layout = p_gtk_widget_create_pango_layout(entry, "A");
    int height = 0;
    if (layout != NULL) {
        p_pango_layout_get_pixel_size(layout, NULL, &height);
        g_object_unref(layout);
    }
    return height > 0 ? height * THUMBNAIL_LINES : THUMBNAIL_SIZE;
}

// The thumbnail goes in where the iter is, standing for the placeholder
static void insert_thumbnail(GtkWidget *entry, GtkTextIter *where, GdkPixbuf *thumbnail, const char *placeholder, const char *path) {
    GtkTextBuffer *buffer = ((GtkIMHtml *)entry)->text_buffer;
    GtkTextChildAnchor *anchor = p_gtk_text_buffer_create_child_anchor(buffer, where);
    g_object_set_data_full(G_OBJECT(anchor), THUMBNAIL_KEY, g_strdup(placeholder), g_free);
    g_object_set_data_full(G_OBJECT(anchor), "gtkimhtml_htmltext", g_markup_escape_text(placeholder, -1), g_free);
    // without text, Pidgin would send no message of a thumbnail alone
    g_object_set_data_full(G_OBJECT(anchor), "gtkimhtml_plaintext", g_strdup(placeholder), g_free);
    GtkWidget *box = p_gtk_event_box_new();
    p_gtk_container_add((GtkContainer *)box, p_gtk_image_new_from_pixbuf(thumbnail));
    char *tooltip = g_strdup_printf("%s\n%s", placeholder, path);
    p_gtk_widget_set_tooltip_text(box, tooltip);
    g_free(tooltip);
    p_gtk_text_view_add_child_at_anchor((GtkTextView *)entry, box, anchor);
    p_gtk_widget_show_all(box);
}

// As file managers keep them, named by the MD5 of the file's URI, unless made before the file last changed
static char *kept_thumbnail(const char *path) {
    char *uri = g_filename_to_uri(path, NULL, NULL);
    GStatBuf file;
    if (uri == NULL || g_stat(path, &file) != 0) {
        g_free(uri);
        return NULL;
    }
    char *md5 = g_compute_checksum_for_string(G_CHECKSUM_MD5, uri, -1);
    g_free(uri);
    char *name = g_strconcat(md5, ".png", NULL);
    g_free(md5);
    const char *kinds[] = {"large", "x-large", "normal", "xx-large", NULL};
    char *found = NULL;
    for (const char **kind = kinds; *kind != NULL && found == NULL; kind++) {
        char *thumbnail = g_build_filename(g_get_user_cache_dir(), "thumbnails", *kind, name, NULL);
        GStatBuf kept;
        if (g_stat(thumbnail, &kept) == 0 && S_ISREG(kept.st_mode) && kept.st_mtime >= file.st_mtime) {
            found = thumbnail;
        } else {
            g_free(thumbnail);
        }
    }
    g_free(name);
    return found;
}

// The command of the first thumbnailer for the type, as freedesktop.org registers them, whose program is there
static char *find_thumbnailer(const char *mimetype) {
    GPtrArray *directories = g_ptr_array_new_with_free_func(g_free);
    g_ptr_array_add(directories, g_build_filename(g_get_user_data_dir(), "thumbnailers", NULL));
    for (const gchar *const *dir = g_get_system_data_dirs(); *dir != NULL; dir++) {
        g_ptr_array_add(directories, g_build_filename(*dir, "thumbnailers", NULL));
    }
    char *command = NULL;
    for (guint i = 0; i < directories->len && command == NULL; i++) {
        GDir *dir = g_dir_open(g_ptr_array_index(directories, i), 0, NULL);
        const char *name;
        while (dir != NULL && command == NULL && (name = g_dir_read_name(dir)) != NULL) {
            if (!g_str_has_suffix(name, ".thumbnailer")) {
                continue;
            }
            GKeyFile *file = g_key_file_new();
            char *entry = g_build_filename(g_ptr_array_index(directories, i), name, NULL);
            if (g_key_file_load_from_file(file, entry, G_KEY_FILE_NONE, NULL)) {
                gchar **types = g_key_file_get_string_list(file, "Thumbnailer Entry", "MimeType", NULL, NULL);
                gchar *exec = g_key_file_get_string(file, "Thumbnailer Entry", "Exec", NULL);
                gchar *try_exec = g_key_file_get_string(file, "Thumbnailer Entry", "TryExec", NULL);
                gchar *program = try_exec != NULL ? g_find_program_in_path(try_exec) : NULL;
                gboolean usable = exec != NULL && (try_exec == NULL || program != NULL);
                for (gchar **type = types; usable && type != NULL && *type != NULL && command == NULL; type++) {
                    if (purple_strequal(*type, mimetype)) {
                        command = g_strdup(exec);
                    }
                }
                g_free(program);
                g_free(try_exec);
                g_free(exec);
                g_strfreev(types);
            }
            g_free(entry);
            g_key_file_free(file);
        }
        if (dir != NULL) {
            g_dir_close(dir);
        }
    }
    g_ptr_array_free(directories, TRUE);
    return command;
}

// A thumbnailer run for a placeholder in a conversation's input field
typedef struct {
    PurpleConversation *conv;
    char *placeholder;
    char *path;
    char *output;
    char *directory;
    GPid pid;
    guint timeout;
} thumbnailer_run;

static gboolean thumbnailer_too_long(gpointer data) {
    thumbnailer_run *run = data;
    run->timeout = 0;
    purple_debug_info(GOWHATSAPP_NAME, "Thumbnailer for %s takes too long.\n", run->path);
#ifndef _WIN32
    kill(run->pid, SIGTERM);
#endif
    return FALSE;
}

// The placeholder's text in the input field, still there, gives way to the thumbnail made
static void thumbnailer_done(GPid pid, gint status, gpointer data) {
    thumbnailer_run *run = data;
    if (run->timeout) {
        g_source_remove(run->timeout);
    }
    g_spawn_close_pid(pid);
    PidginConversation *gtkconv = g_list_find(purple_get_conversations(), run->conv) != NULL ? PIDGIN_CONVERSATION(run->conv) : NULL;
    GdkPixbuf *thumbnail = NULL;
    if (gtkconv != NULL && g_file_test(run->output, G_FILE_TEST_IS_REGULAR)) {
        int size = thumbnail_size(gtkconv->entry);
        thumbnail = p_gdk_pixbuf_new_from_file_at_scale(run->output, size, size, TRUE, NULL);
    }
    GtkTextIter start, end, match, past;
    if (thumbnail != NULL) {
        p_gtk_text_buffer_get_bounds(gtkconv->entry_buffer, &start, &end);
        if (p_gtk_text_iter_forward_search(&start, run->placeholder, GTK_TEXT_SEARCH_TEXT_ONLY, &match, &past, NULL)) {
            p_gtk_text_buffer_delete(gtkconv->entry_buffer, &match, &past);
            insert_thumbnail(gtkconv->entry, &match, thumbnail, run->placeholder, run->path);
        }
        g_object_unref(thumbnail);
    }
    g_unlink(run->output);
    g_rmdir(run->directory);
    g_free(run->placeholder);
    g_free(run->path);
    g_free(run->output);
    g_free(run->directory);
    g_free(run);
}

// Runs the thumbnailer's command, its %i, %u, %o and %s given their values; FALSE if it cannot be started
static gboolean run_thumbnailer(PurpleConversation *conv, const char *command, const char *path, const char *placeholder, int size) {
    gchar **argv = NULL;
    if (!g_shell_parse_argv(command, NULL, &argv, NULL)) {
        return FALSE;
    }
    char *directory = g_dir_make_tmp("whatsapp-thumbnail-XXXXXX", NULL);
    if (directory == NULL) {
        g_strfreev(argv);
        return FALSE;
    }
    char *output = g_build_filename(directory, "thumbnail.png", NULL);
    char *uri = g_filename_to_uri(path, NULL, NULL);
    char *size_text = g_strdup_printf("%d", size);
    for (gchar **arg = argv; *arg != NULL; arg++) {
        GString *expanded = g_string_new(NULL);
        for (const char *s = *arg; *s; s++) {
            if (*s != '%' || s[1] == '\0') {
                g_string_append_c(expanded, *s);
                continue;
            }
            switch (*++s) {
                case 'i': g_string_append(expanded, path); break;
                case 'u': g_string_append(expanded, uri != NULL ? uri : ""); break;
                case 'o': g_string_append(expanded, output); break;
                case 's': g_string_append(expanded, size_text); break;
                case '%': g_string_append_c(expanded, '%'); break;
                default: break;
            }
        }
        g_free(*arg);
        *arg = g_string_free(expanded, FALSE);
    }
    g_free(size_text);
    g_free(uri);
    GPid pid;
    gboolean started = g_spawn_async(NULL, argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_DO_NOT_REAP_CHILD | G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL, &pid, NULL);
    g_strfreev(argv);
    if (!started) {
        g_rmdir(directory);
        g_free(directory);
        g_free(output);
        return FALSE;
    }
    purple_debug_info(GOWHATSAPP_NAME, "Making a thumbnail of %s: %s\n", path, command);
    thumbnailer_run *run = g_new0(thumbnailer_run, 1);
    run->conv = conv;
    run->placeholder = g_strdup(placeholder);
    run->path = g_strdup(path);
    run->output = output;
    run->directory = directory;
    run->pid = pid;
    run->timeout = g_timeout_add_seconds(THUMBNAILER_SECONDS, thumbnailer_too_long, run);
    g_child_watch_add(pid, thumbnailer_done, run);
    return TRUE;
}

// The file's type, as shared-mime-info tells by its content
static char *content_mimetype(const char *path) {
    if (p_g_content_type_guess == NULL || p_g_content_type_get_mime_type == NULL) {
        return NULL;
    }
    gchar *data = NULL;
    gsize length = 0;
    GError *error = NULL;
    GMappedFile *mapped = g_mapped_file_new(path, FALSE, &error);
    if (mapped == NULL) {
        g_clear_error(&error);
        return NULL;
    }
    length = MIN(g_mapped_file_get_length(mapped), 4096);
    data = g_mapped_file_get_contents(mapped);
    char *type = p_g_content_type_guess(NULL, (const guchar *)data, length, NULL);
    g_mapped_file_unref(mapped);
    char *mimetype = type != NULL ? p_g_content_type_get_mime_type(type) : NULL;
    g_free(type);
    return mimetype;
}

/*
 * Each file numbered for the conversation, its thumbnail written into the input field at the
 * cursor: the picture itself, the one the file manager keeps, or one its type's thumbnailer
 * makes, which takes the placeholder's text's place when it is there.
 */
static void insert_placeholders(PurpleConversation *conv, GPtrArray *paths, gboolean temporary) {
    PidginConversation *gtkconv = PIDGIN_CONVERSATION(conv);
    int size = thumbnail_size(gtkconv->entry);
    for (guint i = 0; i < paths->len; i++) {
        const char *path = g_ptr_array_index(paths, i);
        char *placeholder = gowhatsapp_go_paste_file(purple_conversation_get_account(conv), (char *)chat_of(conv), (char *)path, temporary);
        purple_debug_info(GOWHATSAPP_NAME, "Pasted %s as %s.\n", path, placeholder);
        GdkPixbuf *thumbnail = p_gdk_pixbuf_new_from_file_at_scale(path, size, size, TRUE, NULL);
        if (thumbnail == NULL) {
            char *kept = kept_thumbnail(path);
            thumbnail = kept != NULL ? p_gdk_pixbuf_new_from_file_at_scale(kept, size, size, TRUE, NULL) : NULL;
            g_free(kept);
        }
        GtkTextIter cursor;
        p_gtk_text_buffer_get_iter_at_mark(gtkconv->entry_buffer, &cursor, p_gtk_text_buffer_get_insert(gtkconv->entry_buffer));
        if (thumbnail != NULL) {
            insert_thumbnail(gtkconv->entry, &cursor, thumbnail, placeholder, path);
            g_object_unref(thumbnail);
            p_gtk_text_buffer_insert_at_cursor(gtkconv->entry_buffer, " ", -1);
        } else {
            char *text = g_strconcat(placeholder, " ", NULL);
            p_gtk_text_buffer_insert_at_cursor(gtkconv->entry_buffer, text, -1);
            g_free(text);
            char *mimetype = content_mimetype(path);
            char *command = mimetype != NULL ? find_thumbnailer(mimetype) : NULL;
            if (command != NULL) {
                run_thumbnailer(conv, command, path, placeholder, size);
            }
            g_free(command);
            g_free(mimetype);
        }
        free(placeholder);
    }
}

// Pidgin's Backspace after a picture puts its text in its place, as it does a smiley's: not that of a thumbnail, whose text is only for sending
static gboolean backspacing(GSignalInvocationHint *hint, guint count, const GValue *params, gpointer data) {
    GtkWidget *view = count > 0 ? g_value_get_object(&params[0]) : NULL;
    if (entry_conversation(view) == NULL) {
        return TRUE;
    }
    GtkTextBuffer *buffer = ((GtkIMHtml *)view)->text_buffer;
    GtkTextIter cursor;
    p_gtk_text_buffer_get_iter_at_mark(buffer, &cursor, p_gtk_text_buffer_get_insert(buffer));
    GtkTextChildAnchor *anchor = p_gtk_text_iter_backward_char(&cursor) ? p_gtk_text_iter_get_child_anchor(&cursor) : NULL;
    if (anchor != NULL && g_object_get_data(G_OBJECT(anchor), THUMBNAIL_KEY) != NULL) {
        g_object_set_data(G_OBJECT(anchor), "gtkimhtml_plaintext", NULL);
    }
    return TRUE;
}

// A picture of the clipboard's, saved to a file of its own to be sent
static char *save_picture(GdkPixbuf *picture) {
    if (picture_directory == NULL) {
        picture_directory = g_dir_make_tmp("whatsapp-pasted-XXXXXX", NULL);
    }
    if (picture_directory == NULL) {
        return NULL;
    }
    static guint count = 0;
    char *name = g_strdup_printf("image-%u.png", ++count);
    char *path = g_build_filename(picture_directory, name, NULL);
    g_free(name);
    if (!p_gdk_pixbuf_save(picture, path, "png", NULL, NULL)) {
        g_free(path);
        return NULL;
    }
    return path;
}

/*
 * Pasted into an input field: the files copied, as a file manager copies them, or else a picture,
 * go in as placeholders; anything else, as Pidgin pastes it.
 */
static gboolean pasting_clipboard(GSignalInvocationHint *hint, guint count, const GValue *params, gpointer data) {
    GtkWidget *entry = count > 0 ? g_value_get_object(&params[0]) : NULL;
    PurpleConversation *conv = entry_conversation(entry);
    GtkClipboard *clipboard = conv != NULL ? p_gtk_widget_get_clipboard(entry, GDK_SELECTION_CLIPBOARD) : NULL;
    if (clipboard == NULL) {
        return TRUE;
    }
    gchar **uris = p_gtk_clipboard_wait_for_uris(clipboard);
    GPtrArray *paths = local_paths(uris);
    g_strfreev(uris);
    if (paths->len > 0) {
        if (take_over(entry, "paste-clipboard")) {
            insert_placeholders(conv, paths, FALSE);
        }
    } else {
        GdkPixbuf *picture = p_gtk_clipboard_wait_for_image(clipboard);
        char *path = picture != NULL ? save_picture(picture) : NULL;
        if (path != NULL && take_over(entry, "paste-clipboard")) {
            g_ptr_array_add(paths, path);
            insert_placeholders(conv, paths, TRUE);
        } else if (path != NULL) {
            g_unlink(path);
            g_free(path);
        }
        if (picture != NULL) {
            g_object_unref(picture);
        }
    }
    g_ptr_array_free(paths, TRUE);
    // kept for the next paste
    return TRUE;
}

// Dropped onto an input field: files go in as placeholders
static gboolean dropping_data(GSignalInvocationHint *hint, guint count, const GValue *params, gpointer data) {
    if (count < 7) {
        return TRUE;
    }
    GtkWidget *widget = g_value_get_object(&params[0]);
    PurpleConversation *conv = entry_conversation(widget);
    GtkSelectionData *selection = g_value_get_boxed(&params[4]);
    if (conv == NULL || selection == NULL || selection->length <= 0 || selection->target != p_gdk_atom_intern("text/uri-list", FALSE)) {
        return TRUE;
    }
    char *list = g_strndup((const char *)selection->data, selection->length);
    gchar **uris = g_uri_list_extract_uris(list);
    g_free(list);
    GPtrArray *paths = local_paths(uris);
    g_strfreev(uris);
    if (paths->len > 0 && take_over(widget, "drag-data-received")) {
        p_gtk_drag_finish(g_value_get_object(&params[1]), TRUE, FALSE, g_value_get_uint(&params[6]));
        insert_placeholders(conv, paths, FALSE);
        p_gtk_widget_grab_focus(widget);
    }
    g_ptr_array_free(paths, TRUE);
    return TRUE;
}

static void watch_conversation(PidginConversation *gtkconv) {
    PurpleConversation *conv = gtkconv != NULL ? gtkconv->active_conv : NULL;
    if (is_ours(conv) && gtkconv->entry != NULL) {
        watch_signal(gtkconv->entry, paste_signal, "paste-clipboard");
        watch_signal(gtkconv->entry, drop_signal, "drag-data-received");
    }
}

static void conversation_displayed(PidginConversation *gtkconv, gpointer data) {
    watch_conversation(gtkconv);
}

// Pidgin registers its conversation window's signals after protocol plug-ins are loaded
static gboolean connect_signals(gpointer plugin) {
    connect_source = 0;
    paste_signal = g_signal_lookup("paste-clipboard", p_gtk_text_view_get_type());
    drop_signal = g_signal_lookup("drag-data-received", p_gtk_widget_get_type());
    paste_hook = paste_signal ? g_signal_add_emission_hook(paste_signal, 0, pasting_clipboard, NULL, NULL) : 0;
    drop_hook = drop_signal ? g_signal_add_emission_hook(drop_signal, 0, dropping_data, NULL, NULL) : 0;
    backspace_signal = g_signal_lookup("backspace", p_gtk_text_view_get_type());
    backspace_hook = backspace_signal ? g_signal_add_emission_hook(backspace_signal, 0, backspacing, NULL, NULL) : 0;
    purple_signal_connect(p_pidgin_conversations_get_handle(), "conversation-displayed", plugin, PURPLE_CALLBACK(conversation_displayed), NULL);
    for (GList *c = purple_get_conversations(); c != NULL; c = c->next) {
        if (is_ours(c->data)) {
            watch_conversation(PIDGIN_CONVERSATION((PurpleConversation *)c->data));
        }
    }
    return FALSE;
}

void gowhatsapp_pidgin_paste_init(PurplePlugin *plugin) {
    if (!purple_strequal(purple_core_get_ui(), "gtk-gaim")) {
        return;
    }
    GModule *self = g_module_open(NULL, 0);
    if (self == NULL) {
        return;
    }
    ui_available =
        LOOK_UP(self, pidgin_conversations_get_handle) &&
        LOOK_UP(self, gtk_text_view_get_type) &&
        LOOK_UP(self, gtk_widget_get_type) &&
        LOOK_UP(self, gtk_widget_get_clipboard) &&
        LOOK_UP(self, gtk_clipboard_wait_for_uris) &&
        LOOK_UP(self, gtk_clipboard_wait_for_image) &&
        LOOK_UP(self, gtk_text_buffer_insert_at_cursor) &&
        LOOK_UP(self, gtk_drag_finish) &&
        LOOK_UP(self, gdk_atom_intern) &&
        LOOK_UP(self, gtk_widget_grab_focus) &&
        LOOK_UP(self, gdk_pixbuf_save) &&
        LOOK_UP(self, gdk_pixbuf_new_from_file_at_scale) &&
        LOOK_UP(self, gtk_text_buffer_create_child_anchor) &&
        LOOK_UP(self, gtk_text_buffer_get_iter_at_mark) &&
        LOOK_UP(self, gtk_text_buffer_get_insert) &&
        LOOK_UP(self, gtk_text_buffer_insert) &&
        LOOK_UP(self, gtk_text_buffer_get_bounds) &&
        LOOK_UP(self, gtk_text_buffer_delete) &&
        LOOK_UP(self, gtk_text_iter_forward_search) &&
        LOOK_UP(self, gtk_text_iter_backward_char) &&
        LOOK_UP(self, gtk_text_iter_get_child_anchor) &&
        LOOK_UP(self, gtk_text_view_add_child_at_anchor) &&
        LOOK_UP(self, gtk_image_new_from_pixbuf) &&
        LOOK_UP(self, gtk_event_box_new) &&
        LOOK_UP(self, gtk_container_add) &&
        LOOK_UP(self, gtk_widget_show_all) &&
        LOOK_UP(self, gtk_widget_set_tooltip_text) &&
        LOOK_UP(self, gtk_widget_create_pango_layout) &&
        LOOK_UP(self, pango_layout_get_pixel_size);
    // without GIO, files other than pictures get no thumbnail of a thumbnailer
    if (!LOOK_UP(self, g_content_type_guess) || !LOOK_UP(self, g_content_type_get_mime_type)) {
        p_g_content_type_guess = NULL;
    }
    g_module_close(self);
    if (!ui_available) {
        purple_debug_warning(GOWHATSAPP_NAME, "Pidgin's functions not found, pasting files is left to ?paste.\n");
        return;
    }
    connect_source = g_idle_add(connect_signals, plugin);
}

void gowhatsapp_pidgin_paste_uninit(void) {
    // the conversation signal is disconnected with the plug-in's others
    if (connect_source) {
        g_source_remove(connect_source);
        connect_source = 0;
    }
    if (paste_hook) {
        g_signal_remove_emission_hook(paste_signal, paste_hook);
        paste_hook = 0;
    }
    if (drop_hook) {
        g_signal_remove_emission_hook(drop_signal, drop_hook);
        drop_hook = 0;
    }
    if (backspace_hook) {
        g_signal_remove_emission_hook(backspace_signal, backspace_hook);
        backspace_hook = 0;
    }
    for (GList *c = purple_get_conversations(); ui_available && c != NULL; c = c->next) {
        PidginConversation *gtkconv = is_ours(c->data) ? PIDGIN_CONVERSATION((PurpleConversation *)c->data) : NULL;
        if (gtkconv != NULL && gtkconv->entry != NULL) {
            unwatch_signal(gtkconv->entry, "paste-clipboard");
            unwatch_signal(gtkconv->entry, "drag-data-received");
        }
    }
    if (picture_directory != NULL) {
        // the pictures saved go with it
        GDir *dir = g_dir_open(picture_directory, 0, NULL);
        const char *name;
        while (dir != NULL && (name = g_dir_read_name(dir)) != NULL) {
            char *path = g_build_filename(picture_directory, name, NULL);
            g_unlink(path);
            g_free(path);
        }
        if (dir != NULL) {
            g_dir_close(dir);
        }
        g_rmdir(picture_directory);
        g_free(picture_directory);
        picture_directory = NULL;
    }
    ui_available = FALSE;
}

#else
// built without Pidgin's headers: ?paste only

void gowhatsapp_pidgin_paste_init(PurplePlugin *plugin) {
}

void gowhatsapp_pidgin_paste_uninit(void) {
}

#endif
