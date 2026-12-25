#include "gowhatsapp.h"
#include "constants.h"
#include "libwhatsmeow.h"

/*
 * An account deleted by the user (Pidgin's "Delete" in the list of accounts, which asks first):
 * told on "account-removed", while the account is still there. libpurple then closes the
 * account's conversations and frees the account. Its conversations are kept open instead, with
 * their history, and told; the account is logged out of WhatsApp, so that the phone lists the
 * device no more; and the user is offered to delete what is kept of the account here, nothing
 * deleted unasked: its logs, the pictures, videos and voice messages of its chats, and their
 * other files.
 */

static char *account_name(PurpleAccount *account) {
    const char *username = purple_account_get_username(account);
    const char *alias = purple_account_get_alias(account);
    if (alias != NULL && *alias != '\0' && !purple_strequal(alias, username)) {
        return g_strdup_printf("%s (%s)", alias, username);
    }
    return g_strdup(username);
}

/*
 * Kept open, told so. libpurple closes the conversations of an account deleted, and Pidgin's
 * conversation window does not take one with no account (gray_stuff_out() checks its privacy):
 * they are given a stand-in, an account of the same name, never added to purple's accounts, never
 * connected, as an offline account's are. Their logs are closed first, as a log keeps the account,
 * which is freed; the notice is the last line of their old logs, nothing being logged after it
 * unless the user turns that on again. A stand-in is destroyed with the
 * last of its conversations.
 */
static GList *standins = NULL;

static PurpleAccount *new_standin(PurpleAccount *account) {
    // not found among purple's accounts, which the deleted one has left: made anew
    PurpleAccount *standin = purple_account_new(purple_account_get_username(account), purple_account_get_protocol_id(account));
    purple_account_set_alias(standin, purple_account_get_alias(account));
    standins = g_list_prepend(standins, standin);
    return standin;
}

static void keep_conversations(PurpleAccount *account, const char *name) {
    // what still waits to be logged goes first, while the logs and the account are there
    gowhatsapp_media_forget_account(account);
    char *escaped = g_markup_escape_text(name, -1);
    char *notice = g_strdup_printf("Your account %s was removed from Pidgin: no more messages come here. This conversation stays open until you close it.", escaped);
    PurpleAccount *standin = NULL;
    for (GList *c = purple_get_conversations(); c != NULL; c = c->next) {
        PurpleConversation *conv = c->data;
        if (purple_conversation_get_account(conv) != account) {
            continue;
        }
        purple_conversation_write(conv, NULL, notice, PURPLE_MESSAGE_SYSTEM | PURPLE_MESSAGE_NO_LINKIFY, time(NULL));
        g_list_foreach(conv->logs, (GFunc)purple_log_free, NULL);
        g_list_free(conv->logs);
        conv->logs = NULL;
        purple_conversation_set_logging(conv, FALSE);
        if (standin == NULL) {
            standin = new_standin(account);
        }
        /*
         * purple finds conversations by account and name, and does not note a change of account: found
         * as the removed account's, this one would still be when it is closed and freed, should a new
         * account be put at the same address. A change of name is noted: under one never asked for
         * while it changes hands, then its own again.
         */
        char *conv_name = g_strdup(purple_conversation_get_name(conv));
        char *title = g_strdup(purple_conversation_get_title(conv));
        char *unused_name = g_strdup_printf("removed account's %p", conv);
        purple_conversation_set_name(conv, unused_name);
        purple_conversation_set_account(conv, standin);
        purple_conversation_set_name(conv, conv_name);
        purple_conversation_set_title(conv, title);
        g_free(unused_name);
        g_free(title);
        g_free(conv_name);
    }
    g_free(notice);
    g_free(escaped);
}

static guint destroy_source = 0;

static gboolean destroy_unused_standins(gpointer data) {
    destroy_source = 0;
    for (GList *s = standins; s != NULL;) {
        GList *next = s->next;
        gboolean used = FALSE;
        for (GList *c = purple_get_conversations(); c != NULL && !used; c = c->next) {
            used = purple_conversation_get_account(c->data) == s->data;
        }
        if (!used) {
            purple_account_destroy(s->data);
            standins = g_list_delete_link(standins, s);
        }
        s = next;
    }
    return FALSE;
}

// a stand-in's conversation closed: the stand-in destroyed once that conversation is gone
static void deleting_conversation(PurpleConversation *conv, gpointer data) {
    if (destroy_source == 0 && g_list_find(standins, purple_conversation_get_account(conv)) != NULL) {
        destroy_source = g_idle_add(destroy_unused_standins, NULL);
    }
}

static void show_done(const char *title, char *text) {
    if (text != NULL && *text != '\0') {
        purple_notify_info(NULL, "WhatsApp account removed", title, text);
    }
    free(text); // from Go's C.CString
}

static void wipe_chosen(gpointer data, PurpleRequestFields *fields) {
    int token = GPOINTER_TO_INT(data);
    show_done("Local data deleted", gowhatsapp_go_wipe_account(token,
        purple_request_fields_get_bool(fields, "logs"),
        purple_request_fields_get_bool(fields, "media"),
        purple_request_fields_get_bool(fields, "documents")));
}

static void wipe_declined(gpointer data, PurpleRequestFields *fields) {
    free(gowhatsapp_go_wipe_account(GPOINTER_TO_INT(data), FALSE, FALSE, FALSE));
}

/*
 * A size as purple_str_size_to_units() writes it, whose size_t holds less than 4 GB in a 32-bit
 * build, as on Windows; GLib's own for such came with 2.30, and we keep to 2.24.
 */
