package main

/*
#include "constants.h"
#include "opusreader.h"
*/
import "C"

import (
	"bytes"
	"context"
	"fmt"
	"io"
	"net/http"
	"path/filepath"
	"regexp"
	"strconv"
	"strings"

	"go.mau.fi/whatsmeow/proto/waE2E"
	"go.mau.fi/whatsmeow/types"
	"golang.org/x/net/html"
	"google.golang.org/protobuf/proto"
)

// from https://github.com/tulir/whatsmeow/blob/main/mdtest/main.go
func parseJID(arg string) (types.JID, error) {
	if arg[0] == '+' {
		arg = arg[1:]
	}
	if !strings.ContainsRune(arg, '@') {
		return types.NewJID(arg, types.DefaultUserServer), nil
	} else {
		recipient, err := types.ParseJID(arg)
		if err != nil {
			return recipient, fmt.Errorf("invalid JID %s: %v", arg, err)
		} else if recipient.User == "" {
			return recipient, fmt.Errorf("invalid JID %s: no user specified", arg)
		}
		return recipient, nil
	}
}

/*
 * Examines the text for a request to reply to a message. Syntax is
 * ?reply ID text
 * The message is looked up in handler.cachedMessages.
 * Returns (isReply, quoted message, text without command)
 * In case no appropriate message was found in the cache, the nil message is returned.
 */
func (handler *Handler) prepare_reply(chat types.JID, text string) (bool, *CachedMessage, string) {
	parts := strings.Split(text, " ")
	if len(parts) >= 3 && (parts[0] == "?reply" || parts[0] == "?r") {
		cached_message := handler.lookup_cached_message_by_id(parts[1])
		if cached_message == nil || cached_message.Chat.ToNonAD() != chat.ToNonAD() {
			// a message of another chat is none to answer here
			cached_message = handler.lookup_cached_message_by_substring(chat, parts[1])
		}
		text = strings.Join(parts[2:], " ")
		return true, cached_message, text
	}
	return false, nil, text
}

// Where the first space outside an HTML tag is in the markup, or -1
func space_outside_tags(markup string) int {
	in_tag := false
	for i, r := range markup {
		switch {
		case r == '<':
			in_tag = true
		case r == '>':
			in_tag = false
		case r == ' ' && !in_tag:
			return i
		}
	}
	return -1
}

/*
 * Examines the text for a request to vote in a poll. Syntax is
 * ?vote ID [OPTION…]
 * ID is the poll's message ID or a part of its question.
 * OPTION are the numbers of the chosen options, as shown with the poll.
 * Without any option, the vote is removed.
 * Returns (isVote, poll reference, chosen option numbers, error)
 */
func parse_vote_command(text string) (bool, string, []int, error) {
	parts := strings.Fields(text)
	if len(parts) == 0 || parts[0] != "?vote" {
		return false, "", nil, nil
	}
	if len(parts) < 2 {
		return true, "", nil, fmt.Errorf("usage is ?vote ID [OPTION…]")
	}
	var choices []int
	for _, part := range strings.FieldsFunc(strings.Join(parts[2:], " "), func(r rune) bool { return r == ' ' || r == ',' }) {
		choice, err := strconv.Atoi(part)
		if err != nil {
			return true, parts[1], nil, fmt.Errorf("%s is not an option number", part)
		}
		choices = append(choices, choice)
	}
	return true, parts[1], choices, nil
}

/*
 * Votes in a poll from the message cache, replacing any earlier vote.
 *
 * Returns true on success.
 */
