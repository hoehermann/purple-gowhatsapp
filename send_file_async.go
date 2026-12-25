package main

/*
#include "constants.h"
#include "bridge.h"
*/
import "C"

import (
	"context"
	"errors"
	"html"
	"os"
	"path/filepath"
	"sync"
	"time"

	"go.mau.fi/whatsmeow"
	"go.mau.fi/whatsmeow/types"
)

/*
 * A file sent by "Send File", in the background: Pidgin goes on while it is uploaded and its
 * message sent, and its transfer is ended once the message is sent, or not. Cancelled meanwhile,
 * the file is sent no more, and its message, if sent already, is deleted for everyone.
 */
type file_sending struct {
	mutex     sync.Mutex
	handler   *Handler
	recipient types.JID
	id        types.MessageID // of the message, once sent
	cancelled bool
	done      bool
	// closed once its message is sent, or not, and deleted if cancelled
	finished chan struct{}
	// what is shown of the file once its transfer is completed
	response *whatsmeow.SendResponse
	filename string
	data     []byte
}

var file_sendings = map[C.uintptr_t]*file_sending{}
var file_sendings_mutex sync.Mutex

// what is being sent for files, kept past their transfers' ends: their messages and the
// deletions of those cancelled late, each closing its channel once done
var file_messages_sending = map[chan struct{}]*Handler{}

// its message deleted for everyone, as one deleted from its menu
func (sending *file_sending) revoke() {
	client := sending.handler.client
	_, err := client.SendMessage(context.Background(), sending.recipient, client.BuildRevoke(sending.recipient, types.EmptyJID, sending.id))
	if err != nil {
		sending.handler.log.Warnf("Message %s of a file cancelled not deleted: %v", sending.id, err)
	} else {
		sending.handler.log.Infof("Message %s of a file cancelled deleted.", sending.id)
	}
}

//export gowhatsapp_go_send_file_start
func gowhatsapp_go_send_file_start(account *PurpleAccount, who *C.char, filename *C.char, xfer C.uintptr_t) *C.char {
	handler, ok := handlers[account]
	if !ok {
		return C.CString("Not connected.")
	}
	recipient, err := parseJID(C.GoString(who))
	if err != nil {
		return C.CString(err.Error())
	}
	path := C.GoString(filename)
	sending := &file_sending{handler: handler, recipient: recipient, finished: make(chan struct{})}
	file_sendings_mutex.Lock()
	file_sendings[xfer] = sending
	file_sendings_mutex.Unlock()
	go func() {
		data, err := os.ReadFile(path)
		sending.mutex.Lock()
		if err == nil && sending.cancelled {
			err = errors.New("Cancelled.")
		}
		sending.mutex.Unlock()
		// uploaded, it is sent only if not cancelled meanwhile
		may_send := func() bool {
			sending.mutex.Lock()
			defer sending.mutex.Unlock()
			if sending.cancelled {
				return false
			}
			file_sendings_mutex.Lock()
			file_messages_sending[sending.finished] = handler
			file_sendings_mutex.Unlock()
			return true
		}
		var response *whatsmeow.SendResponse
		if err == nil {
			// a group's address says it is one
			response, err = handler.send_file_bytes(recipient, recipient.Server == types.GroupServer, data, filepath.Base(path), true, "", may_send)
		}
		// cancelled before this, it is deleted here; after, by the cancelling
		sending.mutex.Lock()
		sending.done = true
		// failed without an answer, it may have been sent all the same: kept for deleting
		if response != nil && response.ID != "" {
			sending.id = response.ID
		}
		if err == nil {
			sending.response, sending.filename, sending.data = response, filepath.Base(path), data
		}
		revoke := sending.id != "" && sending.cancelled
		sending.mutex.Unlock()
		if revoke {
			sending.revoke()
		}
		file_sendings_mutex.Lock()
		delete(file_messages_sending, sending.finished)
		file_sendings_mutex.Unlock()
		close(sending.finished)
		message := ""
		if err != nil {
			message = err.Error()
		}
		C.gowhatsapp_send_file_done(xfer, C.CString(message))
	}()
	return nil
}

/*
 * The account closing: the files whose messages are being sent are waited for, a while, so
 * that one cancelled is deleted before the connection is gone. Uploads are not: their messages,
 * cancelled, are not sent.
 */
