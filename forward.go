package main

/*
#include <stdlib.h>
#include "constants.h"
#include "bridge.h"
*/
import "C"

import (
	"context"
	"crypto/sha256"
	"encoding/hex"
	"fmt"
	"html"
	"io"
	"math"
	"os"
	"path/filepath"
	"sort"
	"strings"
	"sync"
	"sync/atomic"
	"time"
	"unsafe"

	"go.mau.fi/whatsmeow"
	"go.mau.fi/whatsmeow/proto/waE2E"
	"go.mau.fi/whatsmeow/types"
	"go.mau.fi/whatsmeow/types/events"
	"google.golang.org/protobuf/proto"
)

/*
 * Forwarding a message from its menu, as tdlib-purple does: to a chat of this account, as
 * WhatsApp forwards, marked as forwarded; elsewhere, to another account's buddy or chat, its text
 * said to be forwarded from its sender, its file sent after it where the account takes files.
 */

// The message's content as a forward: marked as such, and counted, as the phone app counts forwards of forwards
func forwarded_copy(message *waE2E.Message) *waE2E.Message {
	copied := proto.Clone(message).(*waE2E.Message)
	info := func(old *waE2E.ContextInfo) *waE2E.ContextInfo {
		score := uint32(1)
		if old != nil {
			score = old.GetForwardingScore() + 1
		}
		return &waE2E.ContextInfo{IsForwarded: proto.Bool(true), ForwardingScore: proto.Uint32(score)}
	}
	content := &waE2E.Message{}
	switch {
	case copied.ImageMessage != nil:
		content.ImageMessage = copied.ImageMessage
		content.ImageMessage.ContextInfo = info(content.ImageMessage.ContextInfo)
	case copied.VideoMessage != nil:
		content.VideoMessage = copied.VideoMessage
		content.VideoMessage.ContextInfo = info(content.VideoMessage.ContextInfo)
	case copied.AudioMessage != nil:
		content.AudioMessage = copied.AudioMessage
		content.AudioMessage.ContextInfo = info(content.AudioMessage.ContextInfo)
	case copied.DocumentMessage != nil:
		content.DocumentMessage = copied.DocumentMessage
		content.DocumentMessage.ContextInfo = info(content.DocumentMessage.ContextInfo)
	case copied.StickerMessage != nil:
		content.StickerMessage = copied.StickerMessage
		content.StickerMessage.ContextInfo = info(content.StickerMessage.ContextInfo)
	case copied.LocationMessage != nil:
		content.LocationMessage = copied.LocationMessage
		content.LocationMessage.ContextInfo = info(content.LocationMessage.ContextInfo)
	case copied.ContactMessage != nil:
		content.ContactMessage = copied.ContactMessage
		content.ContactMessage.ContextInfo = info(content.ContactMessage.ContextInfo)
	case copied.ExtendedTextMessage != nil:
		content.ExtendedTextMessage = copied.ExtendedTextMessage
		content.ExtendedTextMessage.ContextInfo = info(content.ExtendedTextMessage.ContextInfo)
	case copied.Conversation != nil:
		content.ExtendedTextMessage = &waE2E.ExtendedTextMessage{Text: copied.Conversation, ContextInfo: info(nil)}
	default:
		return nil
	}
	return content
}

// The file a message has, to download, and its name
func message_file(message *waE2E.Message) (whatsmeow.DownloadableMessage, string) {
	switch {
	case message.ImageMessage != nil:
		return message.ImageMessage, "image" + extension_of(message.ImageMessage.GetMimetype(), ".jpg")
	case message.VideoMessage != nil:
		return message.VideoMessage, "video" + extension_of(message.VideoMessage.GetMimetype(), ".mp4")
	case message.AudioMessage != nil:
		return message.AudioMessage, "audio" + extension_of(message.AudioMessage.GetMimetype(), ".ogg")
	case message.DocumentMessage != nil:
		name := filepath.Base(message.DocumentMessage.GetFileName())
		if name == "" || name == "." || name == ".." || name == "/" {
			name = "document" + extension_of(message.DocumentMessage.GetMimetype(), "")
		}
		return message.DocumentMessage, name
	case message.StickerMessage != nil:
		return message.StickerMessage, "sticker.webp"
	}
	return nil, ""
}

