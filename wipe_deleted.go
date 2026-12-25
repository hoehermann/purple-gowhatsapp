package main

/*
#include "constants.h"
#include "bridge.h"
*/
import "C"

import (
	"context"
	"time"
	"unsafe"

	"go.mau.fi/whatsmeow/appstate"
	"go.mau.fi/whatsmeow/proto/waCommon"
	"go.mau.fi/whatsmeow/proto/waSyncAction"
	"go.mau.fi/whatsmeow/types"
	"google.golang.org/protobuf/proto"
)

/*
 * A message deleted for everyone, one's own or another's, is wiped as set for its chat, as
 * tdlib-purple does: blanked in Pidgin's logs and window (see glue/log_wipe.c), its notice telling
 * nothing of it; and, one's own, deleted from the phone as well, which keeps what the server does
 * not.
 */

// Whether it is wiped, as set for its chat in the buddy list, else for the account
func (handler *Handler) wipes_deleted(chat types.JID, isGroup bool, own bool) bool {
	if C.gowhatsapp_account_exists(handler.account) != 1 {
		return false
	}
	c_chat := C.CString(chat.ToNonAD().String())
	defer C.free(unsafe.Pointer(c_chat))
	return C.gowhatsapp_wipes_deleted(handler.account, c_chat, C.gboolean(bool_to_Cchar(isGroup)), C.gboolean(bool_to_Cchar(own))) != 0
}

// When a message was sent, as the cache has it; zero if not known
func (handler *Handler) sent_at(id types.MessageID) time.Time {
	if cached_message := handler.lookup_cached_message_by_id(id); cached_message != nil {
		return cached_message.Timestamp
	}
	return time.Time{}
}

/*
 * Whether a message deleted for everyone was ours: as the cache has it, else if we deleted it, and
 * its key says it was ours too (a key's FromMe is as seen by whoever deleted it).
 */
func (handler *Handler) deleted_is_own(deleted_by_me bool, key *waCommon.MessageKey) bool {
	if cached_message := handler.lookup_cached_message_by_id(key.GetID()); cached_message != nil {
		return cached_message.Source.IsFromMe
	}
	return deleted_by_me && key.GetFromMe()
}

/*
 * Shows that a message was deleted for everyone, where Pidgin's window shows it, and wipes it if so
 * set, or chosen, from when it was sent (zero if not known) on. Whether it was wiped, and so its notice is to tell nothing of it.
 */
func (handler *Handler) show_deletion(chat types.JID, isGroup bool, own bool, id types.MessageID, sent time.Time, choice wipe_choice) bool {
	wipe := choice == wipe_it || (choice == wipe_as_set && handler.wipes_deleted(chat, isGroup, own))
	purple_show_deletion(handler.account, chat.ToNonAD().String(), isGroup, id, wipe, sent)
	if wipe && own {
		handler.delete_from_phone(chat, id, sent)
	}
	return wipe
}

/*
 * A message of ours deleted for this account's own devices, the phone among them, as each one's
 * "Delete for me" is told to the others. whatsmeow has no builder for it: as WhatsApp's clients
 * send it, with BuildStar's index.
 */
func (handler *Handler) delete_from_phone(chat types.JID, id types.MessageID, sent time.Time) {
	if sent.IsZero() {
		// a message no more in the cache: the phone wants its time
		handler.log.Infof("Not deleting message %s from the phone: when it was sent is not known", id)
		return
	}
	patch := appstate.PatchInfo{
		Type: appstate.WAPatchRegularHigh,
		Mutations: []appstate.MutationInfo{{
			Index:   []string{appstate.IndexDeleteMessageForMe, chat.ToNonAD().String(), id, "1", "0"},
			Version: 3,
			Value: &waSyncAction.SyncActionValue{
				DeleteMessageForMeAction: &waSyncAction.DeleteMessageForMeAction{
					DeleteMedia:      proto.Bool(true),
					MessageTimestamp: proto.Int64(sent.Unix()),
				},
			},
		}},
	}
	// not holding up the events after it
	go func() {
		if err := handler.client.SendAppState(context.TODO(), patch); err != nil {
			handler.log.Warnf("Could not delete message %s from the phone: %v", id, err)
		} else {
			handler.log.Infof("Deleted message %s from the phone", id)
		}
	}()
}
