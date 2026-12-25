package main

/*
#include "bridge.h"
*/
import "C"

import (
	"bytes"
	"context"
	"fmt"
	"html"
	"image"
	"image/color"
	"image/jpeg"
	_ "image/png"
	"io"
	"net/http"
	"net/url"
	"sort"
	"strings"
	"time"

	"go.mau.fi/whatsmeow"
	"go.mau.fi/whatsmeow/types"
)

/*
 * What is known of a contact or a group, for Pidgin's "Get Info": gathered from WhatsApp in the
 * background and passed to purple as lines of label and value, separated by a tab, the value as
 * HTML; a line with no label breaks the section, one labelled "#" heads one. The picture, scaled
 * down (see info_picture_size), goes along as the blob.
 */
type info_lines struct {
	lines []string
}

// a line each: no tab nor newline in the label or the value, a newline in the value a line break
var info_label_replacer = strings.NewReplacer("\t", " ", "\r", "", "\n", " ")
var info_value_replacer = strings.NewReplacer("\t", " ", "\r", "", "\n", "<br>")

func (info *info_lines) add(label string, value string) {
	if value != "" {
		info.lines = append(info.lines, info_label_replacer.Replace(label)+"\t"+info_value_replacer.Replace(value))
	}
}

func (info *info_lines) text(label string, value string) {
	info.add(label, html.EscapeString(value))
}

func (info *info_lines) header(title string) {
	info.lines = append(info.lines, "#\t"+html.EscapeString(title))
}

func (info *info_lines) when(label string, at time.Time) {
	if !at.IsZero() {
		info.text(label, at.Local().Format("2006-01-02 15:04"))
	}
}

// a member or a person named as the buddy list has them, with their number
func (handler *Handler) info_name(jid types.JID) string {
	jid = handler.lidToPn(jid.ToNonAD(), "info")
	name := purple_get_alias(handler.account, jid.String())
	number := ""
	if jid.Server == types.DefaultUserServer {
		number = "+" + jid.User
	}
	switch {
	case handler.is_own_jid(jid):
		return "you"
	case name == "" || name == jid.String():
		if number != "" {
			return number
		}
		return jid.String()
	case number != "":
		return name + " (" + number + ")"
	}
	return name
}

func (handler *Handler) is_own_jid(jid types.JID) bool {
	own := handler.client.Store.ID
	return own != nil && jid.ToNonAD().User == own.User && jid.Server == own.Server
}

// a client going through the account's proxy, if it has one, as the connection to WhatsApp does
func info_http_client(proxy_address string) (*http.Client, error) {
	client := &http.Client{Timeout: 30 * time.Second}
	if proxy_address != "" {
		proxy, err := url.Parse(proxy_address)
		if err != nil {
			return nil, err
		}
		// for one picture: no connection is kept
		client.Transport = &http.Transport{Proxy: http.ProxyURL(proxy), DisableKeepAlives: true}
	}
	return client, nil
}

// the picture, scaled down to info_picture_size, or nothing
func (handler *Handler) info_picture(jid types.JID, community bool) []byte {
	ppi, err := handler.client.GetProfilePictureInfo(context.TODO(), jid, &whatsmeow.GetProfilePictureParams{Preview: false, IsCommunity: community})
	if err != nil || ppi == nil || ppi.URL == "" {
		return nil
	}
	client, err := info_http_client(handler.proxy_address)
	if err != nil {
		return nil
	}
	resp, err := client.Get(ppi.URL)
	if err != nil {
		return nil
	}
	defer resp.Body.Close()
	if resp.StatusCode != http.StatusOK {
		return nil
	}
	var b bytes.Buffer
	if _, err := io.Copy(&b, io.LimitReader(resp.Body, 16<<20)); err != nil {
		return nil
	}
	return scaled_picture(b.Bytes(), info_picture_size)
}

/*
 * The longest side of the picture in the window of information. Pidgin's window (GtkIMHtml) scales
 * a picture wider than itself to fit on every change of its size; one as big as WhatsApp's full
 * size makes the scroll bar come and go, each time sizing the window anew, and Pidgin hangs.
 */
const info_picture_size = 320

