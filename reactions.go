package main

/*
#include "constants.h"
*/
import "C"

import (
	"context"
	"fmt"
	"sort"
	"strings"
	"sync"

	"go.mau.fi/whatsmeow/types"
)

/*
 * The reactions to a message, one per member at most, as WhatsApp has them, in the order given.
 * Kept as they come while connected: WhatsApp tells of each reaction, not of all a message has.
 */
type given_reaction struct {
	sender types.JID
	emoji  string
}

type reaction_store struct {
	mutex     sync.Mutex
	reactions map[types.MessageID][]given_reaction
}

var reactions_by_account = struct {
	sync.Mutex
	stores map[*PurpleAccount]*reaction_store
}{stores: map[*PurpleAccount]*reaction_store{}}

func (handler *Handler) reaction_store() *reaction_store {
	reactions_by_account.Lock()
	defer reactions_by_account.Unlock()
	store, ok := reactions_by_account.stores[handler.account]
	if !ok {
		store = &reaction_store{reactions: map[types.MessageID][]given_reaction{}}
		reactions_by_account.stores[handler.account] = store
	}
	return store
}

func (handler *Handler) is_own(jid types.JID) bool {
	jid = jid.ToNonAD()
	store_id := handler.client.Store.ID
	return (store_id != nil && jid == store_id.ToNonAD()) || (!handler.client.Store.LID.IsEmpty() && jid == handler.client.Store.LID.ToNonAD())
}

/*
 * A member gave a reaction to a message, replacing any earlier one of theirs, or took theirs back
 * (an empty emoji). The line of reactions under the message is written anew.
 */
func (handler *Handler) note_reaction(chat types.JID, isGroup bool, sender types.JID, id types.MessageID, emoji string) {
	if handler.is_own(sender) && handler.client.Store.ID != nil {
		// ours by our anonymous id (@lid) too, from another device: one sender, by our number
		sender = *handler.client.Store.ID
	}
	store := handler.reaction_store()
	store.mutex.Lock()
	sender = sender.ToNonAD()
	kept := []given_reaction{}
	for _, r := range store.reactions[id] {
		if r.sender != sender {
			kept = append(kept, r)
		}
	}
	if emoji != "" {
		kept = append(kept, given_reaction{sender: sender, emoji: emoji})
	}
	store.reactions[id] = kept
	store.mutex.Unlock()
	handler.show_reactions(chat, isGroup, id)
}

// the emoji of our own reaction to the message, or ""
func (handler *Handler) own_reaction(id types.MessageID) string {
	store := handler.reaction_store()
	store.mutex.Lock()
	defer store.mutex.Unlock()
	for _, r := range store.reactions[id] {
		if handler.is_own(r.sender) {
			return r.emoji
		}
	}
	return ""
}

/*
 * The line of a message's reactions, for Pidgin's window: each reaction on a line of its own, as
 * emoji, count, whether ours ("1" or "0") and who gave it, separated by tabs. The emoji given first
 * goes first.
 */
func (handler *Handler) show_reactions(chat types.JID, isGroup bool, id types.MessageID) {
	store := handler.reaction_store()
	// held until the line is passed on, so that lines are passed on in the order their reactions came
	store.mutex.Lock()
	defer store.mutex.Unlock()
	type shown struct {
		emoji string
		names []string
		ours  bool
	}
	order := []string{}
	by_emoji := map[string]*shown{}
	for _, r := range store.reactions[id] {
		s, ok := by_emoji[r.emoji]
		if !ok {
			s = &shown{emoji: r.emoji}
			by_emoji[r.emoji] = s
			order = append(order, r.emoji)
		}
		if handler.is_own(r.sender) {
			s.ours = true
			s.names = append(s.names, "you")
		} else {
			s.names = append(s.names, purple_get_alias(handler.account, r.sender.String()))
		}
	}
	lines := make([]string, 0, len(order))
	for _, emoji := range order {
		s := by_emoji[emoji]
		ours := "0"
		if s.ours {
			ours = "1"
		}
		sort.Strings(s.names)
		names := strings.ReplaceAll(strings.Join(s.names, ", "), "\t", " ")
		lines = append(lines, fmt.Sprintf("%s\t%d\t%s\t%s", emoji, len(s.names), ours, names))
	}
	purple_show_reactions(handler.account, chat.ToNonAD().String(), isGroup, id, strings.Join(lines, "\n"))
}

/*
 * Examines the text for a request to react to a message. Syntax is
 * ?react ID emoji
 * Without the emoji, our reaction is taken back.
 * Returns (isReaction, ID or needle, emoji)
 */
func parse_react_command(text string) (bool, string, string) {
	parts := strings.Fields(text)
	if len(parts) >= 1 && parts[0] == "?react" {
		if len(parts) < 2 {
			return true, "", ""
		}
		if len(parts) < 3 {
			return true, parts[1], ""
		}
		return true, parts[1], parts[2]
	}
	return false, "", ""
}

/*
 * Gives our reaction to a message, found by its ID or by a word of its text, or takes ours back.
 * Returns true on success.
 */
func (handler *Handler) send_reaction(recipient types.JID, isGroup bool, reference string, emoji string) bool {
	fail := func(reason string) bool {
		purple_display_system_message(handler.account, recipient.ToNonAD().String(), isGroup, "Unable to react: "+reason)
		return false
	}
	if reference == "" {
		return fail("usage is ?react ID emoji")
	}
	cached_message := handler.lookup_cached_message_by_id(reference)
	if cached_message == nil || cached_message.Chat.ToNonAD() != recipient.ToNonAD() {
		cached_message = handler.lookup_cached_message_by_substring(recipient, reference)
	}
	if cached_message == nil {
		return fail("the message was not found in the cache.")
	}
	// keyed as whatsmeow knows the message's chat and sender
	reaction := handler.client.BuildReaction(cached_message.Source.Chat, cached_message.Source.Sender, cached_message.ID, emoji)
	_, err := handler.client.SendMessage(context.TODO(), recipient, reaction)
	if err != nil {
		return fail(err.Error())
	}
	// this device gets no echo of what it sends
	handler.note_reaction(recipient, isGroup, *handler.client.Store.ID, cached_message.ID, emoji)
	return true
}

/*
 * Our reaction to a message, for its menu in Pidgin's window: the emoji, "" if none, or NULL if
 * the message cannot be reacted to, not being in the cache. The caller frees it.
 */
//export gowhatsapp_go_own_reaction
func gowhatsapp_go_own_reaction(account *PurpleAccount, chat *C.char, id *C.char) *C.char {
	handler, ok := handlers[account]
	if !ok {
		return nil
	}
	jid, err := parseJID(C.GoString(chat))
	cached_message := handler.lookup_cached_message_by_id(C.GoString(id))
	if err != nil || cached_message == nil || cached_message.Chat.ToNonAD() != jid.ToNonAD() {
		return nil
	}
	return C.CString(handler.own_reaction(cached_message.ID))
}
