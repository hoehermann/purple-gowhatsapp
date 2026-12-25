package main

/*
#include "constants.h"
*/
import "C"

import (
	"encoding/json"
	"os"
	"strings"
	"time"

	"go.mau.fi/whatsmeow/proto/waE2E"
	"go.mau.fi/whatsmeow/types"
)

type CachedMessage struct {
	ID        types.MessageID
	Chat      types.JID
	Sender    types.JID
	Source    types.MessageSource // chat and sender as whatsmeow knows them, needed for BuildPollVote
	Timestamp time.Time
	Message   waE2E.Message
	seq       int64 // its place in the order the messages came in (see message_store.go)
	pending   bool  // one of the old cache file not read into the store yet: looked up by a word as one kept
	unsure    bool  // one of the old cache file, not known whether deleted or edited since (see settled)
	unread    bool  // its text not here, for the log which has it could not be read: not to be quoted, nor edited
}

/*
 * Add a message to the message cache to it can be looked up later.
 * Useful for replying to a specific message and for displaying relevant information when dealing with reactions.
 */
func (handler *Handler) add_to_cache(message *waE2E.Message, id types.MessageID, chat types.JID, sender types.JID, source types.MessageSource, timestamp time.Time) {
	if message.GetReactionMessage() != nil {
		// ReactionMessage cannot be referred to, do not cache
		return
	}
	//handler.log.Infof("add_to_cache: %s %#v", id, message)
	etm := message.ExtendedTextMessage
	if etm != nil && etm.ContextInfo != nil && etm.ContextInfo.QuotedMessage != nil {
		// TODO: find out which fields of message are actually needed for creating qouted messages
		etm.ContextInfo.QuotedMessage.MessageContextInfo = nil
	}
	handler.cacheMutex.Lock()
	handler.cachedMessages = append(handler.cachedMessages, CachedMessage{
		// an in-place copy of the message must be created field-by-field due to protobuf demanding exclusive authority or something (mutexes are involved)
		Message: waE2E.Message{
			Conversation:          message.Conversation,
			ExtendedTextMessage:   etm,
			ImageMessage:          message.ImageMessage,
			VideoMessage:          message.VideoMessage,
			PtvMessage:            message.PtvMessage,
			AudioMessage:          message.AudioMessage,
			StickerMessage:        message.StickerMessage,
			DocumentMessage:       message.DocumentMessage,
			PollCreationMessage:   message.PollCreationMessage,
			PollCreationMessageV2: message.PollCreationMessageV2,
			PollCreationMessageV3: message.PollCreationMessageV3,
			PollCreationMessageV5: message.PollCreationMessageV5,
		},
		ID:        id,
		Chat:      chat,
		Sender:    sender,
		Source:    source,
		Timestamp: timestamp,
	})
	// from https://www.delftstack.com/howto/go/queue-implementation-in-golang/
	if len(handler.cachedMessages) > purple_get_int(handler.account, C.GOWHATSAPP_MESSAGE_CACHE_SIZE_OPTION, 0) {
		handler.cachedMessages = handler.cachedMessages[1:]
	}
	handler.cacheMutex.Unlock()
	// beyond the cache, kept in the database (see message_store.go)
	handler.store_message(message, id, chat, sender, source, timestamp)
}

func (handler *Handler) lookup_cached_message_by_id(id string) *CachedMessage {
	for i := range handler.cachedMessages {
		if handler.cachedMessages[i].ID == id {
			return handler.settled(&handler.cachedMessages[i])
		}
	}
	// one heard before, kept in the database, its text from Pidgin's log
	return handler.stored_message(id)
}

/*
 * Looks up a poll by its message ID or by a part of its question.
 */
func (handler *Handler) lookup_cached_poll(chat types.JID, reference string) *CachedMessage {
	cached_message := handler.lookup_cached_message_by_id(reference)
	if cached_message != nil && cached_message.Chat.ToNonAD() == chat.ToNonAD() && GetAnyPollCreationMessage(&cached_message.Message) != nil {
		return cached_message
	}
	return handler.find_in_chat(chat, func(cached *CachedMessage) bool {
		pcm := GetAnyPollCreationMessage(&cached.Message)
		return pcm != nil && strings.Contains(pcm.GetName(), reference)
	})
}

/*
 * The newest of a chat's messages one is looked for in: among those in the cache, else among those
 * kept, as the cache held them (see stored_in_chat), and the old cache file's not read into the store
 * yet, by the same order.
 */
func (handler *Handler) find_in_chat(chat types.JID, found func(*CachedMessage) bool) *CachedMessage {
	var pending *CachedMessage
	for i := len(handler.cachedMessages) - 1; i >= 0; i-- {
		cached := &handler.cachedMessages[i]
		if cached.Chat.ToNonAD() != chat.ToNonAD() {
			continue
		}
		message := handler.settled(cached)
		if message == nil || !found(message) {
			continue
		}
		if !cached.pending {
			return message
		}
		if pending == nil {
			pending = message
		}
	}
	// one heard before, kept in the database, its text from Pidgin's log
	stored := handler.stored_in_chat(chat, found)
	if pending == nil || stored != nil && (stored.seq > pending.seq || stored.seq == pending.seq && stored.Timestamp.After(pending.Timestamp)) {
		return stored
	}
	return pending
}

// how many of a chat's messages kept are looked through for a word: as many as the cache holds
var stored_lookup_limit = func(handler *Handler) int {
	return purple_get_int(handler.account, C.GOWHATSAPP_MESSAGE_CACHE_SIZE_OPTION, 0)
}

// whether a message's text (or caption) has a word in it
func has_text(message *waE2E.Message, needle string) bool {
	for _, haystack := range []string{
		message.GetConversation(),
		message.GetExtendedTextMessage().GetText(),
		message.GetImageMessage().GetCaption(),
		message.GetVideoMessage().GetCaption(),
		message.GetDocumentMessage().GetCaption(),
	} {
		if strings.Contains(haystack, needle) {
			return true
		}
	}
	return false
}

func (handler *Handler) lookup_cached_message_by_substring(chat types.JID, needle string) *CachedMessage {
	return handler.find_in_chat(chat, func(cached *CachedMessage) bool { return has_text(&cached.Message, needle) })
}

// generated by ChatGPT
func (handler *Handler) SaveCachedMessages(filePath string) {
	file, err := os.Create(filePath)
	if err != nil {
		handler.log.Errorf("Failed to create cached messages file: %v", err)
		return
	}
	defer file.Close()
	data, err := json.Marshal(handler.cachedMessages)
	if err != nil {
		handler.log.Errorf("Failed to marshal cached messages to JSON: %v", err)
		return
	}
	_, err = file.Write(data)
	if err != nil {
		handler.log.Errorf("Failed to write cached messages to file: %v", err)
		return
	}
}

// generated by ChatGPT
func (handler *Handler) LoadCachedMessages(filePath string) bool {
	file, err := os.Open(filePath)
	if err != nil {
		handler.log.Errorf("Failed to open cached messages file: %v", err)
		return false
	}
	defer file.Close()
	data, err := os.ReadFile(filePath)
	if err != nil {
		handler.log.Errorf("Failed to read cached messages file: %v", err)
		return false
	}
	var cachedMessages []CachedMessage
	err = json.Unmarshal(data, &cachedMessages)
	if err != nil {
		handler.log.Errorf("Failed to unmarshal cached messages: %v", err)
		return false
	}
	handler.cachedMessages = cachedMessages
	handler.log.Infof("Loaded %d cached messages.", len(cachedMessages))
	return true
}