func extension_of(mimetype string, fallback string) string {
	switch strings.SplitN(mimetype, ";", 2)[0] {
	case "image/jpeg":
		return ".jpg"
	case "image/png":
		return ".png"
	case "image/webp":
		return ".webp"
	case "video/mp4":
		return ".mp4"
	case "audio/ogg":
		return ".ogg"
	case "audio/mpeg":
		return ".mp3"
	case "application/pdf":
		return ".pdf"
	}
	return fallback
}

// Media to be viewed once, which WhatsApp does not forward
func is_view_once(message *waE2E.Message) bool {
	return message.GetImageMessage().GetViewOnce() || message.GetVideoMessage().GetViewOnce() || message.GetAudioMessage().GetViewOnce()
}

// Says so in the media itself, as it is cached without the envelope that says it
func mark_view_once(message *waE2E.Message) {
	switch {
	case message.GetImageMessage() != nil:
		message.ImageMessage.ViewOnce = proto.Bool(true)
	case message.GetVideoMessage() != nil:
		message.VideoMessage.ViewOnce = proto.Bool(true)
	case message.GetAudioMessage() != nil:
		message.AudioMessage.ViewOnce = proto.Bool(true)
	}
}

// What can be forwarded: a message of the chat, with text or a file, or a location or contact
func (handler *Handler) forwardable(chat string, id string) *CachedMessage {
	jid, err := parseJID(chat)
	cached_message := handler.lookup_cached_message_by_id(id)
	if err != nil || cached_message == nil || cached_message.Chat.ToNonAD() != jid.ToNonAD() || is_view_once(&cached_message.Message) || forwarded_copy(&cached_message.Message) == nil {
		return nil
	}
	return cached_message
}

func (handler *Handler) forward_failed(chat string, to string, reason string) {
	jid, _ := parseJID(chat)
	purple_display_system_message(handler.account, jid.ToNonAD().String(), jid.Server == types.GroupServer, html.EscapeString(fmt.Sprintf("The message was not forwarded to %s: %s", to, reason)))
}

// The message forwarded to a chat of this account, as the phone app forwards
func (handler *Handler) forward(chat string, id string, to string, label string) {
	cached_message := handler.forwardable(chat, id)
	recipient, err := parseJID(to)
	if cached_message == nil || err != nil {
		handler.forward_failed(chat, label, "no such message or chat")
		return
	}
	content := forwarded_copy(&cached_message.Message)
	cached_message = nil
	if days := purple_get_int(handler.account, C.GOWHATSAPP_EXPIRATION_OPTION, 0); days > 0 && content.ExtendedTextMessage != nil {
		// text disappears as what is typed does; a number of days too large for the field is cut to what fits
		content.ExtendedTextMessage.ContextInfo.Expiration = proto.Uint32(uint32(min(int64(days)*24*60*60, math.MaxUint32)))
	}
	handler.log.Infof("Forwarding message %s to %s.", id, recipient.String())
	response, err := handler.client.SendMessage(context.Background(), recipient, content)
	if err != nil {
		handler.forward_failed(chat, label, err.Error())
		return
	}
	// this device gets no echo of what it sends, nor libpurple of what was not typed: shown here as one
	// sent from another of our devices is, unless never
	// ours by our number, as send_message.go has it: the response may name our LID, which libpurple would not take for us
	own := response.Sender
	if handler.client.Store.ID != nil {
		own = handler.client.Store.ID.ToNonAD()
	}
	setting := purple_get_string(handler.account, C.GOWHATSAPP_ECHO_OPTION, C.GOWHATSAPP_ECHO_CHOICE_ON_SUCCESS)
	if setting == C.GoString(C.GOWHATSAPP_ECHO_CHOICE_NEVER) {
		isGroup := recipient.Server == types.GroupServer
		handler.add_to_cache(content, response.ID, recipient, own, types.MessageSource{Chat: recipient, Sender: own, IsFromMe: true, IsGroup: isGroup}, response.Timestamp)
		return
	}
	info := types.MessageInfo{
		MessageSource: types.MessageSource{Chat: recipient, Sender: own, IsFromMe: true, IsGroup: recipient.Server == types.GroupServer},
		ID:            response.ID,
		Timestamp:     response.Timestamp,
	}
	handler.handle_message(content, info, &events.Message{Info: info, Message: content})
}

