/*
 * Media of received messages, as shown in Pidgin's conversation window.
 *
 * A photo, a sticker or a video's cover is shown at once, as a stand-in of its size:
 * the low-grade thumbnail the message carries, else a grey box.
 * The picture itself is written over its stand-in once it is downloaded,
 * at once where the conversation downloads media automatically, else when the stand-in is clicked.
 * A video, a recording or a document gets a link instead, one for each form it can be had in.
 * Clicking a link, or a picture already downloaded, downloads its file if need be and opens it.
 * Files of every kind go where the file-naming template says, else into the plug-in's own
 * directory, its cache, and are not downloaded again while they are anywhere the index of
 * downloads knows (see media.go). Pictures only shown go into the cache whatever the template says.
 *
 * Other front-ends cannot write over a picture, nor handle links of this plug-in's own:
 * they get what handle_attachment.c gives them.
 */

#include "gowhatsapp.h"
#include "constants.h"
#include "libwhatsmeow.h"
#include "pidgin_ui.h"

#ifdef GOWHATSAPP_PIDGIN_UI
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <glib/gstdio.h>

// so many messages' media are remembered before the oldest are forgotten
#define MEDIA_ITEMS_MAX 5000

// the variants of a medium, as media.go names them
#define VARIANT_ORIGINAL "o"
#define VARIANT_COVER "c" // a bigger cover of a video or document than its thumbnail

// what is to be done with a variant once it is fetched
enum {
    FETCH_SHOW = 1 << 0, // written over its stand-in
    FETCH_OPEN = 1 << 1, // opened with the desktop's program for it
    FETCH_ASKED = 1 << 2, // asked for by a click: failure is reported
    FETCH_SAVE = 1 << 3, // saved where the user picks
    FETCH_COPY = 1 << 4, // put on the clipboard
    FETCH_DRAG = 1 << 5, // given to the drag under way
    FETCH_WARNED = 1 << 6, // asked for with something found against the file said already
};
// what gives the file to the user, which a file just downloaded with something found against it is not
#define FETCH_GIVES (FETCH_OPEN | FETCH_SAVE | FETCH_COPY | FETCH_DRAG)

/*
 * One form a medium can be had in, as its message's link to it says, with what was found in its
 * file once downloaded. The message is written again from these whenever one changes.
 */
typedef struct {
    char *variant;
    char *url;
    char *label; // as the message describes the form
    char *mimetype; // as its sender says
    char *note; // how its name does not fit that, said from the start
    GString *found; // what was found in its file, as HTML to follow the link
    char *unlinked; // the file's path, given instead of the link: a program said to be something else
} media_link;

static void media_link_free(gpointer data) {
    media_link *link = data;
    g_free(link->variant);
    g_free(link->url);
    g_free(link->label);
    g_free(link->mimetype);
    g_free(link->note);
    g_string_free(link->found, TRUE);
    g_free(link->unlinked);
    g_free(link);
}

typedef struct {
    PurpleAccount *account;
    char *chat;
    char *id;
    gboolean isGroup;
    int type; // gowhatsapp_attachment_type
    int standin_id; // the stand-in's id in the image store, which the item keeps a reference to; 0 if there is none
    GdkPixbuf *still; // the picture, or a bigger cover, decoded here, shown over the stand-in
    GdkPixbufAnimation *animation; // and its animation, if any
    gint64 opened; // when the file was last asked to be opened, so that a double click opens it once
    char *mimetype; // the medium's, as its sender says
    GPtrArray *links; // media_link, in the order shown
    char *caption; // as HTML
    gboolean marked; // shown in the conversation, and marked there to be written again
    gboolean shows_picture; // the picture itself is written over the stand-in, not just a video's cover
    gboolean shown; // the stand-in has been written over
    gboolean has_cover; // a video or document has a bigger cover to download
    gboolean cover_shown;
    char *path; // where the file goes
    char *name; // its name, for "Save Image..."
    char *sha256_hex;
    char *downloaded; // where it is, once downloaded
    // for the symbolic links named after aliases (see handle_attachment.c)
    char *template;
    time_t timestamp;
    char *filename;
    char *extension;
    char *sender;
    char *chat_alias;
    char *buddy_alias;
    PurpleMessageFlags flags;
    // logged once the picture is here, so the log has it rather than its stand-in,
    // and once the HD version announced is, so the log has the link to it
    gboolean log_pending;
    gboolean waits_picture;
    int log_image; // the picture for the log, once here
    char *log_who;
    char *log_who_always; // the chat's member who sent the message, or the contact, for logging links added later
    gboolean sent; // the message is ours, sent from another device
    gboolean not_shown; // the picture downloaded is not shown: too big, or not what it is said to be
    PurpleMessageFlags log_flags;
} media_item;

static GHashTable *items = NULL; // by item_key
static GQueue *item_order = NULL;
static GHashTable *fetches = NULL; // what to do with variants being fetched, by fetch_key
static GHashTable *warnings = NULL; // variants of messages not shown, warned of by a notice, by fetch_key

static char *item_key(PurpleAccount *account, const char *chat, const char *id) {
    return g_strdup_printf("%p/%s/%s", (void *)account, chat, id);
}

static char *fetch_key(PurpleAccount *account, const char *chat, const char *id, const char *variant) {
    return g_strdup_printf("%p/%s/%s/%s", (void *)account, chat, id, variant);
}

static void log_message(media_item *item, int image_id, PurpleConversation *conv);

static void media_item_free(gpointer data) {
    media_item *item = data;
    if (item->log_pending) {
        log_message(item, item->log_image, NULL);
    }
    g_free(item->log_who);
    g_free(item->log_who_always);
    if (item->standin_id) {
        purple_imgstore_unref_by_id(item->standin_id);
    }
    if (item->still != NULL) {
        g_object_unref(item->still);
    }
    if (item->animation != NULL) {
        g_object_unref(item->animation);
    }
    g_free(item->mimetype);
    if (item->links != NULL) {
        g_ptr_array_free(item->links, TRUE);
    }
    g_free(item->caption);
    g_free(item->chat);
    g_free(item->id);
    g_free(item->path);
    g_free(item->name);
    g_free(item->sha256_hex);
    g_free(item->downloaded);
    g_free(item->template);
    g_free(item->filename);
    g_free(item->extension);
    g_free(item->sender);
    g_free(item->chat_alias);
    g_free(item->buddy_alias);
    g_free(item);
}

static media_item *find_item(PurpleAccount *account, const char *chat, const char *id) {
    char *key = item_key(account, chat, id);
    media_item *item = g_hash_table_lookup(items, key);
    g_free(key);
    return item;
}

static void add_item(media_item *item) {
    char *key = item_key(item->account, item->chat, item->id);
    g_queue_push_tail(item_order, g_strdup(key));
    g_hash_table_replace(items, key, item);
    while (g_queue_get_length(item_order) > MEDIA_ITEMS_MAX) {
        char *oldest = g_queue_pop_head(item_order);
        g_hash_table_remove(items, oldest);
        g_free(oldest);
    }
}

static PurpleConversation *find_conversation(PurpleAccount *account, const char *chat, gboolean isGroup) {
    return purple_find_conversation_with_account(isGroup ? PURPLE_CONV_TYPE_CHAT : PURPLE_CONV_TYPE_IM, chat, account);
}

/*
 * Whether a conversation downloads media automatically:
 * as set for its contact or group chat in the buddy list, else as set for the account.
 */
static PurpleBlistNode *find_node(PurpleAccount *account, const char *chat, gboolean isGroup) {
    if (isGroup) {
        PurpleChat *blist_chat = gowhatsapp_find_blist_chat(account, chat);
        return blist_chat ? &blist_chat->node : NULL;
    }
    PurpleBuddy *buddy = purple_blist_find_buddy(account, chat);
    return buddy ? &buddy->node : NULL;
}

enum { DOWNLOAD_AS_ACCOUNT = 0, DOWNLOAD_ALWAYS = 1, DOWNLOAD_NEVER = 2 };

static gboolean account_downloads_media(PurpleAccount *account) {
    return purple_account_get_bool(account, GOWHATSAPP_DOWNLOAD_MEDIA_OPTION, TRUE);
}

static gboolean downloads_media(PurpleAccount *account, const char *chat, gboolean isGroup) {
    PurpleBlistNode *node = find_node(account, chat, isGroup);
    int setting = node ? purple_blist_node_get_int(node, GOWHATSAPP_DOWNLOAD_MEDIA_NODE_KEY) : DOWNLOAD_AS_ACCOUNT;
    if (setting == DOWNLOAD_ALWAYS) {
        return TRUE;
    }
    if (setting == DOWNLOAD_NEVER) {
        return FALSE;
    }
    return account_downloads_media(account);
}

