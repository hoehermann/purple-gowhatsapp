#include "gowhatsapp.h"
#include "constants.h"
#include "libwhatsmeow.h" // for gowhatsapp_go_query_contacts
#include "pidgin_edit.h"

static const char *gowhatsapp_message_type_string[] = {
    FOREACH_MESSAGE_TYPE(GENERATE_STRING)
};

static gboolean gowhatsapp_message_is_old(gowhatsapp_message_t *gwamsg) {
    WhatsappProtocolData *wpd = (WhatsappProtocolData *)purple_connection_get_protocol_data(purple_account_get_connection(gwamsg->account));
    if (wpd->connected_at_timestamp > gwamsg->timestamp) {
        const gboolean discard_old_messages = purple_account_get_bool(gwamsg->account, GOWHATSAPP_DISCARD_OLD_MESSAGES_OPTION, FALSE);
        if (discard_old_messages) {
            purple_debug_info(GOWHATSAPP_NAME, "This message is older than the connection.\n");
            return TRUE;
        }
    }
    return FALSE;
}

/*
 * Tells the front-end we are now online.
 *
 * Also tells the front-end to display all our buddies as no longer offline so they can be interacted with.
 * 
 * Additionally requests the profile picture of each buddy.
 */
/* Coming online brings whole conversations into being at once, one per group
 * where chats are joined automatically, and every one of them would otherwise
 * read as the user opening it. See glue/history.c. */
#define GOWHATSAPP_HISTORY_GRACE_SECONDS 15

static void gowhatsapp_connection_set_online(PurpleConnection *connection) {
    PurpleAccount *account = purple_connection_get_account(connection);
    WhatsappProtocolData *wpd = (WhatsappProtocolData *)purple_connection_get_protocol_data(connection);
    purple_connection_set_state(connection, PURPLE_CONNECTION_CONNECTED);

    if (wpd != NULL) {
        wpd->history_requests_from = time(NULL) + GOWHATSAPP_HISTORY_GRACE_SECONDS;
    }

    // display all buddies as "away"
    gowhatsapp_for_all_buddies(account, gowhatsapp_assume_buddy_away);
    // set own presence (and subscribe for presence updates so buddies may displayed as "online")
    gowhatsapp_set_presence(account, purple_account_get_active_status(account));

    gowhatsapp_for_all_buddies(account, gowhatsapp_request_profile_picture);
}

/*
 * Interprets a message received from whatsmeow. Handles login success and failure. Forwards errors.
 */
