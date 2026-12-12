#include "member_mute.h"

#include <string.h>

// the members muted in a group, and those whose mentions are: their names, space-separated
#define MUTED_HERE_KEY "gowhatsapp-muted-members"
#define MENTIONS_MUTED_HERE_KEY "gowhatsapp-mentions-muted-members"
// a buddy's sounds, as Pidgin keeps them (on its contact); and its mentions muted (on the buddy)
#define MUTED_KEY "gtk-mute-sound"
#define MENTIONS_MUTED_KEY "gowhatsapp-mute-mentions"

void (*gowhatsapp_member_mute_changed)(PurpleAccount *account, const char *chat, const char *who, member_mute mute) = NULL;

static gboolean is_here(member_mute mute) {
    return mute == MEMBER_MUTED_HERE || mute == MEMBER_MENTIONS_MUTED_HERE;
}

static PurpleBlistNode *node_of(PurpleAccount *account, const char *chat, const char *who, member_mute mute) {
    if (is_here(mute)) {
        PurpleChat *found = chat != NULL ? purple_blist_find_chat(account, chat) : NULL;
        return found != NULL ? &found->node : NULL;
    }
    PurpleBuddy *buddy = who != NULL ? purple_find_buddy(account, who) : NULL;
    if (buddy == NULL) {
        return NULL;
    }
    // Pidgin reads a buddy's sounds from its contact, as it does for any of the contact's buddies
    if (mute == MEMBER_MUTED) {
        PurpleContact *contact = purple_buddy_get_contact(buddy);
        return contact != NULL ? &contact->node : &buddy->node;
    }
    return &buddy->node;
}

gboolean gowhatsapp_member_mute_possible(PurpleAccount *account, const char *chat, const char *who, member_mute mute) {
    return node_of(account, chat, who, mute) != NULL;
}

// whether the names, space-separated, have the name
static gboolean names_have(const char *names, const char *name) {
    if (names == NULL || name == NULL) {
        return FALSE;
    }
    gchar **split = g_strsplit(names, " ", -1);
    gboolean found = FALSE;
    for (gchar **n = split; *n != NULL && !found; n++) {
        found = purple_strequal(*n, name);
    }
    g_strfreev(split);
    return found;
}

gboolean gowhatsapp_member_mute_get(PurpleAccount *account, const char *chat, const char *who, member_mute mute) {
    PurpleBlistNode *node = node_of(account, chat, who, mute);
    if (node == NULL) {
        return FALSE;
    }
    switch (mute) {
    case MEMBER_MUTED:
        return purple_blist_node_get_bool(node, MUTED_KEY);
    case MEMBER_MENTIONS_MUTED:
        return purple_blist_node_get_bool(node, MENTIONS_MUTED_KEY);
    case MEMBER_MUTED_HERE:
        return names_have(purple_blist_node_get_string(node, MUTED_HERE_KEY), who);
    case MEMBER_MENTIONS_MUTED_HERE:
        return names_have(purple_blist_node_get_string(node, MENTIONS_MUTED_HERE_KEY), who);
    }
    return FALSE;
}

void gowhatsapp_member_mute_set(PurpleAccount *account, const char *chat, const char *who, member_mute mute, gboolean on) {
    PurpleBlistNode *node = node_of(account, chat, who, mute);
    if (node == NULL || who == NULL || gowhatsapp_member_mute_get(account, chat, who, mute) == on) {
        return;
    }
    if (mute == MEMBER_MUTED || mute == MEMBER_MENTIONS_MUTED) {
        purple_blist_node_set_bool(node, mute == MEMBER_MUTED ? MUTED_KEY : MENTIONS_MUTED_KEY, on);
    } else {
        const char *key = mute == MEMBER_MUTED_HERE ? MUTED_HERE_KEY : MENTIONS_MUTED_HERE_KEY;
        const char *names = purple_blist_node_get_string(node, key);
        GString *kept = g_string_new(NULL);
        if (names != NULL) {
            gchar **split = g_strsplit(names, " ", -1);
            for (gchar **n = split; *n != NULL; n++) {
                if (**n != '\0' && !purple_strequal(*n, who)) {
                    g_string_append_printf(kept, "%s%s", kept->len > 0 ? " " : "", *n);
                }
            }
            g_strfreev(split);
        }
        if (on) {
            g_string_append_printf(kept, "%s%s", kept->len > 0 ? " " : "", who);
        }
        if (kept->len > 0) {
            purple_blist_node_set_string(node, key, kept->str);
        } else {
            purple_blist_node_remove_setting(node, key);
        }
        g_string_free(kept, TRUE);
    }
    if (gowhatsapp_member_mute_changed != NULL) {
        gowhatsapp_member_mute_changed(account, chat, who, mute);
    }
}

gboolean gowhatsapp_member_muted(PurpleAccount *account, const char *chat, const char *who) {
    return gowhatsapp_member_mute_get(account, chat, who, MEMBER_MUTED) ||
           gowhatsapp_member_mute_get(account, chat, who, MEMBER_MUTED_HERE);
}

gboolean gowhatsapp_member_mentions_muted(PurpleAccount *account, const char *chat, const char *who) {
    return gowhatsapp_member_mute_get(account, chat, who, MEMBER_MENTIONS_MUTED) ||
           gowhatsapp_member_mute_get(account, chat, who, MEMBER_MENTIONS_MUTED_HERE);
}