// Who sent the message, by name: ourselves by the name we go by
func (handler *Handler) sender_display_name(cached_message *CachedMessage) string {
	if cached_message.Source.IsFromMe {
		if handler.client.Store.PushName != "" {
			return handler.client.Store.PushName
		}
		return cached_message.Sender.User
	}
	who := C.CString(cached_message.Sender.ToNonAD().String())
	defer C.free(unsafe.Pointer(who))
	if name := gowhatsapp_go_get_display_name(handler.account, who); name != nil {
		defer C.free(unsafe.Pointer(name))
		return C.GoString(name)
	}
	return cached_message.Sender.User
}

//export gowhatsapp_go_forwardable
func gowhatsapp_go_forwardable(account *PurpleAccount, chat *C.char, id *C.char) C.int {
	handler, ok := handlers[account]
	if !ok || handler.forwardable(C.GoString(chat), C.GoString(id)) == nil {
		return 0
	}
	return 1
}

//export gowhatsapp_go_forward
func gowhatsapp_go_forward(account *PurpleAccount, chat *C.char, id *C.char, to *C.char, label *C.char) {
	handler, ok := handlers[account]
	if !ok {
		return
	}
	go handler.forward(C.GoString(chat), C.GoString(id), C.GoString(to), C.GoString(label))
}

/*
 * The message as forwarded elsewhere, in HTML: from whom, and its text; NULL if it has neither text
 * nor a file. Whether it has a file is said.
 */
//export gowhatsapp_go_forward_text
func gowhatsapp_go_forward_text(account *PurpleAccount, chat *C.char, id *C.char, has_file *C.int) *C.char {
	handler, ok := handlers[account]
	if !ok {
		return nil
	}
	cached_message := handler.forwardable(C.GoString(chat), C.GoString(id))
	if cached_message == nil {
		return nil
	}
	text := message_text(&cached_message.Message)
	// a location or a contact as shown when it came
	if lm := cached_message.Message.GetLocationMessage(); lm != nil {
		// the position as a geo: URI, whose opening the desktop chooses
		text = format_location(lm) + fmt.Sprintf("\ngeo:%.6f,%.6f", lm.GetDegreesLatitude(), lm.GetDegreesLongitude())
	} else if cm := cached_message.Message.GetContactMessage(); cm != nil {
		text = format_contact(cm.GetDisplayName(), cm.GetVcard())
	}
	file, _ := message_file(&cached_message.Message)
	*has_file = 0
	if file != nil {
		*has_file = 1
		if cached_message.Source.IsFromMe && text == cached_message.Message.GetConversation() {
			// sent from here, cached with the file's name for its text
			text = ""
			if caption := message_caption(&cached_message.Message); caption != "" {
				text = caption
			}
		}
	}
	if text == "" && file == nil {
		return nil
	}
	html := "<b>Forwarded from " + html.EscapeString(handler.sender_display_name(cached_message)) + ":</b>"
	if text != "" {
		html += "<br>" + escape_text(text)
	}
	return C.CString(html)
}

func message_caption(message *waE2E.Message) string {
	switch {
	case message.ImageMessage != nil:
		return message.ImageMessage.GetCaption()
	case message.VideoMessage != nil:
		return message.VideoMessage.GetCaption()
	case message.DocumentMessage != nil:
		return message.DocumentMessage.GetCaption()
	}
	return ""
}

