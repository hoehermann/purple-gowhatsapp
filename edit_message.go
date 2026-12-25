package main

/*
#include "constants.h"
*/
import "C"

import (
	"context"
	"fmt"
	"strings"
	"sync"
	"time"

	"go.mau.fi/whatsmeow"
	"go.mau.fi/whatsmeow/proto/waE2E"
	"go.mau.fi/whatsmeow/types"
	"google.golang.org/protobuf/proto"
)

/*
 * A message's own text, or its picture's, video's or document's caption:
 * what an edit can change.
 */
func message_text(message *waE2E.Message) string {
	// a medium's caption first: one sent from here is cached with its file's name as its text
	switch {
	case message.ImageMessage != nil:
		return message.ImageMessage.GetCaption()
	case message.VideoMessage != nil:
		return message.VideoMessage.GetCaption()
	case message.DocumentMessage != nil:
		return message.DocumentMessage.GetCaption()
	case message.ExtendedTextMessage != nil:
		return message.ExtendedTextMessage.GetText()
	case message.Conversation != nil:
		return message.GetConversation()
	}
	return ""
}

// whether a message has a text, or a caption, which an edit can change (empty or not)
func has_message_text(message *waE2E.Message) bool {
	return message.ExtendedTextMessage != nil || message.Conversation != nil || message.ImageMessage != nil ||
		message.VideoMessage != nil || message.DocumentMessage != nil
}

/*
 * Replaces a message's text, or its media's caption, in place.
 * What is changed is a copy, as the earlier version may be referred to elsewhere, as by a quote.
 * Returns false if the message has neither.
 */
func set_message_text(message *waE2E.Message, text string) bool {
	switch {
	case message.ImageMessage != nil:
		im := proto.Clone(message.ImageMessage).(*waE2E.ImageMessage)
		im.Caption = proto.String(text)
		message.ImageMessage = im
	case message.VideoMessage != nil:
		vm := proto.Clone(message.VideoMessage).(*waE2E.VideoMessage)
		vm.Caption = proto.String(text)
		message.VideoMessage = vm
	case message.DocumentMessage != nil:
		dm := proto.Clone(message.DocumentMessage).(*waE2E.DocumentMessage)
		dm.Caption = proto.String(text)
		message.DocumentMessage = dm
	case message.ExtendedTextMessage != nil:
		etm := proto.Clone(message.ExtendedTextMessage).(*waE2E.ExtendedTextMessage)
		etm.Text = proto.String(text)
		message.ExtendedTextMessage = etm
	case message.Conversation != nil:
		message.Conversation = proto.String(text)
	default:
		return false
	}
	return true
}

/*
 * Shows that a message was edited, by its sender on any device, and keeps the new version in the
 * cache, so that a reply quotes it, and a later edit is compared with it.
 */
func (handler *Handler) show_edit(chat types.JID, isGroup bool, sender types.JID, pushName *string, timestamp time.Time, id types.MessageID, edited *waE2E.Message, text string) {
	var original time.Time
	if cached_message := handler.lookup_cached_message_by_id(id); cached_message != nil {
		original = cached_message.Timestamp
		set_message_text(&cached_message.Message, message_text(edited))
	}
	purple_display_edit(handler.account, chat.ToNonAD().String(), isGroup, sender.ToNonAD().String(), pushName, timestamp, original, escape_text(text), id)
}

/*
 * Examines the text for a request to edit a message of ours. Syntax is
 * ?edit ID text
 * Returns (isEdit, ID or needle, the new text)
 */
func parse_edit_command(text string) (bool, string, string) {
	parts := strings.SplitN(text, " ", 3)
	if len(parts) >= 1 && (parts[0] == "?edit" || parts[0] == "?e") {
		if len(parts) < 3 {
			return true, "", ""
		}
		return true, parts[1], parts[2]
	}
	return false, "", text
}

/*
 * The most recent message of ours in the chat containing the needle.
 */
func (handler *Handler) lookup_own_message_by_substring(chat types.JID, needle string) *CachedMessage {
	for i := len(handler.cachedMessages) - 1; i >= 0; i-- {
		cached_message := &handler.cachedMessages[i]
		if cached_message.Source.IsFromMe && cached_message.Chat.ToNonAD() == chat.ToNonAD() && strings.Contains(message_text(&cached_message.Message), needle) {
			return cached_message
		}
	}
	return nil
}

/*
 * The message of ours in the chat with this ID, if it can still be edited:
 * if it has a text or caption, and was sent no longer ago than WhatsApp allows.
 */
func (handler *Handler) lookup_editable_message(chat types.JID, id string) *CachedMessage {
	cached_message := handler.lookup_cached_message_by_id(id)
	if cached_message == nil || !cached_message.Source.IsFromMe || cached_message.Chat.ToNonAD() != chat.ToNonAD() {
		return nil
	}
	if time.Since(cached_message.Timestamp) > whatsmeow.EditWindow || !has_message_text(&cached_message.Message) {
		return nil
	}
	return cached_message
}

/*
 * Whether a reference to a message is an ID, as Pidgin's menu gives it, and not a word of a text:
 * 16 upper-case hexadecimal digits at least, as WhatsApp's apps and whatsmeow make them.
 */
func is_message_id(reference string) bool {
	return len(reference) >= 16 && strings.Trim(reference, "0123456789ABCDEF") == ""
}

/*
 * The message of ours in the chat with this ID, or else the most recent with this word in it. An ID
 * is not looked for in the texts: the message chosen, gone from the cache, is no other's.
 */
