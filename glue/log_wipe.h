#ifndef GOWHATSAPP_LOG_WIPE_H
#define GOWHATSAPP_LOG_WIPE_H

/*
 * A deleted message wiped from the logs: overwritten with blanks where it was, so that nothing in
 * a log moves, and Pidgin, writing at its end meanwhile, and anything keeping places in it, are
 * not upset. Of nothing but libpurple and the log's text. Named and shaped as tdlib-purple has it
 * (log-history.h), for a library of both.
 */

#include <purple.h>

/*
 * Overwrites a message with blanks in a log's text, as written: its own text, after its sender's
 * name, and the new text its edits' notices give, all but the markers, which are comments, and the
 * line breaks. The names of the pictures it showed are added to pictures (of char *, freed with
 * it). FALSE if it was not there.
 */
gboolean blankLoggedMessage(char *content, gsize length, const char *messageId, GPtrArray *pictures);

/*
 * ...in the conversation's HTML logs begun since then (0: all), and the one begun before, in place;
 * its pictures deleted, unless another log there still shows them. How many logs were changed.
 */
guint wipeLoggedMessage(PurpleAccount *account, PurpleConversationType type, const char *name, time_t since, const char *messageId);

#endif
