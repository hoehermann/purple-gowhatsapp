package main

/*
#include "constants.h"
*/
import "C"

import (
	"bytes"
	"context"
	"fmt"
	"math"
	"net/http"
	"net/url"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"strconv"
	"strings"
	"sync"

	"go.mau.fi/whatsmeow"
	"go.mau.fi/whatsmeow/proto/waE2E"
	"go.mau.fi/whatsmeow/types"
	"google.golang.org/protobuf/proto"
)

/*
 * Files pasted into a message being written, as tdlib-purple has them: numbered, in one sequence
 * per chat, and written into the message by placeholders. [Image#N] and [Video#N] send a picture
 * or video as such, [name#N] sends what is numbered N as a file of that name, its own to begin
 * with. The text after a placeholder is its caption. Files are not copied: one gone by the time
 * the message is sent keeps it from being sent. A picture of the clipboard's is saved to a file of
 * its own, removed once the account disconnects.
 */
type pasted_file struct {
	path      string
	name      string
	kind      string // "Image", "Video" or "" for anything else, by its content
	temporary bool
}

type pasted_files struct {
	last  int
	files map[int]*pasted_file
}

var pasted = struct {
	sync.Mutex
	chats map[*PurpleAccount]map[string]*pasted_files
}{chats: map[*PurpleAccount]map[string]*pasted_files{}}

// what the file's content is, as WhatsApp can send it: a photo, a video, or anything else as a document
func pasted_kind(path string) string {
	file, err := os.Open(path)
	if err != nil {
		return ""
	}
	defer file.Close()
	start := make([]byte, 512)
	n, _ := file.Read(start)
	switch http.DetectContentType(start[:n]) {
	case "image/jpeg", "image/png":
		return "Image"
	case "video/mp4":
		return "Video"
	}
	return ""
}

func (file *pasted_file) placeholder(number int) string {
	if file.kind != "" {
		return fmt.Sprintf("[%s#%d]", file.kind, number)
	}
	return fmt.Sprintf("[%s#%d]", placeholder_name(file.name), number)
}

// A file's name as its placeholder has it: what would end the placeholder, or break its line, as "_"
func placeholder_name(name string) string {
	return strings.Map(func(r rune) rune {
		if r == '#' || r == '[' || r == ']' || r == '\n' {
			return '_'
		}
		return r
	}, name)
}

/*
 * Numbers the file for the chat, a file pasted again keeping its number, and gives its placeholder.
 */
func paste_file(account *PurpleAccount, chat string, path string, temporary bool) string {
	pasted.Lock()
	defer pasted.Unlock()
	chats, ok := pasted.chats[account]
	if !ok {
		chats = map[string]*pasted_files{}
		pasted.chats[account] = chats
	}
	files, ok := chats[chat]
	if !ok {
		files = &pasted_files{files: map[int]*pasted_file{}}
		chats[chat] = files
	}
	for number, file := range files.files {
		if file.path == path {
			return file.placeholder(number)
		}
	}
	files.last++
	file := &pasted_file{path: path, name: filepath.Base(path), kind: pasted_kind(path), temporary: temporary}
	files.files[files.last] = file
	return file.placeholder(files.last)
}

// The files pasted for the account's chats are forgotten, those saved for it removed
func forget_pasted(account *PurpleAccount) {
	pasted.Lock()
	defer pasted.Unlock()
	for _, files := range pasted.chats[account] {
		for _, file := range files.files {
			if file.temporary {
				os.Remove(file.path)
			}
		}
	}
	delete(pasted.chats, account)
}

func lookup_pasted(account *PurpleAccount, chat string, number int) *pasted_file {
	pasted.Lock()
	defer pasted.Unlock()
	if files, ok := pasted.chats[account][chat]; ok {
		if file, ok := files.files[number]; ok {
			copied := *file
			return &copied
		}
	}
	return nil
}

var placeholder_pattern = regexp.MustCompile(`\[([^\[\]#\n]+)#([0-9]+)\]`)

/*
 * A message's parts: the text before its first placeholder, then each file pasted with the text
 * after it as its caption. Placeholders of nothing pasted stay text. nil if there are none.
 */
type message_part struct {
	file    *pasted_file
	as_file bool
	name    string
	text    string
}