func (handler *Handler) lookup_own_message(chat types.JID, reference string) *CachedMessage {
	cached_message := handler.lookup_cached_message_by_id(reference)
	if cached_message != nil && cached_message.Source.IsFromMe && cached_message.Chat.ToNonAD() == chat.ToNonAD() {
		return cached_message
	}
	if is_message_id(reference) {
		return nil
	}
	return handler.lookup_own_message_by_substring(chat, reference)
}

// why an edit was not made, with the text written, the input field having been emptied already; false
func (handler *Handler) edit_refused(recipient types.JID, isGroup bool, reason string, text string) bool {
	notice := "Unable to edit: " + reason
	if text != "" {
		notice += "\nThe text was: " + text
	}
	purple_display_system_message(handler.account, recipient.ToNonAD().String(), isGroup, escape_text(notice))
	return false
}

/*
 * Edits a message of ours, found by its ID or by a word of its text.
 * Returns true on success.
 */
func (handler *Handler) send_edit(recipient types.JID, isGroup bool, reference string, text string) bool {
	fail := func(reason string) bool {
		return handler.edit_refused(recipient, isGroup, reason, text)
	}
	if reference == "" {
		return fail("usage is ?edit ID text")
	}
	cached_message := handler.lookup_own_message(recipient, reference)
	if cached_message == nil {
		return fail("no message of ours found in the cache.")
	}
	if time.Since(cached_message.Timestamp) > whatsmeow.EditWindow {
		return fail(fmt.Sprintf("a message can be edited only within %v of being sent.", whatsmeow.EditWindow))
	}
	// the message as sent, but for the text: a reply's quote and a picture stay; a medium's file
	// name, which the cache keeps as its text, is no part of it
	content := &waE2E.Message{
		ImageMessage:    cached_message.Message.ImageMessage,
		VideoMessage:    cached_message.Message.VideoMessage,
		DocumentMessage: cached_message.Message.DocumentMessage,
	}
	if content.ImageMessage == nil && content.VideoMessage == nil && content.DocumentMessage == nil {
		content.Conversation = cached_message.Message.Conversation
		content.ExtendedTextMessage = cached_message.Message.ExtendedTextMessage
	}
	if !set_message_text(content, text) {
		return fail("the message has neither a text nor a caption.")
	}
	if text == message_text(&cached_message.Message) {
		// nothing changed: nothing to send
		return true
	}
	_, err := handler.client.SendMessage(context.TODO(), recipient, handler.client.BuildEdit(recipient, cached_message.ID, content))
	if err != nil {
		return fail(err.Error())
	}
	// this device gets no echo of what it sends: shown as an edit received is
	pushName := handler.client.Store.PushName
	handler.show_edit(recipient, isGroup, *handler.client.Store.ID, &pushName, time.Now(), cached_message.ID, content, text)
	return true
}

/*
 * The text of a message of ours, if it can still be edited, for editing it in Pidgin's window.
 * Returns NULL otherwise. The caller frees it.
 */
//export gowhatsapp_go_editable_text
func gowhatsapp_go_editable_text(account *PurpleAccount, chat *C.char, id *C.char) *C.char {
	handler, ok := handlers[account]
	if !ok {
		return nil
	}
	jid, err := parseJID(C.GoString(chat))
	if err != nil {
		return nil
	}
	cached_message := handler.lookup_editable_message(jid, C.GoString(id))
	if cached_message == nil {
		return nil
	}
	return C.CString(message_text(&cached_message.Message))
}

/*
 * The ID of the message last sent, for purple's echo of it, which it writes once the sending
 * returns where the plug-in waits for WhatsApp (the "internal" echo): so marked in Pidgin's window
 * as the echo the plug-in writes itself is, to be edited or deleted. An echo written at once,
 * before WhatsApp gave the message its ID, has none.
 */
var last_sent = struct {
	sync.Mutex
	ids    map[*PurpleAccount]string
	quotes map[string]string // by the ID of the reply sent
}{ids: map[*PurpleAccount]string{}, quotes: map[string]string{}}

func (handler *Handler) note_sent(id string) {
	last_sent.Lock()
	defer last_sent.Unlock()
	last_sent.ids[handler.account] = id
}

// the same for a medium, where purple is to write the echo
func (handler *Handler) note_echo(id string) {
	setting := purple_get_string(handler.account, C.GOWHATSAPP_ECHO_OPTION, C.GOWHATSAPP_ECHO_CHOICE_ON_SUCCESS)
	if setting == C.GoString(C.GOWHATSAPP_ECHO_CHOICE_INTERNAL) {
		handler.note_sent(id)
	}
}

// The ID of the message just sent, if the sending waited for it, and is over; NULL otherwise. The caller frees it.
//
//export gowhatsapp_go_last_sent_id
func gowhatsapp_go_last_sent_id(account *PurpleAccount) *C.char {
	last_sent.Lock()
	defer last_sent.Unlock()
	id := last_sent.ids[account]
	delete(last_sent.ids, account)
	if id == "" {
		return nil
	}
	return C.CString(id)
}

/*
 * The quote a reply sent starts with (see quote_header), for the echo of it, as a reply received
 * has it: by the reply's ID, which its echo is written with, sendings finishing in any order.
 */
func note_sent_quote(id string, quote string) {
	if quote == "" {
		return
	}
	last_sent.Lock()
	defer last_sent.Unlock()
	last_sent.quotes[id] = quote
}

// The quote of the reply sent with this ID, for its echo, taken; NULL if none. The caller frees it.
//
//export gowhatsapp_go_take_sent_quote
func gowhatsapp_go_take_sent_quote(id *C.char) *C.char {
	last_sent.Lock()
	defer last_sent.Unlock()
	key := C.GoString(id)
	quote, ok := last_sent.quotes[key]
	delete(last_sent.quotes, key)
	if !ok {
		return nil
	}
	return C.CString(quote)
}
