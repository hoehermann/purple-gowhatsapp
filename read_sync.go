package main

/*
#include "bridge.h"
*/
import "C"

import (
	"context"
	"sync"
	"time"
	"unsafe"

	"go.mau.fi/whatsmeow/types"
	"go.mau.fi/whatsmeow/types/events"
)

/*
 * Our own devices told what was read here, and told by them what was read there: the messages
 * received are unread until seen in Pidgin's window (gowhatsapp_pidgin_seen, as tdlib-purple has
 * it: the tab shown, its window focused, the screen awake, the message on screen), then marked
 * read on the phone and our other devices, with a receipt "read-self", which their senders are not
 * told of (whether they are is the setting "Send receipts", see mark_read.go). Read on another
 * device, the messages are no longer unread here, and their conversation shows none as unseen.
 */
type unread_message struct {
	chat   types.JID // as the message came, for the receipt
	sender types.JID
}

var unread = struct {
	sync.Mutex
	chats map[*Handler]map[types.JID]map[types.MessageID]unread_message // by the chat as purple names it
}{chats: map[*Handler]map[types.JID]map[types.MessageID]unread_message{}}

// so many unread in a chat at most, the oldest forgotten: read on the phone, or never seen
const unread_max = 1000

func (handler *Handler) note_unread(chat types.JID, id types.MessageID, to_chat types.JID, sender types.JID) {
	unread.Lock()
	defer unread.Unlock()
	chats, ok := unread.chats[handler]
	if !ok {
		chats = map[types.JID]map[types.MessageID]unread_message{}
		unread.chats[handler] = chats
	}
	messages, ok := chats[chat]
	if !ok {
		messages = map[types.MessageID]unread_message{}
		chats[chat] = messages
	}
	if len(messages) >= unread_max {
		for old := range messages {
			delete(messages, old)
			break
		}
	}
	messages[id] = unread_message{chat: to_chat, sender: sender}
}

/*
 * These messages of the chat were seen in Pidgin: those still unread marked read on our other
 * devices.
 */
//export gowhatsapp_go_messages_seen
func gowhatsapp_go_messages_seen(account *PurpleAccount, chat *C.char, ids **C.char, count C.int) {
	handler, ok := handlers[account]
	if !ok || count <= 0 {
		return
	}
	jid, err := parseJID(C.GoString(chat))
	if err != nil {
		return
	}
	type receipt_key struct{ chat, sender types.JID }
	receipts := map[receipt_key][]types.MessageID{}
	unread.Lock()
	messages := unread.chats[handler][jid.ToNonAD()]
	for _, cid := range unsafe.Slice(ids, int(count)) {
		id := C.GoString(cid)
		if message, ok := messages[id]; ok {
			key := receipt_key{message.chat, message.sender}
			receipts[key] = append(receipts[key], id)
			delete(messages, id)
		}
	}
	unread.Unlock()
	if len(receipts) == 0 {
		return
	}
	go func() {
		for key, ids := range receipts {
			handler.log.Infof("Marking %d message(s) of %s seen here as read on our other devices.", len(ids), jid)
			if err := handler.client.MarkRead(context.TODO(), ids, time.Now(), key.chat, key.sender, types.ReceiptTypeReadSelf); err != nil {
				handler.log.Warnf("Marking messages read on our other devices failed: %v", err)
			}
		}
	}()
}

/*
 * Messages read on another device of ours: no longer unread here; none left unread in the chat,
 * its conversation shows none as unseen.
 */
func (handler *Handler) handle_read_elsewhere(evt *events.Receipt) {
	if !evt.IsFromMe || (evt.Type != types.ReceiptTypeRead && evt.Type != types.ReceiptTypeReadSelf) {
		return
	}
	chat := handler.lidToPn(evt.Chat, "read elsewhere").ToNonAD()
	unread.Lock()
	messages := unread.chats[handler][chat]
	for _, id := range evt.MessageIDs {
		delete(messages, id)
	}
	left := len(messages)
	unread.Unlock()
	if left == 0 {
		handler.log.Infof("%s read on another device: shown as seen.", chat)
		C.gowhatsapp_process_message_bridge(C.struct_gowhatsapp_message{
			account:   handler.account,
			msgtype:   C.char(C.gowhatsapp_message_type_read_elsewhere),
			remoteJid: C.CString(chat.String()),
			isGroup:   bool_to_Cchar(chat.Server == types.GroupServer),
		})
	}
}
