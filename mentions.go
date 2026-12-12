package main

/*
#include "constants.h"
*/
import "C"

import (
	"sync"

	"go.mau.fi/whatsmeow/proto/waE2E"
)

/*
 * The group messages that mention the user, or answer one of the user's: as the sender's app lists
 * them, for Pidgin to take each for one naming the user. Asked for once each, as shown.
 */
var mentioning = struct {
	sync.Mutex
	ids map[string]bool
}{ids: map[string]bool{}}

// the context of whichever kind the message is, telling what it mentions and answers
func message_context(message *waE2E.Message) *waE2E.ContextInfo {
	for _, ci := range []*waE2E.ContextInfo{
		message.GetExtendedTextMessage().GetContextInfo(),
		message.GetImageMessage().GetContextInfo(),
		message.GetVideoMessage().GetContextInfo(),
		message.GetAudioMessage().GetContextInfo(),
		message.GetDocumentMessage().GetContextInfo(),
		message.GetStickerMessage().GetContextInfo(),
	} {
		if ci != nil {
			return ci
		}
	}
	return nil
}

// whether the message mentions the user, or answers one of the user's, by number or by LID
func (handler *Handler) mentions_me(message *waE2E.Message) bool {
	ci := message_context(message)
	if ci == nil || handler.client.Store.ID == nil {
		return false
	}
	me := map[string]bool{handler.client.Store.ID.User: true}
	if lid := handler.client.Store.GetLID(); !lid.IsEmpty() {
		me[lid.User] = true
	}
	user := func(jid string) string {
		for i, c := range jid {
			if c == '@' || c == ':' {
				return jid[:i]
			}
		}
		return jid
	}
	if ci.GetQuotedMessage() != nil && me[user(ci.GetParticipant())] {
		return true
	}
	for _, mentioned := range ci.GetMentionedJID() {
		if me[user(mentioned)] {
			return true
		}
	}
	return false
}

func remember_mentioning(id string) {
	mentioning.Lock()
	mentioning.ids[id] = true
	mentioning.Unlock()
}

//export gowhatsapp_go_mentions_me
func gowhatsapp_go_mentions_me(id *C.char) C.int {
	mentioning.Lock()
	defer mentioning.Unlock()
	key := C.GoString(id)
	if !mentioning.ids[key] {
		return 0
	}
	delete(mentioning.ids, key)
	return 1
}