func (handler *Handler) send_poll_vote(recipient types.JID, isGroup bool, poll_reference string, choices []int) bool {
	report := func(text string) {
		purple_display_system_message(handler.account, recipient.ToNonAD().String(), isGroup, text)
	}
	cached_message := handler.lookup_cached_poll(recipient, poll_reference)
	if cached_message == nil {
		report("Unable to vote: Poll not found in cache.")
		return false
	}
	pcm := GetAnyPollCreationMessage(&cached_message.Message)
	options := pcm.GetOptions()
	option_names := []string{}
	chosen := make(map[int]bool)
	for _, choice := range choices {
		if choice < 1 || choice > len(options) {
			report(fmt.Sprintf("Unable to vote: The poll has no option %d.", choice))
			return false
		}
		if !chosen[choice] {
			chosen[choice] = true
			option_names = append(option_names, options[choice-1].GetOptionName())
		}
	}
	if selectable := pcm.GetSelectableOptionsCount(); selectable > 0 && len(option_names) > int(selectable) {
		report(fmt.Sprintf("Unable to vote: The poll allows up to %d answers.", selectable))
		return false
	}
	source := cached_message.Source
	if source.Chat.IsEmpty() {
		// cached before the message source was stored
		source = types.MessageSource{
			Chat:     cached_message.Chat,
			Sender:   cached_message.Sender,
			IsFromMe: handler.client.Store.ID != nil && cached_message.Sender.ToNonAD() == handler.client.Store.ID.ToNonAD(),
			IsGroup:  cached_message.Chat.Server == types.GroupServer,
		}
	}
	poll_info := types.MessageInfo{MessageSource: source, ID: cached_message.ID, Timestamp: cached_message.Timestamp}
	vote, err := handler.client.BuildPollVote(context.TODO(), &poll_info, option_names)
	if err != nil {
		report(fmt.Sprintf("Unable to vote: %v", err))
		return false
	}
	_, err = handler.client.SendMessage(context.TODO(), recipient, vote)
	if err != nil {
		report(fmt.Sprintf("Error sending vote: %v", err))
		return false
	}
	if len(option_names) == 0 {
		report(fmt.Sprintf("Removed your vote in poll „%s“.", pcm.GetName()))
	} else {
		report(fmt.Sprintf("Voted in poll „%s“ for „%s“.", pcm.GetName(), strings.Join(option_names, "“, „")))
	}
	return true
}

/*
 * Sends a plain text message to a recipient.
 *
 * Sending may happen asynchronously.
 *
 * Upon success, message is fed back into client iff
 * GOWHATSAPP_ECHO_OPTION is set to GOWHATSAPP_ECHO_CHOICE_ON_SUCCESS.
 *
 * Returns true on success.
 */
