package main

/*
#include "bridge.h"
*/
import "C"

import (
	"context"
	"database/sql"
	"encoding/base64"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"os"
	"slices"
	"strings"
	"sync"
	"sync/atomic"
	"time"

	"go.mau.fi/whatsmeow/proto/waE2E"
	"go.mau.fi/whatsmeow/types"
	"google.golang.org/protobuf/proto"
	"google.golang.org/protobuf/reflect/protoreflect"
)

/*
 * The messages heard, kept in the plug-in's database (as the reactions are), for what is done with
 * them later: replies, reactions, edits, deletions, forwards, poll votes. Kept is only what Pidgin's
 * logs lack: the message's parts (media keys and paths, quoted context, poll options), where it
 * came from, and where in Pidgin's log its line is; its text too, until that line is known to give
 * it back as it is (see strip_logged_text), then read back from there when wanted. One row per
 * message:
 *
 *   gowhatsapp_messages(account, message_id, chat, sender, source, sent, parts, log_path, log_end,
 *                       log_edit, deleted, seq)
 *
 * source the whatsmeow MessageSource (JSON), parts the message, its text dropped once logged (protobuf, in
 * base64, as SQLite and PostgreSQL name binary columns differently), log_end where the line ends
 * in the log, log_edit whether it is an edit's notice, which has the new text, deleted whether
 * deleted, for everyone (1) or for us (2): no more to be acted on. seq orders the messages as they
 * came in, as the cache did, which a word is looked up by (see stored_in_chat): 0 for one known by
 * its log or its deletion only, or kept before the order was.
 *
 * The messages since the account came on are kept in memory too (the message cache), with their
 * text, as before; one not there is read from here.
 *
 * While the cache an earlier version wrote to a file is kept, not read in whole yet, the chats
 * cleared or deleted meanwhile are noted, its messages of them not read in, the file rewritten
 * without them notwithstanding (see store_cleared):
 *
 *   gowhatsapp_cleared(account, chat)
 */
const messages_schema = `CREATE TABLE IF NOT EXISTS gowhatsapp_messages (
	account    TEXT NOT NULL,
	message_id TEXT NOT NULL,
	chat       TEXT NOT NULL DEFAULT '',
	sender     TEXT NOT NULL DEFAULT '',
	source     TEXT NOT NULL DEFAULT '',
	sent       BIGINT NOT NULL DEFAULT 0,
	parts      TEXT NOT NULL DEFAULT '',
	log_path   TEXT NOT NULL DEFAULT '',
	log_end    BIGINT NOT NULL DEFAULT 0,
	log_edit   INTEGER NOT NULL DEFAULT 0,
	deleted    INTEGER NOT NULL DEFAULT 0,
	seq        BIGINT NOT NULL DEFAULT 0,
	PRIMARY KEY (account, message_id)
)`

const cleared_schema = `CREATE TABLE IF NOT EXISTS gowhatsapp_cleared (
	account TEXT NOT NULL,
	chat    TEXT NOT NULL,
	PRIMARY KEY (account, chat)
)`

type message_db struct {
	db       *sql.DB
	owner    string
	old_file string     // the cache an earlier version wrote, kept till read in whole (see open_message_store)
	file     sync.Mutex // its rewriting, by one chat's clearing at a time (see unfile)
	floor    sync.Mutex
	known    bool // whether the order goes on from the latest kept yet (see store_message)
}

var message_dbs = struct {
	sync.Mutex
	stores map[*PurpleAccount]*message_db
}{stores: map[*PurpleAccount]*message_db{}}

func (handler *Handler) message_db() *message_db {
	message_dbs.Lock()
	defer message_dbs.Unlock()
	return message_dbs.stores[handler.account]
}

// the account's store no longer used: logged out, or its database not to be used
func (handler *Handler) close_message_store() {
	message_dbs.Lock()
	defer message_dbs.Unlock()
	delete(message_dbs.stores, handler.account)
}

/*
 * Opens the store as the account logs in, making its table where there is none yet. The cache an
 * earlier version wrote to a file whole, as the account went offline, is read in once, and renamed.
 */
