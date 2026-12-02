#pragma once

#include <purple.h>

struct _GdkPixbuf; // GdkPixbuf, without needing its headers here

/*
 * What only Pidgin's conversation window can do: write a picture over the stand-in shown for it,
 * act on clicks on such pictures, and handle links of this plug-in's own.
 * Pidgin's and GTK's functions are looked up at run time, not linked against,
 * so Finch, Spectrum, BitlBee and others can still load the plug-in.
 * Without Pidgin (or built without its headers), all of this reports itself unavailable.
 */

#define GOWHATSAPP_MEDIA_LINK_SCHEME "whatsmeow://"

typedef void (*gowhatsapp_link_clicked_cb)(const char *url);
typedef void (*gowhatsapp_picture_clicked_cb)(gpointer data);

// Looks Pidgin up and registers the link scheme. TRUE if Pidgin's window is there to use.
gboolean gowhatsapp_pidgin_ui_init(gowhatsapp_link_clicked_cb link_clicked);
void gowhatsapp_pidgin_ui_uninit(void);
gboolean gowhatsapp_pidgin_ui_available(void);

// Pictures are shown no taller than so many lines of the conversation's text, nor wider than it
#define GOWHATSAPP_PICTURE_LINES 23
#define GOWHATSAPP_DEFAULT_LINE_HEIGHT 16 // where the conversation's font is not known yet
// where the conversation's width is not known yet, pictures are no wider than so many times the height they may have
#define GOWHATSAPP_PICTURE_UNMEASURED_WIDTH 3
// a picture to be shrunk more than so many times, which its file says it is, is not decoded at all:
// gdk-pixbuf decodes all but JPEG in full before shrinking it
#define GOWHATSAPP_PICTURE_SHRINK_MAX 17
// nor one of more pixels than this, however big the conversation is: what a camera makes is fewer
#define GOWHATSAPP_PICTURE_PIXELS_MAX (64 * 1000 * 1000)

// The biggest a picture is shown in this conversation
void gowhatsapp_pidgin_picture_limits(PurpleConversation *conv, int *width, int *height);

// Shrinks a size to fit the limits, keeping its shape; one within them is left as it is
void gowhatsapp_fit_size(int *width, int *height, int max_width, int max_height);

// Writes the picture in the file, in the size it is shown in, over the one shown with the image store's id; FALSE if there is none such or the file is no picture
gboolean gowhatsapp_pidgin_replace_picture(PurpleConversation *conv, int image_id, const char *path, const char *name);

// The same for a picture decoded already, shrunk to the limits
gboolean gowhatsapp_pidgin_replace_picture_pixbuf(PurpleConversation *conv, int image_id, struct _GdkPixbuf *pixbuf, const char *name);

// A left click on the picture shown with the image store's id calls back with data, which goes with the picture, or is destroyed at once if there is none
gboolean gowhatsapp_pidgin_picture_on_click(PurpleConversation *conv, int image_id, const char *tooltip, gowhatsapp_picture_clicked_cb clicked, gpointer data, GDestroyNotify destroy);

// Inserts html after the picture shown with the image store's id and so many lines below it, between marks of the name given, for replacing it later
gboolean gowhatsapp_pidgin_insert_after_picture(PurpleConversation *conv, int image_id, int lines, const char *html, const char *mark_name);

// Inserts html right after what was inserted between the marks of the first name, between marks of the second
gboolean gowhatsapp_pidgin_insert_after_marked(PurpleConversation *conv, const char *after_mark_name, const char *html, const char *mark_name);


// Changes the tooltip set by gowhatsapp_pidgin_picture_on_click
void gowhatsapp_pidgin_picture_set_tooltip(PurpleConversation *conv, int image_id, const char *tooltip);
