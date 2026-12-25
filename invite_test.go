package main

import (
	"sort"
	"strings"
	"testing"

	"go.mau.fi/whatsmeow"
	"go.mau.fi/whatsmeow/store"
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

// Only one saved under the name typed, alone, is added with no question asked
func TestMatchInvitees(t *testing.T) {
	number := func(user string) types.JID { return types.NewJID(user, types.DefaultUserServer) }
	me := types.JID{User: "9", Device: 3, Server: types.DefaultUserServer}
	handler := &Handler{client: &whatsmeow.Client{Store: &store.Device{ID: &me}}}
	contacts := map[types.JID]types.ContactInfo{
		number("1"): {FullName: "Mom", PushName: "Olena"},
		number("2"): {PushName: "Taras"},
		number("3"): {FullName: "Ivan Franko", FirstName: "Ivan"},
		number("4"): {PushName: "Lesia"},
		number("5"): {FullName: "Lesia"},
		number("9"): {FullName: "Me", PushName: "Mom"},
		types.NewJID("6", types.HiddenUserServer): {FullName: "Hidden"},
	}
	for _, c := range []struct {
		typed string
		found string
		ask   bool
	}{
		{"mom", "1", false},
		{"Olena", "1", true},
		{"taras", "2", true},
		{"Ivan", "3", true},
		{"Ivan Franko", "3", false},
		{"Lesia", "4 5", true},
		{"hidden", "", true},
		{"nobody", "", true},
	} {
		found, ask := handler.match_invitees(contacts, c.typed)
		users := []string{}
		for _, one := range found {
			users = append(users, one.jid.User)
		}
		sort.Strings(users)
		if got := strings.Join(users, " "); got != c.found || ask != c.ask {
			t.Errorf("%s: found %q, ask %v; want %q, %v", c.typed, got, ask, c.found, c.ask)
		}
	}
}

// A contact known by its number and its LID is one, by its number, with the names of both
func TestContactsByNumber(t *testing.T) {
	number, lid, unknown := types.NewJID("1", types.DefaultUserServer), types.NewJID("100", types.HiddenUserServer), types.NewJID("200", types.HiddenUserServer)
	got := contacts_by_number(map[types.JID]types.ContactInfo{
		number:  {PushName: "Olena"},
		lid:     {FullName: "Mom", PushName: "old"},
		unknown: {PushName: "Hidden"},
	}, func(jid types.JID) types.JID {
		if jid == lid {
			return number
		}
		return jid
	})
	if len(got) != 2 || got[number].FullName != "Mom" || got[number].PushName != "Olena" || got[unknown].PushName != "Hidden" {
		t.Errorf("got %v", got)
	}
}
