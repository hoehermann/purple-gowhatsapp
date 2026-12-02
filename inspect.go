package main

import (
	"crypto/aes"
	"crypto/cipher"
	"fmt"
	"io"
	"mime"
	"net/url"
	"os"
	"path/filepath"
	"strings"
	"sync"

	"go.mau.fi/whatsmeow"
	"go.mau.fi/whatsmeow/types"
	"go.mau.fi/whatsmeow/util/hkdfutil"
)

/*
 * What a medium's file is, as its contents say, against what its sender says it is.
 *
 * Pictures shown in Pidgin are decoded only by the loader of the type their sender says (see
 * pidgin_ui.c), which is their check. Everything else is offered by a link, for the desktop's program for it: what is found is said
 * next to the link, and a file just downloaded with something found against it is not opened,
 * until its link is clicked once more. A program said to be something else gets no link at all,
 * only its path, to be copied by whoever wants to.
 *
 * What a file is, GIO tells (see identify.go). More inspectors, such as a virus scanner, can be
 * added to the list below: each says what it finds, and what is to be done about it.
 */

// what an inspector finds in a file
type finding struct {
	note        string // said next to the link
	withhold    bool   // not opened as it is downloaded: a click on its link once more opens it
	unclickable bool   // not linked at all: its path is given instead
}

// what is known of a file being inspected
type inspection struct {
	claimed     string // the MIME type its sender says
	detected    string // the MIME type its contents say; empty if not known
	description string // what the program is, where that can be told
	path        string // the file, once downloaded in full; empty while only its start is here
	findings    []finding
}

type inspector func(*inspection)

var inspectors = []inspector{inspect_program, inspect_type}

// whether a file found not to be what its sender says gets no link, as a program does
const mismatches_unclickable = false

// what inspectors found, for the front-end
type verdict struct {
	note        string
	withhold    bool
	unclickable bool
}

func (inspected *inspection) verdict() verdict {
	var result verdict
	notes := []string{}
	for _, found := range inspected.findings {
		if found.note != "" {
			notes = append(notes, found.note)
		}
		result.withhold = result.withhold || found.withhold
		result.unclickable = result.unclickable || found.unclickable
	}
	result.note = strings.Join(notes, "; ")
	return result
}

// MIME types of programs and scripts, as shared-mime-info, libmagic and senders' apps name them
var program_types = map[string]bool{
	"application/x-executable": true, "application/x-elf": true, "application/x-pie-executable": true, "application/x-sharedlib": true,
	"application/x-dosexec": true, "application/vnd.microsoft.portable-executable": true,
	"application/x-msdownload": true, "application/x-msdos-program": true, "application/x-mach-binary": true,
	"application/x-msi": true, "application/x-ms-installer": true, "application/x-ms-shortcut": true,
	"application/x-java-applet": true, "application/java-archive": true, "application/x-sh": true,
	"application/x-shellscript": true, "text/x-shellscript": true, "text/x-msdos-batch": true,
	"application/x-bat": true, "text/x-perl": true, "text/x-python": true, "text/x-ruby": true,
	"text/x-php": true, "text/x-tcl": true, "text/x-lua": true, "text/x-awk": true,
	"application/vnd.android.package-archive": true, "application/x-ms-dos-executable": true,
	"application/x-java-archive": true, "application/x-perl": true,
	"application/x-ruby": true, "application/x-php": true, "text/x-python3": true, "application/x-desktop": true,
}

func mime_base(mimetype string) string {
	return strings.ToLower(strings.TrimSpace(strings.SplitN(mimetype, ";", 2)[0]))
}

func is_program(mimetype string) bool {
	base := mime_base(mimetype)
	return program_types[base] || strings.HasPrefix(base, "text/x-script.") || strings.HasSuffix(base, "-executable")
}

// a type that says nothing of what the file is
func is_generic(mimetype string) bool {
	base := mime_base(mimetype)
	return base == "" || base == "application/octet-stream" || base == "binary/octet-stream" || base == "application/x-binary"
}