func (handler *Handler) send_text_message(recipient types.JID, isGroup bool, pango_message string) bool {
	// a reply picked in Pidgin comes as "?reply ID " before the markup: taken off first, so that a
	// picture may still lead the markup, and the command is not echoed
	reply_to := ""
	if rest, ok := strings.CutPrefix(pango_message, "?reply "); ok {
		// a reference typed, part of a message's text, read as decompose_html reads the rest: its markup
		// and entities taken out; it ends at a space outside the tags in it
		if end := space_outside_tags(rest); end > 0 {
			reply_to, pango_message = rest[:end], rest[end+1:]
			if plain, _, err := decompose_html(reply_to); err == nil {
				reply_to = plain
			}
		}
	}
	body_text, image_ids, err := decompose_html(pango_message)
	if err != nil {
		if is_edit, _, _ := parse_edit_command(body_text); is_edit {
			// a picture amid the text: the text told is all of it, not what comes before the picture
			whole, _, _ := decompose_html(without_images(pango_message))
			_, _, new_text := parse_edit_command(whole)
			return handler.edit_refused(recipient, isGroup, "an edit cannot add a picture.", new_text)
		}
		purple_display_system_message(handler.account, recipient.ToNonAD().String(), isGroup, err.Error())
		return false
	}
	if reply_to != "" && len(image_ids) == 0 {
		body_text = "?reply " + reply_to + " " + body_text
	}
	handler.log.Infof("After decomposing, message is „%s“ with %d images.", body_text, len(image_ids))
	// a reply's caption is no command, whatever it starts with
	if is_edit, reference, new_text := parse_edit_command(body_text); is_edit && reply_to == "" {
		if len(image_ids) > 0 {
			handler.edit_refused(recipient, isGroup, "an edit cannot add a picture.", new_text)
			return false
		}
		return handler.send_edit(recipient, isGroup, reference, new_text)
	}
	if len(image_ids) > 1 {
		purple_display_system_message(handler.account, recipient.ToNonAD().String(), isGroup, "May only sent one image per message.")
		return false
	}
	if len(image_ids) == 1 {
		data := purple_imgstore_find_by_id(image_ids[0])
		// a picture answering a message: its context the reply's, its echo with its quote
		var reply *waE2E.ContextInfo
		if reply_to != "" {
			if reply = handler.reply_context(recipient, reply_to); reply == nil {
				purple_display_system_message(handler.account, recipient.ToNonAD().String(), isGroup, "Unable to prepare reply: Quoted message not found in cache.")
				return false
			}
		}
		send_response, err := handler.send_file_reply(recipient, isGroup, data, "image", false, body_text, reply)
		if err != nil {
			purple_display_system_message(handler.account, recipient.ToNonAD().String(), isGroup, err.Error())
			return false
		}
		setting := purple_get_string(handler.account, C.GOWHATSAPP_ECHO_OPTION, C.GOWHATSAPP_ECHO_CHOICE_ON_SUCCESS)
		var echo_id *string
		// the quote kept only for an echo to take
		if reply != nil && (setting == C.GoString(C.GOWHATSAPP_ECHO_CHOICE_INTERNAL) || setting == C.GoString(C.GOWHATSAPP_ECHO_CHOICE_ON_SUCCESS)) {
			note_sent_quote(send_response.ID, handler.quote_header(recipient, reply))
			if setting == C.GoString(C.GOWHATSAPP_ECHO_CHOICE_INTERNAL) {
				handler.note_sent(send_response.ID)
			}
			echo_id = &send_response.ID
		}
		if setting == C.GoString(C.GOWHATSAPP_ECHO_CHOICE_ON_SUCCESS) {
			// injects the original message (with the image tag)
			purple_display_text_message(handler.account, recipient.ToNonAD().String(), isGroup, true, handler.client.Store.ID.ToNonAD().String(), nil, send_response.Timestamp, pango_message, echo_id)
		}
		handler.note_echo(send_response.ID)
		return true
	}
	// a reply's text is no command, whatever it starts with
	is_vote, poll_reference, choices, err := parse_vote_command(pango_message)
	if is_vote && reply_to == "" {
		if err != nil {
			purple_display_system_message(handler.account, recipient.ToNonAD().String(), isGroup, fmt.Sprintf("Unable to vote: %v", err))
			return false
		}
		return handler.send_poll_vote(recipient, isGroup, poll_reference, choices)
	}
	msg := &waE2E.Message{Conversation: &body_text}
	expiration_days := purple_get_int(handler.account, C.GOWHATSAPP_EXPIRATION_OPTION, 0)
	expiration_seconds := uint32(expiration_days) * 24 * 60 * 60
	if expiration_seconds > 0 {
		msg = &waE2E.Message{
			ExtendedTextMessage: &waE2E.ExtendedTextMessage{
				Text: &body_text,
				ContextInfo: &waE2E.ContextInfo{
					Expiration: proto.Uint32(expiration_seconds),
				},
			},
		}
	}
	is_reply, cached_message, body_text := handler.prepare_reply(recipient, body_text)
	if is_reply {
		if cached_message == nil {
			purple_display_system_message(handler.account, recipient.ToNonAD().String(), isGroup, "Unable to prepare reply: Quoted message not found in cache.")
			return false
		} else {
			participant := cached_message.Sender.ToNonAD().String()
			msg = &waE2E.Message{
				ExtendedTextMessage: &waE2E.ExtendedTextMessage{
					Text: &body_text,
					ContextInfo: &waE2E.ContextInfo{
						StanzaID:      &cached_message.ID,
						Participant:   &participant,
						QuotedMessage: proto.Clone(&cached_message.Message).(*waE2E.Message), // its own copy: an edit of the message quoted changes the cache's, not the quote sent
					},
				},
			}
			if expiration_seconds > 0 {
				msg.ExtendedTextMessage.ContextInfo.Expiration = proto.Uint32(expiration_seconds)
			}
		}
	}
	send_response, err := handler.client.SendMessage(context.Background(), recipient, msg)
	if err != nil {
		errmsg := fmt.Sprintf("Error sending message: %v", err)
		purple_display_system_message(handler.account, recipient.ToNonAD().String(), isGroup, errmsg)
		return false
	} else {
		// inject message back to self to indicate success
		setting := purple_get_string(handler.account, C.GOWHATSAPP_ECHO_OPTION, C.GOWHATSAPP_ECHO_CHOICE_ON_SUCCESS)
		// the echo of a reply starts with the quote of what it answers, as a reply received does
		quote := ""
		if ci := msg.GetExtendedTextMessage().GetContextInfo(); ci != nil {
			quote = handler.quote_header(recipient, ci)
		}
		if setting == C.GoString(C.GOWHATSAPP_ECHO_CHOICE_INTERNAL) {
			// for purple's echo, written once the sending returns
			handler.note_sent(send_response.ID)
			note_sent_quote(send_response.ID, quote)
		}
		if setting == C.GoString(C.GOWHATSAPP_ECHO_CHOICE_ON_SUCCESS) {
			note_sent_quote(send_response.ID, quote)
			ownJid := handler.client.Store.ID.ToNonAD().String()
			recipientJid := recipient.ToNonAD().String()
			msgID := send_response.ID
			purple_display_text_message(handler.account, recipientJid, isGroup, true, ownJid, nil, send_response.Timestamp, pango_message, &msgID)
		}
		handler.add_to_cache(msg, send_response.ID, recipient, send_response.Sender, types.MessageSource{Chat: recipient, Sender: send_response.Sender, IsFromMe: true, IsGroup: isGroup}, send_response.Timestamp)
		return true
	}
}