// the picture made no bigger than size on its longest side (averaging the pixels it takes in), as JPEG
func scaled_picture(data []byte, size int) []byte {
	picture, _, err := image.Decode(bytes.NewReader(data))
	if err != nil {
		return nil
	}
	bounds := picture.Bounds()
	width, height := bounds.Dx(), bounds.Dy()
	if width <= size && height <= size {
		return data
	}
	scaled_width, scaled_height := size, height*size/width
	if height > width {
		scaled_width, scaled_height = width*size/height, size
	}
	if scaled_width < 1 {
		scaled_width = 1
	}
	if scaled_height < 1 {
		scaled_height = 1
	}
	scaled := image.NewRGBA(image.Rect(0, 0, scaled_width, scaled_height))
	for y := 0; y < scaled_height; y++ {
		y0, y1 := y*height/scaled_height, (y+1)*height/scaled_height
		for x := 0; x < scaled_width; x++ {
			x0, x1 := x*width/scaled_width, (x+1)*width/scaled_width
			var r, g, b, a, n uint64
			for sy := y0; sy < y1; sy++ {
				for sx := x0; sx < x1; sx++ {
					pr, pg, pb, pa := picture.At(bounds.Min.X+sx, bounds.Min.Y+sy).RGBA()
					r, g, b, a, n = r+uint64(pr), g+uint64(pg), b+uint64(pb), a+uint64(pa), n+1
				}
			}
			if n > 0 {
				scaled.Set(x, y, color.RGBA64{uint16(r / n), uint16(g / n), uint16(b / n), uint16(a / n)})
			}
		}
	}
	var out bytes.Buffer
	if err := jpeg.Encode(&out, scaled, &jpeg.Options{Quality: 90}); err != nil {
		return nil
	}
	return out.Bytes()
}

func (handler *Handler) person_info(jid types.JID) (info_lines, []byte) {
	var info info_lines
	jid = handler.lidToPn(jid.ToNonAD(), "info")
	if jid.Server == types.DefaultUserServer {
		info.text("Phone", "+"+jid.User)
	}
	if contact, err := handler.client.Store.Contacts.GetContact(context.TODO(), jid); err == nil && contact.Found {
		info.text("Name in your contacts", contact.FullName)
		if contact.FirstName != contact.FullName {
			info.text("First name", contact.FirstName)
		}
		info.text("Name they give", contact.PushName)
		info.text("Business name", contact.BusinessName)
	}
	users, err := handler.client.GetUserInfo(context.TODO(), []types.JID{jid})
	if err != nil {
		info.text("Not known to WhatsApp", err.Error())
	} else if user, ok := users[jid]; ok {
		info.text("About", strings.TrimSpace(user.Status))
		if user.VerifiedName != nil && user.VerifiedName.Details != nil {
			info.text("Verified business name", user.VerifiedName.Details.GetVerifiedName())
		}
		if len(user.Devices) > 0 {
			info.text("Devices", fmt.Sprintf("%d", len(user.Devices)))
		}
		if !user.LID.IsEmpty() {
			info.text("Hidden ID", user.LID.String())
		}
		if user.VerifiedName != nil {
			if business, err := handler.client.GetBusinessProfile(context.TODO(), jid); err == nil && business != nil {
				categories := []string{}
				for _, category := range business.Categories {
					categories = append(categories, category.Name)
				}
				info.text("Business categories", strings.Join(categories, ", "))
				info.text("Address", business.Address)
				if business.Email != "" {
					info.add("E-mail", fmt.Sprintf("<a href=\"mailto:%s\">%s</a>", html.EscapeString(business.Email), html.EscapeString(business.Email)))
				}
				if website, ok := business.ProfileOptions["website"]; ok && website != "" {
					info.add("Website", fmt.Sprintf("<a href=\"%s\">%s</a>", html.EscapeString(website), html.EscapeString(website)))
				}
			}
		}
	} else {
		info.text("WhatsApp", "not on WhatsApp")
	}
	// by the number only: a hidden ID (LID) not mapped to one is no number to link to
	if jid.Server == types.DefaultUserServer {
		info.add("Chat", fmt.Sprintf("<a href=\"https://wa.me/%s\">wa.me/%s</a>", jid.User, jid.User))
	}
	return info, handler.info_picture(jid, false)
}