/*
 * Files downloaded to be forwarded stay, by their SHA-256, in a directory of the plug-in's: a file
 * forwarded again, to whichever destination, is not downloaded again, and whoever sends it reads
 * it as long as it needs. Nothing here takes them off: where the plug-in keeps a cache of media,
 * the three below put them there, to be found by the rest of it and pruned with the rest.
 */

// where files to forward go
var forward_directory = func(purple_user_dir string) string {
	return filepath.Join(purple_user_dir, "whatsapp-forwarded")
}

// a file downloaded already, wherever it went, found by its hash
var find_downloaded = func(sha256_hex string, length uint64) string { return "" }

// a file downloaded for a forward, told to whoever indexes downloads
var note_downloaded = func(sha256_hex string, length uint64, path string) {}

// forwarded_file_matches tells whether the file at path is the one with this hash
func forwarded_file_matches(path string, sha256_hex string, length uint64) bool {
	file, err := os.Open(path)
	if err != nil {
		return false
	}
	defer file.Close()
	info, err := file.Stat()
	if err != nil || !info.Mode().IsRegular() || (length != 0 && uint64(info.Size()) != length) {
		return false
	}
	hash := sha256.New()
	if _, err := io.Copy(hash, file); err != nil {
		return false
	}
	return hex.EncodeToString(hash.Sum(nil)) == sha256_hex
}

/*
 * The path of the message's file, downloaded if it is not here yet, under its own name in a
 * directory named by its hash.
 */
func (handler *Handler) forwarded_file(directory string, file whatsmeow.DownloadableMessage, name string) (string, error) {
	sha256_hex := hex.EncodeToString(file.GetFileSHA256())
	length := uint64(0)
	if sized, ok := file.(interface{ GetFileLength() uint64 }); ok {
		length = sized.GetFileLength()
	}
	if len(file.GetFileSHA256()) == 0 {
		// no hash to find it by: a directory of its own
		sub, err := os.MkdirTemp(directory, "")
		if err != nil {
			return "", err
		}
		path := filepath.Join(sub, name)
		if err := handler.download_attachment(path, file); err != nil {
			os.RemoveAll(sub)
			return "", err
		}
		return path, nil
	}
	if path := find_downloaded(sha256_hex, length); path != "" {
		return path, nil
	}
	sub := filepath.Join(directory, sha256_hex)
	path := filepath.Join(sub, name)
	if !forwarded_file_matches(path, sha256_hex, length) {
		// downloaded beside, and put in place only once whole: a file of its own for each download,
		// as two forwards of one file may fetch it at once
		os.MkdirAll(sub, 0o700)
		// named shortly: the file's own name, with a random part added, could be too long
		temporary, err := os.CreateTemp(sub, "forward-*.part")
		if err != nil {
			return "", err
		}
		partial := temporary.Name()
		temporary.Close()
		if err := handler.download_attachment(partial, file); err != nil {
			os.Remove(partial)
			return "", err
		}
		if err := os.Rename(partial, path); err != nil {
			os.Remove(partial)
			// the other download put it in place meanwhile
			if forwarded_file_matches(path, sha256_hex, length) {
				return path, nil
			}
			return "", err
		}
		note_downloaded(sha256_hex, length, path)
	}
	return path, nil
}

/*
 * The message's file, found or downloaded (see above), for libpurple to send to another account's
 * buddy or chat: handed to the main thread once it is there.
 */
