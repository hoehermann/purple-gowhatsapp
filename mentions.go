package main

/*
#include "constants.h"
*/
import "C"

import (
	"maps"
	"sync"
	"time"

	"go.mau.fi/whatsmeow/proto/waE2E"
)

/*
 * The group messages that mention the user, or answer one of the user's: as the sender's app lists
 * them, for Pidgin to take each for one naming the user. Asked for once each, as shown, with when
 * it came: one never shown, as too old or as its file was declined, is forgotten after a day. By
 * account: two of them may be in one group, and get the same message, by the same ID.
 */
type mention struct {
	account *PurpleAccount
	id      string
}

var mentioning = struct {
	sync.Mutex
	ids map[mention]time.Time
}{ids: map[mention]time.Time{}}

// the context of whichever kind the message is, telling what it mentions and answers
func message_context(message *waE2E.Message) *waE2E.ContextInfo {
	for _, ci := range []*waE2E.ContextInfo{
		message.GetExtendedTextMessage().GetContextInfo(),
		message.GetImageMessage().GetContextInfo(),
		message.GetVideoMessage().GetContextInfo(),
		message.GetPtvMessage().GetContextInfo(),
		message.GetAudioMessage().GetContextInfo(),
		message.GetDocumentMessage().GetContextInfo(),
		message.GetStickerMessage().GetContextInfo(),
		message.GetContactMessage().GetContextInfo(),
		message.GetContactsArrayMessage().GetContextInfo(),
		message.GetLocationMessage().GetContextInfo(),
		message.GetLiveLocationMessage().GetContextInfo(),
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

func remember_mentioning(account *PurpleAccount, id string) {
	mentioning.Lock()
	defer mentioning.Unlock()
	now := time.Now()
	maps.DeleteFunc(mentioning.ids, func(_ mention, came time.Time) bool { return now.Sub(came) > 24*time.Hour })
	mentioning.ids[mention{account, id}] = now
}

// whether the message was remembered, for that account; no longer after
func take_mentioning(account *PurpleAccount, id string) bool {
	mentioning.Lock()
	defer mentioning.Unlock()
	key := mention{account, id}
	_, remembered := mentioning.ids[key]
	delete(mentioning.ids, key)
	return remembered
}

//export gowhatsapp_go_mentions_me
func gowhatsapp_go_mentions_me(account *PurpleAccount, id *C.char) C.int {
	if take_mentioning(account, C.GoString(id)) {
		return 1
	}
	return 0
}