func (handler *Handler) group_info(jid types.JID) (info_lines, []byte) {
	var info info_lines
	group, err := handler.client.GetGroupInfo(context.TODO(), jid)
	if err != nil || group == nil {
		info.text("Not to be had", fmt.Sprintf("%v", err))
		return info, nil
	}
	info.text("Name", group.Name)
	if !group.NameSetBy.IsEmpty() {
		info.text("Named by", handler.info_name(group.NameSetBy))
	}
	if group.Topic != "" && !group.TopicDeleted {
		info.text("Description", group.Topic)
		if !group.TopicSetBy.IsEmpty() {
			info.text("Described by", handler.info_name(group.TopicSetBy))
		}
		info.when("Described", group.TopicSetAt)
	}
	info.when("Created", group.GroupCreated)
	if !group.OwnerJID.IsEmpty() {
		info.text("Created by", handler.info_name(group.OwnerJID))
	}
	if group.IsParent {
		info.text("Kind", "community")
	} else if !group.LinkedParentJID.IsEmpty() {
		parent := group.LinkedParentJID.String()
		if community, err := handler.client.GetGroupInfo(context.TODO(), group.LinkedParentJID); err == nil && community != nil && community.Name != "" {
			parent = community.Name
		}
		info.text("In the community", parent)
	}
	settings := []string{}
	if group.IsAnnounce {
		settings = append(settings, "only admins send messages")
	}
	if group.IsLocked {
		settings = append(settings, "only admins change its info")
	}
	if group.IsJoinApprovalRequired {
		settings = append(settings, "admins approve who joins")
	}
	if group.IsEphemeral && group.DisappearingTimer > 0 {
		settings = append(settings, fmt.Sprintf("messages disappear after %s", time.Duration(group.DisappearingTimer)*time.Second))
	}
	if len(settings) > 0 {
		info.text("Settings", strings.Join(settings, "; "))
	}
	// only admins get it; others are told nothing
	if link, err := handler.client.GetGroupInviteLink(context.TODO(), jid, false); err == nil && link != "" {
		info.add("Invite link", fmt.Sprintf("<a href=\"%s\">%s</a>", html.EscapeString(link), html.EscapeString(link)))
	}
	participants := handler.groupChatParticipantsLidToPn(group.Participants, "info")
	type member struct {
		name string
		rank int
	}
	members := []member{}
	for _, participant := range participants {
		m := member{name: handler.info_name(participant.JID)}
		if participant.IsSuperAdmin {
			m.rank, m.name = 0, m.name+", creator"
		} else if participant.IsAdmin {
			m.rank, m.name = 1, m.name+", admin"
		} else {
			m.rank = 2
		}
		members = append(members, m)
	}
	sort.SliceStable(members, func(i, j int) bool {
		if members[i].rank != members[j].rank {
			return members[i].rank < members[j].rank
		}
		return strings.ToLower(members[i].name) < strings.ToLower(members[j].name)
	})
	names := make([]string, len(members))
	for i, m := range members {
		names[i] = html.EscapeString(m.name)
	}
	count := group.ParticipantCount
	if count < len(members) {
		count = len(members)
	}
	info.header(fmt.Sprintf("Members (%d)", count))
	info.add("", strings.Join(names, "<br>"))
	return info, handler.info_picture(jid, group.IsParent)
}

/*
 * Gathers what is known of a contact or a group and passes it to purple, see info_lines.
 */
//export gowhatsapp_go_get_info
func gowhatsapp_go_get_info(account *PurpleAccount, who *C.char) {
	handler, ok := handlers[account]
	name := C.GoString(who)
	if !ok || !handler.client.IsConnected() {
		purple_show_info(account, name, false, "Not to be had\tthe account is not connected", nil)
		return
	}
	jid, err := parseJID(name)
	if err != nil {
		purple_show_info(account, name, false, "Not to be had\t"+html.EscapeString(err.Error()), nil)
		return
	}
	go func() {
		var info info_lines
		var picture []byte
		isGroup := jid.Server == types.GroupServer
		if isGroup {
			info, picture = handler.group_info(jid)
		} else {
			info, picture = handler.person_info(jid)
		}
		purple_show_info(account, name, isGroup, strings.Join(info.lines, "\n"), picture)
	}()
}

// passes what is known to purple, see info_lines
func purple_show_info(account *PurpleAccount, who string, isGroup bool, text string, picture []byte) {
	cmessage := C.struct_gowhatsapp_message{
		account:   account,
		msgtype:   C.char(C.gowhatsapp_message_type_info),
		remoteJid: C.CString(who),
		text:      C.CString(text),
		isGroup:   bool_to_Cchar(isGroup),
	}
	if len(picture) > 0 {
		cmessage.blob = C.CBytes(picture)
		cmessage.blobsize = C.size_t(len(picture))
	}
	C.gowhatsapp_process_message_bridge(cmessage)
}