//export gowhatsapp_go_forward_file
func gowhatsapp_go_forward_file(account *PurpleAccount, chat *C.char, id *C.char, user_dir *C.char, to_account *PurpleAccount, to *C.char, to_chat C.int, label *C.char, text *C.char) {
	handler, ok := handlers[account]
	if !ok {
		return
	}
	chat_string, id_string, dir, to_string, label_string := C.GoString(chat), C.GoString(id), C.GoString(user_dir), C.GoString(to), C.GoString(label)
	// sent with the file, once it is there, or not at all
	text_string := C.GoString(text)
	go func() {
		cached_message := handler.forwardable(chat_string, id_string)
		var file whatsmeow.DownloadableMessage
		name := ""
		if cached_message != nil {
			file, name = message_file(&cached_message.Message)
		}
		if file == nil {
			handler.forward_failed(chat_string, label_string, "its file is gone")
			return
		}
		directory := forward_directory(dir)
		os.MkdirAll(directory, 0o700)
		path, err := handler.forwarded_file(directory, file, name)
		if err != nil {
			handler.forward_failed(chat_string, label_string, err.Error())
			return
		}
		jid, _ := parseJID(chat_string)
		cmessage := C.struct_gowhatsapp_message{
			account:   handler.account,
			msgtype:   C.char(C.gowhatsapp_message_type_forward_file),
			remoteJid: C.CString(jid.ToNonAD().String()),
			senderJid: C.CString(to_string),
			name:      C.CString(label_string),
			filename:  C.CString(path),
			text:      C.CString(text_string),
			subtype:   bool_to_Cchar(to_chat != 0),
			isGroup:   bool_to_Cchar(jid.Server == types.GroupServer),
			blob:      unsafe.Pointer(to_account),
		}
		C.gowhatsapp_process_message_bridge(cmessage)
	}()
}

/*
 * What kind of group each joined one is, for the forward dialog: a community's own group takes no
 * messages, and its announcements group has the community's name. Learnt from the list of joined
 * groups on connecting (tried again a few times, if it fails), from each group joined since or
 * changed, and from the list of rooms, whenever it is fetched.
 */
const (
	group_plain         = 0
	group_community     = 1
	group_announcements = 2
)

var group_kinds = map[*Handler]map[string]int{}

// and their members, as the phone app shows them to tell groups apart
var group_members = map[*Handler]map[string][]types.JID{}
var group_kinds_mutex sync.Mutex

func group_kind(group *types.GroupInfo) int {
	if group.IsParent {
		return group_community
	}
	if group.IsDefaultSubGroup {
		return group_announcements
	}
	return group_plain
}

/*
 * A group's kind and members, as just learnt: changed, if from an event, newer than any list of all
 * groups being fetched; otherwise from such a list, of no known order to another one.
 */
func (handler *Handler) learn_group(group *types.GroupInfo, changed bool) {
	jid := group.JID.ToNonAD().String()
	members := []types.JID{}
	for _, participant := range handler.groupChatParticipantsLidToPn(group.Participants, "forward dialog") {
		members = append(members, participant.JID.ToNonAD())
	}
	group_kinds_mutex.Lock()
	defer group_kinds_mutex.Unlock()
	// a connection closed meanwhile, or replaced, keeps nothing
	if group_learners[handler.account] != handler {
		return
	}
	if group_kinds[handler] == nil {
		group_kinds[handler] = map[string]int{}
	}
	if group_members[handler] == nil {
		group_members[handler] = map[string][]types.JID{}
	}
	group_kinds[handler][jid] = group_kind(group)
	group_members[handler][jid] = members
	if fetch := group_fetches[handler]; changed && fetch != nil {
		fetch.kinds[jid] = group_kind(group)
		fetch.members[jid] = members
	}
}

/*
 * The connection of each account whose groups were last asked for: one asking earlier, finishing
 * later, publishes nothing, as what it learnt is older.
 */
var group_learners = map[*PurpleAccount]*Handler{}

// those whose kinds and members are followed by events, once each
var group_watchers = map[*Handler]bool{}

// the groups changed while all are being fetched, as the events told: newer than what it gets
type group_fetch struct {
	kinds   map[string]int
	members map[string][]types.JID
}

// each connection's fetch of all groups under way, the latest if several: only it publishes
var group_fetches = map[*Handler]*group_fetch{}

/*
 * A group joined, or one changed (members, or made a community's): learnt anew, by its information
 * fetched, as the change says only what changed.
 */
