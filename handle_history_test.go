package main

import (
	"encoding/base64"
	"os"
	"strings"
	"testing"
	"time"

	"go.mau.fi/whatsmeow/proto/waCommon"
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
		start_ids string
		sure      bool
		kept      string
	}{
		"known":     {" C ", true, "AB"},
		"another":   {" BC CB ", true, "ABC"}, // a part of an ID is not it
		"not known": {" C ", false, "A"},
	} {
		past := history_past_logs{logs_start: start, start_ids: test.start_ids, start_sure: test.sure}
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

// A request that failed is taken off, one made since is not
func TestHistoryRequestFailed(t *testing.T) {
	past := history_past_logs{token: 7, start_ids: " A ", start_sure: true}
	history_to_log.Store("test\tfailed", past)
	defer history_to_log.Delete("test\tfailed")
	value, _ := history_to_log.Load("test\tfailed")
	past.token = 8
	if history_to_log.CompareAndDelete("test\tfailed", past) {
		t.Error("another request taken off")
	}
	if !history_to_log.CompareAndDelete("test\tfailed", value) {
		t.Error("the request not taken off")
	}
}

// Edits are told by their own time, however the message is wrapped; a message sent has the time sent
func TestEditWritten(t *testing.T) {
	sent := time.Unix(1700000000, 0)
	edit := func(ms int64) *waE2E.Message {
		return &waE2E.Message{ProtocolMessage: &waE2E.ProtocolMessage{Type: waE2E.ProtocolMessage_MESSAGE_EDIT.Enum(), Key: &waCommon.MessageKey{ID: proto.String("A")},
			TimestampMS: proto.Int64(ms), EditedMessage: &waE2E.Message{Conversation: proto.String("new")}}}
	}
	for name, test := range map[string]struct {
		message *waE2E.Message
		written time.Time
		edited  bool
	}{
		"sent":      {&waE2E.Message{Conversation: proto.String("text")}, sent, false},
		"none":      {nil, sent, false},
		"edit":      {edit(1700000005123), time.UnixMilli(1700000005123), true},
		"no time":   {edit(0), sent, true},
		"ephemeral": {&waE2E.Message{EphemeralMessage: &waE2E.FutureProofMessage{Message: edit(1700000005123)}}, time.UnixMilli(1700000005123), true},
		"wrapped":   {&waE2E.Message{EditedMessage: &waE2E.FutureProofMessage{Message: edit(1700000005123)}}, time.UnixMilli(1700000005123), true},
	} {
		if written, edited := edit_written(test.message, sent); !written.Equal(test.written) || edited != test.edited {
			t.Errorf("%s: %v, %v", name, written, edited)
		}
	}
}

// Where a message is logged anew is kept only if its line is there: else where it was stays
func TestLoggedAnew(t *testing.T) {
	handler, store := test_store(t)
	chat, _ := types.ParseJID("120363000000000000@g.us")
	line := `<span style="font-size: smaller">(10:00:00)</span> <b>A Z:</b></span> привіт<!--gowhatsapp-message ID-->`
	old, ends := test_log(t, line)
	handler.store_message(&waE2E.Message{Conversation: proto.String("привіт")}, "ID", chat, chat, types.MessageSource{Chat: chat}, time.Now())
	handler.store_logged("ID", old, ends[0], false)
	where := func() string {
		var path string
		store.db.QueryRow(`SELECT log_path FROM gowhatsapp_messages WHERE account = $1 AND message_id = 'ID'`, store.owner).Scan(&path)
		return path
	}
	cut, _ := test_log(t, `<span style="font-size: smaller">(10:00:00)</span> <b>A Z:</b></span> при`)
	handler.store_logged("ID", cut, ends[0], false)
	if where() != old {
		t.Errorf("taken to be in a log without its line")
	}
	anew, ends := test_log(t, line)
	handler.store_logged("ID", anew, ends[0], false)
	if where() != anew {
		t.Errorf("not taken to be in the log it is in")
	}
	// a text's log gone, it is where it is told again
	os.Remove(anew)
	handler.store_logged("ID", old, ends[0], false)
	if kept := handler.stored_message("ID"); where() != old || kept == nil || kept.Message.GetConversation() != "привіт" {
		t.Errorf("not had from the log told again: %v", kept)
	}
}

// Nor is a picture's caption taken from a line which tells of the picture in place of it
func TestPictureLoggedAnew(t *testing.T) {
	chat, _ := types.ParseJID("120363000000000000@g.us")
	head := `<span style="font-size: smaller">(10:00:00)</span> <b>A Z:</b></span> `
	link := `<a href="whatsmeow://x">image/png, 4 kB</a><br>`
	marker := `<!--gowhatsapp-message ID-->`
	for name, test := range map[string]struct {
		caption       *string
		before, after string
		moved         bool
	}{
		"captioned, told":   {proto.String("слива"), link + "слива", "[Sent an image.] слива", false},
		"captioned, same":   {proto.String("слива"), link + "слива", link + "слива", true},
		"no caption, told":  {nil, link, "[Sent an image.]", false},
		"never logged":      {nil, "", "[Sent an image.]", false},
		"never logged, now": {nil, "", link, true},
		"no line":           {nil, link, "-", false},
		"log gone, told":    {proto.String("слива"), "gone" + link + "слива", "[Sent an image.] слива", false},
	} {
		handler, store := test_store(t)
		handler.store_message(&waE2E.Message{ImageMessage: &waE2E.ImageMessage{Caption: test.caption}}, "ID", chat, chat, types.MessageSource{Chat: chat}, time.Now())
		if test.before != "" {
			before, gone := strings.CutPrefix(test.before, "gone")
			path, ends := test_log(t, head+before+marker)
			handler.store_logged("ID", path, ends[0], false)
			if gone {
				// and the caption with it, not to be made up
				os.Remove(path)
				test.caption = nil
			}
		}
		line := head + test.after + marker
		if test.after == "-" {
			line = head
		}
		path, ends := test_log(t, line)
		handler.store_logged("ID", path, ends[0], false)
		var at string
		store.db.QueryRow(`SELECT log_path FROM gowhatsapp_messages WHERE account = $1 AND message_id = 'ID'`, store.owner).Scan(&at)
		if (at == path) != test.moved {
			t.Errorf("%s: moved %v", name, at == path)
		}
		want := ""
		if test.caption != nil {
			want = *test.caption
		}
		if kept := handler.stored_message("ID"); kept == nil || kept.Message.GetImageMessage().GetCaption() != want {
			t.Errorf("%s: kept as %v", name, kept)
		}
	}
}

// A message deleted since the phone gave it is not shown
func TestHistoryDeletedSince(t *testing.T) {
	handler, _ := test_store(t)
	handler.store_deletion("ME", deleted_for_me_only)
	handler.store_deletion("ALL", deleted_for_all)
	if kept := handler.not_deleted_since([]historyEntry{{id: "A"}, {id: "ME"}, {id: "ALL"}, {id: "B"}}); len(kept) != 2 || kept[0].id != "A" || kept[1].id != "B" {
		t.Errorf("shown: %v", kept)
	}
}