static char *size_text(long long bytes) {
    static const char *const units[] = {"bytes", "KiB", "MiB", "GiB", "TiB"};
    double size = bytes;
    guint unit = 0;
    while (size >= 1024 && unit + 1 < G_N_ELEMENTS(units)) {
        size /= 1024;
        unit++;
    }
    return g_strdup_printf(unit == 0 ? "%.0f %s" : "%.2f %s", size, units[unit]);
}

static void add_choice(PurpleRequestFieldGroup *group, const char *id, const char *what, int count, long long bytes) {
    char *size = size_text(bytes);
    char *label = count > 0 ? g_strdup_printf("%s: %d, %s", what, count, size) :
        g_strdup_printf(count < 0 ? "%s: not offered, as another account's logs, which may show them, could not be read" : "%s: none", what);
    PurpleRequestField *field = purple_request_field_bool_new(id, label, FALSE);
    purple_request_field_set_visible(field, TRUE);
    purple_request_field_group_add_field(group, field);
    g_free(label);
    g_free(size);
}

static void account_removed(PurpleAccount *account, gpointer data) {
    if (!purple_strequal(purple_account_get_protocol_id(account), GOWHATSAPP_PRPL_ID)) {
        return;
    }
    char *name = account_name(account);
    keep_conversations(account, name);
    // the folder of the account's logs: of its chats' folders, and the system log's
    char *chat_logs = purple_log_get_log_dir(PURPLE_LOG_IM, "-", account);
    char *logs = chat_logs != NULL ? g_path_get_dirname(chat_logs) : g_strdup("");
    char *all_logs = g_path_get_dirname(logs); // all accounts' of the protocol, for the files they share
    int log_count = 0, stored = 0, media_count = 0, document_count = 0;
    long long log_bytes = 0, media_bytes = 0, document_bytes = 0;
    // as login takes them
    const char *credentials = purple_account_get_string(account, GOWHATSAPP_CREDENTIALS_KEY, NULL);
    if (credentials == NULL) {
        credentials = purple_account_get_password(account);
    }
    int token = gowhatsapp_go_account_removed(
        (char *)purple_user_dir(), // cgo does not support const
        (char *)purple_account_get_username(account),
        (char *)credentials,
        (char *)purple_account_get_string(account, GOWHATSAPP_DATABASE_ADDRESS_OPTION, GOWHATSAPP_DATABASE_ADDRESS_DEFAULT),
        chat_logs != NULL ? logs : "", all_logs,
        &log_count, &log_bytes, &stored, &media_count, &media_bytes, &document_count, &document_bytes);
    g_free(all_logs);
    g_free(logs);
    g_free(chat_logs);
    // with no logs, there are no files known of the account's either
    if (log_count == 0 && !stored) {
        free(gowhatsapp_go_wipe_account(token, FALSE, FALSE, FALSE));
        g_free(name);
        return;
    }
    PurpleRequestFields *fields = purple_request_fields_new();
    PurpleRequestFieldGroup *group = purple_request_field_group_new(NULL);
    purple_request_fields_add_group(fields, group);
    if (log_count > 0) {
        add_choice(group, "logs", "Its message logs, and the messages and reactions stored with them", log_count, log_bytes);
    } else {
        purple_request_field_group_add_field(group, purple_request_field_bool_new("logs", "The messages and reactions stored of it; it has no logs", FALSE));
    }
    add_choice(group, "media", "Pictures, videos and voice messages of its chats", media_count, media_bytes);
    add_choice(group, "documents", "Documents and other files of its chats", document_count, document_bytes);
    char *primary = g_strdup_printf("Delete what is kept here of %s?", name);
    // the account is freed when this is answered: not given
    purple_request_fields(purple_get_core(), "WhatsApp account removed", primary,
        "Only files in the plug-in's own folder of downloads are deleted, and none that another account's logs still show. Files saved elsewhere, by the account's attachment path template, are left alone.",
        fields, "_Delete Selected", G_CALLBACK(wipe_chosen), "_Keep All", G_CALLBACK(wipe_declined),
        NULL, NULL, NULL, GINT_TO_POINTER(token));
    g_free(primary);
    g_free(name);
}

static gboolean show_logout(gpointer data) {
    show_done("Logged out", data);
    return FALSE;
}

// the logout's outcome, from Go's goroutine: shown from the main loop
void gowhatsapp_account_logout_done(char *text) {
    g_idle_add(show_logout, text);
}

static guint connect_source = 0;

/*
 * Connected once the core is up: a protocol plug-in is loaded before purple's accounts and
 * conversations are, and connecting to their signals then fails.
 */
static gboolean connect_signals(gpointer plugin) {
    connect_source = 0;
    purple_signal_connect(purple_accounts_get_handle(), "account-removed", plugin, PURPLE_CALLBACK(account_removed), NULL);
    purple_signal_connect(purple_conversations_get_handle(), "deleting-conversation", plugin, PURPLE_CALLBACK(deleting_conversation), NULL);
    return FALSE;
}

void gowhatsapp_account_removal_init(PurplePlugin *plugin) {
    if (connect_source == 0) {
        connect_source = g_idle_add(connect_signals, plugin);
    }
}

void gowhatsapp_account_removal_uninit(void) {
    if (connect_source) {
        g_source_remove(connect_source);
        connect_source = 0;
    }
    // at quit, after purple's accounts are gone: the stand-ins left as they are
    if (destroy_source) {
        g_source_remove(destroy_source);
        destroy_source = 0;
    }
}
