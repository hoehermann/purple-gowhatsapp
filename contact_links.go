package main

/*
#include <purple.h>
*/
import "C"

import (
	"bytes"
	"fmt"
	"html"
	"net/url"
	"os"
	"path/filepath"
	"unicode/utf8"

	"go.mau.fi/whatsmeow/proto/waE2E"
)

/*
 * A shared contact and a shared location are told in words, as before, and get a link too,
 * opening the desktop's program for each: a contact's vCard, saved to a file, opens in the
 * address book, a location's geo: URI (RFC 5870) in the map. The text stays for front-ends that
 * follow no links.
 */

/*
 * The target of a link, as the conversation window follows it, as tdlib-purple has it. Pidgin
 * follows a link only of a scheme it knows, and opens a file:// link by the path after the scheme,
 * escaping it again, so that a name with a space or a letter beyond ASCII cannot be opened. Given
 * "file://" before the URI, it strips that and hands the URI, complete and escaped once, to the
 * desktop's opener, which takes a geo: URI as readily as a file's. Other front-ends take a link as
 * it is written.
 */
func link_target(uri string) string {
	if C.GoString(C.purple_core_get_ui()) == "gtk-gaim" {
		return "file://" + uri
	}
	return uri
}

// where shared contacts' vCards are saved, one file each, named after the contact and the message
func (handler *Handler) contacts_directory() string {
	return filepath.Join(handler.user_dir, "whatsapp-contacts")
}

/*
 * Saves a shared contact's vCard, and gives the link to the file, as HTML, after a line break;
 * nothing if it has no vCard, or it cannot be saved.
 */
func (handler *Handler) contact_link(display_name string, vcard string, id string, index int) string {
	if vcard == "" {
		return ""
	}
	directory := handler.contacts_directory()
	if err := os.MkdirAll(directory, 0700); err != nil {
		handler.log.Warnf("Cannot make the directory for shared contacts: %v", err)
		return ""
	}
	name := display_name
	if name == "" {
		name = "contact"
	}
	path, err := save_vcard(directory, sanitize_file_name(name), sanitize_file_name(fmt.Sprintf(" %s-%d", id, index)), []byte(vcard))
	if err != nil {
		handler.log.Warnf("Cannot save the vCard of %s: %v", name, err)
		return ""
	}
	file_name := filepath.Base(path)
	uri := (&url.URL{Scheme: "file", Path: path}).String()
	return fmt.Sprintf(`<br><a href="%s">%s</a>`, html.EscapeString(link_target(uri)), html.EscapeString(file_name))
}

/*
 * Saves a vCard to a file of its own, and gives its path: one per contact in the message, the same
 * message saving to the same file again. A file of that name with another card is left as it is,
 * for the link given to it before, and this one numbered: a message's ID is chosen by its sender.
 * The name is cut short, at a whole character, for the file's name to stay within 255 bytes.
 */
func save_vcard(directory string, name string, suffix string, vcard []byte) (string, error) {
	const most = 100
	for number := 1; number <= most; number++ {
		ending := suffix + ".vcf"
		if number > 1 {
			ending = fmt.Sprintf("%s (%d).vcf", suffix, number)
		}
		path := filepath.Join(directory, truncate_utf8(name, 255-len(ending))+ending)
		file, err := os.OpenFile(path, os.O_WRONLY|os.O_CREATE|os.O_EXCL, 0600)
		if os.IsExist(err) {
			if saved, err := os.ReadFile(path); err == nil && bytes.Equal(saved, vcard) {
				return path, nil
			}
			continue
		} else if err != nil {
			return "", err
		}
		_, err = file.Write(vcard)
		if closed := file.Close(); err == nil {
			err = closed
		}
		if err != nil {
			os.Remove(path) // not left cut short
			return "", err
		}
		return path, nil
	}
	return "", fmt.Errorf("%d files of that name already", most)
}

// A shared location's geo: URI, as HTML, after a line break, showing its coordinates
func location_link(lm *waE2E.LocationMessage) string {
	uri := fmt.Sprintf("geo:%.6f,%.6f", lm.GetDegreesLatitude(), lm.GetDegreesLongitude())
	if accuracy := lm.GetAccuracyInMeters(); accuracy > 0 {
		uri += fmt.Sprintf(";u=%d", accuracy)
	}
	coordinates := fmt.Sprintf("%.6f, %.6f", lm.GetDegreesLatitude(), lm.GetDegreesLongitude())
	return fmt.Sprintf(`<br><a href="%s">%s</a>`, html.EscapeString(link_target(uri)), coordinates)
}

// The text cut to at most so many bytes, at a whole UTF-8 character
func truncate_utf8(text string, limit int) string {
	if limit <= 0 {
		return ""
	}
	if len(text) <= limit {
		return text
	}
	for limit > 0 && !utf8.RuneStart(text[limit]) {
		limit--
	}
	return text[:limit]
}
