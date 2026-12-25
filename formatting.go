package main

import (
	"html"
	"slices"
	"strings"
	"unicode"
)

/*
 * WhatsApp formats text by marks around it: *bold*, _italic_, ~strikethrough~, `code` and
 * ```blocks of code```, and quotes by "> " starting a line. Pidgin's conversation window shows
 * them as such, as tdlib-purple shows Telegram's formatting; what Pidgin's formatting toolbar
 * makes of a message is sent as these marks.
 */

// the marks around a word or words, and the HTML they stand for
var inline_marks = map[rune]string{'*': "b", '_': "i", '~': "s"}

const monospace_start = `<font face="monospace">`
const monospace_end = `</font>`

// a mark opens only after the start, a space or a punctuation mark, and before what is not a space
func opens_at(text []rune, i int) bool {
	before_ok := i == 0 || !(unicode.IsLetter(text[i-1]) || unicode.IsDigit(text[i-1]))
	return before_ok && i+1 < len(text) && !unicode.IsSpace(text[i+1])
}

// a mark closes only after what is not a space, and before the end, a space or a punctuation mark
func closes_at(text []rune, i int, start int) bool {
	after_ok := i+1 == len(text) || !(unicode.IsLetter(text[i+1]) || unicode.IsDigit(text[i+1]))
	return i > start+1 && !unicode.IsSpace(text[i-1]) && after_ok
}

// one line's text as HTML, its marks as formatting, nested as written
func format_inline(text []rune) string {
	// for each mark, where it was last looked for in vain: no later one of it can close either,
	// so that a text of many marks that close nothing takes no more than a look each
	no_closing := map[rune]int{}
	var out strings.Builder
	last := 0
	for i := 0; i < len(text); i++ {
		mark := text[i]
		tag, is_mark := inline_marks[mark]
		if mark == '`' {
			is_mark = true
		}
		if !is_mark || !opens_at(text, i) {
			continue
		}
		if after, ok := no_closing[mark]; ok && i > after {
			continue
		}
		end := closing_mark(text, i, no_closing)
		if end < 0 {
			no_closing[mark] = i
			continue
		}
		out.WriteString(html.EscapeString(string(text[last:i])))
		if mark == '`' {
			// code: no formatting inside
			out.WriteString(monospace_start + html.EscapeString(string(text[i+1:end])) + monospace_end)
		} else {
			out.WriteString("<" + tag + ">" + format_inline(text[i+1:end]) + "</" + tag + ">")
		}
		last = end + 1
		i = end
	}
	out.WriteString(html.EscapeString(string(text[last:])))
	return out.String()
}

// Where the mark opening at start closes, or -1: a code span within is passed over whole, as its
// marks are text
func closing_mark(text []rune, start int, no_closing map[rune]int) int {
	mark := text[start]
	// a code span may start right after the mark
	for j := start + 1; j < len(text); j++ {
		if text[j] == mark && closes_at(text, j, start) {
			return j
		}
		if mark != '`' && text[j] == '`' && opens_at(text, j) {
			if after, ok := no_closing['`']; ok && j > after {
				continue
			}
			if end := closing_mark(text, j, no_closing); end >= 0 {
				j = end
			} else {
				no_closing['`'] = j
			}
		}
	}
	return -1
}

// Lines of text as HTML: a quote's lines after a bar, as the phone app has them. The first line
// may go on from text before it, as after a block of code, and is then no quote.
func format_lines(text string, at_line_start bool) string {
	lines := strings.Split(text, "\n")
	for i, line := range lines {
		if strings.HasPrefix(line, "> ") && (i > 0 || at_line_start) {
			lines[i] = `<font color="#777777">┃</font> ` + format_inline([]rune(line[len("> "):]))
		} else {
			lines[i] = format_inline([]rune(line))
		}
	}
	return strings.Join(lines, "<br>")
}

/*
 * WhatsApp's text as Pidgin's markup: escaped, which Pidgin needs (a "<" would otherwise start a
 * tag), its lines broken with <br>, and its formatting shown as such. Blocks of code between
 * ``` are kept as written, in a monospace font.
 */
func escape_text(text string) string {
	var out strings.Builder
	at_line_start := true
	for {
		start := strings.Index(text, "```")
		end := -1
		if start >= 0 {
			end = strings.Index(text[start+3:], "```")
		}
		if end < 0 {
			out.WriteString(format_lines(text, at_line_start))
			return out.String()
		}
		end += start + 3
		out.WriteString(format_lines(text[:start], at_line_start))
		code := strings.ReplaceAll(html.EscapeString(text[start+3:end]), "\n", "<br>")
		out.WriteString(monospace_start + code + monospace_end)
		text = text[end+3:]
		// what follows goes on from the block's line
		at_line_start = false
	}
}

/*
 * Pidgin's markup of a message typed, as WhatsApp's marks: <b> as *, <i> as _, <s> as ~.
 * Pidgin does not mind where a formatting starts or ends, WhatsApp needs it on words: a mark is
 * put after the spaces a formatting starts with, and before those it ends with, and one around
 * nothing is left out.
 */