// a program is linked to only if its sender says it is one, or says nothing
func inspect_program(inspected *inspection) {
	if !is_program(inspected.detected) {
		return
	}
	what := inspected.description
	if what == "" {
		what = inspected.detected
	}
	if is_program(inspected.claimed) || is_generic(inspected.claimed) {
		inspected.findings = append(inspected.findings, finding{
			note:     fmt.Sprintf("a program (%s): do not open programs from strangers", what),
			withhold: true,
		})
		return
	}
	inspected.findings = append(inspected.findings, finding{
		note:        fmt.Sprintf("really a program (%s)", what),
		withhold:    true,
		unclickable: true,
	})
}

// a file not of the type its sender says
func inspect_type(inspected *inspection) {
	if is_program(inspected.detected) || is_generic(inspected.claimed) || inspected.detected == "" || same_type(inspected.claimed, inspected.detected) {
		return
	}
	seems := "seems to be nothing recognised"
	if !is_generic(inspected.detected) {
		seems = "seems to be " + inspected.detected
	}
	inspected.findings = append(inspected.findings, finding{
		note:        seems,
		withhold:    true,
		unclickable: mismatches_unclickable,
	})
}

/*
 * A file is of the type its sender says if what is found is that type, or a kind of it (a Word
 * document said to be a ZIP archive), or if what is found is less than what is said, as when the
 * contents show only a ZIP archive of a Word document, or only text of CSV: GIO looks into
 * neither. That nothing could be told is never taken for a match. The aliases below are for where
 * GIO cannot relate the two.
 */
func same_type(claimed string, detected string) bool {
	claimed_base, detected_base := mime_base(claimed), mime_base(detected)
	if is, _ := type_is_a(detected_base, claimed_base); is {
		return true
	}
	if !is_generic(detected_base) {
		if is, _ := type_is_a(claimed_base, detected_base); is {
			return true
		}
	}
	claimed_family, detected_family := media_family(claimed), media_family(detected)
	switch {
	case claimed_family == detected_family:
		return true
	case detected_family == "text/plain" && (strings.HasPrefix(claimed_family, "text/") || claimed_family == "application/json" ||
		strings.HasSuffix(claimed_family, "+json") || claimed_family == "xml" || claimed_family == "application/javascript"):
		// text of a kind not told apart by its contents, such as CSV or JSON
		return true
	}
	return false
}

// so much of a file is read to tell what it is; a bigger one is looked at while the rest still comes
const inspect_bytes = 1024 * 1024

// inspect runs the inspectors on the file downloaded, or on the start of one still coming
func inspect(path string, data []byte, claimed string) verdict {
	inspected := inspection{claimed: claimed, path: path}
	inspected.detected, inspected.description = identify(path, data)
	for _, run := range inspectors {
		run(&inspected)
	}
	return inspected.verdict()
}

// so many verdicts are remembered at most
const inspected_files_max = 1009

// files inspected already, by their path, so that a click on a big one does not read it again
var inspected_files = struct {
	sync.Mutex
	verdicts map[string]verdict
}{verdicts: map[string]verdict{}}

func inspect_file(path string, claimed string) verdict {
	// a file put at the same path later, as when one was removed and another downloaded, is another
	info, err := os.Stat(path)
	if err != nil {
		return inspect(path, nil, claimed)
	}
	key := fmt.Sprintf("%s\x00%s\x00%d\x00%d", path, claimed, info.Size(), info.ModTime().UnixNano())
	inspected_files.Lock()
	result, ok := inspected_files.verdicts[key]
	inspected_files.Unlock()
	if ok {
		return result
	}
	result = inspect(path, nil, claimed)
	inspected_files.Lock()
	if len(inspected_files.verdicts) >= inspected_files_max {
		// the most recent are what clicks ask for again: forgotten all at once, now and then
		inspected_files.verdicts = map[string]verdict{}
	}
	inspected_files.verdicts[key] = result
	inspected_files.Unlock()
	return result
}

/*
 * A file downloaded is marked as come from elsewhere, as the system has such marks (see the
 * mark_*.go files): the Mark of the Web on Windows, the quarantine on macOS, freedesktop.org's
 * attributes elsewhere, which say who it came from: its sender, by WhatsApp's own link to a
 * person, where the sender is known by a phone number (one known by an anonymous id, @lid, has
 * none). The account it came to, and the chat, are not said.
 */
const mark_publisher = "purple-gowhatsapp"