func (handler *Handler) split_at_placeholders(chat string, text string) []message_part {
	matches := placeholder_pattern.FindAllStringSubmatchIndex(text, -1)
	parts := []message_part{{}}
	last := 0
	for _, m := range matches {
		number, _ := strconv.Atoi(text[m[4]:m[5]])
		file := lookup_pasted(handler.account, chat, number)
		if file == nil {
			continue
		}
		parts[len(parts)-1].text += text[last:m[0]]
		label := text[m[2]:m[3]]
		part := message_part{file: file, name: file.name}
		if !strings.EqualFold(label, "Image") && !strings.EqualFold(label, "Video") {
			// a file under the name written, its own extension kept, if it has none
			part.as_file = true
			part.name = label
			if label == placeholder_name(file.name) {
				// the name as pasted, characters a placeholder cannot have included
				part.name = file.name
			}
			if filepath.Ext(part.name) == "" {
				part.name += filepath.Ext(file.path)
			}
		}
		parts = append(parts, part)
		last = m[1]
	}
	if len(parts) == 1 {
		return nil
	}
	parts[len(parts)-1].text += text[last:]
	for i := range parts {
		parts[i].text = strings.TrimSpace(parts[i].text)
	}
	return parts
}

/*
 * A message with files pasted is shown by the plug-in, part by part, as each is sent, with the
 * echo setting "internal" too: Pidgin's echo would show what was typed, placeholders and all, and
 * with no message's ID. The sending, waited for with "internal", is then told to Pidgin as done
 * without an echo (see gowhatsapp_go_send_message).
 */
var shown_parts = struct {
	sync.Mutex
	accounts map[*PurpleAccount]bool
}{accounts: map[*PurpleAccount]bool{}}

/*
 * Shows a file just sent, by the message's ID, as one sent from another device is shown: its
 * picture, its link and what it is. Set where media are shown so (see media.go); false if it is not
 * shown.
 */
var show_sent_file func(handler *Handler, recipient types.JID, isGroup bool, id string, data []byte) bool

// whether the plug-in shows what it sends itself, as the echo setting says
func (handler *Handler) shows_sent() bool {
	setting := purple_get_string(handler.account, C.GOWHATSAPP_ECHO_OPTION, C.GOWHATSAPP_ECHO_CHOICE_ON_SUCCESS)
	return setting == C.GoString(C.GOWHATSAPP_ECHO_CHOICE_ON_SUCCESS) || setting == C.GoString(C.GOWHATSAPP_ECHO_CHOICE_INTERNAL)
}

// whether the message just sent was shown part by part, so that Pidgin's echo is not wanted
func took_echo(account *PurpleAccount) bool {
	shown_parts.Lock()
	defer shown_parts.Unlock()
	shown := shown_parts.accounts[account]
	delete(shown_parts.accounts, account)
	return shown
}

/*
 * Sends a message with files pasted into it: its text before the first, if any, then each file
 * with the text after it as its caption. Returns true if all went.
 */
func (handler *Handler) send_with_attachments(recipient types.JID, isGroup bool, parts []message_part) bool {
	chat := recipient.ToNonAD().String()
	fail := func(reason string) bool {
		purple_display_system_message(handler.account, chat, isGroup, "Unable to send: "+reason)
		return false
	}
	// every file read first: one gone sends no part of the message
	// once each, however often named
	datas := make([][]byte, len(parts))
	read := map[string][]byte{}
	for i, part := range parts {
		if part.file != nil {
			data, ok := read[part.file.path]
			if !ok {
				var err error
				data, err = os.ReadFile(part.file.path)
				if err != nil {
					return fail(fmt.Sprintf("%s cannot be read: %v", part.file.path, err))
				}
				read[part.file.path] = data
			}
			datas[i] = data
		}
	}
	for i, part := range parts {
		if part.file == nil {
			// as text, a command or not: the command was the message's, if any
			if part.text != "" && !handler.send_literal_text(recipient, isGroup, part.text) {
				return false
			}
			continue
		}
		data := datas[i]
		var response *whatsmeow.SendResponse
		var err error
		if part.as_file {
			response, err = handler.send_document_bytes(recipient, isGroup, data, part.name, part.text)
		} else {
			response, err = handler.send_file_bytes(recipient, isGroup, data, part.name, true, part.text)
		}
		if err != nil {
			return fail(fmt.Sprintf("%s: %v", part.name, err))
		}
		// this device gets no echo of what it sends: shown as one sent from the phone is, if it can
		// be, else told as the file's name, with the caption
		if handler.shows_sent() && (show_sent_file == nil || !show_sent_file(handler, recipient, isGroup, response.ID, data)) {
			shown := "<i>" + html_escape(part.name) + "</i>"
			if part.text != "" {
				shown += "<br>" + escape_text(part.text)
			}
			id := response.ID
			purple_display_text_message(handler.account, chat, isGroup, true, handler.client.Store.ID.ToNonAD().String(), nil, response.Timestamp, shown, &id)
		}
	}
	// all sent and shown: with "internal", the sending waited for is told to Pidgin without an echo
	if purple_get_string(handler.account, C.GOWHATSAPP_ECHO_OPTION, C.GOWHATSAPP_ECHO_CHOICE_ON_SUCCESS) == C.GoString(C.GOWHATSAPP_ECHO_CHOICE_INTERNAL) {
		shown_parts.Lock()
		shown_parts.accounts[handler.account] = true
		shown_parts.Unlock()
	}
	return true
}

