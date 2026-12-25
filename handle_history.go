package main

/*
#include "constants.h"
#include "bridge.h"
*/
import "C"

import (
	"context"
	"fmt"
	"slices"
	"sort"
	"strconv"
	"strings"
	"sync"
	"sync/atomic"
	"time"

	"go.mau.fi/whatsmeow/proto/waE2E"
	"go.mau.fi/whatsmeow/proto/waHistorySync"
	"go.mau.fi/whatsmeow/types"
	"go.mau.fi/whatsmeow/types/events"
)

/*
 * The chats whose history was asked for past their logs: the answer goes into a log of its own,
 * not into the conversation (see gowhatsapp_pidgin_history_logged); with when the logs start, and
 * how many times the phone was asked again.
 */
var history_to_log sync.Map

type history_past_logs struct {
	logs_start time.Time // zero if not known
	start_ids  string    // the IDs of the messages logged in that second, a space before and after each
	start_sure bool      // whether they are all of them: a line there may have no ID
	anchor     time.Time // the oldest the phone was asked before, zero if the newest it knows
	rounds     int
	count      int
	cleared    bool   // the chat cleared since: the answer is dropped
	token      uint64 // the request's own, which a request made since has another of
	target     string // the conversation asking, as Pidgin names it, which the answer goes to
}

// compared as a whole as a request fails (sync.Map's CompareAndDelete), which panics with a map, a slice or a function in it
var _ map[history_past_logs]struct{}

var history_tokens atomic.Uint64

/*
 * The logs reach further back than their messages with IDs (written before the plug-in wrote
 * them): what the phone tells from the logs' start on, they have, without an ID; asked again
 * before the oldest message of such an answer, the phone gets past them, so many times at most.
 */
const history_rounds_max = 20
const history_round_count = 50

/*
 * Asks the phone for the messages before the oldest of Pidgin's logs: the anchor is that message,
 * its ID, whether ours and when, as the logs have it; with no ID, as request_history does. With
 * when the logs start, and the IDs of the messages logged in that second, spaces between them
 * (NULL if one there has none).
 */
//export gowhatsapp_go_request_history_before
func gowhatsapp_go_request_history_before(account *PurpleAccount, chat *C.char, id *C.char, from_me C.int, timestamp C.long, logs_start C.long, start_ids *C.char, count C.int) C.ulonglong {
	handler, ok := handlers[account]
	if !ok || handler.client.Store.ID == nil {
		return 0
	}
	chatJid := C.GoString(chat)
	jid, err := parseJID(chatJid)
	if err != nil {
		return 0
	}
	past := history_past_logs{count: int(count), anchor: time.Unix(int64(timestamp), 0), token: history_tokens.Add(1), target: chatJid}
	if C.GoString(id) == "" {
		past.anchor = time.Time{}
	}
	if logs_start > 0 {
		past.logs_start = time.Unix(int64(logs_start), 0)
		if start_ids != nil {
			past.start_ids = " " + C.GoString(start_ids) + " "
			past.start_sure = true
		}
	}
	// kept under the phone number, as the answer is looked for (and under the other, see handle_history_sync)
	history_to_log.Store(account_chat(account, handler.lidToPn(jid, "history request")), past)
	anchor := C.GoString(id)
	if anchor == "" {
		// the logs have no message with an ID: before the newest the cache knows, or now
		delete(handler.historyRequests, chatJid)
		handler.request_history_for(chatJid, int(count), past.token)
		return C.ulonglong(past.token)
	}
	info := types.MessageInfo{
		MessageSource: types.MessageSource{
			Chat:     jid,
			IsGroup:  jid.Server == types.GroupServer,
			IsFromMe: from_me != 0,
		},
		ID:        anchor,
		Timestamp: time.Unix(int64(timestamp), 0),
	}
	handler.request_history_before(&info, int(count), past.token)
	// for the conversation to know a failure of this request from one of a request before
	return C.ulonglong(past.token)
}