static media_link *find_link(media_item *item, const char *variant);

static void fetch(PurpleAccount *account, const char *chat, const char *id, const char *variant, const char *path, const char *sha256_hex, int what) {
    if (what & FETCH_GIVES) {
        // asked for again after a warning: one said while the file came, after it was asked for, is not heeded yet
        media_item *item = find_item(account, chat, id);
        media_link *link = item ? find_link(item, variant) : NULL;
        if (link != NULL && link->found->len > 0) {
            what |= FETCH_WARNED;
        }
    }
    char *key = fetch_key(account, chat, id, variant);
    what |= GPOINTER_TO_INT(g_hash_table_lookup(fetches, key));
    // a variant being fetched already is not fetched twice: its outcome serves both
    g_hash_table_replace(fetches, key, GINT_TO_POINTER(what));
    purple_debug_info(GOWHATSAPP_NAME, "Fetching medium %s of message %s%s.\n", variant, id, (what & FETCH_ASKED) ? ", as asked" : "");
    gowhatsapp_go_fetch_media(account, (char *)chat, (char *)id, (char *)variant, (char *)(path ? path : ""), (char *)(sha256_hex ? sha256_hex : ""));
}

static void fetch_item(media_item *item, const char *variant, int what) {
    fetch(item->account, item->chat, item->id, variant, item->path, item->sha256_hex, what);
}

/*
 * A file opened, as Pidgin would open its link: with xdg-open, but run here, where the desktop is
 * this computer's (Pidgin's, on Unix), so that its failing is told, which Pidgin does not: with
 * no program for the file's type, say, clicking its link did nothing at all. Told in the
 * conversation, if one is given and open, else in a dialog: what it wrote to its standard error
 * with it, read from a file of its own, not from a pipe, which a viewer it starts would inherit,
 * to be killed by writing to it once it is no longer read. Elsewhere (Finch, bitlbee, Windows),
 * the front-end opens the link, as before.
 */
#ifndef _WIN32
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

typedef struct {
    int errors; // the opener's standard error, read from its start
    PurpleAccount *account;
    char *chat;
    char *name;
} opening;

static void redirect_errors(gpointer data) {
    // in the child, where GLib has closed all other descriptors already
    int fd = open(data, O_WRONLY | O_APPEND);
    if (fd >= 0) {
        dup2(fd, STDERR_FILENO);
        close(fd);
    }
}

static void open_failed(PurpleAccount *account, const char *chat, const char *name, const char *reason) {
    char *text = g_strdup_printf("Could not open %s: %s", name, reason);
    PurpleConversation *conv = account != NULL && chat != NULL && g_list_find(purple_accounts_get_all(), account) != NULL ?
        purple_find_conversation_with_account(PURPLE_CONV_TYPE_ANY, chat, account) : NULL;
    if (conv != NULL) {
        char *escaped = g_markup_escape_text(text, -1);
        purple_conversation_write(conv, NULL, escaped, PURPLE_MESSAGE_SYSTEM | PURPLE_MESSAGE_ERROR | PURPLE_MESSAGE_NO_LOG, time(NULL));
        g_free(escaped);
    } else {
        purple_notify_error(NULL, "WhatsApp", "The file could not be opened", text);
    }
    g_free(text);
}

static void opener_exited(GPid pid, gint status, gpointer data) {
    opening *o = data;
    g_spawn_close_pid(pid);
    if (!(WIFEXITED(status) && WEXITSTATUS(status) == 0)) {
        // the start of what it wrote, as much as a line holds
        char buffer[512];
        ssize_t size = pread(o->errors, buffer, sizeof(buffer), 0);
        GString *reason = g_string_new(NULL);
        if (WIFEXITED(status)) {
            g_string_printf(reason, "xdg-open failed with exit code %d", WEXITSTATUS(status));
        } else {
            g_string_printf(reason, "xdg-open was killed by signal %d", WIFSIGNALED(status) ? WTERMSIG(status) : 0);
        }
        if (size > 0) {
            const gchar *end = NULL;
            g_utf8_validate(buffer, size, &end);
            gssize valid = end - buffer;
            while (valid > 0 && g_ascii_isspace(buffer[valid - 1])) {
                valid--;
            }
            if (valid > 0) {
                g_string_append(reason, ": ");
                g_string_append_len(reason, buffer, valid);
                if (end - buffer < size || size == (ssize_t)sizeof(buffer)) {
                    g_string_append(reason, "\u2026");
                }
            }
        }
        purple_debug_warning(GOWHATSAPP_NAME, "Opening %s: %s\n", o->name, reason->str);
        open_failed(o->account, o->chat, o->name, reason->str);
        g_string_free(reason, TRUE);
    }
    close(o->errors);
    g_free(o->chat);
    g_free(o->name);
    g_free(o);
}

// TRUE if the opener was started, its outcome to be told; FALSE if the front-end is to open it
static gboolean open_with_xdg_open(const char *uri, const char *name, PurpleAccount *account, const char *chat) {
    if (!gowhatsapp_pidgin_ui_available()) {
        return FALSE;
    }
    char *program = g_find_program_in_path("xdg-open");
    if (program == NULL) {
        return FALSE;
    }
    g_free(program);
    char *errors_path = NULL;
    int errors = g_file_open_tmp("gowhatsapp-opener-XXXXXX", &errors_path, NULL);
    if (errors < 0) {
        return FALSE;
    }
    char *argv[] = {"xdg-open", (char *)uri, NULL};
    GPid pid;
    GError *error = NULL;
    gboolean started = g_spawn_async(NULL, argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_DO_NOT_REAP_CHILD | G_SPAWN_STDOUT_TO_DEV_NULL,
        redirect_errors, errors_path, &pid, &error);
    // gone once the opener, and whatever it starts, are done with it
    g_unlink(errors_path);
    g_free(errors_path);
    if (!started) {
        close(errors);
        char *reason = g_strdup_printf("xdg-open could not be run: %s", error->message);
        open_failed(account, chat, name, reason);
        g_free(reason);
        g_error_free(error);
        return TRUE;
    }
    purple_debug_misc(GOWHATSAPP_NAME, "Opening %s with xdg-open.\n", uri);
    opening *o = g_new0(opening, 1);
    o->errors = errors;
    o->account = account;
    o->chat = g_strdup(chat);
    o->name = g_strdup(name);
    g_child_watch_add(pid, opener_exited, o);
    return TRUE;
}
#endif

// the conversation it was asked for in, if any, told if it cannot be opened
static void open_file(const char *path, PurpleAccount *account, const char *chat) {
    // a file-naming template may give a path relative to the working directory
    char *here = g_get_current_dir();
    char *absolute = g_path_is_absolute(path) ? g_strdup(path) : g_build_filename(here, path, NULL);
    char *uri = g_filename_to_uri(absolute, NULL, NULL);
    char *name = g_path_get_basename(absolute);
    g_free(absolute);
    g_free(here);
    if (uri != NULL) {
#ifndef _WIN32
        if (!open_with_xdg_open(uri, name, account, chat))
#endif
        purple_notify_uri(NULL, uri);
        g_free(uri);
    }
    g_free(name);
}

void gowhatsapp_open_media_cache(void) {
    char *directory = g_build_filename(purple_user_dir(), "whatsapp-media", NULL);
    g_mkdir_with_parents(directory, 0700);
    open_file(directory, NULL, NULL);
    g_free(directory);
}

static const char *picture_tooltip(media_item *item) {
    if (item->type == gowhatsapp_attachment_type_video) {
        return "Click to play the video";
    }
    if (!item->shows_picture) {
        return "Click to open the file";
    }
    if (item->shown) {
        return "Click to open the picture";
    }
    if (item->not_shown) {
        return "Not shown here: click to open the file";
    }
    return "Click to download the picture";
}

// a second click within this many microseconds, as of a double click, opens nothing more
#define OPEN_AGAIN_AFTER (1000 * 1000)

