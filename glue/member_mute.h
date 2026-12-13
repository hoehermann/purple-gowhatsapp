#pragma once

#include <purple.h>

/*
 * A group's member muted: no sound and no alert of the tray for the member's messages, shown all
 * the same; or only the member's mentions of the user muted, taken then as plain messages. Either
 * everywhere, kept on the member's buddy, and offered only for a buddy (muted everywhere is the
 * buddy's sounds off, as Pidgin's own switch for the buddy's conversation has them); or in one
 * group, kept on the group's chat in the buddy list.
 */
typedef enum {
    MEMBER_MUTED,               // everywhere: the buddy's messages
    MEMBER_MUTED_HERE,          // in this group: the member's messages
    MEMBER_MENTIONS_MUTED,      // everywhere: the buddy's mentions of the user
    MEMBER_MENTIONS_MUTED_HERE, // in this group: the member's mentions of the user
} member_mute;

// whether the setting can be kept: the member a buddy, or the group in the buddy list
gboolean gowhatsapp_member_mute_possible(PurpleAccount *account, const char *chat, const char *who, member_mute mute);
gboolean gowhatsapp_member_mute_get(PurpleAccount *account, const char *chat, const char *who, member_mute mute);
void gowhatsapp_member_mute_set(PurpleAccount *account, const char *chat, const char *who, member_mute mute, gboolean on);

// in the group, whether the member's messages, or mentions, are muted, everywhere or there
// the member's buddy, if any: by the id given, or by phone number for a hidden member
PurpleBuddy *gowhatsapp_member_buddy(PurpleAccount *account, const char *who);
gboolean gowhatsapp_member_muted(PurpleAccount *account, const char *chat, const char *who);
gboolean gowhatsapp_member_mentions_muted(PurpleAccount *account, const char *chat, const char *who);

// told of each setting changed, for the user interface to show it
extern void (*gowhatsapp_member_mute_changed)(PurpleAccount *account, const char *chat, const char *who, member_mute mute);