// the phone asked for the messages before the one given, its answer to be logged
func (handler *Handler) request_history_before(info *types.MessageInfo, count int, token uint64) {
	handler.log.Infof("Requesting history for %s before message %s of %s, past the logs.", info.Chat, info.ID, info.Timestamp)
	request := handler.client.BuildHistorySyncRequest(info, count)
	go func() {
		if _, err := handler.client.SendPeerMessage(context.Background(), request); err != nil {
			handler.log.Warnf("Unable to request history for %s: %v", info.Chat, err)
			handler.history_request_failed(info.Chat, info.IsGroup, token)
		}
	}()
}

/*
 * The phone could not be asked for what came before the logs: the conversation waiting for the
 * answer's end is told so, and may ask again (an end with no text is an answer with no more).
 */
func (handler *Handler) history_request_failed(given types.JID, isGroup bool, token uint64) {
	chat := handler.lidToPn(given, "history request")
	for _, key := range handler.history_keys(given, chat) {
		// the request that failed, not one made since
		value, pending := history_to_log.Load(key)
		past, _ := value.(history_past_logs)
		if pending && past.token == token && history_to_log.CompareAndDelete(key, value) {
			target := past.target
			if target == "" {
				target = chat.ToNonAD().String()
			}
			// the request's token as the sender: the conversation may have asked anew meanwhile
			purple_log_history_message(handler.account, target, isGroup, strconv.FormatUint(token, 10), "", false, time.Time{}, "failed", "")
			return
		}
	}
}

/*
 * How many times each chat was cleared or deleted, by account and chat: an answer of the phone
 * taken before is not logged after (history arrives on a goroutine of its own). Counted, and
 * the clearing passed on, under the lock the answer is passed on under.
 */
var history_clear_mutex sync.Mutex
var history_clears = map[string]int{}

// the chats asked about as their conversations opened (elsewhere than in Pidgin), by account and chat, as cleared then
var history_open_requests sync.Map

/*
 * Whether a chat was cleared since asked about as its conversation opened, under any of the keys
 * (its phone number may have become known since); the request is over. Under history_clear_mutex.
 */
func history_open_cleared(keys []string) bool {
	cleared := false
	for _, key := range keys {
		if asked_clears, asked := history_open_requests.LoadAndDelete(key); asked && history_clears[key] != asked_clears.(int) {
			cleared = true
		}
	}
	return cleared
}

type history_pending_kept int

const (
	history_kept       history_pending_kept = iota
	history_cleared                         // the chat cleared since the answer was taken
	history_superseded                      // a request made since, its own answer awaited
)

// the request pending again, for its answer to be logged; unless the chat was cleared, or asked about anew, since
func history_keep_pending(key string, past history_past_logs, clears int) history_pending_kept {
	history_clear_mutex.Lock()
	defer history_clear_mutex.Unlock()
	if history_clears[key] != clears {
		return history_cleared
	}
	if _, newer := history_to_log.LoadOrStore(key, past); newer {
		return history_superseded
	}
	return history_kept
}

func history_clear_count(key string) int {
	history_clear_mutex.Lock()
	defer history_clear_mutex.Unlock()
	return history_clears[key]
}

/*
 * A chat cleared or deleted: an answer to a request of before is not logged, as the chat now
 * starts after it; pass_on passes the clearing on.
 */
func (handler *Handler) history_clearing(given types.JID, chat types.JID, pass_on func()) {
	history_clear_mutex.Lock()
	defer history_clear_mutex.Unlock()
	// under the JID as given, and the phone number, which a request or its answer may each have
	for _, key := range handler.history_keys(given, chat) {
		history_clears[key]++
		if value, pending := history_to_log.Load(key); pending {
			past, _ := value.(history_past_logs)
			past.cleared = true
			history_to_log.Store(key, past)
		}
	}
	pass_on()
}

/*
 * The JIDs a chat may go by: its phone number, the JID given, and the phone number's LID, under
 * which a request was kept, or a message cached, while the phone number was not known
 */