// What is asked of a stand-in, or of the picture shown over it: done with the medium's own file
static void picture_action(gpointer data, gowhatsapp_picture_action action) {
    char *key = data;
    media_item *item = g_hash_table_lookup(items, key);
    const char *problem = NULL;
    char *reason = NULL;
    if (item == NULL) {
        problem = "This message's media are no longer known. They are remembered only for the most recent messages, while Pidgin runs.";
    } else if (!purple_account_is_connected(item->account)) {
        problem = reason = g_strdup_printf("Account %s is not connected.", purple_account_get_username(item->account));
    }
    if (problem != NULL) {
        if (action == GOWHATSAPP_PICTURE_DRAG) {
            gowhatsapp_pidgin_drag_file(key, NULL, NULL);
        }
        purple_notify_error(NULL, "WhatsApp", "Cannot have the file", problem);
        g_free(reason);
        return;
    }
    switch (action) {
    case GOWHATSAPP_PICTURE_OPEN:
        if (g_get_monotonic_time() - item->opened < OPEN_AGAIN_AFTER) {
            return;
        }
        item->opened = g_get_monotonic_time();
        if (!item->shows_picture || item->shown || item->not_shown) {
            // the file itself, of which this is a preview, or the picture already shown, or one not to be
            fetch_item(item, VARIANT_ORIGINAL, FETCH_OPEN | FETCH_ASKED);
        } else {
            fetch_item(item, VARIANT_ORIGINAL, FETCH_SHOW | FETCH_ASKED);
        }
        break;
    case GOWHATSAPP_PICTURE_SAVE:
        fetch_item(item, VARIANT_ORIGINAL, FETCH_SAVE | FETCH_ASKED);
        break;
    case GOWHATSAPP_PICTURE_COPY:
        fetch_item(item, VARIANT_ORIGINAL, FETCH_COPY | FETCH_ASKED);
        break;
    case GOWHATSAPP_PICTURE_DRAG:
        fetch_item(item, VARIANT_ORIGINAL, FETCH_DRAG | FETCH_ASKED);
        break;
    }
}

/*
 * A link to one variant of a message's medium:
 * whatsmeow://<account>/<chat>/<message id>/<variant>/<sha256>/<file name>
 * The hash finds a file downloaded before the plug-in was last started. The file's name is only
 * for whoever looks at the link, or copies it: it is not needed to find the file.
 */
static char *make_url(PurpleAccount *account, const char *chat, const char *id, const char *variant, const char *sha256_hex, const char *file_name) {
    char *escaped_account = g_uri_escape_string(purple_account_get_username(account), NULL, FALSE);
    char *escaped_chat = g_uri_escape_string(chat, NULL, FALSE);
    char *escaped_id = g_uri_escape_string(id, NULL, FALSE);
    char *escaped_name = g_uri_escape_string(file_name ? file_name : "", NULL, TRUE);
    char *url = g_strdup_printf("%s%s/%s/%s/%s/%s/%s", GOWHATSAPP_MEDIA_LINK_SCHEME, escaped_account, escaped_chat, escaped_id, variant, sha256_hex ? sha256_hex : "", escaped_name);
    g_free(escaped_account);
    g_free(escaped_chat);
    g_free(escaped_id);
    g_free(escaped_name);
    return url;
}

static char *make_link(PurpleAccount *account, const char *chat, const char *id, const char *variant, const char *sha256_hex, const char *label, const char *file_name) {
    char *url = make_url(account, chat, id, variant, sha256_hex, file_name);
    char *escaped_label = g_markup_escape_text(label, -1);
    // the URL has nothing that needs escaping in HTML: all of it but its scheme is URI-escaped
    char *link = g_strdup_printf("<a href=\"%s\">%s</a>", url, escaped_label);
    g_free(url);
    g_free(escaped_label);
    return link;
}

static media_link *find_link(media_item *item, const char *variant) {
    for (guint i = 0; item->links != NULL && i < item->links->len; i++) {
        media_link *link = g_ptr_array_index(item->links, i);
        if (purple_strequal(link->variant, variant)) {
            return link;
        }
    }
    return NULL;
}

static media_link *add_link(media_item *item, const char *variant, const char *url, const char *label, const char *mimetype, const char *note) {
    media_link *link = g_new0(media_link, 1);
    link->variant = g_strdup(variant);
    link->url = g_strdup(url);
    link->label = g_strdup(label);
    link->mimetype = g_strdup(mimetype);
    link->note = note && note[0] ? g_strdup(note) : NULL;
    link->found = g_string_new(NULL);
    if (item->links == NULL) {
        item->links = g_ptr_array_new_with_free_func(media_link_free);
    }
    g_ptr_array_add(item->links, link);
    return link;
}

/*
 * The message as it is shown, and logged: its picture (image_id, if any), a line for each link
 * with what is said of its file, and the caption.
 */
static char *render(media_item *item, int image_id) {
    GString *html = g_string_new(NULL);
    if (image_id) {
        g_string_append_printf(html, "<img id=\"%d\">", image_id);
    }
    for (guint i = 0; item->links != NULL && i < item->links->len; i++) {
        media_link *link = g_ptr_array_index(item->links, i);
        if (html->len > 0) {
            g_string_append(html, "<br>");
        }
        if (link->unlinked != NULL) {
            // a path to be copied, not followed
            char *path = g_markup_escape_text(link->unlinked, -1);
            g_string_append(html, path);
            g_free(path);
        } else {
            // the URL has nothing that needs escaping in HTML: all of it but its scheme is URI-escaped
            char *label = g_markup_escape_text(link->label, -1);
            g_string_append_printf(html, "<a href=\"%s\">%s</a>", link->url, label);
            g_free(label);
        }
        if (link->note != NULL) {
            char *note = g_markup_escape_text(link->note, -1);
            g_string_append_printf(html, " — <i>%s</i>", note);
            g_free(note);
        }
        g_string_append(html, link->found->str);
    }
    if (item->caption != NULL && item->caption[0]) {
        if (html->len > 0) {
            g_string_append(html, "<br>");
        }
        g_string_append(html, item->caption);
    }
    return g_string_free(html, FALSE);
}

static char *message_mark(media_item *item) {
    return g_strdup_printf("gowhatsapp-message-%s", item->id);
}

// The picture shown over the stand-in from now on, the item's references to it given over
static void set_shown(media_item *item, GdkPixbuf *still, GdkPixbufAnimation *animation) {
    if (item->still != NULL) {
        g_object_unref(item->still);
    }
    if (item->animation != NULL) {
        g_object_unref(item->animation);
    }
    item->still = still;
    item->animation = animation;
}

// What goes with the stand-in, which is a new one each time the message is written: the picture over it, what is done with it
static void attach_picture(media_item *item, PurpleConversation *conv) {
    if (!item->standin_id) {
        return;
    }
    if (item->still != NULL) {
        gowhatsapp_pidgin_show_picture(conv, item->standin_id, item->still, item->animation, item->name);
    }
    gowhatsapp_pidgin_picture_actions(conv, item->standin_id, picture_tooltip(item), picture_action, item_key(item->account, item->chat, item->id), g_free);
}

// Writes the message again, as it is now; FALSE if it is not shown, as when its conversation was closed
static gboolean rewrite(media_item *item) {
    PurpleConversation *conv = item->marked ? find_conversation(item->account, item->chat, item->isGroup) : NULL;
    if (conv == NULL) {
        return FALSE;
    }
    char *mark = message_mark(item);
    char *html = render(item, item->standin_id);
    item->marked = gowhatsapp_pidgin_replace_message(conv, mark, html);
    g_free(html);
    g_free(mark);
    if (item->marked) {
        attach_picture(item, conv);
    }
    return item->marked;
}

/*
 * The name a form of the medium is saved under, as far as it is known before: the medium's, with
 * what tells the form apart (its size) before the extension. One taken already gets " (2)" too.
 */
static char *form_file_name(const char *path, const char *addition) {
    char *base = g_path_get_basename(path ? path : "");
    if (addition == NULL || addition[0] == '\0') {
        return base;
    }
    const char *dot = strrchr(base, '.');
    char *name = dot ? g_strdup_printf("%.*s%s%s", (int)(dot - base), base, addition, dot) : g_strconcat(base, addition, NULL);
    g_free(base);
    return name;
}

/*
 * Whether a link's variant and hash are of the forms this plug-in makes: "o", "v" and a number,
 * or "a" and a message id, and a SHA-256 in hex, or none. A link can come from anywhere.
 */
static gboolean is_variant(const char *variant) {
    if (purple_strequal(variant, VARIANT_ORIGINAL)) {
        return TRUE;
    }
    if (variant[0] != 'v' && variant[0] != 'a') {
        return FALSE;
    }
    if (variant[1] == '\0') {
        return FALSE;
    }
    for (const char *c = variant + 1; *c != '\0'; c++) {
        if (variant[0] == 'v' ? !g_ascii_isdigit(*c) : !g_ascii_isalnum(*c)) {
            return FALSE;
        }
    }
    return TRUE;
}

