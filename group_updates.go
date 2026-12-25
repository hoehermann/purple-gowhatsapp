package main

import (
	"context"
	"fmt"
	"html"
	"slices"
	"strings"
	"sync"
	"time"

	"go.mau.fi/whatsmeow/types"
	"go.mau.fi/whatsmeow/types/events"
)

/*
 * Names the members of a group as the conversation shows them: we are "you".
 */
func (handler *Handler) member_names(jids []types.JID) string {
	names := make([]string, 0, len(jids))
	for _, jid := range jids {
		names = append(names, handler.member_name(jid))
	}
	switch len(names) {
	case 0:
		return ""
	case 1:
		return names[0]
	}
	return strings.Join(names[:len(names)-1], ", ") + " and " + names[len(names)-1]
}

func (handler *Handler) is_member_us(jid types.JID) bool {
	jid = handler.lidToPn(jid, "naming a group member").ToNonAD()
	return handler.client.Store.ID != nil && jid == handler.client.Store.ID.ToNonAD()
}

func (handler *Handler) member_name(jid types.JID) string {
	if handler.is_member_us(jid) {
		return "you"
	}
	jid = handler.lidToPn(jid, "naming a group member").ToNonAD()
	return purple_get_alias(handler.account, jid.String())
}

// whether the only member in the list is the one who made the change
func is_only(jids []types.JID, who *types.JID) bool {
	return who != nil && len(jids) == 1 && jids[0].ToNonAD() == who.ToNonAD()
}

/*
 * A group's members, name or description changed. Its conversation, if open, gets a line saying
 * so, and the group is queried again, so that its list of members is the group's as it is now.
 */
func (handler *Handler) handle_group_info(evt *events.GroupInfo) {
	sender := evt.Sender
	if evt.SenderPN != nil {
		sender = evt.SenderPN
	}
	by := "Someone"
	if sender != nil {
		by = handler.sentence_names(*sender)
	}
	lines := []string{}
	if len(evt.Join) > 0 {
		if sender == nil || is_only(evt.Join, sender) {
			how := ""
			if evt.JoinReason == "invite" {
				how = " by an invite link"
			}
			lines = append(lines, fmt.Sprintf("%s joined%s.", handler.sentence_names(evt.Join...), how))
		} else {
			lines = append(lines, fmt.Sprintf("%s added %s.", by, handler.member_names(evt.Join)))
		}
	}
	if len(evt.Leave) > 0 {
		if sender == nil || is_only(evt.Leave, sender) {
			lines = append(lines, fmt.Sprintf("%s left.", handler.sentence_names(evt.Leave...)))
		} else {
			lines = append(lines, fmt.Sprintf("%s removed %s.", by, handler.member_names(evt.Leave)))
		}
	}
	if len(evt.Promote) > 0 {
		lines = append(lines, fmt.Sprintf("%s made %s an admin.", by, handler.member_names(evt.Promote)))
	}
	if len(evt.Demote) > 0 {
		lines = append(lines, fmt.Sprintf("%s made %s no longer an admin.", by, handler.member_names(evt.Demote)))
	}
	if evt.Name != nil {
		lines = append(lines, fmt.Sprintf("%s renamed the group to „%s“.", by, evt.Name.Name))
	}
	if evt.Topic != nil {
		if evt.Topic.TopicDeleted || evt.Topic.Topic == "" {
			lines = append(lines, fmt.Sprintf("%s removed the group's description.", by))
		} else {
			lines = append(lines, fmt.Sprintf("%s changed the group's description to: %s", by, evt.Topic.Topic))
		}
	}
	if evt.Locked != nil {
		if evt.Locked.IsLocked {
			lines = append(lines, fmt.Sprintf("%s allowed only admins to edit the group's info.", by))
		} else {
			lines = append(lines, fmt.Sprintf("%s allowed all members to edit the group's info.", by))
		}
	}
	if evt.Announce != nil {
		if evt.Announce.IsAnnounce {
			lines = append(lines, fmt.Sprintf("%s allowed only admins to send messages.", by))
		} else {
			lines = append(lines, fmt.Sprintf("%s allowed all members to send messages.", by))
		}
	}
	if evt.Ephemeral != nil {
		if evt.Ephemeral.IsEphemeral && evt.Ephemeral.DisappearingTimer > 0 {
			lines = append(lines, fmt.Sprintf("%s turned on disappearing messages: new messages disappear after %s.", by, timer_text(evt.Ephemeral.DisappearingTimer)))
		} else {
			lines = append(lines, fmt.Sprintf("%s turned off disappearing messages.", by))
		}
	}
	if evt.MembershipApprovalMode != nil {
		if evt.MembershipApprovalMode.IsJoinApprovalRequired {
			lines = append(lines, fmt.Sprintf("%s required admins to approve new members.", by))
		} else {
			lines = append(lines, fmt.Sprintf("%s let new members join without admins' approval.", by))
		}
	}
	if evt.NewInviteLink != nil {
		lines = append(lines, fmt.Sprintf("%s reset the group's invite link, now %s", by, *evt.NewInviteLink))
	}
	if evt.Link != nil {
		lines = append(lines, link_text(by, "linked", evt.Link))
	}
	if evt.Unlink != nil {
		if evt.Unlink.UnlinkReason == types.GroupUnlinkReasonDelete {
			lines = append(lines, fmt.Sprintf("The community „%s“ was deleted.", linked_name(evt.Unlink)))
		} else {
			lines = append(lines, link_text(by, "unlinked", evt.Unlink))
		}
	}
	if evt.Suspended {
		lines = append(lines, "WhatsApp suspended the group.")
	}
	if evt.Unsuspended {
		lines = append(lines, "WhatsApp lifted the group's suspension.")
	}
	if evt.Delete != nil {
		deleted := "The group was deleted"
		if sender != nil {
			deleted = fmt.Sprintf("%s deleted the group", by)
		}
		if evt.Delete.DeleteReason != "" {
			deleted += fmt.Sprintf(" (reason: %s)", evt.Delete.DeleteReason)
		}
		lines = append(lines, deleted+".")
	}
	// told as they come, whatever WhatsApp sends that whatsmeow does not understand
	for _, node := range evt.UnknownChanges {
		if node != nil {
			lines = append(lines, fmt.Sprintf("%s changed the group in a way not understood here (%s).", by, node.Tag))
		}
	}
	for i := range lines {
		lines[i] = escape_text(lines[i])
	}
	if len(lines) > 0 {
		purple_display_group_update(handler.account, evt.JID.ToNonAD().String(), evt.Timestamp, strings.Join(lines, "<br>"))
	}
	if len(evt.Join) > 0 || len(evt.Leave) > 0 || evt.Name != nil {
		go handler.refresh_group(evt.JID)
	}
}

