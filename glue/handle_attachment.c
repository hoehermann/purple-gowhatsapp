#include "gowhatsapp.h"
#include "libwhatsmeow.h"

// TODO: inlcude this
typedef struct {
    uint32_t magic;
    size_t struct_size;
    GHashTable *metadata;
    void *data;
} PurpleFileTransferExtraData;
#define PURPLE_FILETRANSFER_EXTRADATA_MAGIC 0xF7ED4AD1 // File 7ransfer Extra Data 4 AutoDown1oader

PurpleFileTransferExtraData * purple_autodownload_filetransferextradata_new() {
    PurpleFileTransferExtraData * fted = g_new0(PurpleFileTransferExtraData, 1);
    fted->magic = PURPLE_FILETRANSFER_EXTRADATA_MAGIC;
    fted->struct_size = sizeof(PurpleFileTransferExtraData);
    fted->metadata = g_hash_table_new_full(g_str_hash, g_str_equal, NULL, g_free);
    return fted;
}

void purple_autodownload_filetransferextradata_delete(PurpleFileTransferExtraData * fted) {
    g_hash_table_destroy(fted->metadata);
    g_free(fted);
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
        // The file has been downloaded, but the caption has not yet been shown
        // Presentation of the caption cannot be offloaded to the autodownload plug-in because it is not guaranteed to be present
        gowhatsapp_display_caption(gwamsg);
    }
    g_free(error);
}

static void xfer_release(PurpleXfer * xfer) {
    if (xfer->data != NULL) {
        PurpleFileTransferExtraData *fted = xfer->data;
        if (fted->data != NULL) {
            gowhatsapp_message_t * gwamsg = fted->data;
            if (gwamsg->download_handle) {
                gowhatsapp_go_delete_handle(gwamsg->download_handle);
                gwamsg->download_handle = 0;
            }
            gowhatsapp_free_message(gwamsg);
            fted->data = NULL;
        }
        purple_autodownload_filetransferextradata_delete(fted);
        xfer->data = NULL;
    }
}

static gowhatsapp_message_t *duplicate_gowhatsapp_message(gowhatsapp_message_t *gwamsg) {
    // NOTE: this is tailored for the use in handle_attachment
    gowhatsapp_message_t *clone = g_new0(gowhatsapp_message_t, 1);
    clone->download_handle = gwamsg->download_handle; // this is needed for the actual download
    // the rest is only needed for gowhatsapp_display_caption
    clone->account = gwamsg->account;
    clone->senderJid = g_strdup(gwamsg->senderJid);
    clone->remoteJid = g_strdup(gwamsg->remoteJid);
    clone->text = g_strdup(gwamsg->text);
    clone->timestamp = gwamsg->timestamp;
    clone->isGroup = gwamsg->isGroup;
    clone->isOutgoing = gwamsg->isOutgoing;
    clone->name = g_strdup(gwamsg->name);
    clone->messageId = g_strdup(gwamsg->messageId);
    //clone->subtype = gwamsg->subtype;
    //clone->mimetype = g_strdup(gwamsg->mimetype);
    return clone;
}

static void download_via_xfer_mechanism(gowhatsapp_message_t *gwamsg) {    
    const char * sender = gwamsg->senderJid; 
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
    PurpleFileTransferExtraData *fted = purple_autodownload_filetransferextradata_new();
    fted->data = duplicate_gowhatsapp_message(gwamsg);
    xfer->data = fted;

    // fill metadata (this should be a separate function)
    {
        // setup direction
        const char *direction = "";
        if (gwamsg->isOutgoing) {
            direction = "sent";
        } else {
            direction = "received";
        }
        g_hash_table_insert(fted->metadata, "home", g_strdup(purple_home_dir()));
        g_hash_table_insert(fted->metadata, "purple", g_strdup(purple_user_dir()));
        g_hash_table_insert(fted->metadata, "hash", g_strdup(gwamsg->hash_hex));
        g_hash_table_insert(fted->metadata, "direction", g_strdup(direction));
        g_hash_table_insert(fted->metadata, "messageid", g_strdup(gwamsg->messageId));
        g_hash_table_insert(fted->metadata, "extension", g_strdup(gwamsg->extension));
        g_hash_table_insert(fted->metadata, "filename", g_strdup(gwamsg->filename));
        g_hash_table_insert(fted->metadata, "mimetype", g_strdup(gwamsg->mimetype));
        g_hash_table_insert(fted->metadata, "timestamp_ms", g_strdup_printf("%ld", ((int64_t)gwamsg->timestamp)*1000));
    }
    
    purple_xfer_set_init_fnc(xfer, xfer_init);
    
    // be very sure to release the data no matter what code-path is taken
    purple_xfer_set_end_fnc(xfer, xfer_release);
    purple_xfer_set_request_denied_fnc(xfer, xfer_release);
    purple_xfer_set_cancel_recv_fnc(xfer, xfer_release);
    
    purple_xfer_request(xfer);
    // MEMCHECK NOTE: purple_xfer_unref calls purple_xfer_destroy which MAY call purple_xfer_cancel_local if (purple_xfer_get_status(xfer) == PURPLE_XFER_STATUS_STARTED) which calls cancel_recv and cancel_local
}

void gowhatsapp_handle_attachment(gowhatsapp_message_t *gwamsg) {
    download_via_xfer_mechanism(gwamsg);
}
