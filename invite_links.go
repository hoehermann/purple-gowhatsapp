package main

/*
#include "constants.h"
#include "bridge.h"
*/
import "C"

import (
	"context"
	"errors"
	"fmt"
	"slices"
	"strconv"
	"time"

	"go.mau.fi/whatsmeow"
	"go.mau.fi/whatsmeow/types"
)

/*
 * A group's invite link, whatsapp://chat?code=..., followed: the group is looked up, and joined
 * once the user agrees, as the phone app asks too.
 */
//export gowhatsapp_go_follow_invite
func gowhatsapp_go_follow_invite(account *PurpleAccount, code *C.char) {
	handler, ok := handlers[account]
	if !ok {
		return
	}
	invite := C.GoString(code)
	go func() {
		group, err := handler.client.GetGroupInfoFromLink(context.TODO(), invite)
		if err != nil || group == nil {
			purple_invite(handler.account, 2, "", "", fmt.Sprintf("The invitation cannot be looked up: %v", err), nil)
			return
		}
		// asking to join, where admins approve those joining (3)
		stage := 0
		if group.GroupMembershipApprovalMode.IsJoinApprovalRequired {
			stage = 3
		}
		members := group.ParticipantCount
		if members == 0 {
			members = len(group.Participants)
		}
		purple_invite_members(handler.account, stage, group.JID.ToNonAD().String(), group.Name, invite, members)
	}()
}

//export gowhatsapp_go_join_invite
func gowhatsapp_go_join_invite(account *PurpleAccount, code *C.char) {
	handler, ok := handlers[account]
	if !ok {
		return
	}
	invite := C.GoString(code)
	go func() {
		jid, err := handler.client.JoinGroupWithLink(context.TODO(), invite)
		if err != nil {
			purple_invite(handler.account, 2, "", "", fmt.Sprintf("The group cannot be joined: %v", err), nil)
			return
		}
		group, err := handler.client.GetGroupInfo(context.TODO(), jid)
		for try := 1; !is_join_told(group, err) && try < join_lookups; try++ {
			time.Sleep(join_lookups_pause)
			group, err = handler.client.GetGroupInfo(context.TODO(), jid)
		}
		if !is_join_told(group, err) {
			// not entered: it may be that the administrators are only asked
			handler.log.Warnf("Whether group %s is joined is not known: %v", jid, err)
			purple_invite(handler.account, 4, jid.ToNonAD().String(), "", "WhatsApp does not say yet whether you are in the group, or its administrators are to let you in first. Once you are in, it is in the account's list of rooms.", nil)
			return
		}
		if is_join_pending(group, err, handler.client.Store.GetJID(), handler.client.Store.GetLID()) {
			purple_invite(handler.account, 4, jid.ToNonAD().String(), "", "The group's administrators have been asked to let you in.", nil)
			return
		}
		group.Participants = handler.groupChatParticipantsLidToPn(group.Participants, "group joined by a link")
		purple_update_group(handler.account, group)
		// the conversation entered has them at once, with no lookup of its own
		purple_invite(handler.account, 1, jid.ToNonAD().String(), group.Name, "", group.Participants)
	}()
}

// how often a group just joined is looked up until it is known whether we are in it, and how long apart
const join_lookups = 3
const join_lookups_pause = 2 * time.Second

// Whether a lookup tells if we are in the group: it is refused for not being in it, or has the members
func is_join_told(group *types.GroupInfo, err error) bool {
	return errors.Is(err, whatsmeow.ErrNotInGroup) || (err == nil && group != nil && len(group.Participants) > 0)
}

/*
 * Whether a group asked to join is only asked: its administrators are to approve it yet. The join
 * is answered the same either way, but a group's members are told only to those in it.
 */
func is_join_pending(group *types.GroupInfo, err error, own ...types.JID) bool {
	if errors.Is(err, whatsmeow.ErrNotInGroup) {
		return true
	}
	if err != nil || group == nil || len(group.Participants) == 0 {
		return false
	}
	for _, participant := range group.Participants {
		for _, jid := range []types.JID{participant.JID, participant.PhoneNumber, participant.LID} {
			if !jid.IsEmpty() && slices.ContainsFunc(own, func(us types.JID) bool { return us.ToNonAD() == jid.ToNonAD() }) {
				return false
			}
		}
	}
	return true
}

// an invitation looked up, with its group's number of members, told as the message's ID
func purple_invite_members(account *PurpleAccount, stage int, remoteJid string, name string, text string, members int) {
	cmessage := C.struct_gowhatsapp_message{
		account:   account,
		msgtype:   C.char(C.gowhatsapp_message_type_invite),
		subtype:   C.char(stage),
		text:      C.CString(text),
		remoteJid: C.CString(remoteJid),
	}
	if name != "" {
		cmessage.name = C.CString(name)
	}
	if members > 0 {
		cmessage.messageId = C.CString(strconv.Itoa(members))
	}
	C.gowhatsapp_process_message_bridge(cmessage)
}

/*
 * An invitation's progress, for purple: looked up (0, or 3 if admins approve those joining),
 * asking to join the group, the number of members, if known, as the message's ID; joined (1), its
 * conversation entered, with the participants if known; asked to join, awaiting approval (4); or
 * failed (2), the text saying which and why.
 */
func purple_invite(account *PurpleAccount, stage int, remoteJid string, name string, text string, participants []types.GroupParticipant) {
	cmessage := C.struct_gowhatsapp_message{
		account: account,
		msgtype: C.char(C.gowhatsapp_message_type_invite),
		subtype: C.char(stage),
		text:    C.CString(text),
	}
	if remoteJid != "" {
		cmessage.remoteJid = C.CString(remoteJid)
	}
	if name != "" {
		cmessage.name = C.CString(name)
	}
	if participants != nil {
		cmessage.participants = participants_to_ntcstrarray(participants)
	}
	C.gowhatsapp_process_message_bridge(cmessage)
}
