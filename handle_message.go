package main

/*
#include "constants.h"
*/
import "C"

import (
	"context"
	"crypto/sha256"
	"fmt"
	"strings"
	"time"

	"go.mau.fi/whatsmeow/proto/waE2E"
	"go.mau.fi/whatsmeow/types"
	"go.mau.fi/whatsmeow/types/events"
	"golang.org/x/net/html"
)

func GetAnyPollCreationMessage(message *waE2E.Message) *waE2E.PollCreationMessage {
	if message.PollCreationMessageV5 != nil {
		return message.PollCreationMessageV5
	}
	if message.PollCreationMessageV3 != nil {
		return message.PollCreationMessageV3
	}
	if message.PollCreationMessageV2 != nil {
		return message.PollCreationMessageV2
	}
	if message.PollCreationMessage != nil {
		return message.PollCreationMessage
	}
	return nil
}

/*
 * Describes a shared location as text with a link to a map.
 */
func format_location(lm *waE2E.LocationMessage) string {
	text := "[LOCATION]"
	if name := lm.GetName(); name != "" {
		text += " " + name
	}
	if address := lm.GetAddress(); address != "" {
		text += "\n" + address
	}
	lat, lon := lm.GetDegreesLatitude(), lm.GetDegreesLongitude()
	text += fmt.Sprintf("\n%f, %f\nhttps://www.openstreetmap.org/?mlat=%f&mlon=%f", lat, lon, lat, lon)
	if url := lm.GetURL(); url != "" {
		text += "\n" + url
	}
	if comment := lm.GetComment(); comment != "" {
		text += "\n" + comment
	}
	return text
}

/*
 * Describes a shared contact card as its name and phone numbers.
 * The vCard is expected to have one property per line, as WhatsApp sends it.
 */
func format_contact(display_name string, vcard string) string {
	name := display_name
	var phones []string
	for _, line := range strings.Split(strings.ReplaceAll(vcard, "\r\n", "\n"), "\n") {
		key, value, found := strings.Cut(line, ":")
		if !found {
			continue
		}
		key = strings.ToUpper(strings.SplitN(key, ";", 2)[0])
		if dot := strings.LastIndexByte(key, '.'); dot >= 0 {
			key = key[dot+1:] // a grouped property such as item1.TEL
		}
		value = strings.TrimSpace(value)
		if key == "FN" && name == "" {
			name = value
		} else if key == "TEL" && value != "" {
			phones = append(phones, value)
		}
	}
	if name == "" {
		name = "unnamed contact"
	}
	text := "[CONTACT] " + name
	for _, phone := range phones {
		text += "\n" + phone
	}
	return text
}

/*
 * Describes a message by looking it up in the message cache,
 * e.g. for telling which message a reaction or a deletion refers to.
 */
func (handler *Handler) describe_cached_message(id string) string {
	quote := fmt.Sprintf("unknown message with ID %s", id)
	cached_message := handler.lookup_cached_message_by_id(id)
	if cached_message != nil {
		//handler.log.Infof("Lookup yielded message: %#v", &cached_message.Message)
		text := cached_message.Message.GetConversation()
		if cached_message.Message.ExtendedTextMessage != nil {
			text = cached_message.Message.ExtendedTextMessage.GetText()
		}
		if text != "" {
			ellipsis := ""
			if len(text) > 50 {
				ellipsis = "…" // add elipis to indicate message body truncation
			}
			quote = fmt.Sprintf("message „%.50s%s“", text, ellipsis)
		} else {
			message_type := "message of unknown type"
			if cached_message.Message.ImageMessage != nil {
				message_type = "image"
			}
			if cached_message.Message.VideoMessage != nil {
				message_type = "video"
			}
			if cached_message.Message.PtvMessage != nil {
				message_type = "voice message"
			}
			if cached_message.Message.AudioMessage != nil {
				message_type = "audio message"
			}
			if cached_message.Message.StickerMessage != nil {
				message_type = "sticker"
			}
			if cached_message.Message.DocumentMessage != nil {
				message_type = "document"
			}
			quote = fmt.Sprintf("%s from %s", message_type, cached_message.Timestamp.Format(time.RFC822))
		}
	}
	return quote
}

func escape_text(text string) string {
	// WhatsApp is a plain-text protocol (allowing < and >), but Pidgin expects HTML (demanding br and swallowing things which are looking like tags)
	// no word joiner, which shows as nothing: one in a message is where its body starts (see BODY_MARKER in glue/pidgin_edit.c)
	text = strings.ReplaceAll(text, "\u2060", "")
	return strings.ReplaceAll(html.EscapeString(text), "\n", "<br>")
}

