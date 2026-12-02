#include "gowhatsapp.h"
#include "libwhatsmeow.h"
#include "constants.h"
#include "pixbuf.h"
#include "pidgin_ui.h"
#include "glib/gstdio.h"
#ifdef WIN32
#include <io.h> // for close
#else
#include <unistd.h> // for close
#endif

/*
 * gdk-pixbuf does not always ship loaders for all image formats (e.g. WebP).
 * On builds where the frontend renders images itself (currently only known
 * for the macOS/Adium frontend), inline all image types regardless of
 * pixbuf support.
 */
static gboolean
gowhatsapp_attachment_is_inline_image(gowhatsapp_message_t *gwamsg) {
    if (pixbuf_is_loadable_image_mimetype(gwamsg->mimetype)) {
        return TRUE;
    }
#ifdef GOWHATSAPP_INLINE_ALL_IMAGES
    return gwamsg->mimetype != NULL && g_str_has_prefix(gwamsg->mimetype, "image/");
#else
    return FALSE;
#endif
}

static void gowhatsapp_display_image_inline(gowhatsapp_message_t *gwamsg, const char *local_file_path) {
    const gboolean inline_images = !purple_strequal(purple_account_get_string(gwamsg->account, GOWHATSAPP_HANDLE_IMAGES_OPTION, GOWHATSAPP_HANDLE_IMAGES_CHOICE_BOTH), GOWHATSAPP_HANDLE_IMAGES_CHOICE_ATTACHMENT);
    if (inline_images && gowhatsapp_attachment_is_inline_image(gwamsg)) {
        gchar *data = NULL;
        size_t len;
        GError *err = NULL;
        if (g_file_get_contents(local_file_path, &data, &len, &err)) {
            int img_id = purple_imgstore_add_with_id(data, len, NULL); // MEMCHECK: released by purple_imgstore_unref_by_id (see below)
            if (img_id > 0) {
                gchar * text = g_strdup_printf("<img id=\"%u\"/>", img_id); // MEMCHECK: released here
                gowhatsapp_display_text_message(gwamsg->account, gwamsg->senderJid, gwamsg->remoteJid, text, gwamsg->timestamp, gwamsg->isGroup, gwamsg->isOutgoing, NULL, PURPLE_MESSAGE_IMAGES, gwamsg->messageId);
                g_free(text);
                purple_imgstore_unref_by_id(img_id);
            }
        }
    }
}

static void gowhatsapp_display_caption(gowhatsapp_message_t *gwamsg) {
    if (gwamsg->text && gwamsg->text[0]) {
        gowhatsapp_display_text_message(gwamsg->account, gwamsg->senderJid, gwamsg->remoteJid, gwamsg->text, gwamsg->timestamp, gwamsg->isGroup, gwamsg->isOutgoing, gwamsg->name, 0, gwamsg->messageId);
    }
}

// This is called after the user accepted the file transfer (and chose a destination)
static void xfer_init(PurpleXfer *xfer) {
    gowhatsapp_message_t * gwamsg = xfer->data;
    const char * local_file_name = purple_xfer_get_local_filename(xfer);
    PurpleAccount *account = purple_xfer_get_account(xfer);
    char *error = gowhatsapp_go_download_attachment(account, (char *)local_file_name, gwamsg->download_handle);
    // NOTE: gowhatsapp_go_delete_handle(gwamsg->download_handle) will be called via xfer_release
    if (error && error[0]) {
        purple_xfer_error(purple_xfer_get_type(xfer), account, xfer->who, error); 
        purple_xfer_cancel_local(xfer);
    } else {
        purple_xfer_set_bytes_sent(xfer, purple_xfer_get_size(xfer));
        purple_xfer_set_completed(xfer, TRUE);
        gowhatsapp_display_image_inline(gwamsg, local_file_name);
        gowhatsapp_display_caption(gwamsg);
    }
    g_free(error);
}