func (handler *Handler) chat_aliases(given types.JID, chat types.JID) []types.JID {
	aliases := []types.JID{chat.ToNonAD()}
	if given.ToNonAD() != chat.ToNonAD() {
		aliases = append(aliases, given.ToNonAD())
	}
	if chat.Server == types.DefaultUserServer {
		lid, err := handler.client.Store.LIDs.GetLIDForPN(context.TODO(), chat.ToNonAD())
		if err == nil && !lid.IsEmpty() && lid.ToNonAD() != given.ToNonAD() {
			aliases = append(aliases, lid.ToNonAD())
		}
	}
	return aliases
}

// the keys a request of a chat may be pending under, by its JIDs
func (handler *Handler) history_keys(given types.JID, chat types.JID) []string {
	keys := []string{}
	for _, alias := range handler.chat_aliases(given, chat) {
		keys = append(keys, account_chat(handler.account, alias))
	}
	return keys
}

// as show_reactions, to the conversation so named (a LID, its phone number not known as it opened)
func (handler *Handler) show_reactions_in(conversation string, isGroup bool, id types.MessageID) {
	store := handler.reaction_store()
	store.mutex.Lock()
	defer store.mutex.Unlock()
	purple_show_reactions(handler.account, conversation, isGroup, id, handler.reactions_text(store, id))
}

func account_chat(account *PurpleAccount, chat types.JID) string {
	return fmt.Sprintf("%p\t%s", account, chat.ToNonAD().String())
}

// passes a message of the phone's history to be logged; with no ID, the answer's end
func purple_log_history_message(account *PurpleAccount, chat string, isGroup bool, sender string, name string, ours bool, timestamp time.Time, html string, id string) {
	cmessage := C.struct_gowhatsapp_message{
		account:    account,
		msgtype:    C.char(C.gowhatsapp_message_type_history_log),
		remoteJid:  C.CString(chat),
		senderJid:  C.CString(sender),
		messageId:  C.CString(id),
		timestamp:  C.time_t(timestamp.Unix()),
		text:       C.CString(html),
		name:       C.CString(name),
		isGroup:    bool_to_Cchar(isGroup),
		isOutgoing: bool_to_Cchar(ours),
	}
	C.gowhatsapp_process_message_bridge(cmessage)
}

/*
 * Asks the primary device for the messages preceding the newest message this
 * client knows of the given conversation. The phone answers asynchronously
 * (and only while WhatsApp is running there) with an events.HistorySync of
 * type ON_DEMAND, handled by handle_history_sync below.
 *
 * The request needs a real anchor message (chat, id, sender and timestamp);
 * the message cache provides it. Without a cached message for the chat the
 * request points at the present moment and names no message.
 */
func (handler *Handler) request_history(chatJid string, count int) {
	handler.request_history_for(chatJid, count, 0)
}