func (handler *Handler) watch_groups() {
	group_kinds_mutex.Lock()
	// a connection closed meanwhile is not to be held by the watchers
	watched := group_watchers[handler] || handler.groupsClosed
	if !watched {
		group_watchers[handler] = true
	}
	group_kinds_mutex.Unlock()
	if watched {
		return
	}
	handler.client.AddEventHandler(func(evt interface{}) {
		switch evt := evt.(type) {
		case *events.JoinedGroup:
			group := evt.GroupInfo
			event := group_event_number()
			go handler.learn_changed_group(&group, event)
		case *events.GroupInfo:
			event := group_event_number()
			go func() {
				group, err := handler.client.GetGroupInfo(context.TODO(), evt.JID)
				if err != nil {
					handler.log.Warnf("Could not get group %s, for its kind: %v", evt.JID, err)
					return
				}
				handler.learn_changed_group(group, event)
			}()
		}
	})
}

/*
 * What events tell of a group is fetched and learnt apart from each other, so that an earlier one's
 * may come after a later one's: it is older then, and is left. By each connection's groups, the
 * number of the latest event learnt from.
 */
var group_events atomic.Uint64
var group_events_learnt = map[*Handler]map[string]uint64{}
var group_events_mutex sync.Mutex // held while one is learnt; taken before group_kinds_mutex

func group_event_number() uint64 {
	return group_events.Add(1)
}

func (handler *Handler) learn_changed_group(group *types.GroupInfo, event uint64) {
	group_events_mutex.Lock()
	defer group_events_mutex.Unlock()
	group_kinds_mutex.Lock()
	closed := handler.groupsClosed
	group_kinds_mutex.Unlock()
	jid := group.JID.ToNonAD().String()
	if closed || event < group_events_learnt[handler][jid] {
		return
	}
	if group_events_learnt[handler] == nil {
		group_events_learnt[handler] = map[string]uint64{}
	}
	group_events_learnt[handler][jid] = event
	handler.learn_group(group, true)
}

// tries to get the list of joined groups, and how long apart
const learn_groups_tries = 4
const learn_groups_pause = 30 * time.Second

func (handler *Handler) learn_groups() {
	group_kinds_mutex.Lock()
	// a connection closed before this began: its successor is the learner
	if handler.groupsClosed {
		group_kinds_mutex.Unlock()
		return
	}
	group_learners[handler.account] = handler
	fetch := &group_fetch{kinds: map[string]int{}, members: map[string][]types.JID{}}
	group_fetches[handler] = fetch
	group_kinds_mutex.Unlock()
	handler.watch_groups()
	var groups []*types.GroupInfo
	var err error
	for try := 1; ; try++ {
		groups, err = handler.client.GetJoinedGroups(context.TODO())
		if err == nil {
			break
		}
		handler.log.Warnf("Could not get the joined groups, for their kinds (try %d of %d): %v", try, learn_groups_tries, err)
		if try == learn_groups_tries || !handler.client.IsConnected() {
			group_kinds_mutex.Lock()
			if group_fetches[handler] == fetch {
				delete(group_fetches, handler)
			}
			group_kinds_mutex.Unlock()
			return
		}
		time.Sleep(learn_groups_pause)
	}
	kinds := map[string]int{}
	members := map[string][]types.JID{}
	for _, group := range groups {
		jid := group.JID.ToNonAD().String()
		kinds[jid] = group_kind(group)
		for _, participant := range handler.groupChatParticipantsLidToPn(group.Participants, "forward dialog") {
			members[jid] = append(members[jid], participant.JID.ToNonAD())
		}
	}
	group_kinds_mutex.Lock()
	defer group_kinds_mutex.Unlock()
	// a later fetch of the same connection, begun meanwhile, gets newer ones
	if group_fetches[handler] != fetch {
		return
	}
	delete(group_fetches, handler)
	if group_learners[handler.account] != handler {
		return
	}
	// those changed meanwhile stay as the events told
	for jid, kind := range fetch.kinds {
		kinds[jid] = kind
		members[jid] = fetch.members[jid]
	}
	// those of the account's earlier connections, now replaced: not looked up in handlers, which
	// purple's main loop writes as accounts log in and out, while this runs in the background; one
	// whose fetch failed has only its watcher noted, so both are looked through
	earlier := map[*Handler]bool{}
	for handler_of := range group_kinds {
		earlier[handler_of] = true
	}
	for handler_of := range group_watchers {
		earlier[handler_of] = true
	}
	for handler_of := range earlier {
		if handler_of != handler && handler_of.account == handler.account {
			delete(group_kinds, handler_of)
			delete(group_members, handler_of)
			delete(group_watchers, handler_of)
			delete(group_fetches, handler_of)
		}
	}
	group_kinds[handler] = kinds
	group_members[handler] = members
}

