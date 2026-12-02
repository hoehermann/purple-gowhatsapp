/*
 * Media of received messages, as shown in Pidgin's conversation window.
 *
 * A photo, a sticker or a video's cover is shown at once, as a stand-in of its size:
 * the low-grade thumbnail the message carries, else a grey box.
 * The picture itself is written over its stand-in once it is downloaded,
 * at once where the conversation downloads media automatically, else when the stand-in is clicked.
 * A video, a recording or a document gets a link instead, one for each form it can be had in.
 * Clicking a link, or a picture already downloaded, downloads its file if need be and opens it.
 * Files go where the file-naming template says, else into a directory of their own,
 * and are not downloaded again if they are there already.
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

// so many messages' media are remembered before the oldest are forgotten
#define MEDIA_ITEMS_MAX 5000

// the variants of a medium, as media.go names them
#define VARIANT_ORIGINAL "o"
#define VARIANT_HD "h" // announced by the message, sent as a message of its own
#define VARIANT_COVER "c" // a bigger cover of a video or document than its thumbnail

// what is to be done with a variant once it is fetched
enum {
    FETCH_SHOW = 1 << 0, // written over its stand-in
    FETCH_OPEN = 1 << 1, // opened with the desktop's program for it
    FETCH_ASKED = 1 << 2, // asked for by a click: failure is reported
};

typedef struct {
    PurpleAccount *account;
    char *chat;
    char *id;
    gboolean isGroup;
    int type; // gowhatsapp_attachment_type
    int standin_id; // the stand-in's id in the image store; 0 if there is none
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
    gboolean waits_hd;
    int log_image; // the picture for the log, once here
    char *log_who;
    char *log_rest; // the message after its picture
    char *log_hd; // the link to the HD version, which goes right after the picture
    PurpleMessageFlags log_flags;
} media_item;

static GHashTable *items = NULL; // by item_key
static GQueue *item_order = NULL;
static GHashTable *fetches = NULL; // what to do with variants being fetched, by fetch_key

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
    g_free(item->log_rest);
    g_free(item->log_hd);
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

static void fetch(PurpleAccount *account, const char *chat, const char *id, const char *variant, const char *path, const char *sha256_hex, int what) {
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

static void open_file(const char *path) {
    char *uri = g_filename_to_uri(path, NULL, NULL);
    if (uri != NULL) {
        purple_notify_uri(NULL, uri);
        g_free(uri);
    }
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
    return "Click to download the picture";
}

// A click on a stand-in, or on the picture written over it
static void picture_clicked(gpointer data) {
    char *key = data;
    media_item *item = g_hash_table_lookup(items, key);
    if (item == NULL) {
        purple_notify_error(NULL, "WhatsApp", "Cannot open the file", "This message's media are no longer known. They are remembered only for the most recent messages, while Pidgin runs.");
        return;
    }
    if (!item->shows_picture || item->shown) {
        // the file itself, of which this is a preview, or the picture already shown
        fetch_item(item, VARIANT_ORIGINAL, FETCH_OPEN | FETCH_ASKED);
    } else {
        fetch_item(item, VARIANT_ORIGINAL, FETCH_SHOW | FETCH_ASKED);
    }
}

/*
 * A link to one variant of a message's medium:
 * whatsmeow://<account>/<chat>/<message id>/<variant>/<sha256>
 * The hash finds a file downloaded before the plug-in was last started.
 */