static void xfer_release(PurpleXfer * xfer) {
    if (xfer->data != NULL) {
        gowhatsapp_message_t * gwamsg = xfer->data;
        if (gwamsg->download_handle) {
            gowhatsapp_go_delete_handle(gwamsg->download_handle);
            gwamsg->download_handle = 0;
        }
        gowhatsapp_free_message(gwamsg);
        xfer->data = NULL;
    }
}

static gowhatsapp_message_t *duplicate_gowhatsapp_message(gowhatsapp_message_t *gwamsg) {
    // NOTE: this is tailored for the use in handle_attachment
    gowhatsapp_message_t *clone = g_new0(gowhatsapp_message_t, 1);
    clone->download_handle = gwamsg->download_handle;
    clone->account = gwamsg->account;
    clone->senderJid = g_strdup(gwamsg->senderJid);
    clone->remoteJid = g_strdup(gwamsg->remoteJid);
    clone->text = g_strdup(gwamsg->text);
    clone->timestamp = gwamsg->timestamp;
    clone->isGroup = gwamsg->isGroup;
    clone->isOutgoing = gwamsg->isOutgoing;
    clone->name = g_strdup(gwamsg->name);
    clone->subtype = gwamsg->subtype;
    clone->messageId = g_strdup(gwamsg->messageId);
    clone->mimetype = g_strdup(gwamsg->mimetype);
    return clone;
}

static void download_via_xfer_mechanism(gowhatsapp_message_t *gwamsg) {    
    const char * sender = gwamsg->senderJid; // by default, the group chat participant is the sender
    if (purple_account_get_bool(gwamsg->account, GOWHATSAPP_GROUP_IS_FILE_ORIGIN_OPTION, TRUE)) {
        sender = gwamsg->remoteJid; // set sender to the group chat
    }
    
    PurpleXfer * xfer = purple_xfer_new(gwamsg->account, PURPLE_XFER_RECEIVE, sender);
    char *filename = NULL;
    if (gwamsg->filename != NULL && gwamsg->filename[0]) {
        // suggest the original file name (documents have one)
        filename = g_strdup_printf("%s%s", gwamsg->filename, gwamsg->extension);
    } else {
        // fall back to the content hash for nameless media
        filename = g_strdup_printf("%s%s", gwamsg->hash_hex, gwamsg->extension);
    }
    purple_xfer_set_filename(xfer, filename);
    g_free(filename);
    purple_xfer_set_size(xfer, gwamsg->filesize);
    // NOTE: xfer->message cannot be used for the caption since in purple_xfer_ask_recv message is automatically written to the conversation of the sender, but purple_xfer_ask_recv does not consider the case where the sender is a chat. also purple_xfer_ask_recv disregards the message timestamp
    xfer->data = duplicate_gowhatsapp_message(gwamsg);
    
    purple_xfer_set_init_fnc(xfer, xfer_init);
    
    // be very sure to release the data no matter what code-path is taken
    purple_xfer_set_end_fnc(xfer, xfer_release);
    purple_xfer_set_request_denied_fnc(xfer, xfer_release);
    purple_xfer_set_cancel_recv_fnc(xfer, xfer_release);
    
    purple_xfer_request(xfer);
    // MEMCHECK NOTE: purple_xfer_unref calls purple_xfer_destroy which MAY call purple_xfer_cancel_local if (purple_xfer_get_status(xfer) == PURPLE_XFER_STATUS_STARTED) which calls cancel_recv and cancel_local
}

struct placeholder {
    const char *key;
    const char *value; // NULL (e.g. an unset alias, filename or extension) is replaced by nothing
};

/*
 * Replaces the placeholders in one pass over the template, the longest that matches first.
 * What is put in is not looked at again: a file's name sent as "..$purple" stays as it is.
 */
static char *replace_placeholders(const char *template, const struct placeholder *placeholders, size_t count) {
    GString *replaced = g_string_new(NULL);
    for (const char *p = template; *p != '\0'; ) {
        const struct placeholder *match = NULL;
        if (*p == '$') {
            for (size_t i = 0; i < count; i++) {
                if (g_str_has_prefix(p, placeholders[i].key) && (match == NULL || strlen(placeholders[i].key) > strlen(match->key))) {
                    match = &placeholders[i];
                }
            }
        }
        if (match != NULL) {
            g_string_append(replaced, match->value ? match->value : "");
            p += strlen(match->key);
        } else {
            g_string_append_c(replaced, *p++);
        }
    }
    return g_string_free(replaced, FALSE);
}

