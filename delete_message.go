package main

/*
#include "constants.h"
*/
import "C"

import (
	"context"
	"strings"
	"time"

	"go.mau.fi/whatsmeow/types"
)

/*
 * Deleting messages for everyone, as tdlib-purple has it: a message deleted is struck out where it
 * stands in Pidgin's conversation window, or taken out, as set for the account; the notice of the
 * deletion follows as before. A message of ours can be deleted from its menu, or with
 * ?delete ID (or a word of it in place of its ID), and wiped from the logs or kept there as set
 * for the chat, or as chosen: ?delete ID wipe, ?delete ID keep.
 */

/*
 * Examines the text for a request to delete a message of ours. Syntax is
 * ?delete ID [wipe|keep]
 * Returns (isDeletion, ID or needle, the choice to wipe it or keep it after it, if made)
 */
func parse_delete_command(text string) (bool, string) {
	parts := strings.Fields(text)
	if len(parts) >= 1 && parts[0] == "?delete" {
		return true, strings.Join(parts[1:], " ")
	}
	return false, ""
}

// Whether a message deleted is wiped from the logs: as set for its chat, unless chosen otherwise
type wipe_choice int

const (
	wipe_as_set wipe_choice = iota
	wipe_it
	keep_it
)

// The ID or needle, and the choice made after it, if any
func parse_wipe_choice(reference string) (string, wipe_choice) {
	if needle, found := strings.CutSuffix(reference, " wipe"); found {
		return needle, wipe_it
	}
	if needle, found := strings.CutSuffix(reference, " keep"); found {
		return needle, keep_it
	}
	return reference, wipe_as_set
}

/*
 * Deletes a message of ours for everyone. Returns true on success.
 */
func (handler *Handler) send_deletion(recipient types.JID, isGroup bool, reference string) bool {
	fail := func(reason string) bool {
		purple_display_system_message(handler.account, recipient.ToNonAD().String(), isGroup, "Unable to delete: "+reason)
		return false
	}
	reference, choice := parse_wipe_choice(reference)
	if reference == "" {
		return fail("usage is ?delete ID [wipe|keep]")
	}
	cached_message := handler.lookup_cached_message_by_id(reference)
	if cached_message == nil || !cached_message.Source.IsFromMe || cached_message.Chat.ToNonAD() != recipient.ToNonAD() {
		cached_message = handler.lookup_own_message_by_substring(recipient, reference)
	}
	if cached_message == nil {
		return fail("no message of ours found in the cache.")
	}
	// taken from the cache before the send, which another deletion coming meanwhile may rearrange
	id := cached_message.ID
	sent := cached_message.Timestamp
	described := handler.describe_cached_message(id)
	note := handler.versions_note(recipient, id)
	_, err := handler.client.SendMessage(context.TODO(), recipient, handler.client.BuildRevoke(recipient, types.EmptyJID, id))
	if err != nil {
		return fail(err.Error())
	}
	// this device gets no echo of what it sends: told as a deletion received is
	if handler.show_deletion(recipient, isGroup, true, id, sent, choice) {
		described, note = "a message", ""
	}
	purple_display_text_message(handler.account, recipient.ToNonAD().String(), isGroup, true, handler.client.Store.ID.ToNonAD().String(), nil, time.Now(), escape_text("deleted "+described+".")+note, nil)
	handler.forget_cached_message(id)
	return true
}

/*
 * A message deleted for everyone is gone from the cache: it can be deleted, edited or replied to no
 * more.
 */
func (handler *Handler) forget_cached_message(id string) {
	for i := range handler.cachedMessages {
		if handler.cachedMessages[i].ID == id {
			handler.cachedMessages = append(handler.cachedMessages[:i], handler.cachedMessages[i+1:]...)
			return
		}
	}
}

/*
 * Whether a message of ours can be deleted from its menu in Pidgin's window: it must be in the cache.
 */
//export gowhatsapp_go_deletable
func gowhatsapp_go_deletable(account *PurpleAccount, chat *C.char, id *C.char) C.int {
	handler, ok := handlers[account]
	if !ok {
		return 0
	}
	jid, err := parseJID(C.GoString(chat))
	cached_message := handler.lookup_cached_message_by_id(C.GoString(id))
	if err != nil || cached_message == nil || !cached_message.Source.IsFromMe || cached_message.Chat.ToNonAD() != jid.ToNonAD() {
		return 0
	}
	return 1
}
