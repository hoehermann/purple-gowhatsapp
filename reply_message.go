package main

/*
#include <stdlib.h>
#include "glue/pidgin_jump.h"
*/
import "C"

import (
	"fmt"
	"html"
	"net/url"
	"strings"

	"go.mau.fi/whatsmeow/proto/waE2E"
	"go.mau.fi/whatsmeow/types"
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
		sender = handler.sender_name(cached_message.Sender, "naming a sender replied to")
	}
	text := message_text(&cached_message.Message)
	if strings.TrimSpace(text) == "" {
		text = message_kind(&cached_message.Message)
	}
	return C.CString(sender + "\n" + text)
}

// A sender as the buddy list names them, else by number
func (handler *Handler) sender_name(sender types.JID, application_context string) string {
	pn := handler.lidToPn(sender, application_context).ToNonAD()
	name := purple_get_alias(handler.account, pn.String())
	if name == pn.String() {
		name = pn.User
	}
	return name
}

/*
 * The header a received reply gets over its text, as tdlib-purple writes one:
 * "> Sender wrote:" in bold, then "> " and the text answered on one line (its kind, if it has
 * none), linked to that message where Pidgin can scroll to it. HTML, ending in a line break and
 * the word joiner pidgin_edit.c takes for where the message's body starts.
 */
func (handler *Handler) quote_header(chat types.JID, ci *waE2E.ContextInfo) string {
	cm := ci.GetQuotedMessage()
	if cm == nil {
		return ""
	}
	quoted := message_text(cm)
	if strings.TrimSpace(quoted) == "" {
		quoted = message_kind(cm)
	}
	quoted = strings.Join(strings.Fields(strings.ReplaceAll(quoted, "\n", " ")), " ")
	// the word joiner ending the header marks where the body starts: none before it
	no_joiner := strings.NewReplacer("\u2060", "")
	body := html.EscapeString(no_joiner.Replace(quoted))
	sender := "Unknown user"
	own := handler.client.Store.ID
	if participant, err := types.ParseJID(ci.GetParticipant()); err == nil && ci.GetParticipant() != "" {
		if own != nil && handler.lidToPn(participant, "naming a sender quoted").ToNonAD().User == own.User {
			sender = handler.client.Store.PushName
		} else {
			sender = handler.sender_name(participant, "naming a sender quoted")
		}
	}
	account := ""
	if own != nil {
		account = url.PathEscape(own.ToNonAD().String())
	}
	if id := ci.GetStanzaID(); id != "" && C.gowhatsapp_pidgin_jump_links() != 0 {
		link := C.GOWHATSAPP_JUMP_LINK_SCHEME + account + "/" + url.PathEscape(chat.ToNonAD().String()) + "/" + url.PathEscape(id)
		body = fmt.Sprintf(`<a href="%s">%s</a>`, html.EscapeString(link), body)
	}
	// the message's body marked as starting after it, so that an edit of the reply leaves it
	return fmt.Sprintf("<b>&gt; %s wrote:</b><br>&gt; %s<br>\u2060", html.EscapeString(no_joiner.Replace(sender)), body)
}
