#pragma once

#include <purple.h>

/*
 * Whom to add to a group, of those found by what was typed into Pidgin's "Invite" dialog, as
 * tdlib-purple asks too (no protocol in it, for a library both may share): none found, refused
 * with the protocol's own reason, saying what it finds people by; one, chosen at once; several,
 * asked in Pidgin's list (without Pidgin, refused). destroy is called with data in each case.
 */
typedef struct {
    const char *label;
    const char *details; // what tells apart those named alike, NULL if nothing
} invitee;

typedef void (*invitees_chosen_func)(GArray *indices, gpointer data);
typedef void (*invitees_refused_func)(const char *reason, gpointer data);

void choose_invitees(PurpleAccount *account, const char *group, const char *typed, const invitee *found, guint count, gboolean loose,
                     const char *none_found, invitees_chosen_func chosen, invitees_refused_func refused, gpointer data, GDestroyNotify destroy);
