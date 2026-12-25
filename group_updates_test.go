package main

import (
	"testing"

	"go.mau.fi/whatsmeow/types"
)

func TestTimerText(t *testing.T) {
	for seconds, want := range map[uint32]string{
		86400:   "1 day",
		604800:  "7 days",
		7776000: "90 days",
		3600:    "1 hour",
		7200:    "2 hours",
		90:      "90 seconds",
		120:     "2 minutes",
	} {
		if got := timer_text(seconds); got != want {
			t.Errorf("timer_text(%d) = %q, want %q", seconds, got, want)
		}
	}
}

func TestLinkText(t *testing.T) {
	change := &types.GroupLinkChange{Type: types.GroupLinkChangeTypeParent}
	change.Group.Name = "Marsupials"
	if got, want := link_text("You", "linked", change), "You added the group to the community „Marsupials“."; got != want {
		t.Errorf("got %q, want %q", got, want)
	}
	change.Type = types.GroupLinkChangeTypeSub
	if got, want := link_text("Bob", "unlinked", change), "Bob removed the group „Marsupials“ from the community."; got != want {
		t.Errorf("got %q, want %q", got, want)
	}
	change.Type = types.GroupLinkChangeTypeSibling
	if got, want := link_text("Bob", "linked", change), "Bob linked the group „Marsupials“ (sibling_group)."; got != want {
		t.Errorf("got %q, want %q", got, want)
	}
}

func TestNewestGroup(t *testing.T) {
	ours, others := new(PurpleAccount), new(PurpleAccount)
	jid := types.NewJID("1", types.GroupServer)
	group := func(name string) *types.GroupInfo {
		g := &types.GroupInfo{JID: jid, Participants: []types.GroupParticipant{{JID: types.NewJID(name, types.DefaultUserServer)}}}
		g.Name = name
		return g
	}
	passed := func(account *PurpleAccount, g *types.GroupInfo) string {
		group_answers.Lock()
		defer group_answers.Unlock()
		newest := newest_group(account, g)
		if newest.Participants[0].JID.User != newest.Name {
			t.Errorf("the members of another answer than %q", newest.Name)
		}
		return newest.Name
	}
	early, late := begin_group_query(), begin_group_query()
	other := begin_group_query()
	a, b, c := group("early"), group("late"), group("other")
	end_group_query(other, c)
	end_group_query(late, b)
	end_group_query(early, a)
	if got := passed(others, c); got != "other" {
		t.Errorf("another account's: %q", got)
	}
	if got := passed(ours, b); got != "late" {
		t.Errorf("the later answer, come first: %q", got)
	}
	b.Participants[0].JID.User = "changed by its owner since"
	if got := passed(ours, a); got != "late" {
		t.Errorf("the earlier answer, come last: %q", got)
	}
	if got := passed(ours, group("told")); got != "told" {
		t.Errorf("as WhatsApp told of it since: %q", got)
	}
	if len(group_answers.pending) != 0 {
		t.Errorf("%d answers still pending", len(group_answers.pending))
	}
}
