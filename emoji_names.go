package main

/*
#include <stdlib.h>
*/
import "C"

import (
	"bufio"
	"encoding/xml"
	"os"
	"path/filepath"
	"strings"
	"sync"
)

/*
 * The names of emoji, for finding one to react with by a word of it: from Unicode's CLDR (its
 * annotations, in the user's language and in English: names and keywords), and Unicode's list of
 * emoji (emoji-test.txt: names in English only), whose order is kept, as is either alone. Read where the systems put them
 * (share/unicode/cldr/common and share/unicode/emoji, as FreeBSD's textproc/CLDR and
 * misc/unicode-emoji, and Debian's unicode-cldr-core and unicode-data, install them), once, when
 * first wanted. Neither there: no names, any emoji still typed or pasted.
 */
type emoji_name struct {
	emoji    string
	name     string   // the user's language's, else English
	keywords []string // the user's language's and English
}

/*
 * CLDR names emoji without the variation selector (U+FE0F) that emoji-test.txt's fully qualified
 * ones have ("❣" for "❣️", "❤‍🔥" for "❤️‍🔥"): matched without it, kept with it, as sent.
 */
func emoji_key(emoji string) string {
	return strings.ReplaceAll(emoji, "\uFE0F", "")
}

var emoji_names struct {
	sync.Once
	list []emoji_name
}

// where the systems install shared data, as the XDG base directories have it
func data_directories() []string {
	if xdg := os.Getenv("XDG_DATA_DIRS"); xdg != "" {
		return filepath.SplitList(xdg)
	}
	return []string{"/usr/local/share", "/usr/share"}
}

func find_data_file(relative string) string {
	for _, dir := range data_directories() {
		path := filepath.Join(dir, relative)
		if _, err := os.Stat(path); err == nil {
			return path
		}
	}
	return ""
}

// the user's language, as the locale names it ("uk_UA.KOI8-U": "uk_UA", then "uk")
func user_languages() []string {
	for _, variable := range []string{"LC_ALL", "LC_MESSAGES", "LANG"} {
		locale := os.Getenv(variable)
		if locale == "" {
			continue
		}
		if dot := strings.IndexAny(locale, ".@"); dot >= 0 {
			locale = locale[:dot]
		}
		if locale == "C" || locale == "POSIX" {
			return nil
		}
		languages := []string{locale}
		if underscore := strings.Index(locale, "_"); underscore > 0 {
			languages = append(languages, locale[:underscore])
		}
		return languages
	}
	return nil
}

type cldr_annotations struct {
	Annotations []struct {
		Emoji string `xml:"cp,attr"`
		Type  string `xml:"type,attr"`
		Text  string `xml:",chardata"`
	} `xml:"annotations>annotation"`
}

// a CLDR annotations file's names and keywords, by emoji, in the file's order
func read_cldr_annotations(path string, names map[string]*emoji_name, order *[]string) {
	data, err := os.ReadFile(path)
	if err != nil {
		return
	}
	var parsed cldr_annotations
	if xml.Unmarshal(data, &parsed) != nil {
		return
	}
	for _, annotation := range parsed.Annotations {
		text := strings.TrimSpace(annotation.Text)
		// "↑↑↑": as the parent locale has it
		if annotation.Emoji == "" || text == "" || strings.Contains(text, "↑↑↑") {
			continue
		}
		key := emoji_key(annotation.Emoji)
		entry, known := names[key]
		if !known {
			entry = &emoji_name{emoji: annotation.Emoji}
			names[key] = entry
			*order = append(*order, key)
		}
		if annotation.Type == "tts" {
			// the first language's name, the others' among the keywords
			if entry.name == "" {
				entry.name = text
			} else {
				entry.keywords = append(entry.keywords, text)
			}
			continue
		}
		for _, keyword := range strings.Split(text, "|") {
			if keyword = strings.TrimSpace(keyword); keyword != "" {
				entry.keywords = append(entry.keywords, keyword)
			}
		}
	}
}

// emoji-test.txt's fully qualified emoji, in its order, with their English names
func read_emoji_test(path string, names map[string]*emoji_name, order *[]string) {
	file, err := os.Open(path)
	if err != nil {
		return
	}
	defer file.Close()
	scanner := bufio.NewScanner(file)
	for scanner.Scan() {
		// 1F44D ; fully-qualified # 👍 E0.6 thumbs up
		line := scanner.Text()
		if strings.HasPrefix(line, "#") || !strings.Contains(line, "; fully-qualified") {
			continue
		}
		hash := strings.Index(line, "#")
		if hash < 0 {
			continue
		}
		fields := strings.Fields(line[hash+1:])
		if len(fields) < 3 {
			continue
		}
		emoji, name := fields[0], strings.Join(fields[2:], " ")
		key := emoji_key(emoji)
		entry, known := names[key]
		if !known {
			entry = &emoji_name{emoji: emoji}
			names[key] = entry
			*order = append(*order, key)
		}
		if entry.name == "" {
			entry.name = name
		} else {
			entry.keywords = append(entry.keywords, name)
		}
	}
}

func load_emoji_names() []emoji_name {
	names := map[string]*emoji_name{}
	order := []string{}
	if cldr := find_data_file("unicode/cldr/common/annotations/en.xml"); cldr != "" {
		common := filepath.Dir(filepath.Dir(cldr))
		// the user's language first, for the names shown; English for its keywords too
		read := map[string]bool{}
		for _, language := range append(user_languages(), "en") {
			if read[language] {
				continue
			}
			read[language] = true
			for _, kind := range []string{"annotations", "annotationsDerived"} {
				read_cldr_annotations(filepath.Join(common, kind, language+".xml"), names, &order)
			}
		}
	}
	/* emoji-test.txt, also with CLDR: its order (by groups, as the phone app shows them), and
	 * any emoji CLDR has no name for yet; CLDR's other symbols after them */
	if test := find_data_file("unicode/emoji/emoji-test.txt"); test != "" {
		test_names := map[string]*emoji_name{}
		test_order := []string{}
		read_emoji_test(test, test_names, &test_order)
		listed := map[string]bool{}
		for _, key := range test_order {
			if entry, known := names[key]; known {
				entry.keywords = append(entry.keywords, test_names[key].name)
				// fully qualified, as the phone app sends it
				entry.emoji = test_names[key].emoji
			} else {
				names[key] = test_names[key]
			}
			listed[key] = true
		}
		for _, emoji := range order {
			if !listed[emoji] {
				test_order = append(test_order, emoji)
			}
		}
		order = test_order
	}
	list := make([]emoji_name, 0, len(order))
	for _, emoji := range order {
		list = append(list, *names[emoji])
	}
	return list
}

/*
 * The emoji known by name, for the picker of reactions: a line each, the emoji, its name and its
 * keywords, a tab apart (keywords a space apart); "" if there are no names. The caller frees it.
 */
//export gowhatsapp_go_emoji_names
func gowhatsapp_go_emoji_names() *C.char {
	emoji_names.Do(func() {
		emoji_names.list = load_emoji_names()
	})
	var b strings.Builder
	for _, entry := range emoji_names.list {
		name := entry.name
		if name == "" && len(entry.keywords) > 0 {
			name = entry.keywords[0]
		}
		b.WriteString(entry.emoji)
		b.WriteByte('\t')
		b.WriteString(strings.ReplaceAll(name, "\t", " "))
		b.WriteByte('\t')
		b.WriteString(strings.ReplaceAll(strings.Join(entry.keywords, " "), "\t", " "))
		b.WriteByte('\n')
	}
	return C.CString(b.String())
}
