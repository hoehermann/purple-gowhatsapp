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

// An edit's new HTML, its words compared with the earlier HTML's: those added and removed marked in colours
char *gowhatsapp_mark_changes(const char *previous_html, const char *html, const char *removed_color, const char *added_color);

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

// Writes the line of a message's reactions under it anew; see show_reactions in reactions.go for the text
void gowhatsapp_pidgin_show_reactions(PurpleConversation *conv, const char *id, const char *text);

// A message deleted for everyone: struck out where it stands if kept, else taken out
void gowhatsapp_pidgin_delete_message(PurpleConversation *conv, const char *id, gboolean keep);

// ...wiped from the logs, but kept: its text replaced by "(deleted)", as a tab filled from the logs shows it
void gowhatsapp_pidgin_blank_message(PurpleConversation *conv, const char *id);

// The ID of the message being edited in the conversation's input field, if any, ending the edit
char *gowhatsapp_pidgin_take_edit(PurpleConversation *conv);

/*
 * Get Info in Pidgin: the window of information about a person or group, opened at its first tab,
 * which asks WhatsApp; FALSE where there is no such window (not Pidgin), Pidgin's own then shown.
 */
gboolean gowhatsapp_pidgin_open_info(PurpleAccount *account, const char *name);
// What WhatsApp told, in HTML, into that tab, if open and asking; dropped if closed since: FALSE without the window (not Pidgin)
gboolean gowhatsapp_pidgin_info_answer(PurpleAccount *account, const char *name, const char *html);