void
gowhatsapp_process_message(gowhatsapp_message_t *gwamsg)
{
    if (gwamsg->msgtype < 0 || gwamsg->msgtype >= gowhatsapp_message_type_max) {
        purple_debug_info(GOWHATSAPP_NAME, "recieved invalid message type %d.\n", gwamsg->msgtype);
        return;
    }
    purple_debug_info(
        GOWHATSAPP_NAME, "recieved %s (subtype %d) for account %p remote %s (isGroup %d) sender %s (alias %s, isOutgoing %d) sent %" G_GINT64_FORMAT ": %s\n",
        gowhatsapp_message_type_string[gwamsg->msgtype],
        gwamsg->subtype,
        gwamsg->account,
        gwamsg->remoteJid,
        gwamsg->isGroup,
        gwamsg->senderJid,
        gwamsg->name,
        gwamsg->isOutgoing,
        (gint64)gwamsg->timestamp,
        gwamsg->text
    );

    PurpleConnection *pc = purple_account_get_connection(gwamsg->account);

    if (!gwamsg->timestamp) {
        gwamsg->timestamp = time(NULL);
    }

    /* Handling a message can bring its conversation into being, whatever kind of
     * message it is, and that is not the user opening it. See glue/history.c. */
    gowhatsapp_history_suppress_requests(TRUE);

    switch(gwamsg->msgtype) {
        case gowhatsapp_message_type_error:
            if (gwamsg->subtype == 0) {
                purple_connection_error(pc, PURPLE_CONNECTION_ERROR_NETWORK_ERROR, gwamsg->text);
            } else {
                purple_connection_error(pc, PURPLE_CONNECTION_ERROR_OTHER_ERROR, gwamsg->text);
            }
            gowhatsapp_close_qrcode(gwamsg->account);
            break;
        case gowhatsapp_message_type_login:
            gowhatsapp_handle_qrcode(pc, gwamsg);
            break;
        case gowhatsapp_message_type_pairing_succeeded:
            gowhatsapp_close_qrcode(gwamsg->account);
            // linked by this version, which asks for history as it links
            gowhatsapp_history_linked(gwamsg->account);
            break;
        case gowhatsapp_message_type_credentials:
            gowhatsapp_store_credentials(gwamsg->account, gwamsg->text);
            break;
        case gowhatsapp_message_type_connected:
            gowhatsapp_close_qrcode(gwamsg->account);
            gowhatsapp_history_offer_link(pc);
            if (purple_account_get_bool(gwamsg->account, GOWHATSAPP_REQUEST_CONTACTS_AFTER_LOGIN_OPTION, TRUE)) {
                // after connecting, fetch contacts.
                // results will come in asyncronously, see next case
                gowhatsapp_go_get_contacts(gwamsg->account, FALSE);
            } else {
                // do not query contacts, just signal we are online now, but note next case
                gowhatsapp_connection_set_online(pc);
            }
            break;
        case gowhatsapp_message_type_name:
            if (NULL == gwamsg->remoteJid) {
                // The end of the list of contacts was reached.
                // The connection can now be regarded as "connected".
                // This does not happen immediately since Spectrum will automatically call roomlist_get_list
                // as soon as the connection ha been established. However, it needs all contacts to be updated
                // before entering any group chat. Or the group chat participants' names will not be resolved.
                gowhatsapp_connection_set_online(pc);
                // we also want to query the room list automatically (so group chats may be added to the buddy list).
                gowhatsapp_roomlist_get_list(pc);
            } else {
                gowhatsapp_ensure_buddy_in_blist(gwamsg->account, gwamsg->remoteJid, gwamsg->name);
            }
            break;
        case gowhatsapp_message_type_disconnected:
            purple_connection_set_state(pc, PURPLE_CONNECTION_DISCONNECTED);
            gowhatsapp_close_qrcode(gwamsg->account);
            break;
        case gowhatsapp_message_type_text:
            if (gwamsg->subtype == gowhatsapp_text_subtype_history) {
                // a replay requested from the primary device, not fresh news;
                // deliberately exempt from the discard-old-messages gate
                gowhatsapp_display_history_message(gwamsg);
            } else if (!gowhatsapp_message_is_old(gwamsg)) {
                gowhatsapp_display_text_message(gwamsg->account, gwamsg->senderJid, gwamsg->remoteJid, gwamsg->text, gwamsg->timestamp, gwamsg->isGroup, gwamsg->isOutgoing, gwamsg->name, 0, gwamsg->messageId);
            }
            break;
        case gowhatsapp_message_type_deletion:
            gowhatsapp_show_deletion(gwamsg);
            break;
        case gowhatsapp_message_type_reactions:
            gowhatsapp_show_reactions(gwamsg);
            break;
        case gowhatsapp_message_type_history_log:
            gowhatsapp_pidgin_history_logged(gwamsg);
            break;
        case gowhatsapp_message_type_chat_action:
            gowhatsapp_chat_action(gwamsg);
            break;
        case gowhatsapp_message_type_edit:
            if (!gowhatsapp_message_is_old(gwamsg)) {
                gowhatsapp_show_edit(gwamsg);
            }
            break;
        case gowhatsapp_message_type_system:
            gowhatsapp_display_text_message(gwamsg->account, gwamsg->senderJid, gwamsg->remoteJid, gwamsg->text, gwamsg->timestamp, gwamsg->isGroup, gwamsg->isOutgoing, gwamsg->name, PURPLE_MESSAGE_SYSTEM, gwamsg->messageId);
            break;
        case gowhatsapp_message_type_typing:
            serv_got_typing(pc, gwamsg->remoteJid, 0, PURPLE_TYPING);
            break;
        case gowhatsapp_message_type_typing_stopped:
            serv_got_typing_stopped(pc, gwamsg->remoteJid);
            break;
        case gowhatsapp_message_type_presence:
            gowhatsapp_handle_presence(gwamsg->account, gwamsg->remoteJid, gwamsg->subtype, gwamsg->timestamp);
            break;
        case gowhatsapp_message_type_attachment:
            if (!gowhatsapp_message_is_old(gwamsg)) {
                gowhatsapp_handle_attachment(gwamsg);
            }
            break;
        case gowhatsapp_message_type_profile_picture:
            gowhatsapp_handle_profile_picture(gwamsg);
            break;
        case gowhatsapp_message_type_group:
            gowhatsapp_handle_group(pc, gwamsg);
            break;
        default:
            purple_debug_info(GOWHATSAPP_NAME, "Handling this message type is not implemented.\n");
            g_free(gwamsg->blob);
    }

    gowhatsapp_history_suppress_requests(FALSE);
}