func media_origin(sender string) string {
	jid, err := types.ParseJID(sender)
	if err != nil || jid.Server != types.DefaultUserServer || jid.User == "" {
		return ""
	}
	return "https://wa.me/" + url.PathEscape(jid.User)
}

// name_note says how a file's name does not fit what its sender says it is, before it is downloaded
func name_note(extension string, claimed string) string {
	named := mime_base(mime.TypeByExtension(extension))
	if named == "" || is_generic(claimed) || same_type(claimed, named) || same_type(named, claimed) {
		return ""
	}
	// what is said of the file is next to its link already
	if is_program(named) {
		return fmt.Sprintf("named %s, as programs are", filepath.Base(extension))
	}
	if is_generic(named) {
		return fmt.Sprintf("named %s", filepath.Base(extension))
	}
	return fmt.Sprintf("named %s, as %s is", filepath.Base(extension), named)
}

/*
 * A file being downloaded, whose start is inspected as soon as so much of it is here as is
 * read to tell what it is, while the rest is still coming: a file bigger than that is otherwise inspected only once
 * it is all here. whatsmeow writes what comes, encrypted, then checks it and decrypts it in place:
 * the start is decrypted here as it is written, with the keys whatsmeow derives from the message.
 * What is found then cannot be trusted to be so (the file is not checked yet), only reported.
 */
type inspecting_file struct {
	inner     whatsmeow.File
	key, iv   []byte // nil for a file not encrypted
	decrypter cipher.BlockMode
	pending   []byte // encrypted, not a whole block
	start     []byte // decrypted
	done      bool   // inspected, or downloaded already
	on_start  func([]byte)
}

func new_inspecting_file(inner whatsmeow.File, media_key []byte, media_type whatsmeow.MediaType, on_start func([]byte)) *inspecting_file {
	file := &inspecting_file{inner: inner, on_start: on_start}
	if media_key != nil {
		expanded := hkdfutil.SHA256(media_key, nil, []byte(media_type), 112)
		file.iv, file.key = expanded[:16], expanded[16:48]
	}
	file.restart()
	return file
}

func (file *inspecting_file) restart() {
	file.pending, file.start, file.decrypter = nil, nil, nil
	if file.key != nil {
		if block, err := aes.NewCipher(file.key); err == nil {
			file.decrypter = cipher.NewCBCDecrypter(block, file.iv)
		} else {
			file.done = true
		}
	}
}

func (file *inspecting_file) take(data []byte) {
	if file.key == nil {
		file.start = append(file.start, data...)
	} else {
		file.pending = append(file.pending, data...)
		whole := len(file.pending) / aes.BlockSize * aes.BlockSize
		if whole > 0 {
			decrypted := make([]byte, whole)
			file.decrypter.CryptBlocks(decrypted, file.pending[:whole])
			file.start = append(file.start, decrypted...)
			file.pending = append([]byte(nil), file.pending[whole:]...)
		}
	}
	if len(file.start) >= inspect_bytes {
		file.done = true
		start := file.start[:inspect_bytes]
		file.start, file.pending = nil, nil
		// inspected while the rest still comes
		go file.on_start(start)
	}
}

func (file *inspecting_file) Write(data []byte) (int, error) {
	n, err := file.inner.Write(data)
	if !file.done && n > 0 {
		file.take(data[:n])
	}
	return n, err
}

func (file *inspecting_file) Seek(offset int64, whence int) (int64, error) {
	if !file.done && offset == 0 && whence == io.SeekStart {
		// whatsmeow starts over, after a failed attempt
		file.restart()
	}
	return file.inner.Seek(offset, whence)
}

func (file *inspecting_file) Truncate(size int64) error {
	// whatsmeow cuts off the checksum: all of it is here, and inspected as such
	file.done = true
	file.start, file.pending = nil, nil
	return file.inner.Truncate(size)
}

func (file *inspecting_file) Read(data []byte) (int, error) { return file.inner.Read(data) }
func (file *inspecting_file) ReadAt(data []byte, offset int64) (int, error) {
	return file.inner.ReadAt(data, offset)
}
func (file *inspecting_file) WriteAt(data []byte, offset int64) (int, error) {
	return file.inner.WriteAt(data, offset)
}
func (file *inspecting_file) Stat() (os.FileInfo, error) { return file.inner.Stat() }
