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

// The ID of the message being edited in the conversation's input field, if any, ending the edit
char *gowhatsapp_pidgin_take_edit(PurpleConversation *conv);

/*
 * Asks to pick from the labels, several to be ticked, in a dialog of Pidgin's whose list is
 * searched by typing; each label's details, if any (details or an item of it NULL for none), are
 * shown under it, in grey, and searched too; each account's protocol icon, if any, before it; then calls chosen with the indices picked, if any, and destroy with data.
 * FALSE, without Pidgin's window, and nothing asked.
 */
typedef void (*gowhatsapp_chosen_func)(GArray *indices, gpointer data);
gboolean gowhatsapp_pidgin_choose_from_list(const char *title, const char *prompt, const char *const *labels, const char *const *details, PurpleAccount *const *accounts, guint count, gowhatsapp_chosen_func chosen, gpointer data, GDestroyNotify destroy);

/*
 * Asks to pick one of the labels, as gowhatsapp_pidgin_choose_from_list does, with no ticks: Enter
 * takes the first one found by the search, Up and Down in the search's field move in the list.
 * The details are searched, not shown; each row's tooltip, if any, is its markup in tooltips.
 * What is found comes best first: the label starting with what is searched, then a word of it.
 * typed, if any, is in the field at first, selected, to be changed.
 * With typed_format, a button "As Typed" (and Ctrl+Enter in the field) takes what was typed, whatever is picked.
 * With typed_format (a "%s" in it, for the text typed, as markup), a row first says what was
 * typed, to be taken as it is. Calls chosen with the index picked, or -1 and the text typed, then
 * destroy with data. FALSE, without Pidgin's window, and nothing asked.
 */
typedef void (*gowhatsapp_chosen_one_func)(int index, const char *typed, gpointer data);
gboolean gowhatsapp_pidgin_choose_one(const char *title, const char *prompt, const char *const *labels, const char *const *details, const char *const *tooltips, guint count, const char *typed_format, const char *typed, gowhatsapp_chosen_one_func chosen, gpointer data, GDestroyNotify destroy);