static gboolean is_sha256_hex(const char *hex) {
    if (hex[0] == '\0') {
        return TRUE;
    }
    if (strlen(hex) != 64) {
        return FALSE;
    }
    for (const char *c = hex; *c != '\0'; c++) {
        if (!g_ascii_isxdigit(*c)) {
            return FALSE;
        }
    }
    return TRUE;
}

static void media_link_clicked(const char *url) {
    gchar **parts = g_strsplit(url + strlen(GOWHATSAPP_MEDIA_LINK_SCHEME), "/", 6);
    if (g_strv_length(parts) < 4) {
        purple_debug_warning(GOWHATSAPP_NAME, "Not a link to a medium: %s\n", url);
        g_strfreev(parts);
        return;
    }
    char *username = g_uri_unescape_string(parts[0], NULL);
    char *chat = g_uri_unescape_string(parts[1], NULL);
    char *id = g_uri_unescape_string(parts[2], NULL);
    const char *variant = parts[3];
    const char *sha256_hex = parts[4] ? parts[4] : "";
    if (!is_variant(variant) || !is_sha256_hex(sha256_hex)) {
        purple_debug_warning(GOWHATSAPP_NAME, "Not a link to a medium: %s\n", url);
        g_free(username);
        g_free(chat);
        g_free(id);
        g_strfreev(parts);
        return;
    }
    PurpleAccount *account = username ? purple_accounts_find(username, GOWHATSAPP_PRPL_ID) : NULL;
    if (account == NULL || !purple_account_is_connected(account)) {
        char *reason = g_strdup_printf("Account %s is not connected.", username ? username : "");
        purple_notify_error(NULL, "WhatsApp", "Cannot open the file", reason);
        g_free(reason);
    } else if (chat != NULL && id != NULL) {
        media_item *item = find_item(account, chat, id);
        int what = FETCH_OPEN | FETCH_ASKED;
        if (item != NULL && item->standin_id && !item->shown && item->shows_picture && purple_strequal(variant, VARIANT_ORIGINAL)) {
            what |= FETCH_SHOW;
        }
        // a message from before the plug-in was last started is found by its hash only
        fetch(account, chat, id, variant, item ? item->path : NULL, sha256_hex, what);
    }
    g_free(username);
    g_free(chat);
    g_free(id);
    g_strfreev(parts);
}

/*
 * The stand-in for a picture still to come, in the size it will be shown in:
 * the thumbnail the message carries, else a box, a clear one for a sticker.
 * Returns its id in the image store, which the caller lets go of once the message is shown.
 */
/*
 * A copy of pixels Go decoded (RGBA, four bytes a pixel, rows one after another), as GdkPixbuf
 * takes them, parsing nothing; NULL if there are not as many as the size says.
 */
static void free_pixels(guchar *pixels, gpointer data) {
    g_free(pixels);
}

static GdkPixbuf *pixbuf_from_rgba(const void *pixels, size_t size, int width, int height) {
    if (pixels == NULL || width <= 0 || height <= 0 || size != (size_t)width * height * 4) {
        return NULL;
    }
    guchar *copy = g_malloc(size);
    memcpy(copy, pixels, size);
    return gdk_pixbuf_new_from_data(copy, GDK_COLORSPACE_RGB, TRUE, 8, width, height, width * 4, free_pixels, NULL);
}

static int make_standin(PurpleConversation *conv, GdkPixbuf *small, int width, int height, gboolean picture, gboolean boxed, gboolean clear) {
    if ((!picture && small != NULL) || width <= 0 || height <= 0) {
        // what is not written over later is shown in the size it came in; so is a picture of unknown size
        if (small != NULL) {
            width = gdk_pixbuf_get_width(small);
            height = gdk_pixbuf_get_height(small);
        } else if (boxed) {
            // with nothing to go by, a square box: a picture is shown in its own size once it comes, a video's cover in its
            width = height = GOWHATSAPP_PICTURE_LINES * GOWHATSAPP_DEFAULT_LINE_HEIGHT / 2;
        } else {
            return 0;
        }
    }
    // a picture's stand-in in the size the picture will be shown in, and nothing bigger than the limits
    int max_width, max_height;
    gowhatsapp_pidgin_picture_limits(conv, &max_width, &max_height);
    gowhatsapp_fit_size(&width, &height, max_width, max_height);
    GdkPixbuf *pixbuf = NULL;
    gchar *data = NULL;
    gsize size = 0;
    gboolean saved = FALSE;
    if (small != NULL) {
        pixbuf = gdk_pixbuf_scale_simple(small, width, height, GDK_INTERP_BILINEAR);
        g_object_unref(small);
    }
    if (pixbuf != NULL) {
        // blurred as it is, JPEG keeps it small
        saved = gdk_pixbuf_save_to_buffer(pixbuf, &data, &size, "jpeg", NULL, "quality", "60", NULL);
    } else {
        pixbuf = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8, width, height);
        if (pixbuf == NULL) {
            return 0;
        }
        gdk_pixbuf_fill(pixbuf, clear ? 0 : 0xC0C0C0FF);
        // one colour, which PNG makes next to nothing of
        saved = gdk_pixbuf_save_to_buffer(pixbuf, &data, &size, "png", NULL, NULL);
    }
    g_object_unref(pixbuf);
    // the image store takes the data
    return saved ? purple_imgstore_add_with_id(data, size, NULL) : 0;
}

/*
 * The name the log gives the message's author, worked out as purple_conversation_write() does.
 */
static char *log_alias(PurpleConversation *conv, PurpleAccount *account, const char *who, PurpleMessageFlags flags) {
    PurpleConnection *gc = purple_account_get_connection(account);
    if (flags & PURPLE_MESSAGE_SEND) {
        PurpleBuddy *own = purple_find_buddy(account, purple_account_get_username(account));
        if (purple_account_get_alias(account) != NULL) {
            return g_strdup(purple_account_get_alias(account));
        }
        if (own != NULL && !purple_strequal(purple_buddy_get_name(own), purple_buddy_get_contact_alias(own))) {
            return g_strdup(purple_buddy_get_contact_alias(own));
        }
        if (gc != NULL && purple_connection_get_display_name(gc) != NULL) {
            return g_strdup(purple_connection_get_display_name(gc));
        }
        return g_strdup(purple_account_get_username(account));
    }
    PurpleBuddy *buddy = purple_find_buddy(account, who);
    if (buddy != NULL) {
        return g_strdup(purple_buddy_get_contact_alias(buddy));
    }
    if (gc != NULL && purple_conversation_get_type(conv) == PURPLE_CONV_TYPE_CHAT) {
        char *alias = gowhatsapp_get_cb_alias(gc, purple_conv_chat_get_id(PURPLE_CONV_CHAT(conv)), who);
        if (alias != NULL) {
            return alias;
        }
    }
    return g_strdup(who);
}

// The picture in the file, or the data, put into the image store for the log; 0 if it cannot be
static int add_picture(const char *path, const void *data, size_t size) {
    gchar *contents = NULL;
    gsize length = 0;
    if (path != NULL && path[0]) {
        if (!g_file_get_contents(path, &contents, &length, NULL)) {
            return 0;
        }
    } else if (data != NULL && size > 0) {
        // not g_memdup2: the GLib of Pidgin for Windows is older
        contents = g_malloc(size);
        memcpy(contents, data, size);
        length = size;
    } else {
        return 0;
    }
    // the image store takes the data
    return purple_imgstore_add_with_id(contents, length, NULL);
}

/*
 * Logs a message that was shown without being logged, with its picture,
 * or with the stand-in if the picture did not come (image_id 0).
 */
/*
 * The message's ID at the end of its logged line, in a comment, as the plug-in's other messages
 * have it: a conversation filled from its logs knows the message again by it.
 */
#ifndef GOWHATSAPP_LOG_MARKER_START
#define GOWHATSAPP_LOG_MARKER_START "<!--gowhatsapp-message "
#define GOWHATSAPP_LOG_MARKER_END "-->"
#endif