func (handler *Handler) open_message_store(db *sql.DB, old_file string) {
	for _, schema := range []string{messages_schema, cleared_schema} {
		if _, err := db.Exec(schema); err != nil {
			handler.log.Errorf("Failed to make the table of messages: %v", err)
			// nor is a database bound before, as one the account used to log in with, used any more
			handler.close_message_store()
			return
		}
	}
	// a table made before its rows had their order: given it, 0 for those in it
	if rows, err := db.Query(`SELECT seq FROM gowhatsapp_messages WHERE 1 = 0`); err == nil {
		rows.Close()
	} else if _, err := db.Exec(`ALTER TABLE gowhatsapp_messages ADD COLUMN seq BIGINT NOT NULL DEFAULT 0`); err != nil {
		handler.log.Errorf("Failed to add the order of messages to their table: %v", err)
		handler.close_message_store()
		return
	}
	store := &message_db{db: db, owner: handler.username, old_file: old_file}
	message_dbs.Lock()
	message_dbs.stores[handler.account] = store
	message_dbs.Unlock()
	// the order goes on from the latest kept, the clock set back since notwithstanding; else read
	// before a message is kept (see store_message)
	if err := store.read_floor(); err != nil {
		handler.log.Errorf("Failed to read the order of messages kept: %v", err)
	}
	if _, err := os.Stat(old_file); err == nil {
		// a file not read whole is kept, for another try
		if !handler.LoadCachedMessages(old_file) {
			return
		}
		failed := 0
		read := len(handler.cachedMessages)
		// those found by a word among the messages kept, as many as the cache holds (see
		// stored_in_chat), else in the cache, in the order of the file, as before
		by_word := stored_lookup_limit(handler) > 0
		// the chats cleared since an earlier try: not known, none of the file's messages read in
		cleared, err := handler.cleared_since()
		if err != nil {
			handler.log.Errorf("Failed to look up the chats cleared since %s was read: %v; it is kept for another try.", old_file, err)
			handler.cachedMessages = nil
			return
		}
		dropped := []int{}
		for i := range handler.cachedMessages {
			cached := &handler.cachedMessages[i]
			// in the order of the file, the same on each try, before those that came since
			seq := int64(i + 1)
			if slices.Contains(cleared, cached.Chat.ToNonAD()) {
				dropped = append(dropped, i)
				continue
			}
			// one kept since (read in by an earlier try, edited or deleted after it): the file's is older
			state, err := handler.stored_since(cached.ID)
			if err == nil && !state.whole && !state.deleted {
				err = state.take_logged_edit(cached)
			}
			switch {
			case err != nil:
				// not known whether deleted, or edited: tried again with the file, the store asked again
				// till then as it is looked up (see settled), by a word in its order among those kept,
				// as one not read in (see find_in_chat)
				handler.log.Errorf("Failed to look up message %s, or its edit: %v", cached.ID, err)
				failed++
				cached.seq, cached.pending, cached.unsure = seq, by_word, true
				continue
			case state.whole, state.deleted:
				// its place in the order the file's too, which an earlier revision's try made the time it was read in
				if _, err := store.db.Exec(`UPDATE gowhatsapp_messages SET seq = $3 WHERE account = $1 AND message_id = $2`, store.owner, cached.ID, seq); err != nil {
					handler.log.Errorf("Failed to order message %s as read in: %v", cached.ID, err)
					failed++
				}
				fresh, err := handler.stored_copy(cached.ID)
				if err != nil {
					// not to be read back: the same
					handler.log.Errorf("Failed to read message %s back from the database: %v", cached.ID, err)
					failed++
					cached.seq, cached.pending, cached.unsure = seq, by_word, true
					continue
				}
				// not looked up by a word among those kept: the store's copy (edited since, say) in the
				// cache, in its place in the file; one deleted since, or not kept whole, not
				if !by_word && fresh != nil {
					cached.Chat, cached.Sender, cached.Source, cached.Timestamp = fresh.Chat, fresh.Sender, fresh.Source, fresh.Timestamp
					proto.Reset(&cached.Message)
					proto.Merge(&cached.Message, &fresh.Message)
					continue
				}
			// with their text, as they have no line in the log known yet
			case !handler.keep_message(&cached.Message, cached.ID, cached.Chat, cached.Sender, cached.Source, cached.Timestamp, seq, true):
				failed++
				// found in the cache till read in by another try; by a word, in its order among those
				// kept, where a word is looked up among them (see find_in_chat)
				cached.seq, cached.pending = seq, by_word
				continue
			case !by_word:
				continue
			}
			// the store's copy looked up, by its ID or a word, in its order among the messages kept since
			dropped = append(dropped, i)
		}
		for i := len(dropped) - 1; i >= 0; i-- {
			handler.cachedMessages = append(handler.cachedMessages[:dropped[i]], handler.cachedMessages[dropped[i]+1:]...)
		}
		if failed > 0 {
			// the file kept, read in again next time; those read in already are not doubled
			handler.log.Errorf("Failed to read %d of the %d cached messages from %s into the database: it is kept for another try.", failed, read, old_file)
		} else if err := os.Rename(old_file, old_file+".imported"); err != nil {
			handler.log.Errorf("Failed to rename %s once read: %v", old_file, err)
		} else {
			handler.log.Infof("Read %d cached messages from %s into the database.", read, old_file)
			// nor noted any more which chats were cleared since
			if _, err := store.db.Exec(`DELETE FROM gowhatsapp_cleared WHERE account = $1`, store.owner); err != nil {
				handler.log.Errorf("Failed to forget the chats cleared since %s was read: %v", old_file, err)
			}
		}
	}
}

// The order messages came in, across restarts: the time, in nanoseconds, made to grow, past the
// latest kept too (see read_floor)
var last_seq atomic.Int64

// the order to go on from the latest kept, once, the clock set back since notwithstanding
func (store *message_db) read_floor() error {
	store.floor.Lock()
	defer store.floor.Unlock()
	if store.known {
		return nil
	}
	var top sql.NullInt64
	if err := store.db.QueryRow(`SELECT MAX(seq) FROM gowhatsapp_messages`).Scan(&top); err != nil {
		return err
	}
	if top.Valid {
		raise_seq(top.Int64)
	}
	store.known = true
	return nil
}

func raise_seq(floor int64) {
	for {
		last := last_seq.Load()
		if floor <= last || last_seq.CompareAndSwap(last, floor) {
			return
		}
	}
}

func next_seq() int64 {
	for {
		last := last_seq.Load()
		seq := time.Now().UnixNano()
		if seq <= last {
			seq = last + 1
		}
		if last_seq.CompareAndSwap(last, seq) {
			return seq
		}
	}
}

// what the store has of a message, as read at once: a deletion or an edit between two reads is not
// to be missed
type kept_state struct {
	whole, deleted bool
	edited         bool // known by the notice of its latest edit, where the log has it:
	log_path       string
	log_end        int64
}

