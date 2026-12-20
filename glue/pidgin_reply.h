#pragma once

#include <purple.h>

/*
 * Replying to a message in Pidgin's conversation window, kept free of anything WhatsApp's, to
 * move into the Pidgin-UI library tdlib-purple shares: the per-message menu's "Reply" puts a bar
 * over the input field ("Replying to <sender>: <text>"), which Escape or its ✕ takes away; the
 * next message sent from that conversation answers the message, and the bar goes.
 * The message's ID is kept with the PurpleConversation as "pidgin-ui-reply-to", a string.
 * Pidgin's and GTK's functions are looked up at run time; without Pidgin all of this does nothing.
 */

// With the input field (a GtkWidget), while a message is edited in it: its Escape comes first
#define PIDGIN_UI_ENTRY_EDIT_KEY "pidgin-ui-entry-edit"

// What the plug-in does first when a reply is picked: give up an edit in the input field
typedef void (*pidgin_ui_reply_hook)(PurpleConversation *conv);

// The plug-in (its handle for libpurple's signals), and what it does first when a reply is picked, if anything
void pidgin_ui_reply_init(void *plugin, pidgin_ui_reply_hook before);
void pidgin_ui_reply_uninit(void);

// Adds "Reply" to a message's menu (a GtkMenu), for the message with this ID, its sender and text
void pidgin_ui_reply_menu_item(PurpleConversation *conv, void *menu, const char *id, const char *sender, const char *text);

// Puts the bar over the conversation's input field, replacing any earlier one
void pidgin_ui_reply_set(PurpleConversation *conv, const char *id, const char *sender, const char *text);

// The ID of the message the next one sent answers, if any, taking the bar away; the caller frees it
char *pidgin_ui_reply_take(PurpleConversation *conv);

// Takes the bar away, the reply given up
void pidgin_ui_reply_clear(PurpleConversation *conv);
