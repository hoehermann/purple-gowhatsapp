package main

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
)

func TestEmojiNames(t *testing.T) {
	dir := t.TempDir()
	write := func(relative string, content string) {
		path := filepath.Join(dir, relative)
		os.MkdirAll(filepath.Dir(path), 0700)
		if err := os.WriteFile(path, []byte(content), 0600); err != nil {
			t.Fatal(err)
		}
	}
	t.Setenv("XDG_DATA_DIRS", dir)
	t.Setenv("LC_ALL", "")
	t.Setenv("LC_MESSAGES", "")
	t.Setenv("LANG", "uk_UA.KOI8-U")
	// without CLDR: emoji-test.txt, in English
	write("unicode/emoji/emoji-test.txt", "# group: Smileys\n1F44D ; fully-qualified # 👍 E0.6 thumbs up\n2763 FE0F ; fully-qualified # ❣️ E1.0 heart exclamation\n2764 ; unqualified # ❤ E0.6 red heart\n2764 FE0F ; fully-qualified # ❤️ E0.6 red heart\n")
	list := load_emoji_names()
	if len(list) != 3 || list[0].emoji != "👍" || list[0].name != "thumbs up" || list[2].emoji != "❤️" {
		t.Fatalf("from emoji-test.txt: %+v", list)
	}
	// with CLDR: the user's language's names first, English among the keywords
	write("unicode/cldr/common/annotations/en.xml", `<ldml><annotations>
		<annotation cp="👍">+1 | hand | thumbs up</annotation>
		<annotation cp="👍" type="tts">thumbs up</annotation>
		<annotation cp="∞">forever | infinity</annotation>
		<annotation cp="∞" type="tts">infinity</annotation>
	</annotations></ldml>`)
	write("unicode/cldr/common/annotations/uk.xml", `<ldml><annotations>
		<annotation cp="👍">+1 | чудово | палець угору</annotation>
		<annotation cp="👍" type="tts">великі пальці вгору</annotation>
		<annotation cp="∞">↑↑↑</annotation>
		<annotation cp="❣">серце | знак оклику</annotation>
		<annotation cp="❣" type="tts">знак оклику у формі серця</annotation>
	</annotations></ldml>`)
	write("unicode/cldr/common/annotationsDerived/en.xml", `<ldml><annotations>
		<annotation cp="👍🏽">thumbs up | medium skin tone</annotation>
		<annotation cp="👍🏽" type="tts">thumbs up: medium skin tone</annotation>
	</annotations></ldml>`)
	list = load_emoji_names()
	// in emoji-test.txt's order (❤️ known from it only), CLDR's others after; ❣ matched to ❣️, sent so
	if len(list) != 5 || list[2].emoji != "❤️" || list[2].name != "red heart" {
		t.Fatalf("from CLDR and emoji-test.txt: %+v", list)
	}
	if list[1].emoji != "❣️" || list[1].name != "знак оклику у формі серця" {
		t.Errorf("❣️: %+v", list[1])
	}
	list = append(list[:1], list[3:]...)
	if len(list) != 3 {
		t.Fatalf("from CLDR: %+v", list)
	}
	thumbs := list[0]
	if thumbs.emoji != "👍" || thumbs.name != "великі пальці вгору" {
		t.Errorf("👍: %+v", thumbs)
	}
	keywords := strings.Join(thumbs.keywords, "|")
	for _, want := range []string{"чудово", "hand", "thumbs up"} {
		if !strings.Contains(keywords, want) {
			t.Errorf("👍 lacks the keyword %q: %v", want, thumbs.keywords)
		}
	}
	// "↑↑↑" (as the parent locale) left for English
	if list[1].emoji != "∞" || list[1].name != "infinity" {
		t.Errorf("∞: %+v", list[1])
	}
	if list[2].emoji != "👍🏽" || list[2].name != "thumbs up: medium skin tone" {
		t.Errorf("👍🏽: %+v", list[2])
	}
}

func TestParseReactCommand(t *testing.T) {
	for _, c := range []struct{ text, reference, reaction string }{
		{"?react слово 👍", "слово", "👍"},
		{"?react слово", "слово", ""},
		{"  ?react  ABC123   так, звісно!  ", "ABC123", "так, звісно!"},
		{"?react слово 👨‍👩‍👧 🇺🇦", "слово", "👨‍👩‍👧 🇺🇦"},
	} {
		is, reference, reaction := parse_react_command(c.text)
		if !is || reference != c.reference || reaction != c.reaction {
			t.Errorf("%q: got %v %q %q", c.text, is, reference, reaction)
		}
	}
	if is, _, _ := parse_react_command("не команда"); is {
		t.Error("not a command, taken for one")
	}
}
