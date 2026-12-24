package main

import (
	"testing"

	"go.mau.fi/whatsmeow/proto/waE2E"
	"go.mau.fi/whatsmeow/types"
	"google.golang.org/protobuf/proto"
)

// A message is edited by its ID, or by a word of it; an ID not found is not looked for in the texts
func TestLookupOwnMessage(t *testing.T) {
	chat, _ := types.ParseJID("120363000000000000@g.us")
	other, _ := types.ParseJID("120363000000000001@g.us")
	const gone = "3EB0AA5D11C0FFEE1234"
	handler := &Handler{}
	add := func(id string, chat types.JID, ours bool, text string) {
		handler.cachedMessages = append(handler.cachedMessages, CachedMessage{ID: id, Chat: chat, Source: types.MessageSource{Chat: chat, IsFromMe: ours},
			Message: waE2E.Message{Conversation: proto.String(text)}})
	}
	add("3EB0000000000000000A", chat, true, "слива")
	add("3EB0000000000000000B", chat, true, "?edit "+gone+" вишня")
	add("3EB0000000000000000C", chat, false, "слива теж")
	add("3EB0000000000000000D", other, true, "слива там")
	for reference, want := range map[string]string{
		"3EB0000000000000000A": "3EB0000000000000000A",
		"3EB0000000000000000C": "", // not ours
		"3EB0000000000000000D": "", // of another chat
		gone:                   "",
		"слива":                "3EB0000000000000000A",
		"3EB0AA5D":             "3EB0000000000000000B", // a word
		"груша":                "",
	} {
		got := ""
		if found := handler.lookup_own_message(chat, reference); found != nil {
			got = found.ID
		}
		if got != want {
			t.Errorf("%s: found %q", reference, got)
		}
	}
}
