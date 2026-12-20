#pragma once

#include <purple.h>

/*
 * What only Pidgin's conversation window can do with edits: write an edited message over its
 * earlier version, and edit a message of ours in the conversation's input field.
 * Pidgin's and GTK's functions are looked up at run time, not linked against, so Finch, Spectrum,
 * BitlBee and others can still load the plug-in.
 * Without Pidgin (or built without its headers), all of this does nothing.
 */

// Looks Pidgin up, and follows what its conversation window writes once it can
void gowhatsapp_pidgin_edit_init(PurplePlugin *plugin);
void gowhatsapp_pidgin_edit_uninit(void);

// The message with this ID is being written into a conversation, which marks where it is; NULL once it is written
void gowhatsapp_pidgin_writing_message(const char *id);

// The next message written into a conversation, libpurple's echo of one sent, has this ID (none if NULL)
void gowhatsapp_pidgin_echo_message(const char *id);

// What is written into a conversation meanwhile goes to its log only
void gowhatsapp_pidgin_log_only(gboolean log_only);

// Writes the message's new text over its earlier version, the changes marked; FALSE if the conversation does not show it
gboolean gowhatsapp_pidgin_write_edit(PurpleConversation *conv, const char *id, const char *html);

// The ID of the message being edited in the conversation's input field, if any, ending the edit
char *gowhatsapp_pidgin_take_edit(PurpleConversation *conv);

// How long, in seconds, a message sent from the conversation's input field is to stay, if it is to
// disappear: 0 for the account's own setting
guint gowhatsapp_pidgin_take_expiration(PurpleConversation *conv);
