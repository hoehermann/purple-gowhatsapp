package main

import "testing"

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