type marked_text struct {
	text    strings.Builder
	pending []string // marks opened before any text of theirs
	closing []string // marks closed in a word, put after its end
}

func is_word_rune(r rune) bool {
	return unicode.IsLetter(r) || unicode.IsDigit(r)
}

var html_marks = map[string]string{"b": "*", "strong": "*", "i": "_", "em": "_", "s": "~", "strike": "~", "del": "~"}

func (marked *marked_text) open(tag string) {
	if mark, ok := html_marks[strings.ToLower(tag)]; ok {
		marked.pending = append(marked.pending, mark)
	}
}

func (marked *marked_text) close(tag string) {
	mark, ok := html_marks[strings.ToLower(tag)]
	if !ok {
		return
	}
	for i := len(marked.pending) - 1; i >= 0; i-- {
		if marked.pending[i] == mark {
			// around nothing: left out
			marked.pending = append(marked.pending[:i], marked.pending[i+1:]...)
			return
		}
	}
	written := marked.text.String()
	trimmed := strings.TrimRightFunc(written, unicode.IsSpace)
	if trimmed == written && written != "" {
		// in a word: put after its end, which the text to come says
		marked.closing = append(marked.closing, mark)
		return
	}
	marked.text.Reset()
	marked.text.WriteString(trimmed + mark + written[len(trimmed):])
}

// Marks closed in a word, with others opened right there: closed before those, which end the word
// for them; the same ones opened again go on instead
func (marked *marked_text) close_before_pending(text string) {
	if len(marked.closing) == 0 || len(marked.pending) == 0 || text == "" {
		return
	}
	same := len(marked.closing) == len(marked.pending)
	for i := 0; same && i < len(marked.pending); i++ {
		same = marked.pending[i] == marked.closing[len(marked.closing)-1-i]
	}
	if same {
		marked.pending = nil
	} else {
		marked.text.WriteString(strings.Join(marked.closing, ""))
	}
	marked.closing = nil
}

// the marks closed in a word go where it ends
func (marked *marked_text) close_words(text string) string {
	if len(marked.closing) == 0 {
		return text
	}
	rest := strings.TrimLeftFunc(text, is_word_rune)
	if rest == "" && text != "" {
		// the word goes on past this text
		marked.text.WriteString(text)
		return ""
	}
	marked.text.WriteString(text[:len(text)-len(rest)] + strings.Join(marked.closing, ""))
	marked.closing = nil
	return rest
}

func (marked *marked_text) write(text string) {
	marked.close_before_pending(text)
	text = marked.close_words(text)
	if len(marked.pending) > 0 {
		trimmed := strings.TrimLeftFunc(text, unicode.IsSpace)
		if trimmed == "" {
			marked.text.WriteString(text)
			return
		}
		spaces := text[:len(text)-len(trimmed)]
		written := marked.text.String()
		if spaces == "" && written != "" {
			// in a word: put before its start
			word := strings.TrimRightFunc(written, is_word_rune)
			if len(word) < len(written) {
				marked.text.Reset()
				marked.text.WriteString(word + strings.Join(marked.pending, "") + written[len(word):])
				marked.pending = nil
				marked.text.WriteString(trimmed)
				return
			}
		}
		marked.text.WriteString(spaces + strings.Join(marked.pending, ""))
		marked.pending = nil
		text = trimmed
	}
	marked.text.WriteString(text)
}

func (marked *marked_text) String() string {
	return marked.text.String() + strings.Join(marked.closing, "")
}

// the commands with an argument, which is a message's ID or part of its text, or a time
var formatted_commands = []string{"?reply", "?r", "?edit", "?e", "?delete", "?react", "?vote", "?expire"}

/*
 * A command, as ?reply ID, written in a formatting, is taken out of it, wherever that ends: what
 * is left of the formatting is the text's after the command and its argument. Other text starting
 * so, or marks that close nowhere, are left as written.
 */
func command_outside_marks(text string) string {
	lead := len(text) - len(strings.TrimLeft(text, "*_~"))
	if lead == 0 {
		return text
	}
	marks := text[:lead] // those still open, the last the innermost
	parts := strings.SplitN(text[lead:], " ", 3)
	for i := 0; i < len(parts) && i < 2; i++ {
		for marks != "" && strings.HasSuffix(parts[i], marks[len(marks)-1:]) {
			parts[i] = parts[i][:len(parts[i])-1]
			marks = marks[:len(marks)-1]
		}
	}
	if !slices.Contains(formatted_commands, parts[0]) {
		return text
	}
	if len(parts) < 3 {
		if marks != "" {
			return text
		}
		return strings.Join(parts, " ")
	}
	for i := range marks {
		if strings.Count(parts[2], marks[i:i+1]) < strings.Count(marks, marks[i:i+1]) {
			return text
		}
	}
	return parts[0] + " " + parts[1] + " " + marks + parts[2]
}