// what the store has of a message; an error if that is not known
func (handler *Handler) stored_since(id types.MessageID) (kept_state, error) {
	store := handler.message_db()
	if store == nil {
		return kept_state{}, nil
	}
	var chat string
	var how, log_edit int
	var state kept_state
	err := store.db.QueryRow(`SELECT chat, deleted, log_path, log_end, log_edit FROM gowhatsapp_messages WHERE account = $1 AND message_id = $2`,
		store.owner, id).Scan(&chat, &how, &state.log_path, &state.log_end, &log_edit)
	if err == sql.ErrNoRows {
		return kept_state{}, nil
	} else if err != nil {
		return kept_state{}, err
	}
	state.deleted = how != not_deleted
	state.whole = chat != "" && !state.deleted
	state.edited = log_edit != 0 && state.log_path != "" && !state.deleted
	return state, nil
}

/*
 * One of the old cache file's, not to be had from the store: if edited since, by a notice the log
 * has, with the text of that, the file's being older; an error if that cannot be read now. A
 * notice gone from the log for good leaves the file's text, there being no other.
 */
func (state *kept_state) take_logged_edit(cached *CachedMessage) error {
	if !state.edited {
		return nil
	}
	text, found, err := read_log_line(state.log_path, state.log_end, true, cached.ID)
	if found {
		with_text(&cached.Message, text)
	}
	return err
}

/*
 * A message of the cache, to be acted on. One of the old cache file which the store could not be
 * asked about as the file was read may have been deleted or edited since the file was written: the
 * store is asked again. None while that is still not known, or if deleted; the store's copy, unless
 * damaged, else the file's, as edited since by a notice in the log. Without its text, if the log
 * that has it is not to be read now: to be reacted to or deleted only.
 */
func (handler *Handler) settled(cached *CachedMessage) *CachedMessage {
	if !cached.unsure {
		return cached
	}
	if handler.message_db() == nil {
		return nil
	}
	state, err := handler.stored_since(cached.ID)
	if err != nil || state.deleted {
		return nil
	}
	if state.whole {
		fresh, err := handler.stored_copy(cached.ID)
		if err == nil || fresh != nil {
			return fresh
		} else if !errors.Is(err, err_damaged) {
			return nil
		}
	}
	if state.take_logged_edit(cached) != nil {
		// known not deleted, but its text in the file older than the edit
		stale := &CachedMessage{ID: cached.ID, Chat: cached.Chat, Sender: cached.Sender, Source: cached.Source,
			Timestamp: cached.Timestamp, seq: cached.seq, unread: true}
		proto.Merge(&stale.Message, without_text(&cached.Message))
		return stale
	}
	if !state.whole {
		// known now: what comes after is made in the cache too
		cached.unsure = false
	}
	return cached
}

// the message without its text, which Pidgin's log has
func without_text(message *waE2E.Message) *waE2E.Message {
	parts := proto.Clone(message).(*waE2E.Message)
	parts.Conversation = nil
	if etm := parts.GetExtendedTextMessage(); etm != nil {
		etm.Text = nil
	}
	if image := parts.GetImageMessage(); image != nil {
		image.Caption = nil
	}
	if video := parts.GetVideoMessage(); video != nil {
		video.Caption = nil
	}
	if document := parts.GetDocumentMessage(); document != nil {
		document.Caption = nil
	}
	return parts
}

// the text put back into the message's parts, where the message has it
func with_text(parts *waE2E.Message, text string) {
	switch {
	case parts.GetExtendedTextMessage() != nil:
		parts.ExtendedTextMessage.Text = proto.String(text)
	case parts.GetImageMessage() != nil:
		parts.ImageMessage.Caption = proto.String(text)
	case parts.GetVideoMessage() != nil:
		parts.VideoMessage.Caption = proto.String(text)
	case parts.GetDocumentMessage() != nil:
		parts.DocumentMessage.Caption = proto.String(text)
	case plain_text(parts):
		parts.Conversation = proto.String(text)
		// else (a poll, a sticker, a location) no text of its own
	}
}

// whether a message is plain text, dropped from it or not: nothing in it but what goes with any
func plain_text(message *waE2E.Message) bool {
	plain := true
	message.ProtoReflect().Range(func(field protoreflect.FieldDescriptor, _ protoreflect.Value) bool {
		switch field.Name() {
		case "conversation", "messageContextInfo", "senderKeyDistributionMessage", "fastRatchetKeySenderKeyDistributionMessage":
		default:
			plain = false
		}
		return plain
	})
	return plain
}

// whether a message is all text, and that gone: dropped, the log having it, and the log deleted since
func text_lost(message *waE2E.Message) bool {
	return !text_present(message) && (message.ExtendedTextMessage != nil || plain_text(message))
}

// whether a message kept may have had its text dropped, the log having it: a medium with no caption
// may have had none
func text_dropped(message *waE2E.Message) bool {
	return text_lost(message) || !text_present(message) && (message.ImageMessage != nil ||
		message.VideoMessage != nil || message.DocumentMessage != nil)
}

/*
 * Keeps a message heard or sent, its log pointer, if already set, left as it is: with its text, until
 * its line in the log is known and gives that text back as it is (see strip_logged_text); where it
 * does not (a log of plain text, which loses the marks; no log at all; a reply, whose line has the
 * quote too), the text stays here. Whether it was kept.
 */
func (handler *Handler) store_message(message *waE2E.Message, id types.MessageID, chat types.JID, sender types.JID, source types.MessageSource, timestamp time.Time) bool {
	store := handler.message_db()
	if store == nil {
		return false
	}
	// not ordered before those kept already: as the database fails, not kept now either
	if err := store.read_floor(); err != nil {
		handler.log.Errorf("Failed to keep message %s, the order of those kept not read: %v", id, err)
		return false
	}
	return handler.keep_message(message, id, chat, sender, source, timestamp, next_seq(), false)
}

