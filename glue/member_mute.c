#include "member_mute.h"
#include "libwhatsmeow.h"

#include <stdlib.h>
#include <string.h>

// the members muted in a group, and those whose mentions are: their names, space-separated
#define MUTED_HERE_KEY "gowhatsapp-muted-members"
#define MENTIONS_MUTED_HERE_KEY "gowhatsapp-mentions-muted-members"
// a buddy's sounds, as Pidgin keeps them (on its contact); and its mentions muted (on the buddy)
#define MUTED_KEY "gtk-mute-sound"
#define MENTIONS_MUTED_KEY "gowhatsapp-mute-mentions"

void (*gowhatsapp_member_mute_changed)(PurpleAccount *account, const char *chat, const char *who, member_mute mute) = NULL;

// a member as kept: by phone number, if known for a hidden member (freed by the caller)
static gchar *member_id(PurpleAccount *account, const char *who) {
    char *id = gowhatsapp_go_member_id(account, (char *)who);
    gchar *kept = g_strdup(id);
    free(id);
    return kept;
}

static gboolean is_here(member_mute mute) {
    return mute == MEMBER_MUTED_HERE || mute == MEMBER_MENTIONS_MUTED_HERE;
}

PurpleBuddy *gowhatsapp_member_buddy(PurpleAccount *account, const char *who) {
    PurpleBuddy *buddy = who != NULL ? purple_find_buddy(account, who) : NULL;
    if (buddy == NULL && who != NULL) {
        gchar *id = member_id(account, who);
        buddy = purple_find_buddy(account, id);
        g_free(id);
    }
    return buddy;
}

static PurpleBlistNode *node_of(PurpleAccount *account, const char *chat, const char *who, member_mute mute) {
    if (is_here(mute)) {
        PurpleChat *found = chat != NULL ? purple_blist_find_chat(account, chat) : NULL;
        return found != NULL ? &found->node : NULL;
    }
    PurpleBuddy *buddy = gowhatsapp_member_buddy(account, who);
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

// whether the names, space-separated, have the member, as kept (the id, by number if known)
static gboolean names_have(PurpleAccount *account, const char *names, const char *id) {
    if (names == NULL || id == NULL) {
        return FALSE;
    }
    gchar **split = g_strsplit(names, " ", -1);
    gboolean found = FALSE;
    for (gchar **n = split; *n != NULL && !found; n++) {
        if (**n != '\0') {
            gchar *kept = member_id(account, *n);
            found = purple_strequal(kept, id);
            g_free(kept);
        }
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
    case MEMBER_MENTIONS_MUTED_HERE: {
        gchar *id = member_id(account, who);
        gboolean found = names_have(account, purple_blist_node_get_string(node, mute == MEMBER_MUTED_HERE ? MUTED_HERE_KEY : MENTIONS_MUTED_HERE_KEY), id);
        g_free(id);
        return found;
    }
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
        gchar *id = member_id(account, who);
        GString *kept = g_string_new(NULL);
        if (names != NULL) {
            // each kept by number, once known, so a hidden member muted before is found again
            gchar **split = g_strsplit(names, " ", -1);
            for (gchar **n = split; *n != NULL; n++) {
                gchar *other = **n != '\0' ? member_id(account, *n) : NULL;
                if (other != NULL && !purple_strequal(other, id)) {
                    g_string_append_printf(kept, "%s%s", kept->len > 0 ? " " : "", other);
                }
                g_free(other);
            }
            g_strfreev(split);
        }
        if (on) {
            g_string_append_printf(kept, "%s%s", kept->len > 0 ? " " : "", id);
        }
        g_free(id);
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
