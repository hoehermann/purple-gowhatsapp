package main

/*
#include "constants.h"
#include "bridge.h"
extern void gowhatsapp_invitees_found(PurpleAccount *account, char *chat, char *typed, char *found, int loose);
*/
import "C"

import (
	"cmp"
	"context"
	"fmt"
	"html"
	"sort"
	"strings"
	"unicode"

	"go.mau.fi/whatsmeow"
	"go.mau.fi/whatsmeow/types"
)

// someone who might be meant, to be added to a group
type invitee struct {
	jid     types.JID
	label   string
	details string
}

// the names a contact goes by, the best first
func contact_names(contact types.ContactInfo) []string {
	names := []string{}
	for _, name := range []string{contact.FullName, contact.PushName, contact.BusinessName, contact.FirstName} {
		if name != "" {
			names = append(names, name)
		}
	}
	return names
}

// whether the text is a phone number, written in any usual way
func phone_digits(text string) string {
	digits := ""
	for _, c := range text {
		switch {
		case unicode.IsDigit(c):
			digits += string(c)
		case strings.ContainsRune("+-() .", c):
		default:
			return ""
		}
	}
	if len(digits) < 7 {
		return ""
	}
	return digits
}

// a name as others chose it, on one line, and without what separates those found (see encode_invitees)
func plain_name(name string) string {
	return strings.TrimSpace(strings.Map(func(c rune) rune {
		if unicode.IsControl(c) {
			return ' '
		}
		return c
	}, name))
}

// those found, as the C side takes them: each as "ID\x1flabel\x1fdetails", separated by "\x1e"
func encode_invitees(found []invitee) string {
	encoded := []string{}
	for _, one := range found {
		encoded = append(encoded, one.jid.String()+"\x1f"+plain_name(one.label)+"\x1f"+plain_name(one.details))
	}
	return strings.Join(encoded, "\x1e")
}

func (handler *Handler) invitee_of(jid types.JID, contacts map[types.JID]types.ContactInfo) invitee {
	found := invitee{jid: jid, label: "+" + jid.User, details: "+" + jid.User}
	if names := contact_names(contacts[jid]); len(names) > 0 {
		found.label = names[0]
		if len(names) > 1 && names[1] != names[0] {
			found.details += ", ~" + names[1]
		}
	}
	return found
}

/*
 * Who might be meant by what was typed into Pidgin's "Invite" dialog: one as such, by ID; one
 * found on WhatsApp by phone number; one contact named so exactly, alone; else all contacts whose
 * names have it, in any case. The user is never among them. Told, too, whether to ask even about
 * one alone: found by part of a name, or by the name they gave themselves, as anyone may give any.
 */
func (handler *Handler) find_invitees(typed string) ([]invitee, bool) {
	typed = strings.TrimSpace(typed)
	if typed == "" {
		// which every name has in it
		return nil, false
	}
	ctx := context.TODO()
	contacts, err := handler.client.Store.Contacts.GetAllContacts(ctx)
	if err != nil {
		handler.log.Warnf("Could not get the contacts, to find whom to add: %v", err)
		contacts = map[types.JID]types.ContactInfo{}
	}
	if strings.Contains(typed, "@") {
		// of a person, as "Bob@Work" is one of no one
		if jid, err := types.ParseJID(typed); err == nil && (jid.Server == types.DefaultUserServer || jid.Server == types.HiddenUserServer) {
			return []invitee{handler.invitee_of(handler.lidToPn(jid, "invite").ToNonAD(), contacts)}, false
		}
	}
	if digits := phone_digits(typed); digits != "" {
		responses, err := handler.client.IsOnWhatsApp(ctx, []string{"+" + digits})
		if err != nil {
			handler.log.Warnf("Could not look up %s on WhatsApp, to add: %v", digits, err)
			return nil, false
		}
		for _, response := range responses {
			if response.IsIn {
				return []invitee{handler.invitee_of(handler.lidToPn(response.JID, "invite").ToNonAD(), contacts)}, false
			}
		}
		return nil, false
	}
	return handler.match_invitees(contacts_by_number(contacts, func(jid types.JID) types.JID { return handler.lidToPn(jid, "invite") }), typed)
}

/*
 * The contacts by phone number: one known by a LID too has the names given there where it has
 * none by its number.
 */