// as request_history; for Pidgin, past its logs, with the request's token (0 for none)
func (handler *Handler) request_history_for(chatJid string, count int, token uint64) {
	if count <= 0 || chatJid == "" {
		return
	}
	// parseJID, not types.ParseJID: purple hands over conversation names like
	// "+4915112345678", which types.ParseJID would silently read as a bare
	// server name and the phone would never answer
	chat, err := parseJID(chatJid)
	if err != nil {
		return
	}
	if handler.client.Store.ID == nil {
		// not linked to a phone yet, so there is nobody to ask
		return
	}
	if last, ok := handler.historyRequests[chatJid]; ok && time.Since(last) < time.Minute {
		// a conversation being re-created in quick succession is not a new request
		return
	}
	for jid, when := range handler.historyRequests {
		// an entry past its minute holds nothing back and need not be kept
		if time.Since(when) > time.Minute {
			delete(handler.historyRequests, jid)
		}
	}
	handler.historyRequests[chatJid] = time.Now()

	/* The request points at a message and asks for what came before it. The
	 * cache supplies that anchor where it can; a conversation nobody has spoken
	 * in since this client started is not in the cache, and rather than give up
	 * there the request points at the present moment and names no message. The
	 * phone decides whether it will answer that. */
	info := types.MessageInfo{
		MessageSource: types.MessageSource{
			Chat:    chat,
			IsGroup: chat.Server == types.GroupServer,
		},
		Timestamp: time.Now(),
	}
	if anchor := handler.newest_cached_anchor(chat); anchor != nil {
		/* Everything but the conversation itself comes from the anchor. The
		 * conversation stays the one that was parsed and asked about: the cache
		 * records a chat as the message path left it, which for a status
		 * broadcast is a particular device rather than the conversation, and
		 * the request goes out with no device suffix trimmed off it. */
		ownJid := handler.client.Store.ID.ToNonAD()
		info.Sender = anchor.sender
		info.IsFromMe = anchor.sender.ToNonAD() == ownJid
		info.ID = anchor.id
		info.Timestamp = anchor.timestamp
		handler.log.Infof("Requesting history for %s before message %s of %s.", chatJid, anchor.id, anchor.timestamp)
	} else {
		handler.log.Infof("Requesting history for %s with no anchor message; the cache knows none.", chatJid)
	}
	// as cleared when asked: cleared before the answer comes, it is not shown
	open_key := account_chat(handler.account, handler.lidToPn(chat, "history request"))
	history_open_requests.Store(open_key, history_clear_count(open_key))
	request := handler.client.BuildHistorySyncRequest(&info, count)
	go func() {
		_, err := handler.client.SendPeerMessage(context.Background(), request)
		if err != nil {
			handler.log.Warnf("Unable to request history for %s: %v", chatJid, err)
			// asked for Pidgin, past its logs, with no message of them to start before
			if token != 0 {
				handler.history_request_failed(chat, info.IsGroup, token)
			}
		}
	}()
}

/* What request_history takes away from the newest cached message: scalars
 * only, copied out under the lock. request_history runs on purple's thread,
 * so a pointer into the slice would race the next append and trim, and a
 * whole CachedMessage must never be copied by value, its embedded protobuf
 * message is marked do-not-copy (the same reason add_to_cache copies
 * field-by-field). */
type cachedAnchor struct {
	id        string
	sender    types.JID
	timestamp time.Time
}

func (handler *Handler) newest_cached_anchor(chat types.JID) *cachedAnchor {
	handler.cacheMutex.Lock()
	defer handler.cacheMutex.Unlock()
	// the newest by when sent: the cache has them as they came, a message delayed after a later one
	var newest *CachedMessage
	for i := range handler.cachedMessages {
		cached := &handler.cachedMessages[i]
		if cached.Chat.ToNonAD() == chat.ToNonAD() && (newest == nil || cached.Timestamp.After(newest.Timestamp)) {
			newest = cached
		}
	}
	if newest == nil {
		return nil
	}
	return &cachedAnchor{
		id:        newest.ID,
		sender:    newest.Sender,
		timestamp: newest.Timestamp,
	}
}

/* The lines the cache can add beyond the phone's answer: messages of this
 * conversation from notBefore on, excluding ids already shown. Built under
 * the lock, reading each protobuf message in place rather than copying it. */
func (handler *Handler) history_entries_from_cache(chat types.JID, seen map[string]bool, notBefore time.Time) []historyEntry {
	handler.cacheMutex.Lock()
	defer handler.cacheMutex.Unlock()
	entries := []historyEntry{}
	for i := range handler.cachedMessages {
		cached := &handler.cachedMessages[i]
		if cached.Chat.ToNonAD() != chat.ToNonAD() {
			continue
		}
		if seen[cached.ID] || cached.Timestamp.Before(notBefore) {
			continue
		}
		// nor one not known whether deleted since, or its text edited, or not to be read now
		message := handler.settled(cached)
		if message == nil || message.unread {
			continue
		}
		text := history_text(&message.Message)
		if text == "" {
			continue
		}
		entries = append(entries, historyEntry{
			id:        cached.ID,
			sender:    cached.Sender,
			timestamp: cached.Timestamp,
			text:      text,
		})
	}
	return entries
}

// one conversation line reconstructed from the phone's history or the cache
type historyEntry struct {
	id        string
	sender    types.JID
	timestamp time.Time
	text      string
	pushName  string
	edited    bool      // the text is an edit's
	written   time.Time // when the text was: the edit's time
}

