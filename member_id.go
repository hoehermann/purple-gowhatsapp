package main

/*
#include "constants.h"
*/
import "C"

import (
	"go.mau.fi/whatsmeow/types"
)

/*
 * A member as kept muted: by phone number once WhatsApp has told it for a hidden (LID) member, so
 * that a mute set on the member before keeps to them after. The caller frees it.
 */
//export gowhatsapp_go_member_id
func gowhatsapp_go_member_id(account *PurpleAccount, who *C.char) *C.char {
	id := C.GoString(who)
	handler, ok := handlers[account]
	if !ok || handler.client == nil {
		return C.CString(id)
	}
	jid, err := types.ParseJID(id)
	if err != nil {
		return C.CString(id)
	}
	return C.CString(handler.lidToPn(jid, "member mute").ToNonAD().String())
}