// The same; one read in from the old cache file only where the store has it by its log at most, not whole nor as deleted
func (handler *Handler) keep_message(message *waE2E.Message, id types.MessageID, chat types.JID, sender types.JID, source types.MessageSource, timestamp time.Time, seq int64, imported bool) bool {
	store := handler.message_db()
	if store == nil || message == nil {
		return false
	}
	data, err := proto.Marshal(message)
	if err != nil {
		return false
	}
	source_json, _ := json.Marshal(source)
	only_new := 0
	if imported {
		only_new = 1
	}
	// its place in the order as it first came, kept as it is kept again
	_, err = store.db.Exec(`INSERT INTO gowhatsapp_messages (account, message_id, chat, sender, source, sent, parts, seq) VALUES ($1, $2, $3, $4, $5, $6, $7, $9)
		ON CONFLICT (account, message_id) DO UPDATE SET chat = excluded.chat, sender = excluded.sender, source = excluded.source, sent = excluded.sent, parts = excluded.parts,
			seq = CASE WHEN gowhatsapp_messages.seq = 0 THEN excluded.seq ELSE gowhatsapp_messages.seq END
		WHERE gowhatsapp_messages.deleted = 0 AND ($8 = 0 OR gowhatsapp_messages.chat = '')`,
		store.owner, id, chat.String(), sender.String(), string(source_json), timestamp.Unix(), base64.StdEncoding.EncodeToString(data), only_new, seq)
	if err != nil {
		handler.log.Errorf("Failed to keep message %s: %v", id, err)
		return false
	}
	// logged already (our own echo, say): its text dropped here now, if the log gives it back
	handler.strip_logged_text(store, id)
	return true
}

/*
 * The text dropped from a message kept, Pidgin's log having it: only where the line of the log, or
 * the notice of its latest edit, gives back the very text the message has, not altered (a reply's
 * quote, a link's preview, the ID shown, Pidgin's plain-text logger dropping the marks), else kept.
 */
func (handler *Handler) strip_logged_text(store *message_db, id types.MessageID) {
	var parts, log_path string
	var log_end int64
	var log_edit int
	err := store.db.QueryRow(`SELECT parts, log_path, log_end, log_edit FROM gowhatsapp_messages WHERE account = $1 AND message_id = $2`,
		store.owner, id).Scan(&parts, &log_path, &log_end, &log_edit)
	if err != nil || parts == "" || log_path == "" {
		return
	}
	data, err := base64.StdEncoding.DecodeString(parts)
	if err != nil {
		return
	}
	var message waE2E.Message
	if proto.Unmarshal(data, &message) != nil {
		return
	}
	text := message_text(&message)
	if text == "" || logged_text(log_path, log_end, log_edit != 0, id) != text {
		return
	}
	stripped, err := proto.Marshal(without_text(&message))
	if err != nil {
		return
	}
	// not one deleted meanwhile, whose parts are gone, nor one edited meanwhile, its new text not logged yet
	store.db.Exec(`UPDATE gowhatsapp_messages SET parts = $3 WHERE account = $1 AND message_id = $2 AND deleted = 0 AND parts = $4 AND log_path = $5 AND log_end = $6 AND log_edit = $7`,
		store.owner, id, base64.StdEncoding.EncodeToString(stripped), parts, log_path, log_end, log_edit)
}

/*
 * An edit's new text kept, the message's text dropped or not: the log's notice of the edit may
 * never come (logging turned off since), and once it does, the text is dropped again (see
 * strip_logged_text). Where the log had the text before, no longer: forgotten, so that it is not
 * read back over the new one, the message still known as edited (log_edit) for the conversation
 * filled from the logs; the notice's place, when it comes, is kept instead.
 */
// called between reading a message to edit and writing it back: for tests to change it meanwhile
var store_edit_read func(id types.MessageID)

func (handler *Handler) store_edit(id types.MessageID, text string) {
	store := handler.message_db()
	if store == nil {
		return
	}
	/*
	 * read again if changed meanwhile by its logged text dropped, to what was read but for the
	 * text: the edit made on what is there now; any other change (a later edit) stands
	 */
	dropped, first, before, first_edit := "", "", "", 0
	for attempt := 0; attempt < 2; attempt++ {
		// a row with no chat has only where the log has it: never stored whole; parts "" are a text dropped
		var chat, parts, log_path string
		var log_end int64
		var log_edit int
		if store.db.QueryRow(`SELECT chat, parts, log_path, log_end, log_edit FROM gowhatsapp_messages WHERE account = $1 AND message_id = $2 AND deleted = 0`,
			store.owner, id).Scan(&chat, &parts, &log_path, &log_end, &log_edit) != nil || chat == "" {
			return
		}
		// its text as it stands, in the parts or, dropped from them, in the log: another edit kept
		// meanwhile, then logged and dropped, leaves the parts as they were, but not the text
		text_now, kept := kept_text(parts)
		if !kept && log_path != "" {
			text_now = logged_text(log_path, log_end, log_edit != 0, id)
		}
		// or the parts as first read, only where the log has it now (a reply, whose text is not dropped);
		// not over an edit kept meanwhile, though it put back the same text
		if attempt == 0 {
			first, before, first_edit = parts, text_now, log_edit
		} else if (parts != dropped && parts != first) || text_now != before || log_edit != first_edit {
			handler.log.Warnf("Edit of message %s not kept: another was kept meanwhile.", id)
			return
		}
		data, err := base64.StdEncoding.DecodeString(parts)
		if err != nil {
			return
		}
		var message waE2E.Message
		if proto.Unmarshal(data, &message) != nil {
			return
		}
		stripped, err := proto.Marshal(without_text(&message))
		if err != nil {
			return
		}
		dropped = base64.StdEncoding.EncodeToString(stripped)
		// a caption added to a medium which had none too
		with_text(&message, text)
		edited, err := proto.Marshal(&message)
		if err != nil {
			return
		}
		if store_edit_read != nil {
			store_edit_read(id)
		}
		// not over what was stored meanwhile: a deletion, another edit (logged and dropped too), or a text dropped
		result, err := store.db.Exec(`UPDATE gowhatsapp_messages SET parts = $3, log_path = '', log_end = 0, log_edit = 1
			WHERE account = $1 AND message_id = $2 AND deleted = 0 AND parts = $4 AND log_path = $5 AND log_end = $6 AND log_edit = $7`,
			store.owner, id, base64.StdEncoding.EncodeToString(edited), parts, log_path, log_end, log_edit)
		if err != nil {
			handler.log.Errorf("Failed to keep the edit of message %s: %v", id, err)
			return
		}
		if n, _ := result.RowsAffected(); n != 0 {
			return
		}
	}
	handler.log.Warnf("Edit of message %s not kept: it kept changing meanwhile.", id)
}