/*
 * An entry of the phone's answer added, or put together with that of the same message, which an
 * edit is given under the ID of: the text last written, whichever the phone gives first, where
 * the message was sent.
 */
func add_history_entry(entries []historyEntry, entry historyEntry) []historyEntry {
	for i := range entries {
		if entries[i].id != entry.id {
			continue
		}
		sent := entries[i].timestamp
		if entry.timestamp.Before(sent) {
			sent = entry.timestamp
		}
		if entry.written.After(entries[i].written) || entry.written.Equal(entries[i].written) && (entry.edited || !entries[i].edited) {
			entries[i] = entry
		}
		entries[i].timestamp = sent
		return entries
	}
	return append(entries, entry)
}

/*
 * When an edit was made, to the millisecond, as the editor's device has it, for two in one second
 * to be told apart; else when its message was sent. And whether it is an edit.
 */
func edit_written(message *waE2E.Message, sent time.Time) (time.Time, bool) {
	edit := (&events.Message{RawMessage: message}).UnwrapRaw().Message.GetProtocolMessage()
	if edit.GetType() != waE2E.ProtocolMessage_MESSAGE_EDIT {
		return sent, false
	}
	if ms := edit.GetTimestampMS(); ms > 0 {
		return time.UnixMilli(ms), true
	}
	return sent, true
}

// in the order sent: those of one second as the phone gave them, turned if it gave the newest first
func sort_history_entries(entries []historyEntry) {
	if len(entries) > 1 && entries[0].timestamp.After(entries[len(entries)-1].timestamp) {
		slices.Reverse(entries)
	}
	sort.SliceStable(entries, func(i, j int) bool {
		return entries[i].timestamp.Before(entries[j].timestamp)
	})
}

// the entries not deleted, as may have been told of since the phone gave them
func (handler *Handler) not_deleted_since(entries []historyEntry) []historyEntry {
	kept := entries[:0]
	for _, entry := range entries {
		if handler.stored_deletion(entry.id) == not_deleted {
			kept = append(kept, entry)
		}
	}
	return kept
}

/*
 * The entries the logs do not have, which start where past says: those sent before, and those of
 * that very second not logged, if it is known which are
 */
func (past *history_past_logs) not_logged(entries []historyEntry) []historyEntry {
	kept := entries[:0]
	for _, entry := range entries {
		if entry.timestamp.Before(past.logs_start) || entry.timestamp.Equal(past.logs_start) && past.start_sure && !strings.Contains(past.start_ids, " "+entry.id+" ") {
			kept = append(kept, entry)
		}
	}
	return kept
}

/*
 * The phone's answer to request_history: conversations full of WebMessageInfo.
 * Each is turned back into a displayable line, merged with what the cache
 * knows (the anchor and anything newer), sorted chronologically and displayed
 * as history: delayed messages carrying their ids.
 */
