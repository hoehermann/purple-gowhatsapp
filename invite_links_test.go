package main

import (
	"errors"
	"fmt"
	"testing"

	"go.mau.fi/whatsmeow"
	"go.mau.fi/whatsmeow/types"
)

// A group is joined if we are among its members, by either of our addresses; else only asked to join
func TestJoinPending(t *testing.T) {
	phone := types.JID{User: "15550001", Device: 7, Server: types.DefaultUserServer}
	lid := types.JID{User: "9990001", Device: 7, Server: types.HiddenUserServer}
	other := types.GroupParticipant{JID: types.NewJID("15550002", types.DefaultUserServer)}
	group := func(participants ...types.GroupParticipant) *types.GroupInfo {
		return &types.GroupInfo{Participants: participants}
	}
	for _, c := range []struct {
		name    string
		group   *types.GroupInfo
		err     error
		pending bool
		told    bool
	}{
		{"not in it", nil, fmt.Errorf("%w: forbidden", whatsmeow.ErrNotInGroup), true, true},
		{"not among its members", group(other), nil, true, true},
		{"a member by phone number", group(other, types.GroupParticipant{JID: phone.ToNonAD()}), nil, false, true},
		{"a member by LID", group(other, types.GroupParticipant{JID: lid.ToNonAD()}), nil, false, true},
		{"a LID with our phone number", group(types.GroupParticipant{JID: types.NewJID("1", types.HiddenUserServer), PhoneNumber: phone.ToNonAD()}), nil, false, true},
		{"lookup failed", nil, errors.New("timed out"), false, false},
		{"members not told", group(), nil, false, false},
	} {
		if got := is_join_pending(c.group, c.err, phone, lid); got != c.pending {
			t.Errorf("%s: pending %v, want %v", c.name, got, c.pending)
		}
		if got := is_join_told(c.group, c.err); got != c.told {
			t.Errorf("%s: told %v, want %v", c.name, got, c.told)
		}
	}
	// our LID not known: an empty one is no member's
	if !is_join_pending(group(other), nil, phone, types.EmptyJID) {
		t.Errorf("taken for a member by an empty address")
	}
}
