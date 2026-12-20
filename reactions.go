package main

/*
#include "constants.h"
*/
import "C"

import (
	"context"
	"database/sql"
	"encoding/json"
	"fmt"
	"os"
	"sort"
	"strings"
	"sync"
	"time"

	"go.mau.fi/whatsmeow/types"
)

/*
 * The reactions to a message, one per member at most, as WhatsApp has them, in the order given.
 * Kept as they come, all of them, in the plug-in's database (the one whatsmeow keeps its store in,
 * SQLite or PostgreSQL), each written as it comes: WhatsApp tells of each reaction once, as a
 * message, and keeps none to be asked for later. One row per member's reaction to a message:
 *
 *   gowhatsapp_reactions(account, message_id, sender, emoji, given)
 *
 * account the account's username (accounts may share the database), given when it was heard, in
 * nanoseconds, for the order the line shows them in.
 */
type given_reaction struct {
	sender types.JID
	emoji  string
}

type reaction_store struct {
	mutex     sync.Mutex
	reactions map[types.MessageID][]given_reaction
	db        *sql.DB // where they are kept, nil until the account logs in
	owner     string  // the account's username, in the rows
}

const reactions_schema = `CREATE TABLE IF NOT EXISTS gowhatsapp_reactions (
	account    TEXT NOT NULL,
	message_id TEXT NOT NULL,
	sender     TEXT NOT NULL,
	emoji      TEXT NOT NULL,
	given      BIGINT NOT NULL,
	PRIMARY KEY (account, message_id, sender)
)`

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
	handler.record_reaction(sender, id, emoji)
	handler.show_reactions(chat, isGroup, id)
}

/*
 * Keeps a member's reaction to a message, replacing any earlier one of theirs, or takes theirs
 * back (an empty emoji), without showing it: for reactions that come in a batch, as with history.
 */
func (handler *Handler) record_reaction(sender types.JID, id types.MessageID, emoji string) {
	if handler.is_own(sender) && handler.client.Store.ID != nil {
		// ours by our anonymous id (@lid) too, from another device: one sender, by our number
		sender = *handler.client.Store.ID
	}
	store := handler.reaction_store()
	store.mutex.Lock()
	sender = sender.ToNonAD()
	own := handler.is_own(sender)
	kept := []given_reaction{}
	for _, r := range store.reactions[id] {
		// ours under either of our ids (one kept before our LID was known, say) replaced alike
		if r.sender != sender && !(own && handler.is_own(r.sender)) {
			kept = append(kept, r)
		}
	}
	if emoji != "" {
		kept = append(kept, given_reaction{sender: sender, emoji: emoji})
	}
	if len(kept) > 0 {
		store.reactions[id] = kept
	} else {
		delete(store.reactions, id)
	}
	if store.db != nil {
		var err error
		if lid := handler.client.Store.LID; own && !lid.IsEmpty() {
			store.db.Exec(`DELETE FROM gowhatsapp_reactions WHERE account = $1 AND message_id = $2 AND sender = $3`, store.owner, id, lid.ToNonAD().String())
		}
		if emoji == "" {
			_, err = store.db.Exec(`DELETE FROM gowhatsapp_reactions WHERE account = $1 AND message_id = $2 AND sender = $3`, store.owner, id, sender.String())
		} else {
			_, err = store.db.Exec(`INSERT INTO gowhatsapp_reactions (account, message_id, sender, emoji, given) VALUES ($1, $2, $3, $4, $5)
				ON CONFLICT (account, message_id, sender) DO UPDATE SET emoji = excluded.emoji, given = excluded.given`,
				store.owner, id, sender.String(), emoji, time.Now().UnixNano())
		}
		if err != nil {
			handler.log.Errorf("Failed to keep the reaction to %s: %v", id, err)
		}
	}
	store.mutex.Unlock()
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
 * goes first. The store is locked by the caller.
 */
func (handler *Handler) reactions_text(store *reaction_store, id types.MessageID) string {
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
		// no field splitting the line (a tab) or the lines (a newline), in a name or a reaction,
		// which is any text a sender chose
		names := line_field(strings.Join(s.names, ", "))
		lines = append(lines, fmt.Sprintf("%s\t%d\t%s\t%s", line_field(emoji), len(s.names), ours, names))
	}
	return strings.Join(lines, "\n")
}

var line_field_replacer = strings.NewReplacer("\t", " ", "\n", " ", "\r", " ")

func line_field(text string) string {
	return line_field_replacer.Replace(text)
}

// Writes the line of a message's reactions under it anew
func (handler *Handler) show_reactions(chat types.JID, isGroup bool, id types.MessageID) {
	store := handler.reaction_store()
	// held until the line is passed on, so that lines are passed on in the order their reactions came
	store.mutex.Lock()
	defer store.mutex.Unlock()
	purple_show_reactions(handler.account, chat.ToNonAD().String(), isGroup, id, handler.reactions_text(store, id))
}

