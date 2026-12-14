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
	"sync"

	"go.mau.fi/whatsmeow/proto/waE2E"
	"go.mau.fi/whatsmeow/types"
	"google.golang.org/protobuf/proto"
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
	// the sender's line breaks as spaces: the first one is where the text starts (see glue/pidgin_edit.c)
	return C.CString(strings.NewReplacer("\r\n", " ", "\n", " ", "\r", " ").Replace(sender) + "\n" + text)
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

/*
 * The context of a message answering another, as WhatsApp shows it: the message answered, by its
 * ID or by part of its text in the chat (as "?reply" takes it), from the cache; nil if not there.
 */
func (handler *Handler) reply_context(chat types.JID, reply_to string) *waE2E.ContextInfo {
	cached_message := handler.lookup_cached_message_by_id(reply_to)
	if cached_message == nil || cached_message.Chat.ToNonAD() != chat.ToNonAD() {
		// a message of another chat is none to answer here
		cached_message = handler.lookup_cached_message_by_substring(chat, reply_to)
	}
	return cached_context(cached_message)
}

/*
 * The context of a reply to the message picked in Pidgin, by its ID only: one gone from the
 * cache is not stood in for by another that has the ID in its text, as a reference typed may be.
 */
func (handler *Handler) picked_reply_context(chat types.JID, id string) *waE2E.ContextInfo {
	cached_message := handler.lookup_cached_message_by_id(id)
	if cached_message == nil || cached_message.Chat.ToNonAD() != chat.ToNonAD() {
		return nil
	}
	return cached_context(cached_message)
}

func cached_context(cached_message *CachedMessage) *waE2E.ContextInfo {
	if cached_message == nil {
		return nil
	}
	participant := cached_message.Sender.ToNonAD().String()
	return &waE2E.ContextInfo{
		StanzaID:      proto.String(cached_message.ID),
		Participant:   &participant,
		QuotedMessage: proto.Clone(&cached_message.Message).(*waE2E.Message), // its own copy, as a text reply's
	}
}

// Where a media message keeps its context, nil for a message of no medium
func media_context(message *waE2E.Message) **waE2E.ContextInfo {
	switch {
	case message == nil:
		return nil
	case message.ImageMessage != nil:
		return &message.ImageMessage.ContextInfo
	case message.VideoMessage != nil:
		return &message.VideoMessage.ContextInfo
	case message.PtvMessage != nil:
		return &message.PtvMessage.ContextInfo
	case message.AudioMessage != nil:
		return &message.AudioMessage.ContextInfo
	case message.DocumentMessage != nil:
		return &message.DocumentMessage.ContextInfo
	case message.StickerMessage != nil:
		return &message.StickerMessage.ContextInfo
	}
	return nil
}

// A media message made a reply: its context the reply's, keeping when it disappears, if it does
func set_reply_context(message *waE2E.Message, reply *waE2E.ContextInfo) {
	context := media_context(message)
	if context == nil || reply == nil {
		return
	}
	if *context != nil && (*context).Expiration != nil && reply.Expiration == nil {
		reply.Expiration = (*context).Expiration
	}
	*context = reply
}

// A received media message's quote of what it answers, if it is a reply (see quote_header)
func (handler *Handler) media_quote(chat types.JID, message *waE2E.Message) string {
	if context := media_context(message); context != nil && *context != nil && (*context).QuotedMessage != nil {
		return handler.quote_header(chat, *context)
	}
	return ""
}

/*
 * The reply the file sent next to a chat makes, as picked in Pidgin before the file was: by the
 * account and the chat, put as the file's transfer starts and taken, before the file is read, in
 * the same call (see glue/send_file.c), so that no other sending meets it.
 */
var file_replies = struct {
	sync.Mutex
	contexts map[string]*waE2E.ContextInfo
}{contexts: map[string]*waE2E.ContextInfo{}}

func (handler *Handler) file_reply_key(chat types.JID) string {
	return fmt.Sprintf("%p %s", handler.account, chat.ToNonAD().String())
}

func (handler *Handler) reply_with_next_file(chat types.JID, reply *waE2E.ContextInfo) {
	file_replies.Lock()
	defer file_replies.Unlock()
	file_replies.contexts[handler.file_reply_key(chat)] = reply
}

func (handler *Handler) take_file_reply(chat types.JID) *waE2E.ContextInfo {
	file_replies.Lock()
	defer file_replies.Unlock()
	key := handler.file_reply_key(chat)
	reply := file_replies.contexts[key]
	delete(file_replies.contexts, key)
	return reply
}

/*
 * The file sent next to who, at once, answers the message with this ID (see glue/send_file.c).
 * Returns why it cannot, the message not found, if so, else NULL; the caller frees it.
 */
//export gowhatsapp_go_reply_with_next_file
func gowhatsapp_go_reply_with_next_file(account *PurpleAccount, who *C.char, id *C.char) *C.char {
	handler, ok := handlers[account]
	if !ok {
		return C.CString("Not connected.")
	}
	chat, err := parseJID(C.GoString(who))
	if err != nil {
		return C.CString(err.Error())
	}
	reply := handler.picked_reply_context(chat, C.GoString(id))
	if reply == nil {
		return C.CString("Unable to prepare reply: Quoted message not found in cache.")
	}
	handler.reply_with_next_file(chat, reply)
	return nil
}

/*
 * The quote a reply to the message with this ID starts with, for its echo, written before it is
 * sent when echoing at once (see glue/send_message.c); NULL if the message is not found.
 * The caller frees it.
 */
//export gowhatsapp_go_reply_quote
func gowhatsapp_go_reply_quote(account *PurpleAccount, who *C.char, id *C.char) *C.char {
	handler, ok := handlers[account]
	if !ok {
		return nil
	}
	chat, err := parseJID(C.GoString(who))
	if err != nil {
		return nil
	}
	reply := handler.picked_reply_context(chat, C.GoString(id))
	if reply == nil {
		return nil
	}
	return C.CString(handler.quote_header(chat, reply))
}