char * gowhatsapp_attachment_fill_template(const char *template, time_t timestamp, const char *hash, const char *filename, const char *extension, const char *remote, const char *sender, const char *chat_alias, const char *buddy_alias, const char *messageid, PurpleMessageFlags flags) {
    // in case of chats, remote and sender may be different
    // but in case of direct messages, they are the same
    // I do not want the sender to appear twice
    if (purple_strequal(remote, sender)) {
        sender = "";
    }
    const char *direction = "";
    if (flags & PURPLE_MESSAGE_RECV) {
        direction = "received";
    }
    if (flags & PURPLE_MESSAGE_SEND) {
        direction = "sent";
    }

    const struct placeholder placeholders[] = {
        {"$home", purple_home_dir()},
        {"$purple", purple_user_dir()},
        {"$hash", hash},
        {"$direction", direction},
        {"$remote", remote},
        {"$sender", sender},
        {"$name", buddy_alias},
        {"$title", chat_alias},
        // the id is chosen by the sender's app: one that would climb out of the directory is not used
        {"$messageid", gowhatsapp_alias_fits_path(messageid) ? messageid : "_"},
        {"$extension", extension},
        {"$filename", filename},
    };
    return replace_placeholders(purple_utf8_strftime(template, localtime(&timestamp)), placeholders, G_N_ELEMENTS(placeholders));
}

#ifndef WIN32
#include <unistd.h> // for symlink
// TODO: for a cross-platform-solution, check out https://github.com/nyaosorg/go-windows-junction
void create_symlinks_recurse(char *path, char *aliased_path) {
    //purple_debug_info(GOWHATSAPP_NAME, "create_symlinks_recurse(%s, %s)…\n", aliased_path, path);
    if (path == NULL || aliased_path == NULL || strlen(path) <= 1 || strlen(aliased_path) <= 1) {
        // we reached / or . – stop recursion
        return;
    }
    char *parent_directory = g_path_get_dirname(path);
    char *aliased_parent_directory = g_path_get_dirname(aliased_path);
    create_symlinks_recurse(parent_directory, aliased_parent_directory);
    g_free(parent_directory);
    g_free(aliased_parent_directory);
    if (symlink(path, aliased_path) == 0) {
        purple_debug_info(GOWHATSAPP_NAME, "Created symlink „%s“ → „%s“.\n", aliased_path, path);
        // TODO: return aliased path, show that in conversation window
    }
}

void create_symlinks(PurpleAccount *account, const char *template, time_t timestamp, const char *hash, const char *filename, const char *extension, const char *remote, const char *sender, const char *chat_alias, const char *buddy_alias, const char *messageid, PurpleMessageFlags flags) {
    // TODO: always store files with their hash, then provide symlink with the filename?
    char *aliased_path = gowhatsapp_attachment_fill_template(template, timestamp, hash, filename, extension, chat_alias, buddy_alias, chat_alias, buddy_alias, messageid, flags);
    char *path = gowhatsapp_attachment_fill_template(template, timestamp, hash, filename, extension, remote, sender, chat_alias, buddy_alias, messageid, flags);
    create_symlinks_recurse(path, aliased_path);
    g_free(aliased_path);
    g_free(path);
}
#endif

/*
 * Whether an alias can name a directory: not empty, not "." or "..", no directory separator
 * (characters unfit for use in file-system are not checked or escaped).
 * Aliases come from the server too, chosen by others: one of ".." would climb out of the directory.
 */
