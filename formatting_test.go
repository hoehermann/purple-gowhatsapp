package main

// The package links against the plug-in's C glue, which a test binary does not have: to run these,
// give the linker a static library defining process_message_bridge and gowhatsapp_blist_get_alias
// (CGO_LDFLAGS), with CGO_CFLAGS for libpurple's and this repository's headers.

import (
	"strings"
	"testing"
)

func TestEscapeText(t *testing.T) {
	cases := map[string]string{
		"plain <text> & more":         "plain &lt;text&gt; &amp; more",
		"*bold* and _italic_":         "<b>bold</b> and <i>italic</i>",
		"~gone~, `code *not bold*`":   `<s>gone</s>, <font face="monospace">code *not bold*</font>`,
		"*bold _both_ here*":          "<b>bold <i>both</i> here</b>",
		"2*3*4 and snake_case_name":   "2*3*4 and snake_case_name",
		"* not bold *":                "* not bold *",
		"> quoted\nreply":             `<font color="#777777">┃</font> quoted<br>reply`,
		"```\nif a < b {\n}\n```done": `<font face="monospace"><br>if a &lt; b {<br>}<br></font>done`,
		"*Привіт*, _світе_":           "<b>Привіт</b>, <i>світе</i>",
		"*a `b* c` d*":                "<b>a <font face=\"monospace\">b* c</font> d</b>",
		"*`b* c` d*":                  "<b><font face=\"monospace\">b* c</font> d</b>",
		"```x```> not a quote":        `<font face="monospace">x</font>&gt; not a quote`,
	}
	for in, want := range cases {
		if got := escape_text(in); got != want {
			t.Errorf("escape_text(%q) = %q, want %q", in, got, want)
		}
	}
}

func TestDecomposeHtml(t *testing.T) {
	cases := map[string]string{
		"plain text":                        "plain text",
		"<b>bold</b> and <i>italic</i>":     "*bold* and _italic_",
		"<b>bold </b>word":                  "*bold* word",
		"a<b> spaced</b>":                   "a *spaced*",
		"<s>gone</s><br>next":               "~gone~\nnext",
		"<b><i>both</i></b>":                "*_both_*",
		"<b></b>empty":                      "empty",
		"<u>underlined</u> &amp; &lt;b&gt;": "underlined & <b>",
		"word<b>bold</b>":                   "*wordbold*",
		"<b>bold</b>word end":               "*boldword* end",
		"half<i>way</i> through":            "_halfway_ through",
		"<b>bold</b><i>italic</i>":          "*bold*_italic_",
		"<b>bold</b><i>ital</i>ic end":      "*bold*_italic_ end",
		"<b>bold</b><i></i>er end":          "*bolder* end",
		"<b>one</b><b> two</b>":             "*one two*",
		"<b>bold</b><i> spaced</i>":         "*bold* _spaced_",
	}
	for in, want := range cases {
		got, _, err := decompose_html(in)
		if err != nil || got != want {
			t.Errorf("decompose_html(%q) = %q, %v; want %q", in, got, err, want)
		}
	}
}

func TestCommandOutsideMarks(t *testing.T) {
	cases := map[string]string{
		"*?reply ABC answer*":    "?reply ABC *answer*",
		"*_?edit ABC new text_*": "?edit ABC *_new text_*",
		"?reply ABC *answer*":    "?reply ABC *answer*",
		"*bold*":                 "*bold*",
		"*?reply ID* answer":     "?reply ID answer",
		"*?reply* ID answer":     "?reply ID answer",
		"*?reply ID some* more":  "?reply ID *some* more",
		"*_?reply_ ID* answer":   "?reply ID answer",
		"*?delete ID*":           "?delete ID",
		"*?what is this*":        "*?what is this*",
		"*?reply ID answer":      "*?reply ID answer",
	}
	for in, want := range cases {
		if got := command_outside_marks(in); got != want {
			t.Errorf("command_outside_marks(%q) = %q, want %q", in, got, want)
		}
	}
}

func TestManyUnclosedMarks(t *testing.T) {
	in := strings.Repeat("*a ", 20000)
	if got := escape_text(in); got != in {
		t.Errorf("escape_text of unclosed marks changed them")
	}
}