static void log_message(media_item *item, int image_id, PurpleConversation *conv) {
    item->log_pending = FALSE;
    if (conv == NULL) {
        conv = find_conversation(item->account, item->chat, item->isGroup);
    }
    // the item's own reference to the stand-in stays: it is the item's
    int logged_id = image_id ? image_id : item->standin_id;
    if (conv != NULL && purple_conversation_is_logging(conv)) {
        if (conv->logs == NULL) {
            // as libpurple opens a conversation's log
            PurpleLogType type = purple_conversation_get_type(conv) == PURPLE_CONV_TYPE_CHAT ? PURPLE_LOG_CHAT : PURPLE_LOG_IM;
            conv->logs = g_list_append(NULL, purple_log_new(type, purple_conversation_get_name(conv), item->account, conv, time(NULL), NULL));
        }
        char *alias = log_alias(conv, item->account, item->log_who, item->log_flags);
        char *rendered = render(item, logged_id);
        char *html = item->id != NULL && *item->id != '\0' ? g_strconcat(rendered, GOWHATSAPP_LOG_MARKER_START, item->id, GOWHATSAPP_LOG_MARKER_END, NULL) : g_strdup(rendered);
        g_free(rendered);
        for (GList *log = conv->logs; log != NULL; log = log->next) {
            purple_log_write(log->data, item->log_flags, alias, item->timestamp, html);
        }
        g_free(html);
        g_free(alias);
    }
    if (image_id) {
        // the file's picture, put into the image store for the log only
        purple_imgstore_unref_by_id(image_id);
    }
}

static void try_log(media_item *item) {
    if (item->log_pending && !item->waits_picture) {
        log_message(item, item->log_image, NULL);
    }
}

/*
 * Shows a message with a medium, at once: its picture as a stand-in, its links, its caption.
 */
void gowhatsapp_show_media(gowhatsapp_message_t *gwamsg) {
    // the medium is fetched by the message's id, not by the handle
    gowhatsapp_go_delete_handle(gwamsg->download_handle);
    gwamsg->download_handle = 0;

    PurpleAccount *account = gwamsg->account;
    if (!purple_privacy_check(account, gwamsg->isGroup ? gwamsg->senderJid : gwamsg->remoteJid)) {
        // libpurple would write nothing of a sender it turns away: no stand-in to fill, nothing fetched or logged
        purple_debug_info(GOWHATSAPP_NAME, "Medium of message %s from %s not shown: the sender is blocked.\n", gwamsg->messageId, gwamsg->isGroup ? gwamsg->senderJid : gwamsg->remoteJid);
        g_free(gwamsg->blob);
        gwamsg->blob = NULL;
        return;
    }
    media_item *item = g_new0(media_item, 1);
    item->account = account;
    item->chat = g_strdup(gwamsg->remoteJid);
    item->id = g_strdup(gwamsg->messageId);
    item->isGroup = gwamsg->isGroup;
    item->type = gwamsg->subtype;
    item->sha256_hex = g_strdup(gwamsg->hash_hex);
    item->has_cover = gwamsg->hasCover;
    item->name = g_strdup_printf("%s%s", gwamsg->filename ? gwamsg->filename : "", gwamsg->extension ? gwamsg->extension : "");

    const char *chat_alias = NULL;
    const char *buddy_alias = NULL;
    gowhatsapp_attachment_aliases(gwamsg, &chat_alias, &buddy_alias, &item->flags);
    // pictures to be shown only, as "download to the folder of downloads and show only" says, go
    // where the file-naming template would not put them: into the plug-in's own directory, its
    // cache, kept there as every file of it is, while wanted (see media.go)
    gboolean shown_only = (item->type == gowhatsapp_attachment_type_image || item->type == gowhatsapp_attachment_type_sticker) &&
        purple_strequal(purple_account_get_string(account, GOWHATSAPP_HANDLE_IMAGES_OPTION, GOWHATSAPP_HANDLE_IMAGES_CHOICE_BOTH), GOWHATSAPP_HANDLE_IMAGES_CHOICE_INLINE);
    const char *template = NULL;
    if (!shown_only && (template = purple_account_get_string(account, GOWHATSAPP_ATTACHMENT_PATH_TEMPLATE_OPTION, GOWHATSAPP_ATTACHMENT_PATH_TEMPLATE_DEFAULT)) && template[0]) {
        item->template = g_strdup(template);
        item->timestamp = gwamsg->timestamp;
        item->filename = g_strdup(gwamsg->filename);
        item->extension = g_strdup(gwamsg->extension);
        item->sender = g_strdup(gwamsg->senderJid);
        item->chat_alias = g_strdup(chat_alias);
        item->buddy_alias = g_strdup(buddy_alias);
    } else {
        // no file-transfer dialog asking where each file goes: they go into the plug-in's own directory
        template = GOWHATSAPP_MEDIA_PATH_TEMPLATE_DEFAULT;
    }
    item->path = gowhatsapp_attachment_fill_template(template, gwamsg->timestamp, gwamsg->hash_hex, gwamsg->filename, gwamsg->extension, gwamsg->remoteJid, gwamsg->senderJid, chat_alias, buddy_alias, gwamsg->messageId, item->flags);
    if (item->path != NULL) {
        // for a later form's link, should it be followed after the conversation is closed
        gowhatsapp_go_media_path(account, gwamsg->remoteJid, gwamsg->messageId, item->path);
    }

    gboolean picture = item->type == gowhatsapp_attachment_type_image || item->type == gowhatsapp_attachment_type_sticker;
    if (purple_strequal(purple_account_get_string(account, GOWHATSAPP_HANDLE_IMAGES_OPTION, GOWHATSAPP_HANDLE_IMAGES_CHOICE_BOTH), GOWHATSAPP_HANDLE_IMAGES_CHOICE_ATTACHMENT)) {
        // pictures are not to be shown: a link like any other file's
        picture = FALSE;
    }
    item->shows_picture = picture;
    item->mimetype = g_strdup(gwamsg->mimetype);
    item->caption = g_strdup(gwamsg->text);
    gboolean automatic = downloads_media(account, gwamsg->remoteJid, gwamsg->isGroup);

    PurpleConversation *conv = find_conversation(account, gwamsg->remoteJid, gwamsg->isGroup);
    // a picture downloaded before is shown as it is, at once, decoded as its sender says it is
    GdkPixbuf *still = NULL;
    GdkPixbufAnimation *animation = NULL;
    if (picture && gwamsg->local_path && gowhatsapp_pidgin_load_picture(conv, gwamsg->local_path, item->mimetype, TRUE, &still, &animation)) {
        // shown over its stand-in as the message is written, before anything is drawn
        item->shown = TRUE;
        item->downloaded = g_strdup(gwamsg->local_path);
        set_shown(item, still, animation);
    }
    // the stand-in, of a picture to come or shown over it, or a video's cover, or a document's preview, such as its first page, if its sender's app made one
    if (picture || item->type == gowhatsapp_attachment_type_video || (item->type == gowhatsapp_attachment_type_document && gwamsg->blob != NULL)) {
        GdkPixbuf *thumbnail = pixbuf_from_rgba(gwamsg->blob, gwamsg->blobsize, gwamsg->thumbnailWidth, gwamsg->thumbnailHeight);
        item->standin_id = make_standin(conv, thumbnail, gwamsg->width, gwamsg->height, picture,
            picture || item->type == gowhatsapp_attachment_type_video, item->type == gowhatsapp_attachment_type_sticker);
    }
    g_free(gwamsg->blob);
    gwamsg->blob = NULL;
    // links: each form of the medium, as sent, whether shown or not
    for (char **variant = gwamsg->variants; variant != NULL && *variant != NULL; variant++) {
        gchar **fields = g_strsplit(*variant, "\t", 6);
        if (g_strv_length(fields) >= 3) {
            char *name = form_file_name(item->path, fields[3] ? fields[4] : NULL);
            char *url = make_url(account, gwamsg->remoteJid, gwamsg->messageId, fields[0], fields[2], name);
            // how its name does not fit what it is said to be
            add_link(item, fields[0], url, fields[1], fields[3], fields[3] && fields[4] ? fields[5] : NULL);
            g_free(url);
            g_free(name);
        }
        g_strfreev(fields);
    }
    PurpleMessageFlags flags = item->standin_id ? PURPLE_MESSAGE_IMAGES : 0;
    item->waits_picture = automatic && item->standin_id && picture;
    // logged with the picture, rather than its stand-in, once it is here; one here already is logged with it at once
    // Held from the log while the conversation is written to, as Pidgin writes a message flagged
    // PURPLE_MESSAGE_NO_LOG without its header (time, sender). A message opening its conversation
    // could not be held so, logged as it was shown, with its stand-in: its conversation is opened
    // first, as writing the message would.
    PurpleConversation *logged = find_conversation(account, gwamsg->remoteJid, gwamsg->isGroup);
    // not for a sender purple's privacy turns away, whose message opens nothing
    if (logged == NULL && (item->waits_picture || item->shown) && purple_privacy_check(account, gwamsg->isGroup ? gwamsg->senderJid : gwamsg->remoteJid)) {
        if (gwamsg->isGroup) {
            gowhatsapp_enter_group_chat(purple_account_get_connection(account), gwamsg->remoteJid, NULL);
        } else {
            purple_conversation_new(PURPLE_CONV_TYPE_IM, account, gwamsg->remoteJid);
        }
        logged = find_conversation(account, gwamsg->remoteJid, gwamsg->isGroup);
    }
    item->log_pending = (item->waits_picture || item->shown) && logged != NULL && logged->logging;
    item->log_who_always = g_strdup(gwamsg->isGroup ? gwamsg->senderJid : gwamsg->remoteJid);
    item->sent = purple_strequal(purple_account_get_username(account), gwamsg->senderJid);
    if (item->log_pending) {
        item->log_who = g_strdup(gwamsg->isGroup ? gwamsg->senderJid : gwamsg->remoteJid);
        item->log_flags = flags | (item->sent ? PURPLE_MESSAGE_SEND : PURPLE_MESSAGE_RECV);
        item->timestamp = gwamsg->timestamp;
        // the field itself, not purple_conversation_set_logging(), which tells the window and saves the setting
        logged->logging = FALSE;
    }
    char *html = render(item, item->standin_id);
    gowhatsapp_display_text_message(account, gwamsg->senderJid, gwamsg->remoteJid, html, gwamsg->timestamp, gwamsg->isGroup, gwamsg->isOutgoing, gwamsg->name, flags, gwamsg->messageId);
    g_free(html);
    if (item->log_pending) {
        logged->logging = TRUE;
    }

    // the conversation holds the message now, if it was opened for it
    conv = find_conversation(account, gwamsg->remoteJid, gwamsg->isGroup);
    if (conv != NULL) {
        char *mark = message_mark(item);
        media_link *first = item->links && item->links->len ? g_ptr_array_index(item->links, 0) : NULL;
        item->marked = gowhatsapp_pidgin_mark_message(conv, item->standin_id, first ? first->url : NULL, mark);
        g_free(mark);
        attach_picture(item, conv);
    }
    add_item(item);
    if (item->shown && item->log_pending) {
        // as here already, its file in the log
        log_message(item, add_picture(item->downloaded, NULL, 0), conv);
    }
    if (automatic && item->standin_id && picture) {
        fetch_item(item, VARIANT_ORIGINAL, FETCH_SHOW);
    } else if (automatic && item->standin_id && item->has_cover) {
        fetch_item(item, VARIANT_COVER, FETCH_SHOW);
    }
}

