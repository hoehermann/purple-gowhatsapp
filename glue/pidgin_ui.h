#pragma once

#include <purple.h>

struct _GdkPixbuf; // GdkPixbuf, without needing its headers here
struct _GdkPixbufAnimation;

/*
 * What only Pidgin's conversation window can do: write a picture over the stand-in shown for it,
 * act on clicks on such pictures, and handle links of this plug-in's own.
 * Pidgin's and GTK's functions are looked up at run time, not linked against,
 * so Finch, Spectrum, BitlBee and others can still load the plug-in.
 * Without Pidgin (or built without its headers), all of this reports itself unavailable.
 */

#define GOWHATSAPP_MEDIA_LINK_SCHEME "whatsmeow://"

typedef void (*gowhatsapp_link_clicked_cb)(const char *url);
// what is asked of a picture: each is done with the medium's own file, fetched first if need be
typedef enum {
    GOWHATSAPP_PICTURE_OPEN, // clicked, or "Open File" picked from its menu
    GOWHATSAPP_PICTURE_SAVE, // "Save File..."
    GOWHATSAPP_PICTURE_COPY, // "Copy File"
    GOWHATSAPP_PICTURE_DRAG, // dragged out: gowhatsapp_pidgin_drag_file gives the file
} gowhatsapp_picture_action;
typedef void (*gowhatsapp_picture_cb)(gpointer data, gowhatsapp_picture_action action);

// Looks Pidgin up and registers the link scheme. TRUE if Pidgin's window is there to use.
gboolean gowhatsapp_pidgin_ui_init(gowhatsapp_link_clicked_cb link_clicked);
void gowhatsapp_pidgin_ui_uninit(void);
gboolean gowhatsapp_pidgin_ui_available(void);

// Pictures are shown no taller than so many lines of the conversation's text, nor wider than it
#define GOWHATSAPP_PICTURE_LINES 23
#define GOWHATSAPP_DEFAULT_LINE_HEIGHT 16 // where the conversation's font is not known yet
// where the conversation's width is not known yet, pictures are no wider than so many times the height they may have
#define GOWHATSAPP_PICTURE_UNMEASURED_WIDTH 3
// a picture more than so many times as big, either way, as the biggest the font allows (as many lines
// tall, three times as wide), which its file says it is, is not decoded at all, however big the window:
// gdk-pixbuf decodes all but JPEG in full before shrinking it
#define GOWHATSAPP_PICTURE_SHRINK_MAX 17
// a picture's file is given to its loader so much at a time, an animation's frames counted after each
#define GOWHATSAPP_PICTURE_CHUNK (64 * 1024)
// an animation (GIF or WebP, as gdk-pixbuf has them) is shown only from a file no bigger than this
// (WhatsApp's own stickers are no bigger than 500 kB), and with no more frames than this
#define GOWHATSAPP_ANIMATION_BYTES_MAX (1024 * 1024)
#define GOWHATSAPP_ANIMATION_FRAMES_MAX 1009

// The biggest a picture is shown in this conversation
void gowhatsapp_pidgin_picture_limits(PurpleConversation *conv, int *width, int *height);

// Shrinks a size to fit the limits, keeping its shape; one within them is left as it is
void gowhatsapp_fit_size(int *width, int *height, int max_width, int max_height);

// Decodes the picture in the file with the loader of the type given only, in the size it is shown in (shrink) or its own; FALSE if it is no such picture, or too big
gboolean gowhatsapp_pidgin_load_picture(PurpleConversation *conv, const char *path, const char *mimetype, gboolean shrink, struct _GdkPixbuf **still, struct _GdkPixbufAnimation **animation);

// Writes a picture decoded here, and its animation if any, over the one shown with the image store's id; FALSE if there is none such
gboolean gowhatsapp_pidgin_show_picture(PurpleConversation *conv, int image_id, struct _GdkPixbuf *still, struct _GdkPixbufAnimation *animation, const char *name);

// What is asked of the picture shown with the image store's id calls back with data, a string naming the picture, which goes with it, or is destroyed at once if there is none
gboolean gowhatsapp_pidgin_picture_actions(PurpleConversation *conv, int image_id, const char *tooltip, gowhatsapp_picture_cb act, gpointer data, GDestroyNotify destroy);

// A medium's file, as asked for: saved where the user picks, put on the clipboard, or given to the drag under way (NULL if it cannot be had)
void gowhatsapp_pidgin_save_file(const char *path, const char *name);
void gowhatsapp_pidgin_copy_file(const char *path, const char *mimetype);
void gowhatsapp_pidgin_drag_file(const char *key, const char *path, const char *mimetype);

// Marks a message just shown, from its picture (by the image store's id) or else its first link to the end, for writing it again
gboolean gowhatsapp_pidgin_mark_message(PurpleConversation *conv, int image_id, const char *first_url, const char *mark_name);

// Writes the message marked again, as the html says
gboolean gowhatsapp_pidgin_replace_message(PurpleConversation *conv, const char *mark_name, const char *html);

// Changes the tooltip set by gowhatsapp_pidgin_picture_on_click
void gowhatsapp_pidgin_picture_set_tooltip(PurpleConversation *conv, int image_id, const char *tooltip);