gboolean gowhatsapp_alias_fits_path(const char *alias) {
#ifdef WIN32
    // what Windows does not take in a file's name
    for (const char *c = alias ? alias : ""; *c != '\0'; c++) {
        if ((unsigned char)*c < 0x20 || strchr("<>:\"|?*", *c) != NULL) {
            return FALSE;
        }
    }
#endif
    return alias != NULL && *alias != 0 && strchr(alias, '/') == NULL && strchr(alias, '\\') == NULL &&
        !purple_strequal(alias, ".") && !purple_strequal(alias, "..");
}

/*
 * The names the file-naming template uses for the chat and the sender: their aliases where they are fit for a path.
 * Also whether we sent the file ourselves (from another device).
 */
void gowhatsapp_attachment_aliases(gowhatsapp_message_t *gwamsg, const char **chat_alias_out, const char **buddy_alias_out, PurpleMessageFlags *flags_out) {
    const char *chat_alias = gwamsg->remoteJid;
    const char *buddy_alias = gwamsg->senderJid;
    PurpleBuddy *buddy = purple_blist_find_buddy(gwamsg->account, gwamsg->senderJid);
    if (buddy) {
        const char *alias = purple_buddy_get_alias(buddy);
        if (gowhatsapp_alias_fits_path(alias)) {
            buddy_alias = alias;
        }
    }
    PurpleChat *chat = purple_blist_find_chat(gwamsg->account, gwamsg->remoteJid);
    if (chat) {
        const char *alias = purple_chat_get_name(chat);
        if (gowhatsapp_alias_fits_path(alias)) {
            chat_alias = alias;
        }
    }
    if (purple_strequal(gwamsg->remoteJid, gwamsg->senderJid)) {
        // chat is contact (direct message)
        chat_alias = buddy_alias;
    } else {
        // group chat
    }
    // assume a contact sent this file
    PurpleMessageFlags flags = PURPLE_MESSAGE_RECV;
    if (purple_strequal(purple_account_get_username(gwamsg->account), gwamsg->senderJid)) {
        // we actually sent this file (from a different device)
        flags = PURPLE_MESSAGE_SEND | PURPLE_MESSAGE_REMOTE_SEND;
    }
    *chat_alias_out = chat_alias;
    *buddy_alias_out = buddy_alias;
    *flags_out = flags;
}

void download_to_templated_destination(gowhatsapp_message_t *gwamsg, const char *local_path_template) {
    const char *chat_alias = NULL;
    const char *buddy_alias = NULL;
    PurpleMessageFlags flags = 0;
    gowhatsapp_attachment_aliases(gwamsg, &chat_alias, &buddy_alias, &flags);
    char *local_path = gowhatsapp_attachment_fill_template(local_path_template, gwamsg->timestamp, gwamsg->hash_hex, gwamsg->filename, gwamsg->extension, gwamsg->remoteJid, gwamsg->senderJid, chat_alias, buddy_alias, gwamsg->messageId, flags);
    char *error = gowhatsapp_go_download_attachment(gwamsg->account, local_path, gwamsg->download_handle);
    gowhatsapp_go_delete_handle(gwamsg->download_handle);
    if (error && error[0]) {
        gowhatsapp_display_text_message(gwamsg->account, gwamsg->senderJid, gwamsg->remoteJid, error, gwamsg->timestamp, gwamsg->isGroup, gwamsg->isOutgoing, gwamsg->name, PURPLE_MESSAGE_ERROR, gwamsg->messageId);
    } else {
        #ifndef WIN32
            if (purple_account_get_bool(gwamsg->account, GOWHATSAPP_ATTACHMENT_SYMLINK_OPTION, TRUE)) {
                create_symlinks(gwamsg->account, local_path_template, gwamsg->timestamp, gwamsg->hash_hex, gwamsg->filename, gwamsg->extension, gwamsg->remoteJid, gwamsg->senderJid, chat_alias, buddy_alias, gwamsg->messageId, flags);
            }
        #endif
        const char *url_template = purple_account_get_string(gwamsg->account, GOWHATSAPP_ATTACHMENT_URL_TEMPLATE_OPTION, GOWHATSAPP_ATTACHMENT_URL_TEMPLATE_DEFAULT);
        char *url = gowhatsapp_go_url_from_local_path(local_path);
        if (url_template && url_template[0]) {
            url = gowhatsapp_attachment_fill_template(url_template, gwamsg->timestamp, gwamsg->hash_hex, gwamsg->filename, gwamsg->extension, gwamsg->remoteJid, gwamsg->senderJid, chat_alias, buddy_alias, gwamsg->messageId, flags);
        }
        gowhatsapp_display_text_message(gwamsg->account, gwamsg->senderJid, gwamsg->remoteJid, url, gwamsg->timestamp, gwamsg->isGroup, gwamsg->isOutgoing, gwamsg->name, 0, gwamsg->messageId);
        g_free(url);
        gowhatsapp_display_image_inline(gwamsg, local_path);
        gowhatsapp_display_caption(gwamsg);
    }
    g_free(error);
    g_free(local_path);
}