// the name of the other group in the change, or its ID if WhatsApp does not say
func linked_name(change *types.GroupLinkChange) string {
	if change.Group.Name != "" {
		return change.Group.Name
	}
	return change.Group.JID.String()
}

// a group linked to or unlinked from a community, or another of its groups
func link_text(by string, done string, change *types.GroupLinkChange) string {
	name := linked_name(change)
	switch change.Type {
	case types.GroupLinkChangeTypeParent:
		if done == "linked" {
			return fmt.Sprintf("%s added the group to the community „%s“.", by, name)
		}
		return fmt.Sprintf("%s removed the group from the community „%s“.", by, name)
	case types.GroupLinkChangeTypeSub:
		if done == "linked" {
			return fmt.Sprintf("%s added the group „%s“ to the community.", by, name)
		}
		return fmt.Sprintf("%s removed the group „%s“ from the community.", by, name)
	}
	return fmt.Sprintf("%s %s the group „%s“ (%s).", by, done, name, change.Type)
}

// how long a disappearing message lasts, as the phone app offers it: in days, else in hours
func timer_text(seconds uint32) string {
	plural := func(n uint32, unit string) string {
		if n == 1 {
			return "1 " + unit
		}
		return fmt.Sprintf("%d %ss", n, unit)
	}
	switch {
	case seconds%86400 == 0:
		return plural(seconds/86400, "day")
	case seconds%3600 == 0:
		return plural(seconds/3600, "hour")
	case seconds%60 == 0:
		return plural(seconds/60, "minute")
	}
	return plural(seconds, "second")
}

// Members' names starting a sentence: we are "You", the others' names are as they are
func (handler *Handler) sentence_names(jids ...types.JID) string {
	names := handler.member_names(jids)
	if len(jids) > 0 && handler.is_member_us(jids[0]) {
		return "You" + names[len("you"):]
	}
	return names
}

/*
 * We were added to a group, or joined it: it is listed as the groups we were in already are,
 * and its conversation, if open, says so.
 */