// how a message was deleted, as the store keeps it
const (
	not_deleted         = 0
	deleted_for_all     = 1
	deleted_for_me_only = 2
)

// a message deleted for everyone: kept as deleted, its parts gone
func (handler *Handler) store_deleted(id types.MessageID) {
	handler.store_deletion(id, deleted_for_all)
}

/*
 * Kept even for a message not kept (logged before the store was), its parts gone; deleted for us
 * stays so, a later deletion for everyone (by its sender) not making it be struck out again.
 */
func (handler *Handler) store_deletion(id types.MessageID, how int) {
	if store := handler.message_db(); store != nil {
		store.db.Exec(`INSERT INTO gowhatsapp_messages (account, message_id, deleted) VALUES ($1, $2, $3)
			ON CONFLICT (account, message_id) DO UPDATE SET parts = '',
			deleted = CASE WHEN gowhatsapp_messages.deleted = $4 THEN gowhatsapp_messages.deleted ELSE excluded.deleted END`,
			store.owner, id, how, deleted_for_me_only)
	}
}

/*
 * Whether the store can be asked about messages, the account logged in and its database open: the
 * conversation is not filled from the logs further while not, as what was deleted would not be known.
 */
//export gowhatsapp_go_store_ready
func gowhatsapp_go_store_ready(account *PurpleAccount) C.int {
	if handler, ok := handlers[account]; ok && handler.message_db() != nil {
		return 1
	}
	return 0
}

/*
 * Whether a message was deleted, as the conversation filled from the logs shows it again: 1 for
 * everyone (struck out, or taken out), 2 for us only (taken out), 0 if not, or not known.
 */
//export gowhatsapp_go_message_deleted
func gowhatsapp_go_message_deleted(account *PurpleAccount, id *C.char) C.int {
	handler, ok := handlers[account]
	if !ok {
		return not_deleted
	}
	return C.int(handler.stored_deletion(C.GoString(id)))
}

// how the store has a message deleted: not_deleted also if not known
func (handler *Handler) stored_deletion(id types.MessageID) int {
	store := handler.message_db()
	if store == nil {
		return not_deleted
	}
	deleted := not_deleted
	store.db.QueryRow(`SELECT deleted FROM gowhatsapp_messages WHERE account = $1 AND message_id = $2`, store.owner, id).Scan(&deleted)
	return deleted
}

// a chat cleared or deleted, by each address it is known by: its messages are gone
func (handler *Handler) store_cleared(chats ...types.JID) {
	store := handler.message_db()
	if store == nil {
		return
	}
	// kept unless known to be gone: one not to be looked at now may be read in later
	_, err := os.Stat(store.old_file)
	filed := store.old_file != "" && !os.IsNotExist(err)
	if err := store.forget_chats(chats, filed); err != nil {
		// the old cache file left as it is too, its messages read in yet or not
		handler.log.Errorf("Failed to forget the messages of %v: %v", chats, err)
		return
	}
	// nor read in again from the old cache file, kept for another try: noted as cleared, which
	// the file's rewriting failing notwithstanding keeps them out, and taken out of it
	if filed {
		if err := store.unfile(chats); err != nil {
			handler.log.Errorf("Failed to take the messages of %v out of %s: %v", chats, store.old_file, err)
		}
	}
}

// the messages of a chat's addresses forgotten; with the old cache file kept, each noted as cleared: all at once
func (store *message_db) forget_chats(chats []types.JID, filed bool) error {
	tx, err := store.db.Begin()
	if err != nil {
		return err
	}
	defer tx.Rollback()
	for _, jid := range chats {
		chat := jid.ToNonAD().String()
		if _, err := tx.Exec(`DELETE FROM gowhatsapp_messages WHERE account = $1 AND chat = $2`, store.owner, chat); err != nil {
			return err
		}
		if filed {
			if _, err := tx.Exec(`INSERT INTO gowhatsapp_cleared (account, chat) VALUES ($1, $2) ON CONFLICT (account, chat) DO NOTHING`, store.owner, chat); err != nil {
				return err
			}
		}
	}
	return tx.Commit()
}

// the chats cleared while the old cache file was kept
func (handler *Handler) cleared_since() ([]types.JID, error) {
	store := handler.message_db()
	if store == nil {
		return nil, nil
	}
	rows, err := store.db.Query(`SELECT chat FROM gowhatsapp_cleared WHERE account = $1`, store.owner)
	if err != nil {
		return nil, err
	}
	defer rows.Close()
	cleared := []types.JID{}
	for rows.Next() {
		var chat string
		if err := rows.Scan(&chat); err != nil {
			return nil, err
		}
		if jid, err := types.ParseJID(chat); err == nil {
			cleared = append(cleared, jid.ToNonAD())
		}
	}
	return cleared, rows.Err()
}

