package main

import (
	"testing"

	"go.mau.fi/whatsmeow/proto/waE2E"
	"google.golang.org/protobuf/proto"
)

func TestSetReplyContext(t *testing.T) {
	reply := func() *waE2E.ContextInfo {
		return &waE2E.ContextInfo{StanzaID: proto.String("ID1"), Participant: proto.String("a@s.whatsapp.net")}
	}
	// a picture made a reply
	msg := &waE2E.Message{ImageMessage: &waE2E.ImageMessage{}}
	set_reply_context(msg, reply())
	if msg.GetImageMessage().GetContextInfo().GetStanzaID() != "ID1" {
		t.Errorf("picture: no reply context")
	}
	// a document set to disappear keeps its expiration
	msg = &waE2E.Message{DocumentMessage: &waE2E.DocumentMessage{ContextInfo: &waE2E.ContextInfo{Expiration: proto.Uint32(86400)}}}
	set_reply_context(msg, reply())
	if ci := msg.GetDocumentMessage().GetContextInfo(); ci.GetStanzaID() != "ID1" || ci.GetExpiration() != 86400 {
		t.Errorf("document: %v", ci)
	}
	// text has no media context; nothing set, nothing broken
	msg = &waE2E.Message{Conversation: proto.String("x")}
	set_reply_context(msg, reply())
	if media_context(msg) != nil {
		t.Errorf("text has a media context")
	}
	set_reply_context(nil, reply())
	// each kind of medium
	for _, m := range []*waE2E.Message{
		{VideoMessage: &waE2E.VideoMessage{}}, {PtvMessage: &waE2E.VideoMessage{}}, {AudioMessage: &waE2E.AudioMessage{}}, {StickerMessage: &waE2E.StickerMessage{}},
	} {
		set_reply_context(m, reply())
		if c := media_context(m); c == nil || (*c).GetStanzaID() != "ID1" {
			t.Errorf("%v: no reply context", m)
		}
	}
}