static void log_line(media_item *item, PurpleConversation *conv, const char *html);

/*
 * What was found in a medium's file is said next to its link, once; a program said to be
 * something else has its link replaced by its path, to be copied by whoever wants to.
 * FALSE if it could not be said in the conversation.
 */
// whether what was found in the file has been said next to its link already
static gboolean said_before(media_item *item, const char *variant, const char *note) {
    media_link *link = find_link(item, variant);
    if (link == NULL || note == NULL || note[0] == '\0') {
        return TRUE;
    }
    char *escaped = g_markup_escape_text(note, -1);
    char *start = g_strdup_printf(" — <i>%s", escaped);
    gboolean said = strstr(link->found->str, start) != NULL;
    g_free(start);
    g_free(escaped);
    return said;
}

static gboolean say_verdict(media_item *item, const char *variant, const char *note, int verdict, const char *path, const char *addition) {
    media_link *link = item ? find_link(item, variant) : NULL;
    if (link == NULL) {
        return FALSE;
    }
    PurpleConversation *conv = find_conversation(item->account, item->chat, item->isGroup);
    gboolean changed = FALSE;
    if (note && note[0]) {
        char *escaped = g_markup_escape_text(note, -1);
        char *plain = g_strdup_printf(" — <i>%s</i>", escaped);
        char *html = g_strdup_printf(" — <i>%s%s</i>", escaped, addition ? addition : "");
        if (strstr(link->found->str, plain) != NULL && addition != NULL) {
            // said while the file was still coming: what is done with it now is added
            char *replaced = purple_strreplace(link->found->str, plain, html);
            g_string_assign(link->found, replaced);
            g_free(replaced);
            changed = TRUE;
        } else if (strstr(link->found->str, html) == NULL) {
            g_string_append(link->found, html);
            changed = TRUE;
            if (!item->log_pending) {
                char *line = g_strdup_printf("For an earlier message: <i>%s</i>", escaped);
                log_line(item, conv, line);
                g_free(line);
            }
        }
        g_free(html);
        g_free(plain);
        g_free(escaped);
    }
    if ((verdict & GOWHATSAPP_VERDICT_UNCLICKABLE) && path && path[0] && link->unlinked == NULL) {
        link->unlinked = g_strdup(path);
        changed = TRUE;
        if (!item->log_pending) {
            char *escaped = g_markup_escape_text(path, -1);
            char *line = g_strdup_printf("For an earlier message, not linked: %s", escaped);
            log_line(item, conv, line);
            g_free(line);
            g_free(escaped);
        }
    }
    // a message still to be logged is logged as it is shown then
    return changed ? rewrite(item) : item->marked;
}

/*
 * What was found in the start of a medium's file, while the rest is still coming.
 */
void gowhatsapp_media_verdict(gowhatsapp_message_t *gwamsg) {
    media_item *item = find_item(gwamsg->account, gwamsg->remoteJid, gwamsg->messageId);
    purple_debug_info(GOWHATSAPP_NAME, "Medium %s of message %s, still coming: %s\n", gwamsg->filename, gwamsg->messageId, gwamsg->name ? gwamsg->name : "");
    // its path is said once it is all here
    say_verdict(item, gwamsg->filename, gwamsg->name, 0, NULL, NULL);
}

/*
 * A medium's result dropped, as the account is gone or not connected: what was to be done
 * with it is forgotten, so that a later fetch of it does not do it.
 */
void gowhatsapp_media_dropped(gowhatsapp_message_t *gwamsg) {
    char *key = fetch_key(gwamsg->account, gwamsg->remoteJid, gwamsg->messageId, gwamsg->filename);
    int what = GPOINTER_TO_INT(g_hash_table_lookup(fetches, key));
    g_hash_table_remove(fetches, key);
    g_free(key);
    if (what & FETCH_DRAG) {
        char *dragged = item_key(gwamsg->account, gwamsg->remoteJid, gwamsg->messageId);
        gowhatsapp_pidgin_drag_file(dragged, NULL, NULL);
        g_free(dragged);
    }
    // an account gone may have left its conversations, and their logs
    media_item *item = gowhatsapp_account_exists(gwamsg->account) ? find_item(gwamsg->account, gwamsg->remoteJid, gwamsg->messageId) : NULL;
    if (item != NULL && item->waits_picture && (what & FETCH_SHOW) && purple_strequal(gwamsg->filename, VARIANT_ORIGINAL)) {
        // the message's own picture is not coming: logged with its stand-in, as on a failure
        item->waits_picture = FALSE;
        try_log(item);
    }
}

/*
 * A medium fetched, or not: written over its stand-in, or opened, as was asked.
 */
