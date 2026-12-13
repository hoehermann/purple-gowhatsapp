#pragma once

#include <purple.h>

/*
 * Pidgin's "Invite" for a group (prpl chat_invite): who is meant by what was typed is looked up by
 * name or number (invite.go), and asked for if several (invitee_chooser.h); those chosen are added.
 */
void gowhatsapp_chat_invite(PurpleConnection *pc, int id, const char *message, const char *who);

// from Go's background, those found: handed to purple's main loop; all three freed here
void gowhatsapp_invitees_found(PurpleAccount *account, char *chat, char *typed, char *found, int loose);
