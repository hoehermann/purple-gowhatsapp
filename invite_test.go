package main

import (
	"strings"
	"testing"

	"go.mau.fi/whatsmeow/types"
)

// A name made up of what separates those found adds no one to them
func TestInviteesEncoded(t *testing.T) {
	one, other := types.NewJID("16170000001", types.DefaultUserServer), types.NewJID("16170000002", types.DefaultUserServer)
	handler := &Handler{}
	contacts := map[types.JID]types.ContactInfo{one: {PushName: "Bob\x1e16170000003@s.whatsapp.net\x1fAlice\n"}}
	entries := strings.Split(encode_invitees([]invitee{handler.invitee_of(one, contacts), handler.invitee_of(other, contacts)}), "\x1e")
	if len(entries) != 2 {
		t.Fatalf("%d entries: %q", len(entries), entries)
	}
	if fields := strings.Split(entries[0], "\x1f"); len(fields) != 3 || fields[0] != one.String() || fields[1] != "Bob 16170000003@s.whatsapp.net Alice" {
		t.Errorf("the first: %q", fields)
	}
	if fields := strings.Split(entries[1], "\x1f"); len(fields) != 3 || fields[1] != "+16170000002" {
		t.Errorf("the second: %q", fields)
	}
}

// Nothing typed but spaces finds no one, not everyone
func TestInviteNothingTyped(t *testing.T) {
	if found, loose := (&Handler{}).find_invitees(" \t "); len(found) != 0 || loose {
		t.Errorf("found %v, %v", found, loose)
	}
}

func TestPhoneDigits(t *testing.T) {
	for text, want := range map[string]string{"+1 (617) 000-0001": "16170000001", "617.000.0001": "6170000001", "12345": "", "Bob 1234567": ""} {
		if got := phone_digits(text); got != want {
			t.Errorf("%s: %q", text, got)
		}
	}
}