func (handler *Handler) wait_file_sendings(limit time.Duration) {
	var waited []chan struct{}
	file_sendings_mutex.Lock()
	for finished, of := range file_messages_sending {
		if of == handler {
			waited = append(waited, finished)
		}
	}
	file_sendings_mutex.Unlock()
	deadline := time.After(limit)
	for _, finished := range waited {
		select {
		case <-finished:
		case <-deadline:
			handler.log.Warnf("Closing while the message of a file is still being sent.")
			return
		}
	}
}

/*
 * Shows a file just sent, by the message's ID, as one sent from another device is shown: its
 * picture, its link and what it is. Set where media are shown so; false if it is not shown.
 */
var show_sent_file_media func(handler *Handler, recipient types.JID, isGroup bool, id string, data []byte) bool

/*
 * A file sent shown in its conversation as a message of ours, as this device gets no echo of what
 * it sends and Pidgin echoes no file: by its name, unless shown as media are. Not with the echo
 * setting "never".
 */
func (handler *Handler) show_file_sent(recipient types.JID, isGroup bool, response *whatsmeow.SendResponse, filename string, data []byte) {
	if purple_get_string(handler.account, C.GOWHATSAPP_ECHO_OPTION, C.GOWHATSAPP_ECHO_CHOICE_ON_SUCCESS) == C.GoString(C.GOWHATSAPP_ECHO_CHOICE_NEVER) || handler.client.Store.ID == nil {
		return
	}
	if show_sent_file_media != nil && show_sent_file_media(handler, recipient, isGroup, response.ID, data) {
		return
	}
	id := response.ID
	purple_display_text_message(handler.account, recipient.ToNonAD().String(), isGroup, true, handler.client.Store.ID.ToNonAD().String(), nil, response.Timestamp, "<i>"+html.EscapeString(filename)+"</i>", &id)
}

// Cancelled by the user: its message deleted, if sent already, or not sent at all
//
//export gowhatsapp_go_send_file_cancel
func gowhatsapp_go_send_file_cancel(xfer C.uintptr_t) {
	file_sendings_mutex.Lock()
	sending, ok := file_sendings[xfer]
	file_sendings_mutex.Unlock()
	if !ok {
		return
	}
	sending.mutex.Lock()
	sending.cancelled = true
	// sent already, the goroutine past its check: deleted here
	revoke := sending.done && sending.id != ""
	sending.mutex.Unlock()
	if revoke {
		// waited for by the account closing, as the message's sending is
		deleted := make(chan struct{})
		file_sendings_mutex.Lock()
		file_messages_sending[deleted] = sending.handler
		file_sendings_mutex.Unlock()
		go func() {
			sending.revoke()
			file_sendings_mutex.Lock()
			delete(file_messages_sending, deleted)
			file_sendings_mutex.Unlock()
			close(deleted)
		}()
	}
}

// Whether the file's message is sent already, its transfer not yet ended
//
//export gowhatsapp_go_send_file_sent
func gowhatsapp_go_send_file_sent(xfer C.uintptr_t) C.int {
	file_sendings_mutex.Lock()
	sending, ok := file_sendings[xfer]
	file_sendings_mutex.Unlock()
	if !ok {
		return 0
	}
	sending.mutex.Lock()
	defer sending.mutex.Unlock()
	if sending.done && sending.response != nil && !sending.cancelled {
		return 1
	}
	return 0
}

/*
 * The transfer ended, in the main loop, as a cancel is told: forgotten, and its file shown as sent
 * if it was sent and not cancelled before this.
 */
//
//export gowhatsapp_go_send_file_finish
func gowhatsapp_go_send_file_finish(xfer C.uintptr_t, shown C.int) {
	file_sendings_mutex.Lock()
	sending, ok := file_sendings[xfer]
	delete(file_sendings, xfer)
	file_sendings_mutex.Unlock()
	if !ok || shown == 0 {
		return
	}
	sending.mutex.Lock()
	response, filename, data := sending.response, sending.filename, sending.data
	sending.data = nil
	sending.mutex.Unlock()
	if response != nil {
		sending.handler.show_file_sent(sending.recipient, sending.recipient.Server == types.GroupServer, response, filename, data)
	}
}
