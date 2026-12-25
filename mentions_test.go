package main

import (
	"testing"
	"time"

	"go.mau.fi/whatsmeow/proto/waE2E"
)

// One message to two accounts in one group: each has it for itself, once
func TestMentioningByAccount(t *testing.T) {
	one, other := new(PurpleAccount), new(PurpleAccount)
	remember_mentioning(one, "ID")
	remember_mentioning(other, "ID")
	for _, account := range []*PurpleAccount{one, other} {
		if !take_mentioning(account, "ID") {
			t.Error("forgotten")
		}
		if take_mentioning(account, "ID") {
			t.Error("remembered still")
		}
	}
}

// One never shown is forgotten in a day, once another comes
func TestMentioningForgotten(t *testing.T) {
	account := new(PurpleAccount)
	remember_mentioning(account, "OLD")
	mentioning.ids[mention{account, "OLD"}] = time.Now().Add(-25 * time.Hour)
	remember_mentioning(account, "NEW")
	if take_mentioning(account, "OLD") || !take_mentioning(account, "NEW") {
		t.Error("the old one kept, or the new one not")
	}
	// also when no other comes
	remember_mentioning(account, "OLD")
	mentioning.ids[mention{account, "OLD"}] = time.Now().Add(-25 * time.Hour)
	sweep_mentions()
	if len(mentioning.ids) != 0 || mentions_swept {
		t.Error("an old one kept after the sweep, or the sweep going on with none left")
	}
}

// What a message answers is told by its kind, a video note's too
func TestMessageContext(t *testing.T) {
	ci := &waE2E.ContextInfo{}
	for name, message := range map[string]*waE2E.Message{
		"text":       {ExtendedTextMessage: &waE2E.ExtendedTextMessage{ContextInfo: ci}},
		"video note": {PtvMessage: &waE2E.VideoMessage{ContextInfo: ci}},
		"contact":    {ContactMessage: &waE2E.ContactMessage{ContextInfo: ci}},
		"location":   {LocationMessage: &waE2E.LocationMessage{ContextInfo: ci}},
	} {
		if message_context(message) != ci {
			t.Errorf("%s: not found", name)
		}
	}
}