// the old cache file, kept for another try, without the messages of the chats cleared
func (store *message_db) unfile(chats []types.JID) error {
	if store.old_file == "" {
		return nil
	}
	store.file.Lock()
	defer store.file.Unlock()
	data, err := os.ReadFile(store.old_file)
	if os.IsNotExist(err) {
		return nil
	} else if err != nil {
		return err
	}
	var cached []CachedMessage
	if err := json.Unmarshal(data, &cached); err != nil {
		return err
	}
	kept := []*CachedMessage{}
	for i := range cached {
		if !slices.ContainsFunc(chats, func(chat types.JID) bool { return chat.ToNonAD() == cached[i].Chat.ToNonAD() }) {
			kept = append(kept, &cached[i])
		}
	}
	if len(kept) == len(cached) {
		return nil
	}
	if data, err = json.Marshal(kept); err != nil {
		return err
	}
	// written whole before it takes the file's place: a file cut short is not read at all
	if err := os.WriteFile(store.old_file+".new", data, 0600); err != nil {
		return err
	}
	return os.Rename(store.old_file+".new", store.old_file)
}

/*
 * The addresses a chat with a person is known by: its phone number's and its LID, either of which a
 * message may have been kept by, as the one was known for the other or not yet when it came.
 */
func (handler *Handler) chat_addresses(chats ...types.JID) []types.JID {
	aliases := []types.JID{}
	add := func(jid types.JID) {
		jid = jid.ToNonAD()
		if jid.IsEmpty() || slices.Contains(aliases, jid) {
			return
		}
		aliases = append(aliases, jid)
	}
	for _, chat := range chats {
		add(chat)
		if handler.client == nil || handler.client.Store == nil || handler.client.Store.LIDs == nil {
			continue
		}
		switch chat.Server {
		case types.DefaultUserServer:
			if lid, err := handler.client.Store.LIDs.GetLIDForPN(context.TODO(), chat.ToNonAD()); err == nil {
				add(lid)
			}
		case types.HiddenUserServer:
			if pn, err := handler.client.Store.LIDs.GetPNForLID(context.TODO(), chat.ToNonAD()); err == nil {
				add(pn)
			}
		}
	}
	return aliases
}

/*
 * Where a message's line is in Pidgin's log: told by the C part as the line is written, the end of
 * the log file then where the line ends; an edit's notice, with the new text, takes the place of
 * the line before it.
 */
//export gowhatsapp_go_message_logged
func gowhatsapp_go_message_logged(account *PurpleAccount, id *C.char, path *C.char, end C.long, edit C.int) {
	handler, ok := handlers[account]
	if !ok {
		return
	}
	handler.store_logged(C.GoString(id), C.GoString(path), int64(end), edit != 0)
}

/*
 * The same, kept, unless it is older than what is kept: the line of a message whose edit is kept
 * already, or, for a message kept whole, the notice of an edit other than the text kept (told
 * late, after the next edit was kept), which a text kept empty (a caption taken away) would give
 * way to, as the log is read where the text kept is empty.
 */
func (handler *Handler) store_logged(id types.MessageID, path string, end int64, edit bool) {
	store := handler.message_db()
	if store == nil {
		return
	}
	edit_flag := 0
	if edit {
		edit_flag = 1
	}
	var chat, parts, log_path string
	var log_end int64
	var log_edit int
	err := store.db.QueryRow(`SELECT chat, parts, log_path, log_end, log_edit FROM gowhatsapp_messages WHERE account = $1 AND message_id = $2`,
		store.owner, id).Scan(&chat, &parts, &log_path, &log_end, &log_edit)
	switch {
	case err == sql.ErrNoRows:
		_, err = store.db.Exec(`INSERT INTO gowhatsapp_messages (account, message_id, log_path, log_end, log_edit) VALUES ($1, $2, $3, $4, $5)
			ON CONFLICT (account, message_id) DO NOTHING`,
			store.owner, id, path, end, edit_flag)
	case err == nil:
		if !edit && log_edit != 0 {
			return
		}
		if !edit && chat != "" && !text_as_logged(parts, log_path, log_end, path, end, id) {
			return
		}
		if edit && chat != "" {
			if text, ok := kept_text(parts); !ok || logged_text(path, end, true, id) != text {
				return
			}
		}
		// not over what was kept meanwhile
		_, err = store.db.Exec(`UPDATE gowhatsapp_messages SET log_path = $3, log_end = $4, log_edit = $5 WHERE account = $1 AND message_id = $2 AND parts = $6 AND log_edit = $7`,
			store.owner, id, path, end, edit_flag, parts, log_edit)
	}
	if err != nil {
		handler.log.Errorf("Failed to keep where message %s is logged: %v", id, err)
		return
	}
	handler.strip_logged_text(store, id)
}

/*
 * Whether a message kept without its text, which is read from the log, has it in the line given
 * now: the phone may have told it again, a medium by what it is ("[Sent an image.]"), which is no
 * caption. As the line known before has it; that gone, a text's is taken, there being no other.
 */