func contacts_by_number(contacts map[types.JID]types.ContactInfo, number_of func(types.JID) types.JID) map[types.JID]types.ContactInfo {
	by_number := map[types.JID]types.ContactInfo{}
	for _, by_lid := range []bool{false, true} {
		for jid, contact := range contacts {
			if (jid.Server == types.HiddenUserServer) != by_lid {
				continue
			}
			number := jid.ToNonAD()
			if by_lid {
				number = number_of(jid).ToNonAD()
			}
			known := by_number[number]
			known.FullName = cmp.Or(known.FullName, contact.FullName)
			known.PushName = cmp.Or(known.PushName, contact.PushName)
			known.BusinessName = cmp.Or(known.BusinessName, contact.BusinessName)
			known.FirstName = cmp.Or(known.FirstName, contact.FirstName)
			by_number[number] = known
		}
	}
	return by_number
}

// Those of the contacts named as typed, as find_invitees gives them
func (handler *Handler) match_invitees(contacts map[types.JID]types.ContactInfo, typed string) ([]invitee, bool) {
	me := handler.client.Store.ID
	exact := map[types.JID]bool{} // whether so in the user's address book
	partial := map[types.JID]bool{}
	wanted := strings.ToLower(typed)
	for jid, contact := range contacts {
		if jid.Server != types.DefaultUserServer || (me != nil && jid.User == me.User) {
			continue
		}
		for i, name := range []string{contact.FullName, contact.PushName, contact.BusinessName, contact.FirstName} {
			if name == "" {
				continue
			}
			lower := strings.ToLower(name)
			// a first name alone is taken as part of a name, as tdlib-purple takes it
			if lower == wanted && i < 3 {
				exact[jid] = exact[jid] || i == 0
			}
			if strings.Contains(lower, wanted) {
				partial[jid] = true
			}
		}
	}
	chosen, ask := partial, true
	if len(exact) == 1 {
		chosen = exact
		for _, saved := range exact {
			ask = !saved
		}
	}
	found := []invitee{}
	for jid := range chosen {
		found = append(found, handler.invitee_of(jid, contacts))
	}
	sort.Slice(found, func(i, j int) bool { return found[i].label < found[j].label })
	return found, ask
}

/*
 * Finds who might be meant, in the background, as a number is looked up on WhatsApp; told to the
 * C side, which asks which, if need be, in purple's main loop.
 */
//export gowhatsapp_go_find_invitees
func gowhatsapp_go_find_invitees(account *PurpleAccount, chat *C.char, typed *C.char) {
	handler, ok := handlers[account]
	if !ok {
		return
	}
	chat_jid := C.GoString(chat)
	text := C.GoString(typed)
	go func() {
		found, loose := handler.find_invitees(text)
		c_chat := C.CString(chat_jid)
		c_typed := C.CString(text)
		c_found := C.CString(encode_invitees(found))
		c_loose := C.int(0)
		if loose {
			c_loose = 1
		}
		C.gowhatsapp_invitees_found(account, c_chat, c_typed, c_found, c_loose)
	}()
}

// why WhatsApp would not add one, by the code it gives
func add_refusal(code int) string {
	switch code {
	case 403:
		return "they take invitations to groups only from their contacts; send them the group's invite link instead"
	case 408:
		return "they left the group recently"
	case 409:
		return "they are in the group already"
	case 401:
		return "one of you has blocked the other"
	}
	return fmt.Sprintf("WhatsApp refused (code %d)", code)
}

/*
 * Adds those chosen to the group, in the background: each one not added told in the group's
 * conversation.
 */
//export gowhatsapp_go_add_participants
func gowhatsapp_go_add_participants(account *PurpleAccount, chat *C.char, jids *C.char) {
	handler, ok := handlers[account]
	if !ok {
		return
	}
	chat_jid := C.GoString(chat)
	list := strings.Fields(C.GoString(jids))
	go func() {
		group, err := types.ParseJID(chat_jid)
		if err != nil {
			return
		}
		adding := []types.JID{}
		for _, one := range list {
			if jid, err := types.ParseJID(one); err == nil {
				adding = append(adding, jid)
			}
		}
		results, err := handler.client.UpdateGroupParticipants(context.TODO(), group, adding, whatsmeow.ParticipantChangeAdd)
		if err != nil {
			purple_display_system_message(handler.account, chat_jid, true, html.EscapeString(fmt.Sprintf("Cannot add user to group: %v", err)))
			return
		}
		for _, result := range results {
			if result.Error != 0 {
				refused := handler.lidToPn(result.JID, "invite").ToNonAD()
				// by the contact's name, or the number: the buddy list is for purple's main loop only
				contacts := map[types.JID]types.ContactInfo{}
				if contact, err := handler.client.Store.Contacts.GetContact(context.TODO(), refused); err == nil {
					contacts[refused] = contact
				}
				who := handler.invitee_of(refused, contacts).label
				purple_display_system_message(handler.account, chat_jid, true, html.EscapeString(fmt.Sprintf("Cannot add user to group: %s: %s.", who, add_refusal(result.Error))))
			}
		}
	}()
}
