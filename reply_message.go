package main

/*
#include <stdlib.h>
*/
import "C"

import (
	"strings"

	"go.mau.fi/whatsmeow/proto/waE2E"
)

/*
 * What a message is, where it has no text of its own: its kind, in brackets, as the reply bar
 * and a quote show it.
 */
func message_kind(message *waE2E.Message) string {
	switch {
	case message.ImageMessage != nil:
		return "[photo]"
	case message.VideoMessage != nil, message.PtvMessage != nil:
		return "[video]"
	case message.AudioMessage != nil && message.AudioMessage.GetPTT():
		return "[voice message]"
	case message.AudioMessage != nil:
		return "[audio]"
	case message.StickerMessage != nil:
		return "[sticker]"
	case message.DocumentMessage != nil:
		return "[document]"
	case message.LocationMessage != nil, message.LiveLocationMessage != nil:
		return "[location]"
	case message.ContactMessage != nil, message.ContactsArrayMessage != nil:
		return "[contact]"
	case GetAnyPollCreationMessage(message) != nil:
		return "[poll]"
	}
	return "[message]"
}

/*
 * Whom a reply to a message in the chat would answer, and the message's text (or its kind),
 * for Pidgin's "Reply" item and the bar it puts over the input field: "sender\ntext".
 * NULL if the message is not one to reply to: not in the cache, or not in that chat.
 * The caller frees it.
 */
//export gowhatsapp_go_reply_target
func gowhatsapp_go_reply_target(account *PurpleAccount, chat *C.char, id *C.char) *C.char {
	handler, ok := handlers[account]
	if !ok {
		return nil
	}
	jid, err := parseJID(C.GoString(chat))
	if err != nil {
		return nil
	}
	cached_message := handler.lookup_cached_message_by_id(C.GoString(id))
	if cached_message == nil || cached_message.Chat.ToNonAD() != jid.ToNonAD() {
		return nil
	}
	sender := "yourself"
	if !cached_message.Source.IsFromMe {
		pn := handler.lidToPn(cached_message.Sender, "naming a sender replied to").ToNonAD()
		sender = purple_get_alias(handler.account, pn.String())
		if sender == pn.String() {
			sender = pn.User
		}
	}
	text := message_text(&cached_message.Message)
	if strings.TrimSpace(text) == "" {
		text = message_kind(&cached_message.Message)
	}
	return C.CString(sender + "\n" + text)
}