func text_as_logged(parts string, known_path string, known_end int64, path string, end int64, id types.MessageID) bool {
	var message waE2E.Message
	if data, err := base64.StdEncoding.DecodeString(parts); err != nil || proto.Unmarshal(data, &message) != nil || !text_dropped(&message) {
		return true // its text is not read from the log
	}
	text, found := read_logged(path, end, false, id)
	if !found {
		return false
	}
	if known_path == "" {
		// nothing was dropped: a medium with no caption
		return text == "" || text_lost(&message)
	}
	known, found, err := read_log_line(known_path, known_end, false, id)
	if err != nil {
		return false
	}
	return found && text == known || !found && text_lost(&message)
}

/*
 * The text of a message's parts, and whether they have it: an empty caption is one, a text
 * dropped (as the log has it) or never there is not
 */
func kept_text(parts string) (string, bool) {
	data, err := base64.StdEncoding.DecodeString(parts)
	if err != nil {
		return "", false
	}
	var message waE2E.Message
	if proto.Unmarshal(data, &message) != nil {
		return "", false
	}
	return message_text(&message), text_present(&message)
}

// whether the text message_text gives is in the message, if empty
func text_present(message *waE2E.Message) bool {
	switch {
	case message.ImageMessage != nil:
		return message.ImageMessage.Caption != nil
	case message.VideoMessage != nil:
		return message.VideoMessage.Caption != nil
	case message.DocumentMessage != nil:
		return message.DocumentMessage.Caption != nil
	case message.ExtendedTextMessage != nil:
		return message.ExtendedTextMessage.Text != nil
	}
	return message.Conversation != nil
}

const log_marker_start = "<!--gowhatsapp-message "
const edit_marker_start = "<!--gowhatsapp-edit "
const text_marker = "<!--gowhatsapp-text-->"
const log_header_end = "</b></span> "

/*
 * The text of a message, as Pidgin's log has its line (or its latest edit's notice), in WhatsApp's
 * marks: "" if the log has it no more.
 */
func logged_text(path string, end int64, edit bool, id string) string {
	text, _ := read_logged(path, end, edit, id)
	return text
}

// the same, and whether the log has the line at all
func read_logged(path string, end int64, edit bool, id string) (string, bool) {
	text, found, _ := read_log_line(path, end, edit, id)
	return text, found
}

// the same, and an error if the log is there, but cannot be read
func read_log_line(path string, end int64, edit bool, id string) (string, bool, error) {
	file, err := os.Open(path)
	if os.IsNotExist(err) {
		return "", false, nil
	} else if err != nil {
		return "", false, err
	}
	defer file.Close()
	const most = 256 * 1024 // no line is longer
	start := end - most
	if start < 0 {
		start = 0
	}
	buffer := make([]byte, end-start)
	if _, err := file.ReadAt(buffer, start); err != nil && err != io.EOF {
		return "", false, err
	}
	content := strings.TrimRight(string(buffer), "\r\n")
	line := content[strings.LastIndex(content, "\n")+1:]
	var html string
	if edit {
		from := strings.Index(line, text_marker)
		to := strings.Index(line, edit_marker_start+id+"-->")
		if from < 0 || to < from {
			return "", false, nil
		}
		html = line[from+len(text_marker) : to]
	} else {
		to := strings.Index(line, log_marker_start+id+"-->")
		if to < 0 {
			return "", false, nil
		}
		html = line[:to]
		// a medium's caption follows its link
		if link := strings.LastIndex(html, "</a>"); link >= 0 && strings.Contains(html, "href=\"whatsmeow://") {
			html = strings.TrimPrefix(strings.TrimPrefix(html[link+len("</a>"):], "<br>"), "<br/>")
		} else if header := strings.Index(html, log_header_end); header >= 0 {
			html = html[header+len(log_header_end):]
		}
	}
	text, _, _ := decompose_html(html)
	return text, true, nil
}

/*
 * The text of a message as last edited, from its edit's notice in the log, or as kept where no
 * notice was logged (yet), for the conversation filled from the logs to show the edit where the
 * message is (NULL if not edited, or not known), as the notice has it. The caller frees it.
 */
//export gowhatsapp_go_edited_text
func gowhatsapp_go_edited_text(account *PurpleAccount, id *C.char) *C.char {
	handler, ok := handlers[account]
	if !ok {
		return nil
	}
	// "" for a caption taken away by the edit
	text, known := handler.edited_text(C.GoString(id))
	if !known {
		return nil
	}
	return C.CString(escape_text(text))
}

// the text as last edited, in WhatsApp's marks: "" if not edited, or not known
func (handler *Handler) edited_text(id types.MessageID) (string, bool) {
	store := handler.message_db()
	if store == nil {
		return "", false
	}
	var parts, log_path string
	var log_end int64
	var log_edit int
	// none of a message deleted since
	if store.db.QueryRow(`SELECT parts, log_path, log_end, log_edit FROM gowhatsapp_messages WHERE account = $1 AND message_id = $2 AND deleted = 0`,
		store.owner, id).Scan(&parts, &log_path, &log_end, &log_edit) != nil || log_edit == 0 {
		return "", false
	}
	data, err := base64.StdEncoding.DecodeString(parts)
	if err != nil {
		return "", false
	}
	var message waE2E.Message
	if proto.Unmarshal(data, &message) != nil {
		return "", false
	}
	// the text kept, unless dropped as the log has it: newer than a notice logged of an older edit
	if text := message_text(&message); text != "" || log_path == "" {
		return text, true
	}
	return read_logged(log_path, log_end, true, id)
}

// a message not in memory, from the store: with its text from the log, or marked unread while that is
// not to be read; nil if not kept, or deleted
func (handler *Handler) stored_message(id string) *CachedMessage {
	cached, _ := handler.stored_copy(id)
	return cached
}

// a row whose message is not to be had from it, ever
var err_damaged = errors.New("damaged")