func (handler *Handler) handle_history_sync(data *waHistorySync.HistorySync) {
	if handler.client.Store.ID == nil {
		return
	}
	// the phone answers asynchronously or not at all, so say when it did
	handler.log.Infof("History sync answer for %d conversation(s).", len(data.GetConversations()))
	ownJid := handler.client.Store.ID.ToNonAD()
	for _, conversation := range data.GetConversations() {
		chat, err := types.ParseJID(conversation.GetID())
		if err != nil {
			handler.log.Warnf("History sync for unparseable conversation %s: %v", conversation.GetID(), err)
			continue
		}
		given := chat
		chat = handler.lidToPn(chat, "handling history conversation")
		isGroup := chat.Server == types.GroupServer

		entries := []historyEntry{}
		seen := map[string]bool{}
		var newestFromPhone time.Time
		var unshowable int
		// the oldest message of the answer with something to show, to ask before it again: the
		// phone keys its history by such, not by reactions, edits or other protocol messages
		var oldest *types.MessageInfo
		// the reactions the answer names, kept in the order given, so that a member's later one wins
		type history_reaction struct {
			sender types.JID
			id     types.MessageID
			emoji  string
			at     int64
		}
		reactions := []history_reaction{}
		for _, historyMsg := range conversation.GetMessages() {
			webMsg := historyMsg.GetMessage()
			evt, err := handler.client.ParseWebMessage(chat, webMsg)
			if err != nil {
				handler.log.Warnf("Dropping unparseable history message in %s: %v", chat, err)
				continue
			}
			/* Our own messages name their author in whatever identity the phone
			 * recorded at the time, which for some is the hidden lid rather than
			 * the phone number, and no mapping brings that one home: it is our
			 * own, and the store maps other people's. A room would then seat us
			 * twice, under two names, one of them a number nobody recognises. */
			sender := ownJid
			if !evt.Info.IsFromMe {
				sender = handler.lidToPn(evt.Info.Sender, "handling history sender")
			}

			/* A reaction is a message in its own right here, naming the message
			 * it belongs to. It is not a line of conversation: it is kept with the
			 * reactions heard live, and shown under its message. */
			if reaction := evt.Message.GetReactionMessage(); reaction != nil {
				// to a message of this chat only: the store has reactions by message, of any chat
				if target := reaction.GetKey().GetRemoteJID(); target != "" {
					if parsed, err := types.ParseJID(target); err != nil || handler.lidToPn(parsed, "history reaction target").ToNonAD() != chat.ToNonAD() {
						handler.log.Warnf("History for %s: a reaction to a message of %s, dropped.", chat, target)
						continue
					}
				}
				reactions = append(reactions, history_reaction{sender, reaction.GetKey().GetID(), reaction.GetText(), reaction.GetSenderTimestampMS()})
				continue
			}
			// those the phone has gathered on the message itself
			for _, reaction := range webMsg.GetReactions() {
				reactor := ownJid
				if !reaction.GetKey().GetFromMe() {
					who := reaction.GetKey().GetParticipant()
					if who == "" {
						who = reaction.GetKey().GetRemoteJID()
					}
					parsed, err := types.ParseJID(who)
					if err != nil {
						continue
					}
					reactor = handler.lidToPn(parsed, "handling history reaction")
				}
				reactions = append(reactions, history_reaction{reactor, evt.Info.ID, reaction.GetText(), reaction.GetSenderTimestampMS()})
			}

			text := history_text(evt.Message)
			if text == "" {
				unshowable++
				continue
			}
			if oldest == nil || evt.Info.Timestamp.Before(oldest.Timestamp) {
				info := evt.Info
				oldest = &info
			}
			written, edited := edit_written(webMsg.GetMessage(), evt.Info.Timestamp)
			entries = add_history_entry(entries, historyEntry{
				id:        evt.Info.ID,
				sender:    sender,
				timestamp: evt.Info.Timestamp,
				text:      text,
				pushName:  evt.Info.PushName,
				edited:    edited,
				written:   written,
			})
			seen[evt.Info.ID] = true
			if evt.Info.Timestamp.After(newestFromPhone) {
				newestFromPhone = evt.Info.Timestamp
			}
		}

		handler.log.Infof("History for %s: %d in the answer, %d to show, %d reaction(s) kept, %d with nothing to show.",
			chat, len(conversation.GetMessages()), len(entries), len(reactions), unshowable)
		sort.SliceStable(reactions, func(i, j int) bool { return reactions[i].at < reactions[j].at })
		reacted := map[types.MessageID]bool{}
		for _, reaction := range reactions {
			handler.record_reaction(reaction.sender, reaction.id, reaction.emoji)
			reacted[reaction.id] = true
		}

		/* The phone answers with what lies before the anchor and stops there, so
		 * the anchor itself and anything after it is missing from its answer.
		 * The cache fills exactly that gap, and nothing else: an older message
		 * the cache happens to hold is one the phone chose not to send, and it
		 * is not this client's place to overrule that. An answer that brought no
		 * messages marks no gap, so the cache stays out of it entirely. */
		// the reactions to messages shown already, which no line written anew brings
		// shown in the conversation that asked, as Pidgin names it; kept under the chat's own JID
		refresh_reactions := func(target string, written []historyEntry) {
			new_lines := map[types.MessageID]bool{}
			for _, entry := range written {
				new_lines[entry.id] = true
			}
			for id := range reacted {
				if !new_lines[id] {
					handler.show_reactions_in(target, isGroup, id)
				}
			}
		}
		/*
		 * The request is kept under the phone number, or under the JID the answer gives, if
		 * its phone number was not known as it was asked; as cleared before the answer is
		 * taken: cleared after, it is not logged.
		 */
		key := account_chat(handler.account, chat)
		for _, other := range handler.history_keys(given, chat) {
			if _, pending := history_to_log.Load(other); pending {
				key = other
				break
			}
		}
		clears := history_clear_count(key)
		past_value, to_log := history_to_log.LoadAndDelete(key)
		// the conversation that asked, as Pidgin names it (a LID, its phone number not known then)
		target := chat.ToNonAD().String()
		if asked, _ := past_value.(history_past_logs); to_log && asked.target != "" {
			target = asked.target
		}
		if to_log {
			past, _ := past_value.(history_past_logs)
			if past.cleared {
				handler.log.Infof("History for %s: an answer of before the chat was cleared, dropped.", chat)
				purple_log_history_message(handler.account, target, isGroup, "", "", false, time.Time{}, "", "")
				continue
			}
			if !past.logs_start.IsZero() {
				// the logs have these already, written before they had IDs
				given := len(entries)
				entries = past.not_logged(entries)
				if len(entries) < given {
					handler.log.Infof("History for %s: %d of the answer the logs have already, from %s on.", chat, given-len(entries), past.logs_start)
				}
			}
			if len(entries) == 0 && oldest != nil && !past.anchor.IsZero() && !oldest.Timestamp.Before(past.anchor) {
				/* The phone answers in chunks, and repeats what it told before: a chunk that
				 * reaches no further back than asked before is dropped, the walk awaiting the
				 * rest (unanswered, Pidgin asks again, see ask_phone). */
				handler.log.Infof("History for %s: an answer reaching no further back than %s, dropped.", chat, past.anchor)
				if history_keep_pending(key, past, clears) == history_cleared {
					handler.log.Infof("History for %s: the chat was cleared as the answer came, not asked on.", chat)
					purple_log_history_message(handler.account, target, isGroup, "", "", false, time.Time{}, "", "")
				}
				refresh_reactions(target, nil)
				continue
			}
			if len(entries) == 0 && oldest != nil && past.rounds < history_rounds_max {
				// nothing past the logs yet: asked again, before the oldest of this answer
				past.rounds++
				past.anchor = oldest.Timestamp
				switch history_keep_pending(key, past, clears) {
				case history_kept:
					// as many as the phone gives at once, to get past the logs in fewer rounds
					handler.request_history_before(oldest, max(past.count, history_round_count), past.token)
				case history_cleared:
					handler.log.Infof("History for %s: the chat was cleared as the answer came, not asked on.", chat)
					purple_log_history_message(handler.account, target, isGroup, "", "", false, time.Time{}, "", "")
				case history_superseded:
					// asked anew meanwhile: that request goes on, and this one with it
					handler.log.Infof("History for %s: asked anew as the answer came, not asked on.", chat)
				}
				refresh_reactions(target, nil)
				continue
			}
		}

		sort_history_entries(entries)
		// the user asked for a number of messages, so show that many of the phone's, the newest
		if wanted := purple_get_int(handler.account, C.GOWHATSAPP_FETCH_HISTORY_OPTION, 0); wanted > 0 && len(entries) > wanted {
			entries = entries[len(entries)-wanted:]
		}
		// and the cache's from where the phone's end on, which they do not take the room of
		if len(entries) > 0 && !to_log {
			entries = append(entries, handler.history_entries_from_cache(chat, seen, newestFromPhone)...)
			sort_history_entries(entries)
		}

		if to_log {
			history_clear_mutex.Lock()
			if history_clears[key] != clears {
				history_clear_mutex.Unlock()
				handler.log.Infof("History for %s: the chat was cleared as the answer came, dropped.", chat)
				purple_log_history_message(handler.account, target, isGroup, "", "", false, time.Time{}, "", "")
				continue
			}
			// before the oldest of the logs: a log of its own, then the conversation goes on into it
			for _, entry := range entries {
				name := entry.pushName
				ours := entry.sender.ToNonAD() == ownJid
				if !ours {
					if alias := purple_get_alias(handler.account, entry.sender.ToNonAD().String()); alias != "" {
						name = alias
					}
				}
				purple_log_history_message(handler.account, target, isGroup, entry.sender.ToNonAD().String(), name, ours, entry.timestamp, escape_text(entry.text), entry.id)
			}
			purple_log_history_message(handler.account, target, isGroup, "", "", false, time.Time{}, "", "")
			history_clear_mutex.Unlock()
			refresh_reactions(target, entries)
			continue
		}
		// shown as the chat was when asked, before a clearing passed on since
		history_clear_mutex.Lock()
		if history_open_cleared(handler.history_keys(given, chat)) {
			history_clear_mutex.Unlock()
			handler.log.Infof("History for %s: the chat was cleared since it was asked about, dropped.", chat)
			continue
		}
		for _, entry := range handler.not_deleted_since(entries) {
			var pushName *string
			if entry.pushName != "" {
				name := entry.pushName
				pushName = &name
			}
			purple_display_history_message(handler.account, chat.ToNonAD().String(), isGroup, entry.sender.ToNonAD().String(), pushName, entry.timestamp, escape_text(entry.text), entry.id)
		}
		history_clear_mutex.Unlock()
		// under the messages they are to, written by now (or shown before), in the order of the bridge
		for id := range reacted {
			handler.show_reactions(chat, isGroup, id)
		}
	}
}