/*
 * Text sent as it is, without a look for commands or placeholders in it: the part of a message
 * before its first file. Shown as sent, as the files after it are.
 */
func (handler *Handler) send_literal_text(recipient types.JID, isGroup bool, text string) bool {
	msg := &waE2E.Message{Conversation: &text}
	if expiration_days := purple_get_int(handler.account, C.GOWHATSAPP_EXPIRATION_OPTION, 0); expiration_days > 0 {
		msg = &waE2E.Message{ExtendedTextMessage: &waE2E.ExtendedTextMessage{Text: &text, ContextInfo: &waE2E.ContextInfo{Expiration: proto.Uint32(expiration_seconds(expiration_days))}}}
	}
	response, err := handler.client.SendMessage(context.Background(), recipient, msg)
	if err != nil {
		purple_display_system_message(handler.account, recipient.ToNonAD().String(), isGroup, html_escape(fmt.Sprintf("Error sending message: %v", err)))
		return false
	}
	if handler.shows_sent() {
		id := response.ID
		purple_display_text_message(handler.account, recipient.ToNonAD().String(), isGroup, true, handler.client.Store.ID.ToNonAD().String(), nil, response.Timestamp, escape_text(text), &id)
	}
	handler.add_to_cache(msg, response.ID, recipient, response.Sender, types.MessageSource{Chat: recipient, Sender: response.Sender, IsFromMe: true, IsGroup: isGroup}, response.Timestamp)
	return true
}

// the most days whose seconds fit the message's expiration
const expiration_days_most = math.MaxUint32 / (24 * 60 * 60)

// the account's "Message duration in days" in seconds, as many as fit if more
func expiration_seconds(days int) uint32 {
	if days > expiration_days_most {
		days = expiration_days_most
	}
	return uint32(days) * 24 * 60 * 60
}

/*
 * A file's message made to disappear as the account's "Message duration in days" says, as its text
 * messages do: the expiration in the context of whichever kind it is, its other context kept.
 */
func (handler *Handler) expire_file_message(msg *waE2E.Message) {
	days := purple_get_int(handler.account, C.GOWHATSAPP_EXPIRATION_OPTION, 0)
	if days <= 0 || msg == nil {
		return
	}
	expiration := proto.Uint32(expiration_seconds(days))
	set := func(context **waE2E.ContextInfo) {
		if *context == nil {
			*context = &waE2E.ContextInfo{}
		}
		(*context).Expiration = expiration
	}
	switch {
	case msg.ImageMessage != nil:
		set(&msg.ImageMessage.ContextInfo)
	case msg.VideoMessage != nil:
		set(&msg.VideoMessage.ContextInfo)
	case msg.AudioMessage != nil:
		set(&msg.AudioMessage.ContextInfo)
	case msg.DocumentMessage != nil:
		set(&msg.DocumentMessage.ContextInfo)
	case msg.StickerMessage != nil:
		set(&msg.StickerMessage.ContextInfo)
	}
}

func html_escape(text string) string {
	return strings.ReplaceAll(strings.ReplaceAll(strings.ReplaceAll(text, "&", "&amp;"), "<", "&lt;"), ">", "&gt;")
}