void gowhatsapp_media_fetched(gowhatsapp_message_t *gwamsg) {
    const char *variant = gwamsg->filename;
    char *key = fetch_key(gwamsg->account, gwamsg->remoteJid, gwamsg->messageId, variant);
    int what = GPOINTER_TO_INT(g_hash_table_lookup(fetches, key));
    g_hash_table_remove(fetches, key);
    g_free(key);
    media_item *item = find_item(gwamsg->account, gwamsg->remoteJid, gwamsg->messageId);

    if (gwamsg->subtype != 0) {
        purple_debug_warning(GOWHATSAPP_NAME, "Medium %s of message %s not fetched: %s\n", variant, gwamsg->messageId, gwamsg->text);
        if (item != NULL && item->waits_picture && (what & FETCH_SHOW) && purple_strequal(variant, VARIANT_ORIGINAL)) {
            // the message's own picture is not coming: logged with its stand-in, unless another form came first
            item->waits_picture = FALSE;
            try_log(item);
        }
        if (what & FETCH_DRAG) {
            char *dragged = item_key(gwamsg->account, gwamsg->remoteJid, gwamsg->messageId);
            gowhatsapp_pidgin_drag_file(dragged, NULL, NULL);
            g_free(dragged);
        }
        if (what & FETCH_ASKED) {
            purple_notify_error(NULL, "WhatsApp", "Cannot download the file", gwamsg->text);
        }
        g_free(gwamsg->blob);
        return;
    }
    if (purple_strequal(variant, VARIANT_COVER)) {
        // shown in the size the thumbnail would be, in its place
        GdkPixbuf *cover = pixbuf_from_rgba(gwamsg->blob, gwamsg->blobsize, gwamsg->width, gwamsg->height);
        if (item != NULL && item->standin_id && !item->shown && !item->cover_shown && cover != NULL) {
            PurpleConversation *conv = find_conversation(item->account, item->chat, item->isGroup);
            int width = gdk_pixbuf_get_width(cover), height = gdk_pixbuf_get_height(cover);
            int max_width, max_height;
            gowhatsapp_pidgin_picture_limits(conv, &max_width, &max_height);
            gowhatsapp_fit_size(&width, &height, max_width, max_height);
            GdkPixbuf *shown = (width == gdk_pixbuf_get_width(cover) && height == gdk_pixbuf_get_height(cover))
                ? g_object_ref(cover) : gdk_pixbuf_scale_simple(cover, width, height, GDK_INTERP_BILINEAR);
            if (shown != NULL) {
                set_shown(item, shown, NULL);
                item->cover_shown = TRUE;
                rewrite(item);
            }
        }
        if (cover != NULL) {
            g_object_unref(cover);
        }
        g_free(gwamsg->blob);
        return;
    }
    const char *path = gwamsg->text;
    if (item != NULL && purple_strequal(variant, VARIANT_ORIGINAL) && path && path[0] && !purple_strequal(item->downloaded, path)) {
        g_free(item->downloaded);
        item->downloaded = g_strdup(path);
        #ifndef WIN32
        if (item->template && purple_account_get_bool(item->account, GOWHATSAPP_ATTACHMENT_SYMLINK_OPTION, TRUE)) {
            create_symlinks(item->account, item->template, item->timestamp, item->sha256_hex, item->filename, item->extension, item->chat, item->sender, item->chat_alias, item->buddy_alias, item->id, item->flags);
        }
        #endif
    }
    int verdict = gwamsg->verdict;
    if (gwamsg->name && gwamsg->name[0]) {
        purple_debug_warning(GOWHATSAPP_NAME, "Medium %s of message %s, %s: %s\n", variant, gwamsg->messageId, path, gwamsg->name);
    }
    if ((what & FETCH_SHOW) && item != NULL && item->standin_id && !item->shown) {
        PurpleConversation *conv = find_conversation(item->account, item->chat, item->isGroup);
        // decoded only by the loader of the type its sender says it is, and shown over its stand-in
        media_link *link = find_link(item, variant);
        const char *mimetype = link && link->mimetype && link->mimetype[0] ? link->mimetype : item->mimetype;
        GdkPixbuf *still = NULL;
        GdkPixbufAnimation *animation = NULL;
        gboolean replaced = path && path[0] && gowhatsapp_pidgin_load_picture(conv, path, mimetype, TRUE, &still, &animation);
        if (replaced) {
            set_shown(item, still, animation);
            item->shown = TRUE;
        } else if (purple_strequal(variant, VARIANT_ORIGINAL)) {
            item->not_shown = TRUE;
        }
        // logged with the picture shown, from whichever form came first; one of another form not
        // shown leaves the message waiting for its own
        if (item->waits_picture && (replaced || purple_strequal(variant, VARIANT_ORIGINAL))) {
            item->log_image = replaced ? add_picture(path, gwamsg->blob, gwamsg->blobsize) : 0;
            item->waits_picture = FALSE;
            try_log(item);
        }
        // with its picture, or with what its picture's tooltip says now
        rewrite(item);
        if (!replaced && path && path[0] && (what & FETCH_ASKED)) {
            // no picture Pidgin can show (or the message is no longer shown): opened instead
            what |= FETCH_OPEN;
        }
    }
    // a file with something found against it is not given, opened or otherwise, until that has been said for this
    // message and it is asked for once more; where the message is not shown, as when its link is followed in the
    // log, a notice says it, and it is given when asked for after that
    char *warning_key = fetch_key(gwamsg->account, gwamsg->remoteJid, gwamsg->messageId, variant);
    gboolean warned = item == NULL ? g_hash_table_lookup_extended(warnings, warning_key, NULL, NULL) :
        find_link(item, variant) == NULL || gwamsg->name == NULL || gwamsg->name[0] == '\0' ||
        ((what & FETCH_WARNED) && said_before(item, variant, gwamsg->name));
    gboolean gives = (what & FETCH_GIVES) && path && path[0] && !(verdict & GOWHATSAPP_VERDICT_UNCLICKABLE) &&
        (!(verdict & GOWHATSAPP_VERDICT_WITHHOLD) || warned);
    const char *addition = NULL;
    if ((what & FETCH_GIVES) && !gives && !(verdict & GOWHATSAPP_VERDICT_UNCLICKABLE)) {
        addition = (what & FETCH_OPEN) ? "; not opened: click again to open it anyway" : "; not given: ask again to have it anyway";
    }
    gboolean said = say_verdict(item, variant, gwamsg->name, verdict, path, addition);
    if ((what & FETCH_GIVES) && (what & FETCH_ASKED) && !gives && !said) {
        // the message is not shown here, as when its link is followed in the log
        char *reason = g_strdup_printf("%s%s\n\nThe file is %s", gwamsg->name ? gwamsg->name : "",
            (verdict & GOWHATSAPP_VERDICT_UNCLICKABLE) ? "" : ".\n\nAsk for it again to have it anyway", path);
        purple_notify_warning(NULL, "WhatsApp", "The file was not given", reason);
        g_free(reason);
        g_hash_table_insert(warnings, g_strdup(warning_key), GINT_TO_POINTER(TRUE)); // g_hash_table_add: GLib 2.32
    }
    const char *mimetype = item != NULL ? item->mimetype : NULL;
    if (what & FETCH_DRAG) {
        // the drop of this picture waits for it, or for its not coming
        char *dragged = item_key(gwamsg->account, gwamsg->remoteJid, gwamsg->messageId);
        gowhatsapp_pidgin_drag_file(dragged, gives ? path : NULL, mimetype);
        g_free(dragged);
    }
    if (gives && (what & FETCH_OPEN)) {
        open_file(path, gwamsg->account, gwamsg->remoteJid);
    }
    if (gives && (what & FETCH_COPY)) {
        gowhatsapp_pidgin_copy_file(path, mimetype);
    }
    if (gives && (what & FETCH_SAVE)) {
        gowhatsapp_pidgin_save_file(path, item != NULL ? item->name : NULL);
    }
    g_free(warning_key);
    g_free(gwamsg->blob);
}

/*
 * A link added to a message after it was shown and logged is logged on a line of its own,
 * so that it still works from the log after Pidgin is started again.
 */
static void log_line(media_item *item, PurpleConversation *conv, const char *html) {
    if (conv == NULL || !purple_conversation_is_logging(conv)) {
        return;
    }
    if (conv->logs == NULL) {
        PurpleLogType type = purple_conversation_get_type(conv) == PURPLE_CONV_TYPE_CHAT ? PURPLE_LOG_CHAT : PURPLE_LOG_IM;
        conv->logs = g_list_append(NULL, purple_log_new(type, purple_conversation_get_name(conv), item->account, conv, time(NULL), NULL));
    }
    PurpleMessageFlags flags = item->sent ? PURPLE_MESSAGE_SEND : PURPLE_MESSAGE_RECV;
    char *alias = log_alias(conv, item->account, item->log_who_always, flags);
    for (GList *log = conv->logs; log != NULL; log = log->next) {
        purple_log_write(log->data, flags, alias, time(NULL), html);
    }
    g_free(alias);
}

/*
 * Another form of a message's medium has come, in a message of its own: a link to it is added
 * to the message, after the links of the forms come before; where the message is no longer
 * shown, the link is said on its own. Nothing else is done, and nothing waits for such forms.
 */
