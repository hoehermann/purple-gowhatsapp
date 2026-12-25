package main

/*
#include "constants.h"
*/
import "C"

import (
	"context"
	"time"

	"go.mau.fi/whatsmeow/types"
)

/*
 * Whether the chat is muted, as set on the phone: its sounds in Pidgin are off then, unless set
 * there. Not known, it is not.
 */
//export gowhatsapp_go_chat_muted
func gowhatsapp_go_chat_muted(account *PurpleAccount, who *C.char) C.int {
	handler, ok := handlers[account]
	if !ok || handler.client == nil || handler.client.Store.ChatSettings == nil {
		return 0
	}
	jid, err := types.ParseJID(C.GoString(who))
	if err != nil {
		return 0
	}
	settings, err := handler.client.Store.ChatSettings.GetChatSettings(context.TODO(), jid)
	if err != nil || !settings.Found || !time.Now().Before(settings.MutedUntil) {
		return 0
	}
	return 1
}
