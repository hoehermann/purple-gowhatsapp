package main

/*
#include <gmodule.h>

typedef gchar *(*content_type_guess)(const gchar *filename, const guchar *data, gsize data_size, gboolean *result_uncertain);
typedef gchar *(*content_type_get_mime_type)(const gchar *type);

static content_type_guess guess = NULL;
static content_type_get_mime_type get_mime_type = NULL;

// GIO's, as Pidgin has it loaded with GTK: looked up, as Pidgin's own functions are, not linked against
static void gowhatsapp_gio_init(void) {
    GModule *self = g_module_open(NULL, 0);
    if (self != NULL) {
        g_module_symbol(self, "g_content_type_guess", (gpointer *)&guess);
        g_module_symbol(self, "g_content_type_get_mime_type", (gpointer *)&get_mime_type);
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
*/
import "C"

import (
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
	mimetype := C.gowhatsapp_gio_guess(unsafe.Pointer(&data[0]), C.gsize(len(data)))
	if mimetype == nil {
		return "", ""
	}
	defer C.g_free(C.gpointer(mimetype))
	return mime_base(C.GoString(mimetype)), ""
}