/*
 * Send a message to a contact.
 *
 * In case message contains nothing but a single http link to a compatible
 * image, audio or video file, the file is sent as a media message.
 * This feature must be enabled explicitly and the file must be small enough.
 *
 * Sending a message causes all previously received messages to become "read" (configurable).
 *
 * Returns true on success.
 */
func (handler *Handler) send_message(who string, message string, isGroup bool) bool {
	recipient, err := parseJID(who)
	if err != nil {
		purple_error(handler.account, fmt.Sprintf("%#v", err), ERROR_FATAL)
		return false
	} else {
		// I am interacting with this recipient. Mark all messages they have sent as "read".
		handler.mark_read_if_on_answer(recipient)
		// now do the actual sending
		if handler.is_link_only_message(message) {
			// this is a link-only message – try to send the linked file, if compatible
			if handler.send_link_message(recipient, isGroup, message) {
				return true
			} else {
				// sending the link message failed. just send as a normal text message
				return handler.send_text_message(recipient, isGroup, message)
			}
		} else {
			// this is a normal message
			return handler.send_text_message(recipient, isGroup, message)
		}
	}
}

func (handler *Handler) check_url_trust(url string) bool {
	trusted_url_regex := purple_get_string(handler.account, C.GOWHATSAPP_TRUSTED_URL_REGEX_OPTION, C.GOWHATSAPP_TRUSTED_URL_REGEX_DEFAULT)
	if trusted_url_regex != "" {
		matched, err := regexp.MatchString(trusted_url_regex, url)
		if err != nil {
			handler.log.Errorf("Checking URL trust failed due to %v.", err)
			return false
		}
		return matched
	}
	return false
}

/*
 * Checks wheter message contains a link to a file which can be sent as a
 * media message. Performs HTTP request, checks size.
 */
