package main

/*
#include "constants.h"
*/
import "C"

import (
	"context"
	"sync"
	"time"

	"go.mau.fi/whatsmeow/types"
)

/*
 * The receipts waiting, reached from whatsmeow's events and from purple's main loop: kept under
 * the chat as purple names it, sent to the chat as WhatsApp addressed the message (a hidden ID's
 * chat, say), which is kept here by the former.
 */
var receipts_lock sync.Mutex
var receipt_chats = map[types.JID]types.JID{}

/*
 * Puts ID and sender of a received message in the store: chat as purple names it, to_chat and
 * sender as the message came, for the receipt.
 *
 * Except if the purple setting is "never send receipts". Then it does nothing.
 */
func (handler *Handler) mark_read_defer(id types.MessageID, chat types.JID, to_chat types.JID, sender types.JID) {
	default_setting := C.GOWHATSAPP_SEND_RECEIPT_CHOICE_ON_ANSWER
	never := C.GoString(C.GOWHATSAPP_SEND_RECEIPT_CHOICE_NEVER)
	setting := purple_get_string(handler.account, C.GOWHATSAPP_SEND_RECEIPT_OPTION, default_setting)
	if never == setting {
		return
	}
	receipts_lock.Lock()
	defer receipts_lock.Unlock()
	receipt_chats[chat] = to_chat

	// append to map of map of ids
	// I really could go for a python defaultdict here
	senders, ok := handler.deferredReceipts[chat]
	if !ok {
		// first sender in this chat
		senders = make(map[types.JID][]types.MessageID)
		ids := []types.MessageID{id}
		senders[sender] = ids
	} else {
		// chat already has senders
		ids, ok := senders[sender]
		if !ok {
			// first id for this sender
			ids = []types.MessageID{id}
		} else {
			ids = append(ids, id)
		}
		senders[sender] = ids
	}
	handler.deferredReceipts[chat] = senders
}

/*
 * In case the purple setting is matching,
 * ths will send all receipts stored for the given chat.
 * mark_read_defer(…) should have been called before.
 */
func (handler *Handler) mark_read_if(chat types.JID, choice *C.char) {
	default_setting := C.GOWHATSAPP_SEND_RECEIPT_CHOICE_ON_ANSWER
	setting := purple_get_string(handler.account, C.GOWHATSAPP_SEND_RECEIPT_OPTION, default_setting)
	if C.GoString(choice) == setting {
		handler.log.Infof("Sending read receipt due to setting %s...", C.GoString(choice))
		handler.mark_read_unconditionally(chat)
	}
}

/*
 * Shorthand for handler.mark_read_if(chat, C.GOWHATSAPP_SEND_RECEIPT_CHOICE_ON_ANSWER)
 */
func (handler *Handler) mark_read_if_on_answer(chat types.JID) {
	handler.mark_read_if(chat, C.GOWHATSAPP_SEND_RECEIPT_CHOICE_ON_ANSWER)
}

/*
 * Shorthand for handler.mark_read_if(chat, C.GOWHATSAPP_SEND_RECEIPT_CHOICE_IMMEDIATELY)
 */
func (handler *Handler) mark_read_if_on_receival(chat types.JID) {
	handler.mark_read_if(chat, C.GOWHATSAPP_SEND_RECEIPT_CHOICE_IMMEDIATELY)
}

/*
 * In case the purple setting is "send receipt when interacting with conversation",
 * ths will send all receipts stored for the given chat.
 * mark_read_defer(…) should have been called before.
 */
func (handler *Handler) mark_read_conversation(chat string) {
	recipient, err := parseJID(chat)
	if err != nil {
		// fail silently
	} else {
		handler.mark_read_if(recipient, C.GOWHATSAPP_SEND_RECEIPT_CHOICE_ON_INTERACT)
	}
}

/*
 * This unconditionally sends all receipts stored in regard to the given chat.
 * mark_read_defer(…) should have been called before.
 */
func (handler *Handler) mark_read_unconditionally(chat types.JID) {
	receipts_lock.Lock()
	senders, ok := handler.deferredReceipts[chat]
	to_chat, known := receipt_chats[chat]
	// sent once: taken out
	delete(handler.deferredReceipts, chat)
	delete(receipt_chats, chat)
	receipts_lock.Unlock()
	if !known {
		to_chat = chat
	}
	if ok {
		for sender, ids := range senders {
			handler.mark_read(ids, to_chat, sender)
		}
	}
}

/*
 * This actually sends the receipts.
 */
func (handler *Handler) mark_read(ids []types.MessageID, chat types.JID, sender types.JID) {
	handler.log.Infof("Sending read receipt to %s...", sender.ToNonAD().String())
	err := handler.client.MarkRead(context.TODO(), ids, time.Now(), chat, sender)
	if err != nil {
		handler.log.Warnf("Sending read receipt failed: %#v", err)
	}
}