/*
 * The line of text a historical message displays as. Text carries over as-is;
 * media becomes a short placeholder (historical attachments are not
 * downloaded), keeping its caption if it had one.
 */
func history_text(message *waE2E.Message) string {
	if message == nil {
		return ""
	}
	if text := message.GetConversation(); text != "" {
		return text
	}
	if text := message.GetExtendedTextMessage().GetText(); text != "" {
		return text
	}
	if m := message.GetImageMessage(); m != nil {
		return history_placeholder("an image", m.GetCaption())
	}
	if m := message.GetVideoMessage(); m != nil {
		return history_placeholder("a video", m.GetCaption())
	}
	if message.GetPtvMessage() != nil {
		return "[Sent a video message.]"
	}
	if message.GetAudioMessage() != nil {
		return "[Sent a voice message.]"
	}
	if message.GetStickerMessage() != nil {
		return "[Sent a sticker.]"
	}
	if m := message.GetDocumentMessage(); m != nil {
		return history_placeholder("a file: "+m.GetFileName(), m.GetCaption())
	}
	if message.GetContactMessage() != nil || message.GetContactsArrayMessage() != nil {
		return "[Sent a contact.]"
	}
	/* Kinds that carry no text but enough to be named, so that a conversation
	 * replayed from the phone has no silent holes in it. */
	if m := message.GetLocationMessage(); m != nil {
		label := m.GetName()
		if label == "" {
			label = m.GetAddress()
		}
		if label == "" {
			label = "Shared location"
		}
		return fmt.Sprintf("%s: geo:%.6f,%.6f", label,
			m.GetDegreesLatitude(), m.GetDegreesLongitude())
	}
	if m := message.GetLiveLocationMessage(); m != nil {
		return fmt.Sprintf("Shared a live location, of which only the initial position can be shown: geo:%.6f,%.6f",
			m.GetDegreesLatitude(), m.GetDegreesLongitude())
	}
	if m := GetAnyPollCreationMessage(message); m != nil {
		return "[POLL] " + m.GetName()
	}
	/* Everything else, group events and calls and votes among them, has nothing
	 * to say as a line of conversation and is left out on purpose. */
	return ""
}

func history_placeholder(what string, caption string) string {
	if caption != "" {
		return "[Sent " + what + ".] " + caption
	}
	return "[Sent " + what + ".]"
}