func (handler *Handler) is_link_only_message(message string) bool {
	max_file_size := purple_get_int(handler.account, C.GOWHATSAPP_EMBED_MAX_FILE_SIZE_OPTION, 0)
	if max_file_size <= 0 {
		return false
	}
	if !strings.HasPrefix(message, "http") {
		return false
	}
	res, err := http.Head(message)
	if err != nil {
		handler.log.Infof("HTTP HEAD request on '%s' failed with %#v.", message, err)
		return false
	}
	if res.StatusCode != 200 {
		handler.log.Infof("HTTP HEAD request on '%s' returned status code %d.", message, res.StatusCode)
		return false
	}
	return res.ContentLength <= int64(max_file_size)*1024*1024
}

/*
 * Downloads a file given as a HTTP link. Sends it to the recipient as a media message.
 *
 * This is a custom feature requested by https://github.com/theassemblerguy.
 */
func (handler *Handler) send_link_message(recipient types.JID, isGroup bool, link string) bool {
	resp, err := http.Get(link)
	if err != nil {
		handler.log.Infof("Unable to perform HTTP GET request on '%s' due to %v.", link, err)
		return false
	}
	defer resp.Body.Close()
	if resp.StatusCode != 200 {
		handler.log.Infof("HTTP GET on '%s' returned status code %d.", link, resp.StatusCode)
		return false
	}
	var b bytes.Buffer
	_, err = io.Copy(&b, resp.Body)
	if err != nil {
		handler.log.Infof("Error while downloading file from '%s': %v", link, err)
		return false
	}
	data := b.Bytes()
	filename := filepath.Base(resp.Request.URL.Path)
	send_response, err := handler.send_file_bytes(recipient, isGroup, data, filename, handler.check_url_trust(link), link)
	if err != nil {
		handler.log.Infof("Error while sending file: %s", err)
		return false
	} else {
		handler.note_echo(send_response.ID)
		purple_display_system_message(handler.account, recipient.ToNonAD().String(), isGroup, fmt.Sprintf("%s has been forwarded.", link)) // TODO: specify whether image, video, audio or document message has been chosen
		return true
	}
}

// The markup without the pictures in it
func without_images(htmldata string) string {
	var rest strings.Builder
	tokenizer := html.NewTokenizer(strings.NewReader(htmldata))
	for tokenizer.Next() != html.ErrorToken {
		raw := string(tokenizer.Raw()) // before Token(), which goes on from there
		if token := tokenizer.Token(); !strings.EqualFold(token.Data, "img") || token.Type == html.TextToken {
			rest.WriteString(raw)
		}
	}
	return rest.String()
}

func decompose_html(htmldata string) (string, []int, error) {
	var plaintext strings.Builder
	var image_ids []int
	var err error
	tokenizer := html.NewTokenizer(strings.NewReader(htmldata))
	for {
		next := tokenizer.Next()
		switch {
		case next == html.ErrorToken:
			// nothing left to tokenize (this is the happy ending)
			return plaintext.String(), image_ids, err
		case next == html.StartTagToken:
			token := tokenizer.Token()
			switch {
			case strings.EqualFold(token.Data, "img"):
				if plaintext.String() != "" {
					return plaintext.String(), image_ids, fmt.Errorf("The image must preceed the text.")
				}
				for _, attr := range token.Attr {
					if attr.Key == "id" {
						image_id, err := strconv.Atoi(attr.Val)
						if err == nil {
							image_ids = append(image_ids, image_id)
						} else {
							// exit early due to error
							return plaintext.String(), image_ids, fmt.Errorf("%v cannot be parsed as int due to %v. This is probably a bug in the front-end.", attr.Val, err)
						}
					}
				}
			case strings.EqualFold(token.Data, "br"):
				plaintext.WriteString("\n")
			case strings.EqualFold(token.Data, "b"):
				// TODO
			case strings.EqualFold(token.Data, "i"):
				// TODO
			}
		case next == html.EndTagToken:
			// TODO
		case next == html.TextToken:
			token := tokenizer.Token()
			plaintext.WriteString(token.Data)
		}
	}
}