func (handler *Handler) handle_joined_group(evt *events.JoinedGroup) {
	group := evt.GroupInfo
	group.Participants = handler.groupChatParticipantsLidToPn(group.Participants, "joined group")
	purple_update_group(handler.account, &group)
	text := "You joined the group."
	if evt.Reason == "invite" {
		text = "You joined the group by an invite link."
	} else if sender := evt.Sender; sender != nil {
		if evt.SenderPN != nil {
			sender = evt.SenderPN
		}
		text = fmt.Sprintf("%s added you to the group.", handler.sentence_names(*sender))
	}
	purple_display_group_update(handler.account, group.JID.ToNonAD().String(), time.Now(), html.EscapeString(text))
}

/*
 * The queries of groups, numbered as they start: whoever passes a group to purple, the answer to
 * the latest query of it goes (see purple_update_group_info), so that the members and the name
 * shown never go back to earlier ones. By account, as each gets its own answers.
 */
type group_key struct {
	account *PurpleAccount
	jid     types.JID
}
type group_answer struct {
	query uint64
	group types.GroupInfo
}

var group_answers = struct {
	sync.Mutex
	queries uint64                      // begun so far
	pending map[*types.GroupInfo]uint64 // answers not passed on yet: to which query each is
	newest  map[group_key]group_answer
}{pending: map[*types.GroupInfo]uint64{}, newest: map[group_key]group_answer{}}

func begin_group_query() uint64 {
	group_answers.Lock()
	defer group_answers.Unlock()
	group_answers.queries++
	return group_answers.queries
}

// The answers to the query, which are to be passed to purple
func end_group_query(query uint64, groups ...*types.GroupInfo) {
	group_answers.Lock()
	defer group_answers.Unlock()
	for _, group := range groups {
		if group != nil {
			group_answers.pending[group] = query
		}
	}
}

/*
 * What to pass to purple for this group: itself, or the answer to a later query. One that is no
 * answer to a query, as WhatsApp told of it, is the latest there is. The lock is the caller's,
 * who holds it until the group is passed on.
 */
func newest_group(account *PurpleAccount, group *types.GroupInfo) *types.GroupInfo {
	query, queried := group_answers.pending[group]
	delete(group_answers.pending, group)
	if !queried {
		group_answers.queries++
		query = group_answers.queries
	}
	key := group_key{account, group.JID.ToNonAD()}
	newest, known := group_answers.newest[key]
	if !known || newest.query <= query {
		// a copy, as the caller may change its own
		newest = group_answer{query, *group}
		newest.group.Participants = slices.Clone(group.Participants)
		group_answers.newest[key] = newest
	}
	return &newest.group
}

// A group as WhatsApp has it, to be passed to purple
func (handler *Handler) query_group(jid types.JID) (*types.GroupInfo, error) {
	query := begin_group_query()
	group, err := handler.client.GetGroupInfo(context.TODO(), jid)
	if err != nil {
		return nil, err
	}
	end_group_query(query, group)
	return group, nil
}

// All the groups we are in, each to be passed to purple
func (handler *Handler) query_joined_groups() ([]*types.GroupInfo, error) {
	query := begin_group_query()
	groups, err := handler.client.GetJoinedGroups(context.TODO())
	if err != nil {
		return nil, err
	}
	end_group_query(query, groups...)
	return groups, nil
}

/*
 * Queries the group anew, as joining its conversation does: its name and its members; not
 * answered, some more times, each after a longer while.
 * This joins no conversation, as a group known already does not when it changes.
 */
func (handler *Handler) refresh_group(jid types.JID) {
	jid = jid.ToNonAD()
	for wait := time.Second; ; wait *= 2 {
		group, err := handler.query_group(jid)
		if err == nil && group != nil {
			group.Participants = handler.groupChatParticipantsLidToPn(group.Participants, "group update")
			purple_update_group_info(handler.account, group, true)
			return
		}
		handler.log.Warnf("Cannot get information on group %s after its update: %v", jid.String(), err)
		if wait > 30*time.Second {
			return
		}
		time.Sleep(wait)
	}
}

// a group's picture changed or removed: its conversation, if open, says by whom, as for the rest
func (handler *Handler) handle_group_picture(evt *events.Picture) {
	if evt.JID.Server != types.GroupServer {
		return
	}
	by := "Someone"
	if !evt.Author.IsEmpty() {
		by = handler.sentence_names(evt.Author)
	}
	text := fmt.Sprintf("%s changed the group's picture.", by)
	if evt.Remove {
		text = fmt.Sprintf("%s removed the group's picture.", by)
	}
	purple_display_group_update(handler.account, evt.JID.ToNonAD().String(), evt.Timestamp, html.EscapeString(text))
}
