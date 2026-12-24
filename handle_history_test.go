package main

import (
	"encoding/base64"
	"testing"
	"time"

	"go.mau.fi/whatsmeow/proto/waE2E"
	"go.mau.fi/whatsmeow/types"
	"google.golang.org/protobuf/proto"
)

// A message of the cache not known whether deleted since (see settled) is not shown in the
// history, nor one deleted; the others are
func TestHistoryUnsure(t *testing.T) {
	handler, store := test_store(t)
	chat, _ := types.ParseJID("120363000000000000@g.us")
	if _, err := store.db.Exec(`INSERT INTO gowhatsapp_messages (account, message_id, chat, deleted) VALUES ($1, 'UNREAD', $2, 'x'), ($1, 'DELETED', $2, 1)`, store.owner, chat.String()); err != nil {
		t.Fatal(err)
	}
	for _, id := range []string{"UNREAD", "DELETED", "NONE", "SURE"} {
		handler.cachedMessages = append(handler.cachedMessages, CachedMessage{ID: id, Chat: chat, Sender: chat, Timestamp: time.Now(), Message: waE2E.Message{Conversation: proto.String(id)}, unsure: id != "SURE"})
	}
	// a picture, the log with its caption not to be read now
	if _, err := store.db.Exec(`INSERT INTO gowhatsapp_messages (account, message_id, chat, log_path, log_end, parts) VALUES ($1, 'PICTURE', $2, $3, 10, $4)`,
		store.owner, chat.String(), t.TempDir(), picture_parts(t)); err != nil {
		t.Fatal(err)
	}
	handler.cachedMessages = append(handler.cachedMessages, CachedMessage{ID: "PICTURE", Chat: chat, Sender: chat, Timestamp: time.Now(), unsure: true,
		Message: waE2E.Message{ImageMessage: &waE2E.ImageMessage{Caption: proto.String("слива")}}})
	if m := handler.lookup_cached_message_by_id("PICTURE"); m == nil || !m.unread {
		t.Fatalf("the picture not unread: %v", m)
	}
	got := []string{}
	for _, entry := range handler.history_entries_from_cache(chat, map[string]bool{}, time.Time{}) {
		got = append(got, entry.id)
	}
	if len(got) != 2 || got[0] != "NONE" || got[1] != "SURE" {
		t.Errorf("shown: %v", got)
	}
}

// a picture's parts, as the store has them, with no caption
func picture_parts(t *testing.T) string {
	data, err := proto.Marshal(&waE2E.Message{ImageMessage: &waE2E.ImageMessage{}})
	if err != nil {
		t.Fatal(err)
	}
	return base64.StdEncoding.EncodeToString(data)
}

// An edit is given under the ID of its message: the text last written stays, where the message was
// sent, whichever of the two the phone gives first
func TestHistoryEdits(t *testing.T) {
	at := func(second int64) time.Time { return time.Unix(1700000000+second, 0) }
	sent := historyEntry{id: "A", timestamp: at(0), written: at(0), text: "sent"}
	other := historyEntry{id: "B", timestamp: at(3), written: at(3), text: "other"}
	first := historyEntry{id: "A", timestamp: at(5), written: at(5), text: "first", edited: true}
	last := historyEntry{id: "A", timestamp: at(9), written: at(9), text: "last", edited: true}
	at_once := historyEntry{id: "A", timestamp: at(0), written: at(0), text: "at once", edited: true}
	for name, test := range map[string]struct {
		given []historyEntry
		text  string
	}{
		"oldest first":           {[]historyEntry{sent, other, first, last}, "last"},
		"newest first":           {[]historyEntry{last, first, other, sent}, "last"},
		"edited in the second":   {[]historyEntry{sent, at_once, other}, "at once"},
		"the same, newest first": {[]historyEntry{other, at_once, sent}, "at once"},
	} {
		entries := []historyEntry{}
		for _, entry := range test.given {
			entries = add_history_entry(entries, entry)
		}
		sort_history_entries(entries)
		if len(entries) != 2 || entries[0].text != test.text || !entries[0].timestamp.Equal(at(0)) || entries[1].text != "other" {
			t.Errorf("%s: %+v", name, entries)
		}
	}
}

// Messages of one second stay in the order sent, whichever way the phone gives them
func TestHistoryOrder(t *testing.T) {
	ids := func(entries []historyEntry) string {
		got := ""
		for _, entry := range entries {
			got += entry.id
		}
		return got
	}
	for _, given := range []string{"ABCD", "DCBA"} {
		entries := []historyEntry{}
		for _, id := range given {
			second := map[rune]int64{'A': 1, 'B': 2, 'C': 2, 'D': 3}[id]
			entries = append(entries, historyEntry{id: string(id), timestamp: time.Unix(second, 0)})
		}
		sort_history_entries(entries)
		if ids(entries) != "ABCD" {
			t.Errorf("%s: %s", given, ids(entries))
		}
	}
}

// Of the second the logs start in, the messages not logged are kept, if it is known which are
func TestHistoryNotLogged(t *testing.T) {
	start := time.Unix(1700000000, 0)
	for name, test := range map[string]struct {
		start_ids map[types.MessageID]bool
		kept      string
	}{
		"known":     {map[types.MessageID]bool{"C": true}, "AB"},
		"not known": {nil, "A"},
	} {
		past := history_past_logs{logs_start: start, start_ids: test.start_ids}
		got := ""
		for _, entry := range past.not_logged([]historyEntry{
			{id: "A", timestamp: start.Add(-time.Second)}, {id: "B", timestamp: start}, {id: "C", timestamp: start}, {id: "D", timestamp: start.Add(time.Second)}}) {
			got += entry.id
		}
		if got != test.kept {
			t.Errorf("%s: %s", name, got)
		}
	}
}

// A chat asked about by its LID and cleared once its phone number is known: the answer is dropped
func TestHistoryOpenCleared(t *testing.T) {
	number, lid := "test\tnumber", "test\tlid"
	defer func() {
		delete(history_clears, number)
		delete(history_clears, lid)
	}()
	history_open_requests.Store(lid, history_clears[lid])
	if history_open_cleared([]string{number, lid}) {
		t.Error("dropped, not cleared")
	}
	history_open_requests.Store(lid, history_clears[lid])
	history_clears[number]++
	history_clears[lid]++
	if !history_open_cleared([]string{number, lid}) {
		t.Error("cleared, not dropped")
	}
	if history_open_cleared([]string{number, lid}) {
		t.Error("dropped again, not asked about")
	}
}
