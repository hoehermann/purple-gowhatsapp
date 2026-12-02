#pragma once

#include <purple.h>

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

// The room the conversation's text has for a picture, or FALSE if it is not known
gboolean gowhatsapp_pidgin_picture_room(PurpleConversation *conv, int *width, int *height);

// Writes the picture in the file over the one shown with the image store's id; FALSE if there is none such or the file is no picture
gboolean gowhatsapp_pidgin_replace_picture(PurpleConversation *conv, int image_id, const char *path, const void *data, size_t size, const char *name);

// A left click on the picture shown with the image store's id calls back with data, which goes with the picture
gboolean gowhatsapp_pidgin_picture_on_click(PurpleConversation *conv, int image_id, const char *tooltip, gowhatsapp_picture_clicked_cb clicked, gpointer data, GDestroyNotify destroy);

// Inserts html right after the picture shown with the image store's id, between marks of the name given, for replacing it later
gboolean gowhatsapp_pidgin_insert_after_picture(PurpleConversation *conv, int image_id, const char *html, const char *mark_name);

// Replaces what was inserted between the marks of the name given; FALSE if there are none such
gboolean gowhatsapp_pidgin_replace_marked(PurpleConversation *conv, const char *mark_name, const char *html);

// Changes the tooltip set by gowhatsapp_pidgin_picture_on_click
void gowhatsapp_pidgin_picture_set_tooltip(PurpleConversation *conv, int image_id, const char *tooltip);
