#pragma once

#include <purple.h>

/*
 * What only Pidgin's conversation window can do with edits: write an edited message over its
 * earlier version, and edit a message of ours in the conversation's input field.
 * Pidgin's and GTK's functions are looked up at run time, not linked against, so Finch, Spectrum,
 * BitlBee and others can still load the plug-in.
 * Without Pidgin (or built without its headers), all of this does nothing.
 */

// The comment after a message logged, saying which message it is: <!--gowhatsapp-message ID-->
#define GOWHATSAPP_LOG_MARKER_START "<!--gowhatsapp-message "
#define GOWHATSAPP_LOG_MARKER_END "-->"
// an edit's notice in the log: the new text after this, the edited message's ID in a comment after it
#define GOWHATSAPP_TEXT_MARKER "<!--gowhatsapp-text-->"
#define GOWHATSAPP_EDIT_MARKER_START "<!--gowhatsapp-edit "
// where a chat was cleared or deleted on another device: the logs before it are not filled in
#define GOWHATSAPP_CLEARED_MARKER "<!--gowhatsapp-cleared-->"

// Looks Pidgin up, and follows what its conversation window writes once it can
void gowhatsapp_pidgin_edit_init(PurplePlugin *plugin);
void gowhatsapp_pidgin_edit_uninit(void);
struct gowhatsapp_message;
// A message of the phone's history, written to a log of its own; with no ID, the answer's end
void gowhatsapp_pidgin_history_logged(struct gowhatsapp_message *gwamsg);
// Whether conversations are filled from their logs, and scrolled back into the phone's history
gboolean gowhatsapp_pidgin_history_available(void);
// Forgets the answers of the phone an account was getting, as its connection closes
void gowhatsapp_pidgin_history_forget(PurpleAccount *account);
// The conversation emptied, filled anew from its logs after the notice that it was cleared
void gowhatsapp_pidgin_history_cleared(PurpleConversation *conv);

// The message with this ID is being written into a conversation, which marks where it is; NULL once it is written
void gowhatsapp_pidgin_writing_message(const char *id);

// The next message written into a conversation, libpurple's echo of one sent, has this ID (none if NULL)
void gowhatsapp_pidgin_echo_message(const char *id);

// What is written into a conversation meanwhile goes to its log only
void gowhatsapp_pidgin_log_only(gboolean log_only);

// Writes the message's new text over its earlier version, the changes marked; FALSE if the conversation does not show it
gboolean gowhatsapp_pidgin_write_edit(PurpleConversation *conv, const char *id, const char *html);

// Writes the line of a message's reactions under it anew; see show_reactions in reactions.go for the text
void gowhatsapp_pidgin_show_reactions(PurpleConversation *conv, const char *id, const char *text);

// A message deleted for everyone: struck out where it stands if kept, else taken out
void gowhatsapp_pidgin_delete_message(PurpleConversation *conv, const char *id, gboolean keep);

// The ID of the message being edited in the conversation's input field, if any, ending the edit
char *gowhatsapp_pidgin_take_edit(PurpleConversation *conv);
