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