func (handler *Handler) handle_message(message *waE2E.Message, info types.MessageInfo, evt *events.Message) {
	//handler.log.Infof("message: %#v", message)
	if info.MessageSource.Chat.Server == types.NewsletterServer {
		// Channel (newsletter) posts would show up as chats with a raw JID.
		if purple_get_bool(handler.account, C.GOWHATSAPP_IGNORE_NEWSLETTERS_OPTION, true) {
			handler.log.Infof("Ignoring channel (newsletter) message.")
			return
		}
	}
	text := ""
	if info.MessageSource.Chat == types.StatusBroadcastJID {
		if purple_get_bool(handler.account, C.GOWHATSAPP_IGNORE_STATUS_BROADCAST_OPTION, false) {
			// some people find status broadcasts annoying
			handler.log.Warnf("Ignoring status broadcast.")
			return
		} else {
			// the protocol implements status broadcasts in the form of a group
			// we just treat those messages as if they were direct messages
			info.MessageSource.Chat = info.MessageSource.Sender
			info.MessageSource.IsGroup = false
			text = "[STATUS] "
		}
	}
	info.MessageSource.Chat = handler.lidToPn(info.MessageSource.Chat, "handling message chat")
	info.MessageSource.Sender = handler.lidToPn(info.MessageSource.Sender, "handling message sender")
	if message.SecretEncryptedMessage != nil {
		decrypted_message, err := handler.client.DecryptSecretEncryptedMessage(context.TODO(), evt)
		if err != nil {
			purple_display_system_message(handler.account, info.MessageSource.Chat.ToNonAD().String(), info.MessageSource.IsGroup, "Explicitly decrypting secret message failed.")
		} else {
			//handler.log.Infof("decrypted_message: %#v", message)
			message = decrypted_message
		}
	}
	if message.SenderKeyDistributionMessage != nil {
		// Apparently, a SenderKeyDistributionMessage can share the a message ID with a conversation message which is to arrive later
		// I do not need this message type in the front-end, so I rather drop it
		// This should be safe (as in "will not inadvertedly drop message with actual payload") since all …Messsage fields seem to be mutually exclusive
		handler.log.Infof("Ignoring SenderKeyDistributionMessage.")
		return
	}
	isEdit := false
	edited_id := ""
	{
		if pm := message.GetProtocolMessage(); pm != nil {
			if em := pm.GetEditedMessage(); em != nil {
				message = em
				isEdit = true
				edited_id = pm.GetKey().GetID()
			} else if pm.Type != nil && pm.GetType() == waE2E.ProtocolMessage_REVOKE {
				// the sender deleted a message for everyone
				// Type must be checked for presence since REVOKE is the enum's zero value
				text += fmt.Sprintf("deleted %s.", handler.describe_cached_message(pm.GetKey().GetID()))
				// struck out, or taken out, where it stands
				purple_show_deletion(handler.account, info.MessageSource.Chat.ToNonAD().String(), info.MessageSource.IsGroup, pm.GetKey().GetID())
				handler.forget_cached_message(pm.GetKey().GetID())
			}
		}
	}
	text += message.GetConversation()
	{
		etm := message.ExtendedTextMessage
		if etm != nil {
			// message containing quote or link to group
			// link messages have message.Conversation set to nil anyway
			// it should be safe to overwrite here
			// quoted message repeats the text
			ci := etm.ContextInfo
			if ci != nil {
				cm := ci.QuotedMessage
				// the quoted message may itself be an extended text (a reply, a mention or a link)
				quoted := cm.GetConversation()
				if quoted == "" {
					quoted = cm.GetExtendedTextMessage().GetText()
				}
				if quoted != "" {
					quotelines := strings.Split(quoted, "\n")
					text = "> " + strings.Join(quotelines, "\n> ") + "\n"
				}
			}
			if etm.Text != nil {
				etmText := *etm.Text
				for _, mentioned := range etm.GetContextInfo().GetMentionedJID() {
					mentionedJID, err := types.ParseJID(mentioned)
					if err == nil {
						alias := purple_get_alias(handler.account, handler.lidToPn(mentionedJID, "resolving mention").ToNonAD().String())
						etmText = strings.ReplaceAll(etmText, mentionedJID.User, alias)
					}
				}
				text += etmText
			}
			// a link preview carries the title and the description of the linked page
			for _, preview := range []string{etm.GetTitle(), etm.GetDescription()} {
				if preview != "" {
					text += "\n" + preview
				}
			}
		}

	}
	{
		rm := message.GetReactionMessage()
		if rm != nil && rm.Text != nil && rm.Key != nil && rm.Key.ID != nil {
			quote := handler.describe_cached_message(rm.Key.GetID())
			if *rm.Text == "" {
				text += fmt.Sprintf("removed their reaction to %s.", quote)
			} else {
				text += fmt.Sprintf("reacted with %s to %s.", *rm.Text, quote)
			}
			// the line of reactions under the message too
			handler.note_reaction(info.MessageSource.Chat, info.MessageSource.IsGroup, info.MessageSource.Sender, rm.Key.GetID(), rm.GetText())
		}
	}
	{
		pcm := GetAnyPollCreationMessage(message)
		if pcm != nil {
			//handler.log.Infof("message poll creation: %#v", pcm)
			text = fmt.Sprintf("[POLL] %s\n", pcm.GetName())
			for i, option := range pcm.GetOptions() {
				if option.OptionHash == nil {
					// taken from whatsmeow.HashPollOptions()
					hash := fmt.Sprintf("%X", sha256.Sum256([]byte(option.GetOptionName())))
					option.OptionHash = &hash
				}
				text += fmt.Sprintf("%d: %s\n", i+1, option.GetOptionName())
				//handler.log.Infof("message poll creation option #%d: %#v", i, option)
			}
			selectable_options := pcm.GetSelectableOptionsCount()
			switch selectable_options {
			case 0:
				text += "One may chose multiple answers."
			case 1:
				text += "One may chose one answer."
			default:
				text += fmt.Sprintf("One may chose up to %d answers.", selectable_options)
			}
		}
	}
	{
		if lm := message.GetLocationMessage(); lm != nil {
			text = format_location(lm)
		}
		if cm := message.GetContactMessage(); cm != nil {
			text = format_contact(cm.GetDisplayName(), cm.GetVcard())
		}
		if cam := message.GetContactsArrayMessage(); cam != nil {
			contacts := make([]string, 0, len(cam.GetContacts()))
			for _, cm := range cam.GetContacts() {
				contacts = append(contacts, format_contact(cm.GetDisplayName(), cm.GetVcard()))
			}
			text = strings.Join(contacts, "\n")
		}
	}
	{
		pum := message.GetPollUpdateMessage()
		if pum != nil {
			cached_message := handler.lookup_cached_message_by_id(pum.GetPollCreationMessageKey().GetID())
			if cached_message == nil {
				text = "voted in a poll, but this plug-in failed to keep track of the poll."
			} else {
				decrypted, err := handler.client.DecryptPollVote(context.TODO(), evt)
				if err != nil {
					handler.log.Warnf("Failed to decrypt poll vote: %v", err)
				} else {
					pcm := GetAnyPollCreationMessage(&cached_message.Message)
					text = fmt.Sprintf("voted in poll „%s“ for", pcm.GetName())
					if len(decrypted.SelectedOptions) == 0 {
						text += " nothing (removed vote)"
					} else {
						for index, option_hash := range decrypted.SelectedOptions {
							hash := fmt.Sprintf("%X", option_hash)
							var option_name *string = nil
							for _, option := range pcm.Options {
								if option.GetOptionHash() == hash {
									option_name = option.OptionName
								}
							}
							if option_name == nil {
								handler.log.Warnf("Failed look-up poll vote option %s in %#v", hash, &cached_message.Message)
								text += " an unknown option"
							} else {
								separator := ""
								if len(decrypted.SelectedOptions) > 1 {
									if index > 0 {
										separator = ","
									}
									if index == len(decrypted.SelectedOptions)-1 {
										separator = " and"
									}
								}
								text += fmt.Sprintf("%s „%s“", separator, *option_name)
							}
						}
					}
					text += "."
				}
			}
		}
	}
	if !isEdit && is_forwarded(message) {
		// said before the message, as the phone does: a line of its own, the message's own after it;
		// its first part, under its ID, so taken out with it, while its body is the next part
		purple_display_text_message(handler.account, info.MessageSource.Chat.ToNonAD().String(), info.MessageSource.IsGroup, false, info.MessageSource.Sender.ToNonAD().String(), &info.PushName, info.Timestamp, "<i>Forwarded</i>", &info.ID)
	}
	if isEdit {
		// the edited message's new text or caption; its attachments cannot change
		if text == "" {
			text = message_text(message)
		}
		handler.show_edit(info.MessageSource.Chat, info.MessageSource.IsGroup, info.MessageSource.Sender, &info.PushName, info.Timestamp, edited_id, message, text)
		return
	}
	if text != "" {
		text := escape_text(text)
		// note: info.PushName always denotes the sender (not the chat)
		purple_display_text_message(handler.account, info.MessageSource.Chat.ToNonAD().String(), info.MessageSource.IsGroup, false, info.MessageSource.Sender.ToNonAD().String(), &info.PushName, info.Timestamp, text, &info.ID)
	}
	handler.handle_attachment(message, info.ID, info.MessageSource, info.Timestamp)
	if evt.IsViewOnce {
		mark_view_once(message)
	}
	// evt.Info still holds the chat and sender as received, before the conversions above
	handler.add_to_cache(message, info.ID, info.MessageSource.Chat, info.MessageSource.Sender, evt.Info.MessageSource, info.Timestamp)
}