// What a connection learnt of its groups, forgotten as it closes; what it still learns is not kept
func (handler *Handler) forget_groups() {
	group_events_mutex.Lock()
	defer group_events_mutex.Unlock()
	delete(group_events_learnt, handler)
	group_kinds_mutex.Lock()
	defer group_kinds_mutex.Unlock()
	delete(group_kinds, handler)
	delete(group_members, handler)
	delete(group_watchers, handler)
	delete(group_fetches, handler)
	if group_learners[handler.account] == handler {
		delete(group_learners, handler.account)
	}
	handler.groupsClosed = true
}

// how many members' names a group's line shows, before "and N more"
const members_shown = 5

/*
 * The members of a group, by name, as the phone app lists them under each group to forward to:
 * ourselves as "You", last; NULL if the group's members are not known.
 */
//export gowhatsapp_go_group_members
func gowhatsapp_go_group_members(account *PurpleAccount, jid *C.char) *C.char {
	handler, ok := handlers[account]
	if !ok {
		return nil
	}
	group_kinds_mutex.Lock()
	members := group_members[handler][C.GoString(jid)]
	group_kinds_mutex.Unlock()
	if len(members) == 0 {
		return nil
	}
	own := types.EmptyJID
	if handler.client.Store.ID != nil {
		own = handler.client.Store.ID.ToNonAD()
	}
	names := []string{}
	with_us := false
	for _, member := range members {
		if member == own || (handler.client.Store.LID.User != "" && member.User == handler.client.Store.LID.User) {
			with_us = true
			continue
		}
		name := member.User
		if member.Server == types.DefaultUserServer {
			name = "+" + member.User
		}
		who := C.CString(member.String())
		if display := gowhatsapp_go_get_display_name(account, who); display != nil {
			name = C.GoString(display)
			C.free(unsafe.Pointer(display))
		}
		C.free(unsafe.Pointer(who))
		names = append(names, name)
	}
	sort.Strings(names)
	more := 0
	if len(names) > members_shown {
		more = len(names) - members_shown
		names = names[:members_shown]
	}
	if with_us {
		names = append(names, "You")
	}
	summary := strings.Join(names, ", ")
	if more > 0 {
		summary += fmt.Sprintf(" and %d more", more)
	}
	return C.CString(summary)
}

//export gowhatsapp_go_group_kind
func gowhatsapp_go_group_kind(account *PurpleAccount, jid *C.char) C.int {
	handler, ok := handlers[account]
	if !ok {
		return group_plain
	}
	group_kinds_mutex.Lock()
	defer group_kinds_mutex.Unlock()
	return C.int(group_kinds[handler][C.GoString(jid)])
}

// whether a message says it was forwarded, as WhatsApp's apps show it
func is_forwarded(message *waE2E.Message) bool {
	for _, context := range []*waE2E.ContextInfo{
		message.GetExtendedTextMessage().GetContextInfo(),
		message.GetImageMessage().GetContextInfo(),
		message.GetVideoMessage().GetContextInfo(),
		message.GetAudioMessage().GetContextInfo(),
		message.GetDocumentMessage().GetContextInfo(),
		message.GetStickerMessage().GetContextInfo(),
		message.GetLocationMessage().GetContextInfo(),
		message.GetContactMessage().GetContextInfo(),
	} {
		if context.GetIsForwarded() {
			return true
		}
	}
	return false
}
