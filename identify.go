package main

/*
#include <stdlib.h>
#include <gmodule.h>

typedef gchar *(*content_type_guess)(const gchar *filename, const guchar *data, gsize data_size, gboolean *result_uncertain);
typedef gchar *(*content_type_get_mime_type)(const gchar *type);
typedef gchar *(*content_type_from_mime_type)(const gchar *mime_type);
typedef gboolean (*content_type_is_a)(const gchar *type, const gchar *supertype);

static content_type_guess guess = NULL;
static content_type_get_mime_type get_mime_type = NULL;
static content_type_from_mime_type from_mime_type = NULL;
static content_type_is_a is_a = NULL;

// GIO's, as Pidgin has it loaded with GTK: looked up, as Pidgin's own functions are, not linked against
static void gowhatsapp_gio_init(void) {
    GModule *self = g_module_open(NULL, 0);
    if (self != NULL) {
        g_module_symbol(self, "g_content_type_guess", (gpointer *)&guess);
        g_module_symbol(self, "g_content_type_get_mime_type", (gpointer *)&get_mime_type);
        g_module_symbol(self, "g_content_type_from_mime_type", (gpointer *)&from_mime_type);
        g_module_symbol(self, "g_content_type_is_a", (gpointer *)&is_a);
        g_module_close(self);
    }
}

// the MIME type the data is of, as GIO tells by them alone, or NULL if it cannot tell
static gchar *gowhatsapp_gio_guess(const void *data, gsize size) {
    if (guess == NULL || get_mime_type == NULL) {
        return NULL;
    }
    gboolean uncertain = FALSE;
    gchar *type = guess(NULL, data, size, &uncertain);
    gchar *mimetype = (type != NULL && !uncertain) ? get_mime_type(type) : NULL;
    g_free(type);
    return mimetype;
}

// whether the type is the other, or a kind of it, as shared-mime-info has their aliases and
// subclasses; -1 if GIO cannot tell, or is not there
static int gowhatsapp_gio_is_a(const char *mimetype, const char *supertype) {
    if (from_mime_type == NULL || is_a == NULL) {
        return -1;
    }
    gchar *type = from_mime_type(mimetype);
    gchar *super = from_mime_type(supertype);
    int result = (type != NULL && super != NULL) ? is_a(type, super) != FALSE : -1;
    g_free(type);
    g_free(super);
    return result;
}
*/
import "C"

import (
	"bytes"
	"io"
	"os"
	"sync"
	"unsafe"
)

var gio_once sync.Once

/*
 * What a file is, as GIO's g_content_type_guess() tells by its start alone, its name not given:
 * with shared-mime-info's database on Unix and macOS; on Windows, GIO tells only text from
 * anything else, and Windows' own warnings (see mark_windows.go) and virus checkers are relied on.
 * GIO says nothing of what a program is but its type.
 */
func identify(path string, data []byte) (string, string) {
	gio_once.Do(func() { C.gowhatsapp_gio_init() })
	if data == nil {
		file, err := os.Open(path)
		if err != nil {
			return "", ""
		}
		data = make([]byte, inspect_bytes)
		n, _ := io.ReadFull(file, data)
		data = data[:n]
		file.Close()
	}
	if len(data) > inspect_bytes {
		data = data[:inspect_bytes]
	}
	if len(data) == 0 {
		return "", ""
	}
	guessed := ""
	if mimetype := C.gowhatsapp_gio_guess(unsafe.Pointer(&data[0]), C.gsize(len(data))); mimetype != nil {
		guessed = mime_base(C.GoString(mimetype))
		C.g_free(C.gpointer(mimetype))
	}
	if guessed == "" || is_generic(guessed) || guessed == "text/plain" {
		// nothing GIO is sure of, or only that it is some data or text, as on Windows, where it looks at no
		// contents: a program still shows by its first bytes, as tdlib-purple tells it too
		if program := program_by_start(data); program != "" {
			return program, ""
		}
	}
	return guessed, ""
}

// type_is_a tells whether the type is the other, or a kind of it (as a Word document is a ZIP
// archive, and CSV plain text), as GIO has it; known is false where GIO cannot tell
func type_is_a(mimetype string, supertype string) (is bool, known bool) {
	gio_once.Do(func() { C.gowhatsapp_gio_init() })
	if mimetype == "" || supertype == "" {
		return false, false
	}
	cmimetype, csupertype := C.CString(mimetype), C.CString(supertype)
	defer C.free(unsafe.Pointer(cmimetype))
	defer C.free(unsafe.Pointer(csupertype))
	switch C.gowhatsapp_gio_is_a(cmimetype, csupertype) {
	case 1:
		return true, true
	case 0:
		return false, true
	}
	return false, false
}

// program_by_start tells a program, or a script, by its first bytes alone; empty if it is none
func program_by_start(data []byte) string {
	switch {
	case bytes.HasPrefix(data, []byte("MZ")):
		return "application/x-msdownload"
	case bytes.HasPrefix(data, []byte("\x7fELF")):
		return "application/x-executable"
	case bytes.HasPrefix(data, []byte{0xfe, 0xed, 0xfa, 0xce}), bytes.HasPrefix(data, []byte{0xfe, 0xed, 0xfa, 0xcf}),
		bytes.HasPrefix(data, []byte{0xce, 0xfa, 0xed, 0xfe}), bytes.HasPrefix(data, []byte{0xcf, 0xfa, 0xed, 0xfe}):
		return "application/x-mach-binary"
	case bytes.HasPrefix(data, []byte("#!")):
		return "application/x-shellscript"
	}
	return ""
}
