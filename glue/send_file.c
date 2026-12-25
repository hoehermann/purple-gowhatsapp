#include "gowhatsapp.h"
#include "libwhatsmeow.h"

/*
 * Sent in the background (send_file_async.go): the transfer started, at none of its size while the
 * file is uploaded and its message sent, and ended once the message is sent, or not. A
 * reference is held until then, the transfer cancelled by the user meanwhile or not. Here, in the
 * main loop, where a cancel is told too, the file sent is shown, unless cancelled before.
 */
typedef struct {
    PurpleXfer *xfer;
    char *error;
} send_file_outcome;

// sent: shown, and its transfer completed
static void
gowhatsapp_send_file_completed(PurpleXfer *xfer)
{
    gowhatsapp_go_send_file_finish((uintptr_t)xfer, TRUE);
    purple_xfer_set_bytes_sent(xfer, purple_xfer_get_size(xfer));
    purple_xfer_update_progress(xfer);
    purple_xfer_set_completed(xfer, TRUE);
    purple_xfer_end(xfer);
}

static gboolean
gowhatsapp_send_file_ended(gpointer data)
{
    send_file_outcome *outcome = data;
    PurpleXfer *xfer = outcome->xfer;
    if (purple_xfer_is_canceled(xfer) || purple_xfer_is_completed(xfer)) {
        // cancelled by the user, or ended as its account closed: the message not sent, or deleted
        gowhatsapp_go_send_file_finish((uintptr_t)xfer, FALSE);
    } else if (outcome->error != NULL && outcome->error[0] != '\0') {
        gowhatsapp_go_send_file_finish((uintptr_t)xfer, FALSE);
        purple_xfer_error(purple_xfer_get_type(xfer), purple_xfer_get_account(xfer), purple_xfer_get_remote_user(xfer), outcome->error);
        purple_xfer_cancel_remote(xfer);
    } else {
        gowhatsapp_send_file_completed(xfer);
    }
    purple_xfer_unref(xfer);
    free(outcome->error); // from Go's C.CString
    g_free(outcome);
    return FALSE;
}

// from the goroutine sending the file: taken on in the main loop
void
gowhatsapp_send_file_done(uintptr_t xfer, char *error)
{
    send_file_outcome *outcome = g_new0(send_file_outcome, 1);
    outcome->xfer = (PurpleXfer *)xfer;
    outcome->error = error;
    g_idle_add(gowhatsapp_send_file_ended, outcome);
}

static void
gowhatsapp_xfer_send_cancel(PurpleXfer *xfer)
{
    gowhatsapp_go_send_file_cancel((uintptr_t)xfer);
}

static void
gowhatsapp_xfer_send_init(PurpleXfer *xfer)
{
    PurpleAccount *account = purple_xfer_get_account(xfer);
    const char *who = purple_xfer_get_remote_user(xfer);
    const char *filename = purple_xfer_get_local_filename(xfer);
    purple_xfer_ref(xfer);
    purple_xfer_start(xfer, -1, NULL, 0);
    char *error = gowhatsapp_go_send_file_start(account, (char *)who, (char *)filename, (uintptr_t)xfer);
    if (error != NULL) {
        purple_xfer_error(purple_xfer_get_type(xfer), account, who, error);
        purple_xfer_cancel_local(xfer);
        purple_xfer_unref(xfer);
        free(error); // from Go's C.CString
    }
}

/*
 * The account closing, while it is still there: its files being sent are ended, as their transfers
 * outlive it, so that what ends them later needs it no more: completed, if sent already, else
 * cancelled.
 */
void
gowhatsapp_send_file_cancel_all(PurpleAccount *account)
{
    GList *xfers = g_list_copy(purple_xfers_get_all());
    // a file sent shown now, while the connection is there
    gowhatsapp_bridge_at_once(TRUE);
    for (GList *x = xfers; x != NULL; x = x->next) {
        PurpleXfer *xfer = x->data;
        if (purple_xfer_get_account(xfer) == account && xfer->ops.cancel_send == gowhatsapp_xfer_send_cancel
            && purple_xfer_get_status(xfer) == PURPLE_XFER_STATUS_STARTED) {
            if (gowhatsapp_go_send_file_sent((uintptr_t)xfer)) {
                gowhatsapp_send_file_completed(xfer);
            } else {
                purple_xfer_cancel_local(xfer);
            }
        }
    }
    gowhatsapp_bridge_at_once(FALSE);
    g_list_free(xfers);
}

PurpleXfer *
gowhatsapp_new_xfer(PurpleConnection *pc, const char *who)
{
    PurpleAccount *account = purple_connection_get_account(pc);
    PurpleXfer *xfer = purple_xfer_new(account, PURPLE_XFER_TYPE_SEND, who);
    purple_xfer_set_init_fnc(xfer, gowhatsapp_xfer_send_init);
    purple_xfer_set_cancel_send_fnc(xfer, gowhatsapp_xfer_send_cancel);
    return xfer;
}

void
gowhatsapp_send_file(PurpleConnection *pc, const gchar *who, const gchar *filename)
{
    PurpleXfer *xfer = gowhatsapp_new_xfer(pc, who);

    if (filename && *filename) {
        purple_xfer_request_accepted(xfer, filename);
    } else {
        purple_xfer_request(xfer);
    }
}

void
gowhatsapp_chat_send_file(PurpleConnection *pc, int id, const char *filename)
{
    PurpleConversation *conv = purple_find_chat(pc, id);
    if (conv != NULL) {
        const gchar *who = purple_conversation_get_data(conv, "name");
        if (who != NULL) {
            gowhatsapp_send_file(pc, who, (gchar *)filename); // TODO: there should be a group flag here somewhere
        }
    }
    // TODO: display error if conv or who are NULL
}