/*
 * Sends the data as a document, whatever its content, as a file pasted is when its placeholder
 * names it.
 */
func (handler *Handler) send_document_bytes(recipient types.JID, isGroup bool, data []byte, filename string, caption string) (*whatsmeow.SendResponse, error) {
	mimetype := http.DetectContentType(data)
	// the name as written, its extension kept, as the phone shows it: what the receiving app makes of a name without one is its own guess
	msg, err := handler.send_file_document(data, mimetype, filename, caption)
	if err != nil {
		return nil, fmt.Errorf("failed to upload file: %v", err)
	}
	handler.expire_file_message(msg)
	response, err := handler.client.SendMessage(context.Background(), recipient, msg)
	if err != nil {
		return nil, fmt.Errorf("error sending file: %v", err)
	}
	cached := &waE2E.Message{DocumentMessage: msg.DocumentMessage, Conversation: &filename}
	handler.add_to_cache(cached, response.ID, recipient, response.Sender, types.MessageSource{Chat: recipient, Sender: response.Sender, IsFromMe: true, IsGroup: isGroup}, response.Timestamp)
	return &response, nil
}

/*
 * ?paste, for front-ends without Pidgin's window, such as Finch, which take nothing into their
 * input line: the files copied to the clipboard, or its picture, are numbered, and their
 * placeholders said, to be written into the message where they go. The clipboard is read with
 * xclip, found in PATH.
 */
func (handler *Handler) paste_from_clipboard(recipient types.JID, isGroup bool) bool {
	chat := recipient.ToNonAD().String()
	say := func(text string) bool {
		purple_display_system_message(handler.account, chat, isGroup, html_escape(text))
		return true
	}
	xclip, err := exec.LookPath("xclip")
	if err != nil {
		return say("?paste needs xclip, which is not found.")
	}
	targets, _ := exec.Command(xclip, "-selection", "clipboard", "-o", "-t", "TARGETS").Output()
	placeholders := []string{}
	if bytes.Contains(targets, []byte("text/uri-list")) {
		list, _ := exec.Command(xclip, "-selection", "clipboard", "-o", "-t", "text/uri-list").Output()
		for _, line := range strings.Split(string(list), "\n") {
			line = strings.TrimSpace(line)
			if path, ok := local_path(line); ok {
				placeholders = append(placeholders, paste_file(handler.account, chat, path, false))
			}
		}
	} else if bytes.Contains(targets, []byte("image/png")) {
		picture, err := exec.Command(xclip, "-selection", "clipboard", "-o", "-t", "image/png").Output()
		if err == nil && len(picture) > 0 {
			file, err := os.CreateTemp("", "gowhatsapp-pasted-*.png")
			if err != nil {
				return say("The clipboard's picture cannot be saved: " + err.Error())
			}
			_, err = file.Write(picture)
			if close_err := file.Close(); err == nil {
				err = close_err
			}
			if err != nil {
				os.Remove(file.Name())
				return say("The clipboard's picture cannot be saved: " + err.Error())
			}
			placeholders = append(placeholders, paste_file(handler.account, chat, file.Name(), true))
		}
	}
	if len(placeholders) == 0 {
		return say("Nothing to paste: the clipboard has neither files nor a picture.")
	}
	return say("Pasted: " + strings.Join(placeholders, " ") + " – write them into the message where they go.")
}

// The path of a file:// URI of this machine
func local_path(uri string) (string, bool) {
	if !strings.HasPrefix(uri, "file://") {
		return "", false
	}
	rest := strings.TrimPrefix(uri, "file://")
	if !strings.HasPrefix(rest, "/") {
		// a host named: only this one's
		slash := strings.Index(rest, "/")
		if slash < 0 || (rest[:slash] != "localhost" && rest[:slash] != "") {
			return "", false
		}
		rest = rest[slash:]
	}
	path, err := url.PathUnescape(rest)
	return path, err == nil
}

//export gowhatsapp_go_paste_file
func gowhatsapp_go_paste_file(account *PurpleAccount, chat *C.char, path *C.char, temporary C.int) *C.char {
	return C.CString(paste_file(account, C.GoString(chat), C.GoString(path), temporary != 0))
}