void gowhatsapp_media_variant_added(gowhatsapp_message_t *gwamsg, gboolean old) {
    gchar **fields = gwamsg->variants && gwamsg->variants[0] ? g_strsplit(gwamsg->variants[0], "\t", 6) : NULL;
    media_item *item = find_item(gwamsg->account, gwamsg->remoteJid, gwamsg->messageId);
    if (fields == NULL || g_strv_length(fields) < 3) {
        purple_debug_warning(GOWHATSAPP_NAME, "Another form of message %s is not described.\n", gwamsg->messageId);
        g_strfreev(fields);
        return;
    }
    if (item == NULL && old) {
        // of a message not shown, from before the account signed on
        g_strfreev(fields);
        return;
    }
    if (item == NULL) {
        // the message's conversation was closed: the link is said on its own, the name of its file not known
        char *link = make_link(gwamsg->account, gwamsg->remoteJid, gwamsg->messageId, fields[0], fields[2], fields[1], NULL);
        char *text = g_strdup_printf("For an earlier message: %s", link);
        gowhatsapp_display_text_message(gwamsg->account, NULL, gwamsg->remoteJid, text, time(NULL), gwamsg->isGroup, FALSE, NULL, PURPLE_MESSAGE_SYSTEM, gwamsg->messageId);
        g_free(text);
        g_free(link);
        g_strfreev(fields);
        return;
    }
    char *name = form_file_name(item->path, fields[3] ? fields[4] : NULL);
    char *link = make_link(gwamsg->account, gwamsg->remoteJid, gwamsg->messageId, fields[0], fields[2], fields[1], name);
    char *url = make_url(gwamsg->account, gwamsg->remoteJid, gwamsg->messageId, fields[0], fields[2], name);
    g_free(name);
    media_link *known = find_link(item, fields[0]);
    if (known == NULL) {
        add_link(item, fields[0], url, fields[1], fields[3], NULL);
    } else {
        // the same form again, as it is described now
        g_free(known->url);
        g_free(known->label);
        known->url = g_strdup(url);
        known->label = g_strdup(fields[1]);
    }
    g_free(url);
    gboolean shown = rewrite(item);
    if (!shown) {
        char *text = g_strdup_printf("For an earlier message: %s", link);
        gowhatsapp_display_text_message(gwamsg->account, NULL, gwamsg->remoteJid, text, time(NULL), item->isGroup, FALSE, NULL, PURPLE_MESSAGE_SYSTEM, gwamsg->messageId);
        g_free(text);
    } else if (!item->log_pending) {
        // a message still to be logged is logged with it; one logged already gets it on a line of its own
        char *line = g_strdup_printf("For an earlier message: %s", link);
        log_line(item, find_conversation(item->account, item->chat, item->isGroup), line);
        g_free(line);
    }
    // a picture in another form may come before the message's own: whichever is here first is shown
    if (item->shows_picture && item->standin_id && !item->shown && fields[3] != NULL && g_str_has_prefix(fields[3], "image/") &&
        downloads_media(item->account, item->chat, item->isGroup)) {
        fetch_item(item, fields[0], FETCH_SHOW);
    }
    g_free(link);
    g_strfreev(fields);
}

/*
 * The buddy-list menu of a contact or group chat (Pidgin's conversation menu has it too):
 * whether its media are downloaded as they come.
 */
static void toggle_downloads(PurpleBlistNode *node, gpointer data) {
    PurpleAccount *account = NULL;
    const char *chat = NULL;
    gboolean isGroup = FALSE;
    if (PURPLE_BLIST_NODE_IS_BUDDY(node)) {
        account = purple_buddy_get_account((PurpleBuddy *)node);
        chat = purple_buddy_get_name((PurpleBuddy *)node);
    } else if (PURPLE_BLIST_NODE_IS_CHAT(node)) {
        account = purple_chat_get_account((PurpleChat *)node);
        chat = g_hash_table_lookup(purple_chat_get_components((PurpleChat *)node), "name");
        isGroup = TRUE;
    }
    if (account == NULL || chat == NULL) {
        return;
    }
    gboolean was = downloads_media(account, chat, isGroup);
    purple_blist_node_set_int(node, GOWHATSAPP_DOWNLOAD_MEDIA_NODE_KEY, was ? DOWNLOAD_NEVER : DOWNLOAD_ALWAYS);
    if (was) {
        return;
    }
    // the conversation's pictures still shown as stand-ins are fetched now
    GHashTableIter iter;
    gpointer value;
    g_hash_table_iter_init(&iter, items);
    while (g_hash_table_iter_next(&iter, NULL, &value)) {
        media_item *item = value;
        if (item->account == account && purple_strequal(item->chat, chat) && item->standin_id && !item->shown) {
            if (item->shows_picture) {
                fetch_item(item, VARIANT_ORIGINAL, FETCH_SHOW);
            } else if (item->has_cover && !item->cover_shown) {
                fetch_item(item, VARIANT_COVER, FETCH_SHOW);
            }
        }
    }
}

GList *gowhatsapp_blist_node_menu(PurpleBlistNode *node) {
    if (!gowhatsapp_pidgin_ui_available()) {
        return NULL;
    }
    PurpleAccount *account = NULL;
    const char *chat = NULL;
    gboolean isGroup = FALSE;
    if (PURPLE_BLIST_NODE_IS_BUDDY(node)) {
        account = purple_buddy_get_account((PurpleBuddy *)node);
        chat = purple_buddy_get_name((PurpleBuddy *)node);
    } else if (PURPLE_BLIST_NODE_IS_CHAT(node)) {
        account = purple_chat_get_account((PurpleChat *)node);
        chat = g_hash_table_lookup(purple_chat_get_components((PurpleChat *)node), "name");
        isGroup = TRUE;
    }
    if (account == NULL || chat == NULL) {
        return NULL;
    }
    const char *label = downloads_media(account, chat, isGroup) ? "Stop downloading media automatically" : "Download media automatically";
    PurpleMenuAction *action = purple_menu_action_new(label, PURPLE_CALLBACK(toggle_downloads), NULL, NULL);
    return g_list_append(NULL, action);
}

// A conversation closed: its messages' media are forgotten
static void deleting_conversation(PurpleConversation *conv, gpointer data) {
    PurpleAccount *account = purple_conversation_get_account(conv);
    const char *chat = purple_conversation_get_name(conv);
    GHashTableIter iter;
    gpointer value;
    g_hash_table_iter_init(&iter, items);
    while (g_hash_table_iter_next(&iter, NULL, &value)) {
        media_item *item = value;
        if (item->account == account && purple_strequal(item->chat, chat)) {
            // libpurple no longer finds the conversation while it is being deleted
            if (item->log_pending) {
                log_message(item, item->log_image, conv);
            }
            g_hash_table_iter_remove(&iter);
        }
    }
}

static guint connect_source = 0;

/*
 * Connected once the core is up: a protocol plug-in is loaded before purple's conversations are,
 * and connecting to their signals then fails.
 */
static gboolean connect_signals(gpointer plugin) {
    connect_source = 0;
    purple_signal_connect(purple_conversations_get_handle(), "deleting-conversation", plugin, PURPLE_CALLBACK(deleting_conversation), NULL);
    return FALSE;
}

void gowhatsapp_media_init(PurplePlugin *plugin) {
    if (items == NULL) {
        items = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, media_item_free);
        item_order = g_queue_new();
        fetches = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
        warnings = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    }
    if (gowhatsapp_pidgin_ui_init(media_link_clicked)) {
        if (connect_source == 0) {
            connect_source = g_idle_add(connect_signals, plugin);
        }
        purple_debug_info(GOWHATSAPP_NAME, "Media are shown at once in Pidgin, links to them are %s.\n", GOWHATSAPP_MEDIA_LINK_SCHEME);
    }
}

void gowhatsapp_media_uninit(void) {
    if (connect_source) {
        g_source_remove(connect_source);
        connect_source = 0;
    }
    gowhatsapp_pidgin_ui_uninit();
}

#else
// built without Pidgin's headers: handle_attachment.c handles all media

void gowhatsapp_show_media(gowhatsapp_message_t *gwamsg) {
}

void gowhatsapp_media_fetched(gowhatsapp_message_t *gwamsg) {
    g_free(gwamsg->blob);
}

void gowhatsapp_media_variant_added(gowhatsapp_message_t *gwamsg, gboolean old) {
}

void gowhatsapp_media_verdict(gowhatsapp_message_t *gwamsg) {
}

void gowhatsapp_media_dropped(gowhatsapp_message_t *gwamsg) {
}

GList *gowhatsapp_blist_node_menu(PurpleBlistNode *node) {
    return NULL;
}

void gowhatsapp_media_init(PurplePlugin *plugin) {
}

void gowhatsapp_media_uninit(void) {
}
#endif
