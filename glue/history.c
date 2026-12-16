#include "gowhatsapp.h"
#include "constants.h"
#include "libwhatsmeow.h"
#include "pidgin_edit.h"

static gulong conversation_created_signal = 0;
static int requests_suppressed = 0;

/*
 * Displaying a message brings its conversation into being if it did not exist,
 * which would otherwise read as "the user just opened this" and pull a heap of
 * old messages in underneath the new one. Requests are held during a display
 * for that reason, and it is the same guard that keeps the history we fetch
 * from asking for more history.
 */
void
gowhatsapp_history_suppress_requests(gboolean suppress) {
    if (suppress) {
        requests_suppressed++;
    } else if (requests_suppressed > 0) {
        requests_suppressed--;
    }
}

/*
 * A message the primary device sent back in answer to a history request.
 *
 * It travels the ordinary display path so it carries its message id like any
 * other message, but marked PURPLE_MESSAGE_DELAYED: a front-end can then show
 * it as the old news it is rather than announcing it.
 */
void
gowhatsapp_display_history_message(gowhatsapp_message_t *gwamsg) {
    // the conversation filled from Pidgin's logs may show it already: not shown, nor logged, twice
    PurpleConversation *conv = purple_find_conversation_with_account(gwamsg->isGroup ? PURPLE_CONV_TYPE_CHAT : PURPLE_CONV_TYPE_IM, gwamsg->remoteJid, gwamsg->account);
    if (conv != NULL && gowhatsapp_pidgin_shows_message(conv, gwamsg->messageId)) {
        return;
    }
    gowhatsapp_display_text_message(
        gwamsg->account, gwamsg->senderJid, gwamsg->remoteJid, gwamsg->text,
        gwamsg->timestamp, gwamsg->isGroup, FALSE, gwamsg->name,
        PURPLE_MESSAGE_DELAYED, gwamsg->messageId
    );
}

/*
 * A conversation just came into being, either because the user opened it or
 * because a message arrived. Ask the primary device for what came before.
 *
 * The Go part holds off requests it has answered recently, so a conversation
 * being re-created (and the messages fetched here creating it again) does not
 * turn into a loop.
 */
static void conversation_created(PurpleConversation *conv, gpointer data) {
    PurpleAccount *account = purple_conversation_get_account(conv);
    if (requests_suppressed) {
        // a message brought this conversation into being, not the user
        return;
    }
    if (gowhatsapp_pidgin_history_available()) {
        // Pidgin's window is filled from the logs; the phone is asked when scrolled back past them
        return;
    }
    if (!purple_strequal(purple_account_get_protocol_id(account), GOWHATSAPP_PRPL_ID)) {
        return;
    }
    int count = purple_account_get_int(account, GOWHATSAPP_FETCH_HISTORY_OPTION, 0);
    if (count <= 0) {
        return;
    }
    PurpleConnection *pc = purple_account_get_connection(account);
    WhatsappProtocolData *wpd = pc ? (WhatsappProtocolData *)purple_connection_get_protocol_data(pc) : NULL;
    if (wpd == NULL || wpd->history_requests_from == 0 || time(NULL) < wpd->history_requests_from) {
        // still settling in after connecting, where conversations appear by themselves
        return;
    }
    char *who = (char *)purple_conversation_get_name(conv); // cgo does not suport const
    gowhatsapp_go_request_history(account, who, count); // this does all other checks (e.g. connection state)
}

/*
 * This registers a call-back: This prpl shall be notified every time a
 * conversation comes into being.
 */
void
gowhatsapp_history_init(PurpleConnection *pc) {
    if (!conversation_created_signal) {
        conversation_created_signal = purple_signal_connect(
            purple_conversations_get_handle(),
            "conversation-created",
            purple_connection_get_protocol(pc),
            PURPLE_CALLBACK(conversation_created),
            NULL
        );
    }
}

/*
 * The phone answers requests for history only from a device that said, as it was linked, that it
 * asks for history (see login.go): a device linked before is linked anew, scanning a new QR code,
 * once. Offered as the account connects with history to fetch, until the device is linked anew
 * (pairing sets GOWHATSAPP_HISTORY_LINKED_SETTING) or the user says not to ask again.
 */
static gboolean
connect_anew(gpointer data) {
    PurpleAccount *account = data;
    if (g_list_find(purple_accounts_get_all(), account) != NULL && purple_account_is_disconnected(account)) {
        purple_account_connect(account);
    }
    return FALSE;
}

static void
link_anew(PurpleAccount *account, int action) {
    // connected, or connecting still, its contacts being fetched as the prompt shows
    if (g_list_find(purple_accounts_get_all(), account) == NULL || purple_account_is_disconnected(account)) {
        return;
    }
    // logged out, the device is unlinked; connecting again shows a new QR code
    gowhatsapp_go_logout(account);
    purple_timeout_add_seconds(2, connect_anew, account);
}

static void
never_ask(PurpleAccount *account, int action) {
    if (g_list_find(purple_accounts_get_all(), account) != NULL) {
        purple_account_set_bool(account, GOWHATSAPP_HISTORY_LINKED_SETTING, TRUE);
    }
}

void
gowhatsapp_history_linked(PurpleAccount *account) {
    purple_account_set_bool(account, GOWHATSAPP_HISTORY_LINKED_SETTING, TRUE);
}

void
gowhatsapp_history_offer_link(PurpleConnection *pc) {
    PurpleAccount *account = purple_connection_get_account(pc);
    if (purple_account_get_int(account, GOWHATSAPP_FETCH_HISTORY_OPTION, 0) <= 0 || purple_account_get_bool(account, GOWHATSAPP_HISTORY_LINKED_SETTING, FALSE)) {
        return;
    }
    char *primary = g_strdup_printf("Link %s anew to fetch history from the phone?", purple_account_get_username(account));
    purple_request_action(pc, "History from the Phone", primary,
        "The phone sends history only to a device that asked for it as it was linked; this one was linked before. "
        "Linking anew logs this device out of WhatsApp and shows a new QR code to scan with the phone "
        "(WhatsApp: Settings, Linked Devices, Link a Device). Nothing kept here is lost.",
        1, account, NULL, NULL, account, 3,
        "_Link Anew", PURPLE_CALLBACK(link_anew),
        "_Not Now", NULL,
        "_Never Ask", PURPLE_CALLBACK(never_ask));
    g_free(primary);
}