// the same; nil and no error if not kept, or deleted; an error if it could not be read, with the
// message if only its text in the log could not
func (handler *Handler) stored_copy(id string) (*CachedMessage, error) {
	store := handler.message_db()
	if store == nil || id == "" {
		return nil, nil
	}
	var chat, sender, source, parts, log_path string
	var sent, log_end, seq int64
	var log_edit, deleted int
	err := store.db.QueryRow(`SELECT chat, sender, source, sent, parts, log_path, log_end, log_edit, deleted, seq FROM gowhatsapp_messages WHERE account = $1 AND message_id = $2`,
		store.owner, id).Scan(&chat, &sender, &source, &sent, &parts, &log_path, &log_end, &log_edit, &deleted, &seq)
	// a row with no chat has only where the log has it: never stored whole
	if err == sql.ErrNoRows || err == nil && (deleted != 0 || chat == "") {
		return nil, nil
	}
	if err != nil {
		return nil, err
	}
	data, err := base64.StdEncoding.DecodeString(parts)
	if err != nil {
		return nil, fmt.Errorf("%w: %v", err_damaged, err)
	}
	cached := &CachedMessage{ID: id, Timestamp: time.Unix(sent, 0), seq: seq}
	if err := proto.Unmarshal(data, &cached.Message); err != nil {
		return nil, fmt.Errorf("%w: %v", err_damaged, err)
	}
	cached.Chat, _ = types.ParseJID(chat)
	cached.Sender, _ = types.ParseJID(sender)
	json.Unmarshal([]byte(source), &cached.Source)
	// its text as kept (newer than a notice logged of an older edit), else (dropped, the log
	// having it) from the log; an edit's from its notice
	if log_path != "" && text_dropped(&cached.Message) {
		text, _, err := read_log_line(log_path, log_end, log_edit != 0, id)
		if err != nil {
			cached.unread = true
			return cached, err
		}
		if text != "" {
			with_text(&cached.Message, text)
		}
	}
	return cached, nil
}

/*
 * The newest of a chat's messages kept, as many as the cache holds, which one is looked for by a
 * word in: found newest first, by the order they came in, as in the cache, which its file, read
 * back at login, kept before the store took its place (see open_message_store); those kept before
 * that order was, by the time they were sent, after them. NULL if none of them is.
 */
func (handler *Handler) stored_in_chat(chat types.JID, found func(*CachedMessage) bool) *CachedMessage {
	store := handler.message_db()
	limit := stored_lookup_limit(handler)
	if store == nil || limit <= 0 {
		return nil
	}
	rows, err := store.db.Query(`SELECT message_id FROM gowhatsapp_messages WHERE account = $1 AND chat = $2 AND deleted = 0 ORDER BY seq DESC, sent DESC LIMIT $3`,
		store.owner, chat.ToNonAD().String(), limit)
	if err != nil {
		handler.log.Errorf("Failed to look up the messages kept of %s: %v", chat, err)
		return nil
	}
	ids := []string{}
	for rows.Next() {
		var id string
		if rows.Scan(&id) == nil {
			ids = append(ids, id)
		}
	}
	rows.Close()
	for _, id := range ids {
		if cached := handler.stored_message(id); cached != nil && found(cached) {
			return cached
		}
	}
	return nil
}

/*
 * Done on another device (the phone): a message deleted for us, a chat cleared or deleted. Taken
 * out of the conversation, or the conversation emptied or closed, with a notice in its log; the
 * store forgets them. Actions replayed by a full sync, as when linking, are of the past: let be.
 */
func (handler *Handler) handle_delete_for_me(chat types.JID, id types.MessageID) {
	// deleted for everyone already, here or elsewhere: the phone then deletes its own copy too,
	// which is no news, and is not to take out one kept struck out here
	if handler.stored_deletion(id) == deleted_for_all {
		handler.log.Infof("Message %s, deleted for everyone already, was deleted on another device too.", id)
		return
	}
	handler.forget_cached_message(id)
	handler.store_deletion(id, deleted_for_me_only)
	purple_chat_action(handler.account, handler.lidToPn(chat, "deleted for me").ToNonAD(), id, C.gowhatsapp_chat_action_delete_for_me)
}

func (handler *Handler) handle_clear_chat(given types.JID, deleted bool) {
	chat := handler.lidToPn(given, "cleared").ToNonAD()
	// forgotten by any of its JIDs, kept and in memory (under a LID, its phone number not known then)
	aliases := handler.chat_addresses(given, chat)
	handler.store_cleared(aliases...)
	handler.cacheMutex.Lock()
	for i := len(handler.cachedMessages) - 1; i >= 0; i-- {
		if slices.Contains(aliases, handler.cachedMessages[i].Chat.ToNonAD()) {
			handler.cachedMessages = append(handler.cachedMessages[:i], handler.cachedMessages[i+1:]...)
		}
	}
	handler.cacheMutex.Unlock()
	var action C.int = C.gowhatsapp_chat_action_clear
	if deleted {
		action = C.gowhatsapp_chat_action_delete
	}
	handler.history_clearing(given, chat, func() { purple_chat_action(handler.account, chat, "", action) })
}

func purple_chat_action(account *PurpleAccount, chat types.JID, id string, action C.int) {
	cmessage := C.struct_gowhatsapp_message{
		account:   account,
		msgtype:   C.char(C.gowhatsapp_message_type_chat_action),
		subtype:   C.char(action),
		remoteJid: C.CString(chat.String()),
		messageId: C.CString(id),
		isGroup:   bool_to_Cchar(chat.Server == types.GroupServer),
	}
	C.gowhatsapp_process_message_bridge(cmessage)
}
