#include "invite.h"
#include "invitee_chooser.h"
#include "gowhatsapp.h"
#include "libwhatsmeow.h"

#include <stdlib.h>
#include <string.h>

typedef struct {
    PurpleAccount *account;
    char *chat;
    char *typed;
    char *found;
    gboolean loose;      // found by part of a name only
    GPtrArray *ids;      // of char *: the IDs of those offered, by index
    GArray *invitees;    // of invitee, pointing into parts
    GPtrArray *parts;    // of gchar **: each found's fields
} invite_search;

static void invite_search_free(gpointer data) {
    invite_search *search = data;
    free(search->chat);
    free(search->typed);
    free(search->found);
    if (search->ids != NULL) {
        g_ptr_array_free(search->ids, TRUE);
    }
    if (search->invitees != NULL) {
        g_array_free(search->invitees, TRUE);
    }
    if (search->parts != NULL) {
        g_ptr_array_free(search->parts, TRUE);
    }
    g_free(search);
}

static PurpleConversation *group_conversation(PurpleAccount *account, const char *chat) {
    return purple_find_conversation_with_account(PURPLE_CONV_TYPE_CHAT, chat, account);
}

static void invite_refused(const char *reason, gpointer data) {
    invite_search *search = data;
    PurpleConversation *conv = group_conversation(search->account, search->chat);
    if (conv != NULL) {
        char *text = g_strdup_printf("Cannot add user to group: %s", reason);
        char *escaped = g_markup_escape_text(text, -1);
        purple_conversation_write(conv, NULL, escaped, PURPLE_MESSAGE_SYSTEM | PURPLE_MESSAGE_NO_LOG, time(NULL));
        g_free(escaped);
        g_free(text);
    }
}

static void invite_chosen(GArray *indices, gpointer data) {
    invite_search *search = data;
    if (g_list_find(purple_accounts_get_all(), search->account) == NULL || !purple_account_is_connected(search->account)) {
        return;
    }
    GString *jids = g_string_new(NULL);
    for (guint i = 0; i < indices->len; i++) {
        int index = g_array_index(indices, int, i);
        if (index >= 0 && (guint)index < search->ids->len) {
            g_string_append_printf(jids, "%s%s", jids->len > 0 ? " " : "", (char *)g_ptr_array_index(search->ids, index));
        }
    }
    if (jids->len > 0) {
        gowhatsapp_go_add_participants(search->account, search->chat, jids->str);
    }
    g_string_free(jids, TRUE);
}

// in purple's main loop: those found, less the group's members, offered
static gboolean invitees_found_main(gpointer data) {
    invite_search *search = data;
    if (g_list_find(purple_accounts_get_all(), search->account) == NULL || !purple_account_is_connected(search->account)) {
        invite_search_free(search);
        return FALSE;
    }
    PurpleConversation *conv = group_conversation(search->account, search->chat);
    PurpleConvChat *chat = conv != NULL ? purple_conversation_get_chat_data(conv) : NULL;
    search->ids = g_ptr_array_new_with_free_func(g_free);
    search->invitees = g_array_new(FALSE, TRUE, sizeof(invitee));
    search->parts = g_ptr_array_new_with_free_func((GDestroyNotify)g_strfreev);
    // the user, and those in the group already, left out: told so if they were all found
    const char *me = purple_account_get_username(search->account);
    guint members = 0;
    gchar **entries = g_strsplit(search->found, "\x1e", -1);
    for (gchar **entry = entries; *entry != NULL && **entry != '\0'; entry++) {
        gchar **fields = g_strsplit(*entry, "\x1f", 3);
        g_ptr_array_add(search->parts, fields);
        if (fields[0] == NULL || fields[1] == NULL || purple_strequal(fields[0], me)) {
            continue;
        }
        if (chat != NULL && purple_conv_chat_find_user(chat, fields[0])) {
            members++;
        } else {
            invitee one = {fields[1], fields[2] != NULL && *fields[2] != '\0' ? fields[2] : NULL};
            g_ptr_array_add(search->ids, g_strdup(fields[0]));
            g_array_append_val(search->invitees, one);
        }
    }
    g_strfreev(entries);
    const char *group = conv != NULL ? purple_conversation_get_title(conv) : search->chat;
    choose_invitees(search->account, group, search->typed, (invitee *)search->invitees->data, search->invitees->len, search->loose,
        members > 0 && search->invitees->len == 0 ? "they are in the group already" :
        "No one found by that name: WhatsApp finds people by phone number, besides your contacts",
        invite_chosen, invite_refused, search, invite_search_free);
    return FALSE;
}

void gowhatsapp_invitees_found(PurpleAccount *account, char *chat, char *typed, char *found, int loose) {
    invite_search *search = g_new0(invite_search, 1);
    search->account = account;
    search->chat = chat;
    search->typed = typed;
    search->found = found;
    search->loose = loose != 0;
    g_idle_add(invitees_found_main, search);
}

void gowhatsapp_chat_invite(PurpleConnection *pc, int id, const char *message, const char *who) {
    PurpleConversation *conv = purple_find_chat(pc, id);
    const char *chat = conv != NULL ? purple_conversation_get_data(conv, "name") : NULL;
    if (chat == NULL || who == NULL || *who == '\0') {
        return;
    }
    gowhatsapp_go_find_invitees(purple_connection_get_account(pc), (char *)chat, (char *)who);
}
