#include "gowhatsapp.h"
#include "constants.h"
#include "../bridge.h"
#include "bridge.h"
#include "libwhatsmeow.h" // for gowhatsapp_go_delete_handle

/*
 * This is the C/gtk side of the go → C communication.
 */

/////////////////////////////////////////////////////////////////////
//                                                                 //
//      WELCOME TO THE LAND OF ABANDONMENT OF TYPE AND SAFETY      //
//                        Wanderer, beware.                        //
//                                                                 //
/////////////////////////////////////////////////////////////////////

/*
 * Basic message processing.
 * Log messages are always processed.
 * Queries Pidgin for a list of all accounts.
 * Ignores message if no appropriate connection exists.
 */
// a message not handled: what only its handler would release
static void drop_message(gowhatsapp_message_t * gwamsg) {
    if (gwamsg->msgtype == gowhatsapp_message_type_attachment || gwamsg->msgtype == gowhatsapp_message_type_media) {
        if (gwamsg->download_handle) {
            gowhatsapp_go_delete_handle(gwamsg->download_handle);
            gwamsg->download_handle = 0;
        }
        g_free(gwamsg->blob);
        gwamsg->blob = NULL;
    }
    if (gwamsg->msgtype == gowhatsapp_message_type_media) {
        gowhatsapp_media_dropped(gwamsg);
    }
}

static void process_message(gowhatsapp_message_t * gwamsg) {
    if (gwamsg->msgtype == gowhatsapp_message_type_log) {
        // log messages do not need an active connection
        purple_debug(gwamsg->subtype, GOWHATSAPP_NAME, "%s", gwamsg->text);
        return;
    }
    int account_exists = gowhatsapp_account_exists(gwamsg->account);
    if (account_exists == 0) {
        purple_debug_warning(GOWHATSAPP_NAME, "No account %p. Ignoring message.\n", gwamsg->account);
        drop_message(gwamsg);
        return;
    }
    PurpleConnection *connection = purple_account_get_connection(gwamsg->account);
    if (connection == NULL) {
        purple_debug_warning(GOWHATSAPP_NAME, "No active connection for account %p. Ignoring message.\n", gwamsg->account);
        drop_message(gwamsg);
        return;
    }
    gowhatsapp_process_message(gwamsg);
}

/*
 * Handler for a message received by go-whatsapp.
 * Called inside of the GTK eventloop.
 * Releases almost all memory allocated by CGO on heap.
 *
 * @return Whether to execute again. Always FALSE.
 */
gboolean process_message_bridge(gpointer data) {
    gowhatsapp_message_t * gwamsg = (gowhatsapp_message_t *)data;
    process_message(gwamsg);
    gowhatsapp_free_message(gwamsg); // always clean up data in heap
    return FALSE;
}

void gowhatsapp_free_message(gowhatsapp_message_t *gwamsg) {
    g_free(gwamsg->remoteJid);
    g_free(gwamsg->senderJid);
    g_free(gwamsg->text);
    g_free(gwamsg->name);
    // g_free(gwamsg->blob); this is cleared after handling the qrcode PNG or profile picture
    // TODO: do free the blob here. in the situations where we want to keep it, we can transfer the pointer and then set it to NULL
    g_free(gwamsg->hash_hex);
    g_free(gwamsg->filename);
    g_free(gwamsg->extension);
    g_free(gwamsg->mimetype);
    g_free(gwamsg->messageId);
    g_free(gwamsg->pairing_code);
    g_free(gwamsg->pairing_qrdata);
    g_free(gwamsg->pairing_qrterminal);
    g_strfreev(gwamsg->participants);
    g_free(gwamsg->local_path);
    g_strfreev(gwamsg->variants);
    g_free(gwamsg);
}