// as an earlier version wrote them to a file, read once into the database
type saved_reaction struct {
	Sender types.JID
	Emoji  string
}

// the reactions an earlier version wrote to a file, into the database in one transaction
func import_reactions(db *sql.DB, owner string, saved map[types.MessageID][]saved_reaction) error {
	tx, err := db.Begin()
	if err != nil {
		return err
	}
	given := time.Now().UnixNano()
	for id, reactions := range saved {
		for _, r := range reactions {
			given++
			if _, err := tx.Exec(`INSERT INTO gowhatsapp_reactions (account, message_id, sender, emoji, given) VALUES ($1, $2, $3, $4, $5)
				ON CONFLICT (account, message_id, sender) DO NOTHING`, owner, id, r.Sender.String(), r.Emoji, given); err != nil {
				tx.Rollback()
				return err
			}
		}
	}
	return tx.Commit()
}

/*
 * Reads the reactions kept in the database, making its table where there is none yet, those come
 * since kept over them. A file of them an earlier version wrote is read in first, and renamed.
 */
func (handler *Handler) load_reactions(db *sql.DB, old_file string) {
	if _, err := db.Exec(reactions_schema); err != nil {
		handler.log.Errorf("Failed to make the table of reactions: %v", err)
		return
	}
	store := handler.reaction_store()
	store.mutex.Lock()
	store.db = db
	store.owner = handler.username
	store.mutex.Unlock()
	if data, err := os.ReadFile(old_file); err == nil {
		saved := map[types.MessageID][]saved_reaction{}
		if err := json.Unmarshal(data, &saved); err == nil {
			// whole or not at all, the file kept for another try if not
			if err := import_reactions(db, handler.username, saved); err != nil {
				handler.log.Errorf("Failed to read the reactions from %s, kept for another try: %v", old_file, err)
			} else if err := os.Rename(old_file, old_file+".imported"); err != nil {
				// not read in again, over reactions taken back since
				handler.log.Errorf("Failed to rename %s once read: %v", old_file, err)
				if err := os.Remove(old_file); err != nil {
					handler.log.Errorf("Failed to remove %s once read, which will be read again: %v", old_file, err)
				}
			} else {
				handler.log.Infof("Read the reactions to %d messages from %s into the database.", len(saved), old_file)
			}
		}
	}
	rows, err := db.Query(`SELECT message_id, sender, emoji FROM gowhatsapp_reactions WHERE account = $1 ORDER BY given`, handler.username)
	if err != nil {
		handler.log.Errorf("Failed to read the reactions: %v", err)
		return
	}
	defer rows.Close()
	store.mutex.Lock()
	defer store.mutex.Unlock()
	loaded := map[types.MessageID][]given_reaction{}
	for rows.Next() {
		var id, sender, emoji string
		if rows.Scan(&id, &sender, &emoji) != nil {
			continue
		}
		jid, err := types.ParseJID(sender)
		if err != nil {
			continue
		}
		loaded[id] = append(loaded[id], given_reaction{sender: jid, emoji: emoji})
	}
	if err := rows.Err(); err != nil {
		// not taken for all of them: read again next time
		handler.log.Errorf("Failed to read all the reactions: %v", err)
		return
	}
	for id, reactions := range loaded {
		if _, known := store.reactions[id]; !known {
			store.reactions[id] = reactions
		}
	}
	handler.log.Infof("Loaded the reactions to %d messages.", len(loaded))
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
		// the reaction is the rest of the line, as typed: WhatsApp takes any text, words too
		rest := strings.TrimLeft(strings.TrimPrefix(strings.TrimLeft(text, " \t"), "?react"), " \t")
		rest = strings.TrimLeft(strings.TrimPrefix(rest, parts[1]), " \t")
		return true, parts[1], strings.TrimRight(rest, " \t\r\n")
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
	chat, sender := cached_message.Source.Chat, cached_message.Source.Sender
	if chat.IsEmpty() {
		// cached before the message's source was kept
		chat, sender = cached_message.Chat, cached_message.Sender
	}
	reaction := handler.client.BuildReaction(chat, sender, cached_message.ID, emoji)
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

/*
 * The line of a message's reactions, as for show_reactions, for a message written from the logs:
 * NULL if it has none. The caller frees it.
 */
//export gowhatsapp_go_reactions_text
func gowhatsapp_go_reactions_text(account *PurpleAccount, id *C.char) *C.char {
	handler, ok := handlers[account]
	if !ok {
		return nil
	}
	store := handler.reaction_store()
	store.mutex.Lock()
	defer store.mutex.Unlock()
	text := handler.reactions_text(store, types.MessageID(C.GoString(id)))
	if text == "" {
		return nil
	}
	return C.CString(text)
}