static void download_to_temporary_directory(gowhatsapp_message_t *gwamsg) {
    // create a new file with a unique name: a fixed name in the shared temporary directory could have been prepared by someone else
    char *name_template = g_strdup_printf("whatsapp_image_XXXXXX%s", gwamsg->extension);
    char *local_path_tmp = NULL;
    GError *tmp_error = NULL;
    int fd = g_file_open_tmp(name_template, &local_path_tmp, &tmp_error);
    g_free(name_template);
    if (fd < 0) {
        gowhatsapp_go_delete_handle(gwamsg->download_handle);
        char *error = g_strdup_printf("Failed to create a temporary file: %s", tmp_error->message);
        gowhatsapp_display_text_message(gwamsg->account, gwamsg->senderJid, gwamsg->remoteJid, error, gwamsg->timestamp, gwamsg->isGroup, gwamsg->isOutgoing, gwamsg->name, PURPLE_MESSAGE_ERROR, gwamsg->messageId);
        g_free(error);
        g_error_free(tmp_error);
        return;
    }
    close(fd);
    char *error = gowhatsapp_go_download_attachment(gwamsg->account, local_path_tmp, gwamsg->download_handle);
    gowhatsapp_go_delete_handle(gwamsg->download_handle);
    if (error && error[0]) {
        gowhatsapp_display_text_message(gwamsg->account, gwamsg->senderJid, gwamsg->remoteJid, error, gwamsg->timestamp, gwamsg->isGroup, gwamsg->isOutgoing, gwamsg->name, PURPLE_MESSAGE_ERROR, gwamsg->messageId);
    } else {
        gowhatsapp_display_image_inline(gwamsg, local_path_tmp);
        gowhatsapp_display_caption(gwamsg);
    }
    g_remove(local_path_tmp);
    g_free(local_path_tmp);
}

void gowhatsapp_handle_attachment(gowhatsapp_message_t *gwamsg) {
    if (gowhatsapp_pidgin_ui_available()) {
        gowhatsapp_show_media(gwamsg);
        return;
    }
    g_free(gwamsg->blob); // the thumbnail is of no use here
    gwamsg->blob = NULL;
    gboolean inline_only = purple_strequal(purple_account_get_string(gwamsg->account, GOWHATSAPP_HANDLE_IMAGES_OPTION, GOWHATSAPP_HANDLE_IMAGES_CHOICE_BOTH), GOWHATSAPP_HANDLE_IMAGES_CHOICE_INLINE);
    inline_only &= gowhatsapp_attachment_is_inline_image(gwamsg); // only inline images which can be loaded
    if (inline_only) {
        download_to_temporary_directory(gwamsg);
    } else {
        const char *local_path_template = purple_account_get_string(gwamsg->account, GOWHATSAPP_ATTACHMENT_PATH_TEMPLATE_OPTION, GOWHATSAPP_ATTACHMENT_PATH_TEMPLATE_DEFAULT);
        if (local_path_template && local_path_template[0]) {
            // local path set, invoke auto-downloader
            download_to_templated_destination(gwamsg, local_path_template);
        } else {
            download_via_xfer_mechanism(gwamsg);
        }
    }
}