static char *make_link(PurpleAccount *account, const char *chat, const char *id, const char *variant, const char *sha256_hex, const char *label) {
    char *escaped_account = g_uri_escape_string(purple_account_get_username(account), NULL, FALSE);
    char *escaped_chat = g_uri_escape_string(chat, NULL, FALSE);
    char *escaped_id = g_uri_escape_string(id, NULL, FALSE);
    char *escaped_label = g_markup_escape_text(label, -1);
    char *link = g_strdup_printf("<a href=\"%s%s/%s/%s/%s/%s\">%s</a>", GOWHATSAPP_MEDIA_LINK_SCHEME, escaped_account, escaped_chat, escaped_id, variant, sha256_hex ? sha256_hex : "", escaped_label);
    g_free(escaped_account);
    g_free(escaped_chat);
    g_free(escaped_id);
    g_free(escaped_label);
    return link;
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

static int make_standin(PurpleConversation *conv, GdkPixbuf *small, int width, int height, gboolean picture, gboolean clear) {
    if ((!picture && small != NULL) || width <= 0 || height <= 0) {
        // what is not written over later is shown in the size it came in; so is a picture of unknown size
        if (small == NULL) {
            return 0;
        }
        width = gdk_pixbuf_get_width(small);
        height = gdk_pixbuf_get_height(small);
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
static void log_message(media_item *item, int image_id, PurpleConversation *conv) {
    item->log_pending = FALSE;
    if (conv == NULL) {
        conv = find_conversation(item->account, item->chat, item->isGroup);
    }
    if (image_id == 0) {
        image_id = item->standin_id;
    } else {
        // the stand-in's reference kept for the log
        purple_imgstore_unref_by_id(item->standin_id);
    }
    if (conv != NULL && purple_conversation_is_logging(conv)) {
        if (conv->logs == NULL) {
            // as libpurple opens a conversation's log
            PurpleLogType type = purple_conversation_get_type(conv) == PURPLE_CONV_TYPE_CHAT ? PURPLE_LOG_CHAT : PURPLE_LOG_IM;
            conv->logs = g_list_append(NULL, purple_log_new(type, purple_conversation_get_name(conv), item->account, conv, time(NULL), NULL));
        }
        char *alias = log_alias(conv, item->account, item->log_who, item->log_flags);
        char *html = g_strdup_printf("<img id=\"%d\">%s%s", image_id, item->log_hd ? item->log_hd : "", item->log_rest ? item->log_rest : "");
        for (GList *log = conv->logs; log != NULL; log = log->next) {
            purple_log_write(log->data, item->log_flags, alias, item->timestamp, html);
        }
        g_free(html);
        g_free(alias);
    }
    purple_imgstore_unref_by_id(image_id);
}

static void try_log(media_item *item) {
    if (item->log_pending && !item->waits_picture && !item->waits_hd) {
        log_message(item, item->log_image, NULL);
    }
}

// so long the log waits for the message with the HD version's size, if it does not come
#define HD_WAIT_SECONDS 60

static gboolean hd_wait_over(gpointer data) {
    media_item *item = g_hash_table_lookup(items, data);
    if (item != NULL && item->waits_hd) {
        item->waits_hd = FALSE;
        try_log(item);
    }
    return FALSE;
}

/*
 * Shows a message with a medium, at once: its picture as a stand-in, its links, its caption.
 */
void gowhatsapp_show_media(gowhatsapp_message_t *gwamsg) {
    // the medium is fetched by the message's id, not by the handle
    gowhatsapp_go_delete_handle(gwamsg->download_handle);
    gwamsg->download_handle = 0;

    PurpleAccount *account = gwamsg->account;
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
    const char *template = purple_account_get_string(account, GOWHATSAPP_ATTACHMENT_PATH_TEMPLATE_OPTION, GOWHATSAPP_ATTACHMENT_PATH_TEMPLATE_DEFAULT);
    if (template && template[0]) {
        item->template = g_strdup(template);
        item->timestamp = gwamsg->timestamp;
        item->filename = g_strdup(gwamsg->filename);
        item->extension = g_strdup(gwamsg->extension);
        item->sender = g_strdup(gwamsg->senderJid);
        item->chat_alias = g_strdup(chat_alias);
        item->buddy_alias = g_strdup(buddy_alias);
    } else {
        // no file-transfer dialog asking where each file goes: they go into a directory of their own
        template = GOWHATSAPP_MEDIA_PATH_TEMPLATE_DEFAULT;
    }
    item->path = gowhatsapp_attachment_fill_template(template, gwamsg->timestamp, gwamsg->hash_hex, gwamsg->filename, gwamsg->extension, gwamsg->remoteJid, gwamsg->senderJid, chat_alias, buddy_alias, gwamsg->messageId, item->flags);

    gboolean picture = item->type == gowhatsapp_attachment_type_image || item->type == gowhatsapp_attachment_type_sticker;
    if (purple_strequal(purple_account_get_string(account, GOWHATSAPP_HANDLE_IMAGES_OPTION, GOWHATSAPP_HANDLE_IMAGES_CHOICE_BOTH), GOWHATSAPP_HANDLE_IMAGES_CHOICE_ATTACHMENT)) {
        // pictures are not to be shown: a link like any other file's
        picture = FALSE;
    }
    item->shows_picture = picture;
    gboolean automatic = downloads_media(account, gwamsg->remoteJid, gwamsg->isGroup);

    GString *html = g_string_new(NULL);
    PurpleConversation *conv = find_conversation(account, gwamsg->remoteJid, gwamsg->isGroup);
    // a document's preview too, such as its first page, if its sender's app made one
    if (picture || item->type == gowhatsapp_attachment_type_video || (item->type == gowhatsapp_attachment_type_document && gwamsg->blob != NULL)) {
        GdkPixbuf *thumbnail = pixbuf_from_rgba(gwamsg->blob, gwamsg->blobsize, gwamsg->thumbnailWidth, gwamsg->thumbnailHeight);
        item->standin_id = make_standin(conv, thumbnail, gwamsg->width, gwamsg->height, picture, item->type == gowhatsapp_attachment_type_sticker);
        if (item->standin_id) {
            g_string_append_printf(html, "<img id=\"%d\">", item->standin_id);
        }
    }
    g_free(gwamsg->blob);
    gwamsg->blob = NULL;
    // links: each form of a video, a file, or a picture not shown or not downloaded yet;
    // the one to an HD version goes after the picture, to be written over once it is here
    char *hd_link = NULL;
    for (char **variant = gwamsg->variants; variant != NULL && *variant != NULL; variant++) {
        gchar **fields = g_strsplit(*variant, "\t", 3);
        if (g_strv_length(fields) == 3 && purple_strequal(fields[0], VARIANT_HD) && item->standin_id) {
            g_free(hd_link);
            hd_link = make_link(account, gwamsg->remoteJid, gwamsg->messageId, fields[0], fields[2], fields[1]);
        } else if (g_strv_length(fields) == 3 && (!picture || !automatic || !item->standin_id || purple_strequal(fields[0], VARIANT_HD))) {
            char *link = make_link(account, gwamsg->remoteJid, gwamsg->messageId, fields[0], fields[2], fields[1]);
            if (html->len > 0) {
                g_string_append(html, "<br>");
            }
            g_string_append(html, link);
            g_free(link);
        }
        g_strfreev(fields);
    }
    if (gwamsg->text && gwamsg->text[0]) {
        if (html->len > 0) {
            g_string_append(html, "<br>");
        }
        g_string_append(html, gwamsg->text);
    }
    PurpleMessageFlags flags = item->standin_id ? PURPLE_MESSAGE_IMAGES : 0;
    item->waits_picture = automatic && item->standin_id && picture;
    item->waits_hd = hd_link != NULL;
    item->log_pending = item->waits_picture || item->waits_hd;
    if (item->log_pending) {
        item->log_who = g_strdup(gwamsg->isGroup ? gwamsg->senderJid : gwamsg->remoteJid);
        item->log_rest = g_strdup(html->str + strcspn(html->str, ">") + 1);
        item->log_flags = flags | (purple_strequal(purple_account_get_username(account), gwamsg->senderJid) ? PURPLE_MESSAGE_SEND : PURPLE_MESSAGE_RECV);
        item->log_hd = hd_link ? g_strconcat("<br>", hd_link, NULL) : NULL;
        item->timestamp = gwamsg->timestamp;
        flags |= PURPLE_MESSAGE_NO_LOG;
    }
    gowhatsapp_display_text_message(account, gwamsg->senderJid, gwamsg->remoteJid, html->str, gwamsg->timestamp, gwamsg->isGroup, gwamsg->isOutgoing, gwamsg->name, flags, gwamsg->messageId);
    g_string_free(html, TRUE);

    // the conversation holds the stand-in now, if it was opened for the message
    conv = find_conversation(account, gwamsg->remoteJid, gwamsg->isGroup);
    int standin_id = item->standin_id;
    char *key = item_key(account, item->chat, item->id);
    add_item(item);
    if (standin_id && hd_link) {
        char *html = g_strconcat("<br>", hd_link, NULL);
        char *mark = g_strdup_printf("gowhatsapp-hd-%s", item->id);
        gowhatsapp_pidgin_insert_after_picture(conv, standin_id, html, mark);
        g_free(mark);
        g_free(html);
    }
    if (hd_link) {
        g_timeout_add_seconds_full(G_PRIORITY_DEFAULT, HD_WAIT_SECONDS, hd_wait_over, g_strdup(key), g_free);
    }
    g_free(hd_link);
    if (standin_id) {
        gowhatsapp_pidgin_picture_on_click(conv, standin_id, picture_tooltip(item), picture_clicked, key, g_free);
        if (!item->log_pending) {
            // the conversation holds its own reference; one is kept for the log until it is written
            purple_imgstore_unref_by_id(standin_id);
        }
    } else {
        g_free(key);
    }
    if (automatic && item->standin_id && picture) {
        fetch_item(item, VARIANT_ORIGINAL, FETCH_SHOW);
    } else if (automatic && item->standin_id && item->has_cover) {
        fetch_item(item, VARIANT_COVER, FETCH_SHOW);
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
        if (item != NULL && item->waits_picture && (what & FETCH_SHOW)) {
            item->waits_picture = FALSE;
            try_log(item);
        }
        if (what & FETCH_ASKED) {
            purple_notify_error(NULL, "WhatsApp", "Cannot download the file", gwamsg->text);
        }
        g_free(gwamsg->blob);
        return;
    }
    if (purple_strequal(variant, VARIANT_COVER)) {
        // shown in the size the thumbnail would be, written over it
        if (item != NULL && item->standin_id && !item->cover_shown) {
            PurpleConversation *conv = find_conversation(item->account, item->chat, item->isGroup);
            GdkPixbuf *cover = pixbuf_from_rgba(gwamsg->blob, gwamsg->blobsize, gwamsg->width, gwamsg->height);
            item->cover_shown = cover != NULL && gowhatsapp_pidgin_replace_picture_pixbuf(conv, item->standin_id, cover, item->name);
            if (cover != NULL) {
                g_object_unref(cover);
            }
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
    if (gwamsg->name && gwamsg->name[0]) {
        // not what its sender says it is: neither shown nor opened, but left for whoever wants to look at it
        purple_debug_warning(GOWHATSAPP_NAME, "Medium %s of message %s, %s, is not shown: %s\n", variant, gwamsg->messageId, path, gwamsg->name);
        if (item != NULL && item->waits_picture && (what & FETCH_SHOW)) {
            item->waits_picture = FALSE;
            try_log(item);
        }
        if (what & FETCH_ASKED) {
            char *reason = g_strdup_printf("%s\n\nThe file is %s", gwamsg->name, path);
            purple_notify_warning(NULL, "WhatsApp", "The file was not opened", reason);
            g_free(reason);
        }
        g_free(gwamsg->blob);
        return;
    }
    if ((what & FETCH_SHOW) && item != NULL && item->standin_id && !item->shown) {
        PurpleConversation *conv = find_conversation(item->account, item->chat, item->isGroup);
        gboolean replaced = gowhatsapp_pidgin_replace_picture(conv, item->standin_id, path, item->name);
        if (replaced) {
            item->shown = TRUE;
        }
        if (item->waits_picture) {
            item->log_image = replaced ? add_picture(path, gwamsg->blob, gwamsg->blobsize) : 0;
            item->waits_picture = FALSE;
            try_log(item);
        }
        if (replaced) {
            gowhatsapp_pidgin_picture_set_tooltip(conv, item->standin_id, picture_tooltip(item));
        } else if (path && path[0] && (what & FETCH_ASKED)) {
            // no picture Pidgin can show (or the message is no longer shown): opened instead
            what |= FETCH_OPEN;
        }
    }
    if ((what & FETCH_OPEN) && path && path[0]) {
        open_file(path);
    }
    g_free(gwamsg->blob);
}

/*
 * Another form of a message's medium has come, as a message of its own: the link to it is written
 * over the one that announced it, or put after the picture, or, failing that, said on its own.
 */
void gowhatsapp_media_variant_added(gowhatsapp_message_t *gwamsg) {
    gchar **fields = gwamsg->variants && gwamsg->variants[0] ? g_strsplit(gwamsg->variants[0], "\t", 3) : NULL;
    if (fields == NULL || g_strv_length(fields) != 3) {
        g_strfreev(fields);
        return;
    }
    char *link = make_link(gwamsg->account, gwamsg->remoteJid, gwamsg->messageId, fields[0], fields[2], fields[1]);
    char *html = g_strconcat("<br>", link, NULL);
    media_item *item = find_item(gwamsg->account, gwamsg->remoteJid, gwamsg->messageId);
    PurpleConversation *conv = item ? find_conversation(item->account, item->chat, item->isGroup) : NULL;
    char *mark = g_strdup_printf("gowhatsapp-hd-%s", gwamsg->messageId);
    gboolean shown = conv != NULL && (gowhatsapp_pidgin_replace_marked(conv, mark, html) || gowhatsapp_pidgin_insert_after_picture(conv, item->standin_id, html, mark));
    if (item != NULL && item->log_pending) {
        g_free(item->log_hd);
        item->log_hd = g_strdup(html);
        item->waits_hd = FALSE;
        try_log(item);
    }
    if (!shown && item != NULL) {
        char *text = g_strdup_printf("For an earlier message: %s", link);
        gowhatsapp_display_text_message(gwamsg->account, NULL, gwamsg->remoteJid, text, time(NULL), item->isGroup, FALSE, NULL, PURPLE_MESSAGE_SYSTEM, gwamsg->messageId);
        g_free(text);
    } else if (!shown) {
        // whether the chat is a group is not known without the message: an IM opened for a group would not work
        purple_debug_info(GOWHATSAPP_NAME, "Not showing the HD medium of message %s, which is no longer known.\n", gwamsg->messageId);
    }
    g_free(mark);
    g_free(html);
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

void gowhatsapp_media_init(PurplePlugin *plugin) {
    if (items == NULL) {
        items = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, media_item_free);
        item_order = g_queue_new();
        fetches = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    }
    if (gowhatsapp_pidgin_ui_init(media_link_clicked)) {
        purple_signal_connect(purple_conversations_get_handle(), "deleting-conversation", plugin, PURPLE_CALLBACK(deleting_conversation), NULL);
        purple_debug_info(GOWHATSAPP_NAME, "Media are shown at once in Pidgin, links to them are %s.\n", GOWHATSAPP_MEDIA_LINK_SCHEME);
    }
}

void gowhatsapp_media_uninit(void) {
    gowhatsapp_pidgin_ui_uninit();
}

#else
// built without Pidgin's headers: handle_attachment.c handles all media

void gowhatsapp_show_media(gowhatsapp_message_t *gwamsg) {
}

void gowhatsapp_media_fetched(gowhatsapp_message_t *gwamsg) {
    g_free(gwamsg->blob);
}

void gowhatsapp_media_variant_added(gowhatsapp_message_t *gwamsg) {
}

GList *gowhatsapp_blist_node_menu(PurpleBlistNode *node) {
    return NULL;
}

void gowhatsapp_media_init(PurplePlugin *plugin) {
}

void gowhatsapp_media_uninit(void) {
}
#endif
