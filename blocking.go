package main

/*
#include "constants.h"
*/
import "C"

import (
	"context"
	"sync"
	"time"

	"go.mau.fi/whatsmeow/types"
	"go.mau.fi/whatsmeow/types/events"
)

/*
 * Blocking contacts, with libpurple's own "Block" and "Unblock" (prpl add_deny and rem_deny), as
 * tdlib-purple has a member's or a stranger's menu block them: purple's list of those blocked
 * follows WhatsApp's, as it is on connecting and as it changes, on any device.
 */

/*
 * What changes purple's list, or WhatsApp's, is done in the order it comes, one at a time: a block
 * asked for after an unblock is the last sent, and a list fetched is published before the changes
 * that come after it, and never over them.
 */
var blocklist_queues = map[*Handler][]func(){}
var blocklist_retries = map[*Handler]bool{} // those to ask for the list again a minute after it was not got
var blocklist_mutex sync.Mutex

func (handler *Handler) in_blocklist_order(work func()) {
	blocklist_mutex.Lock()
	queue, running := blocklist_queues[handler]
	blocklist_queues[handler] = append(queue, work)
	blocklist_mutex.Unlock()
	if running {
		return
	}
	go func() {
		for {
			blocklist_mutex.Lock()
			queue := blocklist_queues[handler]
			if len(queue) == 0 || handler.closed.Load() {
				// done, or the account signed off: what is left is dropped
				delete(blocklist_queues, handler)
				blocklist_mutex.Unlock()
				return
			}
			blocklist_queues[handler] = queue[1:]
			blocklist_mutex.Unlock()
			queue[0]()
		}
	}()
}

// Asks for the list again after that long: once, however often it was not got meanwhile
func (handler *Handler) retry_blocklist(after time.Duration) {
	blocklist_mutex.Lock()
	defer blocklist_mutex.Unlock()
	if blocklist_retries[handler] {
		return
	}
	blocklist_retries[handler] = true
	time.AfterFunc(after, func() {
		blocklist_mutex.Lock()
		delete(blocklist_retries, handler)
		blocklist_mutex.Unlock()
		if !handler.closed.Load() {
			handler.in_blocklist_order(handler.sync_blocklist)
		}
	})
}

// Purple's list of those blocked is WhatsApp's from now on; not got, it is asked for again a minute later
func (handler *Handler) sync_blocklist() {
	blocklist, err := handler.client.GetBlocklist(context.TODO(), "")
	if err != nil || blocklist == nil {
		handler.log.Warnf("Cannot get the list of those blocked, trying again in a minute: %v", err)
		handler.retry_blocklist(time.Minute)
		return
	}
	jids := make([]string, 0, len(blocklist.Items))
	complete := true
	for _, item := range blocklist.Items {
		jid := item.PN
		if jid.IsEmpty() {
			jid = handler.lidToPn(item.LID, "blocklist")
		}
		// one whose number is not known may be in purple's list by number, which then stays
		complete = complete && jid.Server != types.HiddenUserServer
		jids = append(jids, jid.ToNonAD().String())
	}
	if !handler.closed.Load() {
		purple_set_blocklist(handler.account, jids, complete)
	}
}

// Puts one in purple's list or takes them out, unless the account signed off meanwhile: signed on
// again, its list may be newer (what was passed to purple before that is shown before it, too)
func (handler *Handler) show_blocked(who string, blocked bool) {
	if !handler.closed.Load() {
		purple_set_blocked(handler.account, who, blocked)
	}
}

func (handler *Handler) handle_blocklist(evt *events.Blocklist) {
	handler.in_blocklist_order(func() {
		if evt.Action == events.BlocklistActionModify || len(evt.Changes) == 0 {
			// the whole list is to be asked for again
			handler.sync_blocklist()
			return
		}
		jids := make([]string, 0, len(evt.Changes))
		for _, change := range evt.Changes {
			jid := handler.lidToPn(change.JID, "blocklist change")
			if jid.Server == types.HiddenUserServer {
				// one whose number is not known: purple's list may have them by number, which the
				// whole list says
				handler.sync_blocklist()
				return
			}
			jids = append(jids, jid.ToNonAD().String())
		}
		for i, change := range evt.Changes {
			handler.show_blocked(jids[i], change.Action == events.BlocklistChangeActionBlock)
		}
	})
}

//export gowhatsapp_go_block
func gowhatsapp_go_block(account *PurpleAccount, who *C.char, block C.int) {
	handler, ok := handlers[account]
	if !ok {
		return
	}
	name := C.GoString(who)
	handler.in_blocklist_order(func() {
		jid, err := parseJID(name)
		if err == nil {
			action := events.BlocklistChangeActionUnblock
			if block != 0 {
				action = events.BlocklistChangeActionBlock
			}
			_, err = handler.client.UpdateBlocklist(context.TODO(), jid.ToNonAD(), action, "")
		}
		if err == nil {
			// as WhatsApp has it now, whatever a list fetched meanwhile said
			handler.show_blocked(jid.ToNonAD().String(), block != 0)
		} else {
			verb := "unblock"
			if block != 0 {
				verb = "block"
			}
			// told in the log, not in a conversation of the contact's, which it would open; purple's
			// list, changed by libpurple already, is as it was, and then WhatsApp's again (which alone
			// would unblock no one, if it has someone whose number is not known)
			handler.log.Warnf("Unable to %s %s: %v", verb, name, err)
			handler.show_blocked(name, block == 0)
			handler.sync_blocklist()
		}
	})
}

/*
 * Who sent a message, for its menu in Pidgin's window to block or unblock them, as tdlib-purple's
 * menu of a message does: their JID, or NULL if the message is ours or not in the cache. The caller
 * frees it.
 */
//export gowhatsapp_go_message_sender
func gowhatsapp_go_message_sender(account *PurpleAccount, chat *C.char, id *C.char) *C.char {
	handler, ok := handlers[account]
	if !ok {
		return nil
	}
	jid, err := parseJID(C.GoString(chat))
	cached_message := handler.lookup_cached_message_by_id(C.GoString(id))
	if err != nil || cached_message == nil || cached_message.Source.IsFromMe || cached_message.Chat.ToNonAD() != jid.ToNonAD() {
		return nil
	}
	return C.CString(cached_message.Sender.ToNonAD().String())
}
