#include "gowhatsapp.h"
#include "constants.h"
#include "libwhatsmeow.h"
#include "pidgin_edit.h"

/*
 * Forwarding a message, as tdlib-purple does: where to, asked in a list of the buddy list's
 * buddies and chats of every connected account, and the chats open, several to be ticked. To a
 * chat of this account, WhatsApp forwards it (forward.go); elsewhere, its text is sent said to be
 * forwarded from its sender, and its file after it, where the account takes files from a buddy.
 */

typedef struct {
    char *account_name;
    char *protocol_id;
    gboolean is_chat;
    char *name;
    char *label;
    char *details; // a group's members, NULL if not known
    GHashTable *components; // a chat's of the buddy list, to enter it by if closed
    gboolean may_join;      // closed when listed, and said to be joined if picked
} destination;

typedef struct {
    PurpleAccount *account;
    char *chat;
    char *id;
    GPtrArray *destinations;
} forward_request;

static void destination_free(gpointer data) {
    destination *to = data;
    g_free(to->account_name);
    g_free(to->protocol_id);
    g_free(to->name);
    g_free(to->label);
    g_free(to->details);
    if (to->components != NULL) {
        g_hash_table_destroy(to->components);
    }
    g_free(to);
}

static void forward_request_free(forward_request *request) {
    g_free(request->chat);
    g_free(request->id);
    g_ptr_array_free(request->destinations, TRUE);
    g_free(request);
}

static gboolean is_ours(PurpleAccount *account) {
    return purple_strequal(purple_account_get_protocol_id(account), GOWHATSAPP_PRPL_ID);
}

static destination *add_destination(GPtrArray *list, PurpleAccount *account, gboolean is_chat, const char *name, const char *alias) {
    if (account == NULL || !purple_account_is_connected(account) || name == NULL || *name == '\0') {
        return NULL;
    }
    for (guint i = 0; i < list->len; i++) {
        destination *to = g_ptr_array_index(list, i);
        if (to->is_chat == is_chat && purple_strequal(to->name, name) && purple_strequal(to->account_name, purple_account_get_username(account)) &&
            purple_strequal(to->protocol_id, purple_account_get_protocol_id(account))) {
            return NULL;
        }
    }
    int kind = is_chat && is_ours(account) ? gowhatsapp_go_group_kind(account, (char *)name) : 0;
    if (kind == 1) {
        // a community's own group takes no messages: its announcements group, or its groups, do
        return NULL;
    }
    destination *to = g_new0(destination, 1);
    to->account_name = g_strdup(purple_account_get_username(account));
    to->protocol_id = g_strdup(purple_account_get_protocol_id(account));
    to->is_chat = is_chat;
    to->name = g_strdup(name);
    // a community's announcements group has the community's name
    // another account's is named after, in destinations()
    to->label = g_strdup_printf("%s%s", alias != NULL && *alias != '\0' ? alias : name, kind == 2 ? " \xe2\x80\x94 announcements" : "");
    if (is_chat && is_ours(account)) {
        // told apart by their members, as the phone app does: groups are often called alike
        char *members = gowhatsapp_go_group_members(account, (char *)name);
        to->details = g_strdup(members);
        free(members);
    }
    g_ptr_array_add(list, to);
    return to;
}

// Labels alike, as two buddies of one alias, told apart by the names, then by the protocols: purple's list tells its items by their labels
static void make_labels_unique(GPtrArray *list, gboolean by_name) {
    // all those alike first, then each told apart: told apart at once, the first would no longer be like the others
    gboolean *alike = g_new0(gboolean, list->len);
    for (guint i = 0; i < list->len; i++) {
        destination *to = g_ptr_array_index(list, i);
        for (guint j = 0; j < list->len && !alike[i]; j++) {
            alike[i] = j != i && purple_strequal(((destination *)g_ptr_array_index(list, j))->label, to->label);
        }
    }
    for (guint i = 0; i < list->len; i++) {
        destination *to = g_ptr_array_index(list, i);
        if (alike[i]) {
            char *label = g_strdup_printf("%s [%s]", to->label, by_name ? to->name : to->protocol_id);
            g_free(to->label);
            to->label = label;
        }
    }
    g_free(alike);
}

static gint by_label(gconstpointer a, gconstpointer b) {
    const destination *x = *(destination **)a, *y = *(destination **)b;
    return g_utf8_collate(x->label, y->label);
}

/*
 * Whether entering the account's chat only opens its window, as on WhatsApp, Telegram, Google
 * Chat, Hangouts, Discord or Facebook, where one is a member already: on IRC or XMPP it joins the
 * room before everyone, and stays in it; on Slack it makes one a member of the channel.
 */
static gboolean enters_locally(PurpleAccount *account) {
    static const char *const local[] = {
        GOWHATSAPP_PRPL_ID, "telegram-tdlib", "prpl-googlechat", "prpl-hangouts", "prpl-eionrobb-discord", "prpl-facebook",
    };
    for (gsize i = 0; i < G_N_ELEMENTS(local); i++) {
        if (purple_strequal(purple_account_get_protocol_id(account), local[i])) {
            return TRUE;
        }
    }
    return FALSE;
}

// Whether the account is in the chat now: its conversation open, and not left
static gboolean chat_is_open(PurpleAccount *account, const char *name) {
    PurpleConversation *conv = name != NULL ? purple_find_conversation_with_account(PURPLE_CONV_TYPE_CHAT, name, account) : NULL;
    return conv != NULL && !purple_conv_chat_has_left(PURPLE_CONV_CHAT(conv));
}

// Those of the buddy list, its chats entered first if closed or left, and the chats open
static GPtrArray *destinations(PurpleAccount *source) {
    GPtrArray *list = g_ptr_array_new_with_free_func(destination_free);
    for (PurpleBlistNode *group = purple_blist_get_root(); group != NULL; group = purple_blist_node_get_sibling_next(group)) {
        for (PurpleBlistNode *node = purple_blist_node_get_first_child(group); node != NULL; node = purple_blist_node_get_sibling_next(node)) {
            if (PURPLE_BLIST_NODE_IS_CHAT(node)) {
                PurpleChat *chat = PURPLE_CHAT(node);
                PurpleAccount *account = purple_chat_get_account(chat);
                PurpleConnection *gc = purple_account_get_connection(account);
                PurplePlugin *prpl = gc != NULL ? purple_connection_get_prpl(gc) : NULL;
                PurplePluginProtocolInfo *info = prpl != NULL ? PURPLE_PLUGIN_PROTOCOL_INFO(prpl) : NULL;
                // a closed chat is entered, then sent to, its components kept for it
                if (info != NULL && info->get_chat_name != NULL) {
                    GHashTable *components = purple_chat_get_components(chat);
                    char *name = info->get_chat_name(components);
                    destination *to = add_destination(list, account, TRUE, name, purple_chat_get_name(chat));
                    g_free(name);
                    if (to != NULL && to->details == NULL && !enters_locally(account) && !chat_is_open(account, to->name)) {
                        // picked deliberately, it is joined, as anyone posting there must be: said, so that it is
                        to->details = g_strdup("Not joined: forwarding joins the room");
                        to->may_join = TRUE;
                    }
                    if (to != NULL && components != NULL) {
                        to->components = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
                        GHashTableIter iter;
                        gpointer key, value;
                        g_hash_table_iter_init(&iter, components);
                        while (g_hash_table_iter_next(&iter, &key, &value)) {
                            g_hash_table_insert(to->components, g_strdup(key), g_strdup(value));
                        }
                    }
                }
            } else if (PURPLE_BLIST_NODE_IS_CONTACT(node)) {
                for (PurpleBlistNode *child = purple_blist_node_get_first_child(node); child != NULL; child = purple_blist_node_get_sibling_next(child)) {
                    if (PURPLE_BLIST_NODE_IS_BUDDY(child)) {
                        PurpleBuddy *buddy = PURPLE_BUDDY(child);
                        add_destination(list, purple_buddy_get_account(buddy), FALSE, purple_buddy_get_name(buddy), purple_buddy_get_alias(buddy));
                    }
                }
            }
        }
    }
    for (GList *c = purple_get_chats(); c != NULL; c = c->next) {
        PurpleConversation *conv = c->data;
        // one left can be entered again only from the buddy list, which keeps how (its components)
        if (purple_conv_chat_has_left(PURPLE_CONV_CHAT(conv))) {
            continue;
        }
        add_destination(list, purple_conversation_get_account(conv), TRUE, purple_conversation_get_name(conv), purple_conversation_get_title(conv));
    }
    // the source account's are its own, others' are named after their protocols and accounts
    for (guint i = 0; i < list->len; i++) {
        destination *to = g_ptr_array_index(list, i);
        if (!purple_strequal(to->account_name, purple_account_get_username(source)) || !purple_strequal(to->protocol_id, purple_account_get_protocol_id(source))) {
            PurplePlugin *prpl = purple_find_prpl(to->protocol_id);
            const char *protocol = prpl != NULL ? purple_plugin_get_name(prpl) : NULL;
            char *label = protocol != NULL ? g_strdup_printf("%s (%s: %s)", to->label, protocol, to->account_name) : g_strdup_printf("%s (%s)", to->label, to->account_name);
            g_free(to->label);
            to->label = label;
        }
    }
    make_labels_unique(list, TRUE);
    make_labels_unique(list, FALSE);
    g_ptr_array_sort(list, by_label);
    return list;
}

static PurpleConversation *find_chat(PurpleAccount *account, const char *chat) {
    PurpleConversation *conv = purple_find_conversation_with_account(PURPLE_CONV_TYPE_CHAT, chat, account);
    return conv != NULL ? conv : purple_find_conversation_with_account(PURPLE_CONV_TYPE_IM, chat, account);
}

// Said in the conversation the message is in, if open; in the debug log either way
static void forward_failed(PurpleAccount *account, const char *chat, const char *text) {
    purple_debug_warning(GOWHATSAPP_NAME, "%s\n", text);
    PurpleConversation *conv = find_chat(account, chat);
    if (conv != NULL) {
        char *html = g_markup_escape_text(text, -1);
        purple_conversation_write(conv, NULL, html, PURPLE_MESSAGE_ERROR | PURPLE_MESSAGE_NO_LOG, time(NULL));
        g_free(html);
    }
}

// Whether the account's protocol can send the buddy a file
static gboolean can_send_file(PurpleAccount *account, const char *who) {
    PurpleConnection *gc = purple_account_get_connection(account);
    PurplePlugin *prpl = gc != NULL ? purple_connection_get_prpl(gc) : NULL;
    PurplePluginProtocolInfo *info = prpl != NULL ? PURPLE_PLUGIN_PROTOCOL_INFO(prpl) : NULL;
    return info != NULL && info->send_file != NULL && (info->can_receive_file == NULL || info->can_receive_file(gc, who));
}

/*
 * Whether the chat's protocol takes files there, as purple lets it since 2.14 (Telegram's does);
 * the chat's open conversation, NULL if none.
 */
static gboolean can_send_file_to_chat(PurpleAccount *account, PurpleConversation *conv) {
#if PURPLE_VERSION_CHECK(2, 14, 0)
    PurpleConnection *gc = purple_account_get_connection(account);
    PurplePlugin *prpl = gc != NULL ? purple_connection_get_prpl(gc) : NULL;
    PurplePluginProtocolInfo *info = prpl != NULL ? PURPLE_PLUGIN_PROTOCOL_INFO(prpl) : NULL;
    if (conv == NULL || info == NULL || !PURPLE_PROTOCOL_PLUGIN_HAS_FUNC(info, chat_send_file)) {
        return FALSE;
    }
    int id = purple_conv_chat_get_id(PURPLE_CONV_CHAT(conv));
    return !PURPLE_PROTOCOL_PLUGIN_HAS_FUNC(info, chat_can_receive_file) || info->chat_can_receive_file(gc, id);
#else
    return FALSE;
#endif
}

/*
 * A forward to another account's chat that was closed, waiting for it to be entered: sent when
 * it is, told as failed if it is not within a minute.
 */
#define ENTERING_SECONDS 60

typedef struct {
    PurpleAccount *source; // the message's
    char *chat;
    char *id;
    PurpleAccount *account; // the chat's
    char *name;
    char *label;
    guint timeout; // the minute for entering, then the moment after for sending
    gboolean entered;
} entering_chat;

static GList *entering = NULL;

static void entering_chat_free(entering_chat *forward) {
    if (forward->timeout) {
        purple_timeout_remove(forward->timeout);
    }
    g_free(forward->chat);
    g_free(forward->id);
    g_free(forward->name);
    g_free(forward->label);
    g_free(forward);
}

// Sends the message's text, then its file, to an open conversation of another account
/*
 * The text forwarded, into the chat, which must be open, or to the buddy, whose conversation is
 * opened only now: FALSE if the chat is not open.
 */
static gboolean send_text_elsewhere(PurpleAccount *account, gboolean is_chat, const char *name, const char *html) {
    if (is_chat) {
        if (!chat_is_open(account, name)) {
            return FALSE;
        }
        purple_conv_chat_send(PURPLE_CONV_CHAT(purple_find_conversation_with_account(PURPLE_CONV_TYPE_CHAT, name, account)), html);
        return TRUE;
    }
    PurpleConversation *conv = purple_find_conversation_with_account(PURPLE_CONV_TYPE_IM, name, account);
    if (conv == NULL) {
        conv = purple_conversation_new(PURPLE_CONV_TYPE_IM, account, name);
    }
    purple_conv_im_send(PURPLE_CONV_IM(conv), html);
    return TRUE;
}

/*
 * A message with a file goes with it or not at all: the file is fetched first, the text sent
 * once it is there, the file right after (gowhatsapp_forward_file); where files cannot go, neither
 * does the text.
 */
static void send_elsewhere(PurpleAccount *source, const char *chat, const char *id, PurpleAccount *account, gboolean is_chat, const char *name, const char *label) {
    int has_file = 0;
    char *html = gowhatsapp_go_forward_text(source, (char *)chat, (char *)id, &has_file);
    if (html == NULL) {
        char *text = g_strdup_printf("The message was not forwarded to %s: it has neither text nor a file", label);
        forward_failed(source, chat, text);
        g_free(text);
        return;
    }
    purple_debug_info(GOWHATSAPP_NAME, "Forwarding message %s to %s of %s.\n", id, name, purple_account_get_username(account));
    if (!has_file) {
        send_text_elsewhere(account, is_chat, name, html);
        g_free(html);
        return;
    }
    PurpleConversation *conv = is_chat ? purple_find_conversation_with_account(PURPLE_CONV_TYPE_CHAT, name, account) : NULL;
    if (is_chat ? !can_send_file_to_chat(account, conv) : !can_send_file(account, name)) {
        char *text = g_strdup_printf("The message was not forwarded to %s: files cannot be sent there.", label);
        forward_failed(source, chat, text);
        g_free(text);
        g_free(html);
        return;
    }
    gowhatsapp_go_forward_file(source, (char *)chat, (char *)id, (char *)purple_user_dir(), account, (char *)name, is_chat, (char *)label, html);
    g_free(html);
}

// Tells why a forward waiting for a chat was not sent, and frees it
static void entering_failed(entering_chat *forward, const char *reason) {
    entering = g_list_remove(entering, forward);
    if (g_list_find(purple_accounts_get_all(), forward->source) != NULL) {
        char *text = g_strdup_printf("The message was not forwarded to %s: %s.", forward->label, reason);
        forward_failed(forward->source, forward->chat, text);
        g_free(text);
    }
    entering_chat_free(forward);
}

static gboolean entering_timed_out(gpointer data) {
    entering_chat *forward = data;
    forward->timeout = 0;
    entering_failed(forward, "the chat could not be entered");
    return FALSE;
}

// whether a conversation's name is the chat's, outright or as the account's protocol normalizes it
static gboolean is_chat_named(PurpleAccount *account, const char *name, const char *wanted) {
    if (purple_strequal(name, wanted)) {
        return TRUE;
    }
    // purple_normalize gives a buffer of its own, overwritten by the next call
    char *normalized = g_strdup(purple_normalize(account, name));
    gboolean same = normalized != NULL && purple_strequal(normalized, purple_normalize(account, wanted));
    g_free(normalized);
    return same;
}

// Sends a forward to the chat entered, once the protocol is done setting it up
static gboolean send_entered(gpointer data) {
    entering_chat *forward = data;
    forward->timeout = 0;
    entering = g_list_remove(entering, forward);
    if (g_list_find(purple_accounts_get_all(), forward->account) == NULL) {
        // the account to send from deleted meanwhile: nothing to send from
        entering_failed(forward, "its account is gone");
        return FALSE;
    }
    PurpleConversation *conv = purple_find_conversation_with_account(PURPLE_CONV_TYPE_CHAT, forward->name, forward->account);
    if (conv == NULL || purple_conv_chat_has_left(PURPLE_CONV_CHAT(conv))) {
        // joined, then left before the forward went: as forward_elsewhere says it
        entering_failed(forward, "the chat is no longer open");
        return FALSE;
    }
    if (g_list_find(purple_accounts_get_all(), forward->source) != NULL) {
        send_elsewhere(forward->source, forward->chat, forward->id, forward->account, TRUE, purple_conversation_get_name(conv), forward->label);
    }
    entering_chat_free(forward);
    return FALSE;
}

/*
 * Each forward waiting for this chat, by its name, is sent there; a chat joined by other means
 * is taken for none, and the forwards waiting for another chat are left to their timeouts.
 * "chat-joined" comes from serv_got_joined_chat, before the protocol has finished with the
 * conversation, which may not take a message yet: the sending waits for the moment after.
 */
static void chat_joined(PurpleConversation *conv, gpointer data) {
    PurpleAccount *account = purple_conversation_get_account(conv);
    const char *name = purple_conversation_get_name(conv);
    for (GList *e = entering; e != NULL; e = e->next) {
        entering_chat *forward = e->data;
        if (!forward->entered && forward->account == account && is_chat_named(account, name, forward->name)) {
            forward->entered = TRUE;
            purple_timeout_remove(forward->timeout);
            g_free(forward->name);
            forward->name = g_strdup(name);
            forward->timeout = purple_timeout_add(0, send_entered, forward);
        }
    }
}

static void forward_elsewhere(forward_request *request, const destination *to) {
    const char *reason = NULL;
    PurpleAccount *account = purple_accounts_find(to->account_name, to->protocol_id);
    PurpleConversation *conv = NULL;
    if (account == NULL || !purple_account_is_connected(account)) {
        reason = "the account is not connected";
    } else {
        // a buddy's conversation is opened only once something is sent there
        conv = to->is_chat && chat_is_open(account, to->name) ? purple_find_conversation_with_account(PURPLE_CONV_TYPE_CHAT, to->name, account) : NULL;
        // one open when listed, and left meanwhile, is not joined unasked
        if (to->is_chat && conv == NULL && (to->components == NULL || !(to->may_join || enters_locally(account)))) {
            reason = "the chat is no longer open";
        }
    }
    if (reason != NULL) {
        char *text = g_strdup_printf("The message was not forwarded to %s: %s", to->label, reason);
        forward_failed(request->account, request->chat, text);
        g_free(text);
        return;
    }
    if (!to->is_chat || conv != NULL) {
        send_elsewhere(request->account, request->chat, request->id, account, to->is_chat, to->is_chat ? purple_conversation_get_name(conv) : to->name, to->label);
        return;
    }
    // closed: entered first, then sent to
    entering_chat *forward = g_new0(entering_chat, 1);
    forward->source = request->account;
    forward->chat = g_strdup(request->chat);
    forward->id = g_strdup(request->id);
    forward->account = account;
    forward->name = g_strdup(to->name);
    forward->label = g_strdup(to->label);
    forward->timeout = purple_timeout_add_seconds(ENTERING_SECONDS, entering_timed_out, forward);
    entering = g_list_append(entering, forward);
    purple_debug_info(GOWHATSAPP_NAME, "Entering %s of %s, to forward message %s there.\n", to->name, to->account_name, request->id);
    serv_join_chat(purple_account_get_connection(account), to->components);
}

static void forward_to(forward_request *request, const destination *to);

static void forward_chosen(void *data, PurpleRequestFields *fields) {
    forward_request *request = data;
    PurpleRequestField *field = purple_request_fields_get_field(fields, "to");
    if (g_list_find(purple_accounts_get_all(), request->account) != NULL && purple_account_is_connected(request->account) && field != NULL) {
        for (GList *selected = purple_request_field_list_get_selected(field); selected != NULL; selected = selected->next) {
            const destination *to = purple_request_field_list_get_data(field, selected->data);
            if (to == NULL) {
                continue;
            }
            forward_to(request, to);
        }
    }
    forward_request_free(request);
}

static void forward_cancelled(void *data, PurpleRequestFields *fields) {
    forward_request_free(data);
}

static void forward_to(forward_request *request, const destination *to) {
    if (g_ascii_strcasecmp(to->account_name, purple_account_get_username(request->account)) == 0 && purple_strequal(to->protocol_id, GOWHATSAPP_PRPL_ID)) {
        gowhatsapp_go_forward(request->account, request->chat, request->id, to->name, to->label);
    } else {
        forward_elsewhere(request, to);
    }
}

static void forward_picked(GArray *indices, gpointer data) {
    forward_request *request = data;
    if (g_list_find(purple_accounts_get_all(), request->account) == NULL || !purple_account_is_connected(request->account)) {
        return;
    }
    for (guint i = 0; i < indices->len; i++) {
        int index = g_array_index(indices, int, i);
        if (index >= 0 && (guint)index < request->destinations->len) {
            forward_to(request, g_ptr_array_index(request->destinations, index));
        }
    }
}

static void forward_request_destroy(gpointer data) {
    forward_request_free(data);
}

void gowhatsapp_ask_forward(PurpleAccount *account, const char *chat, const char *id) {
    GPtrArray *list = destinations(account);
    if (list->len == 0) {
        g_ptr_array_free(list, TRUE);
        forward_failed(account, chat, "Nowhere to forward the message to: the buddy list is empty.");
        return;
    }
    forward_request *request = g_new0(forward_request, 1);
    request->account = account;
    request->chat = g_strdup(chat);
    request->id = g_strdup(id);
    request->destinations = list;
    // Pidgin's dialog searches the list; elsewhere, the list is as libpurple shows it
    const char **labels = g_new0(const char *, list->len + 1);
    const char **details = g_new0(const char *, list->len + 1);
    PurpleAccount **accounts = g_new0(PurpleAccount *, list->len + 1);
    for (guint i = 0; i < list->len; i++) {
        destination *to = g_ptr_array_index(list, i);
        labels[i] = to->label;
        details[i] = to->details;
        // for its protocol's icon
        accounts[i] = purple_accounts_find(to->account_name, to->protocol_id);
    }
    gboolean asked = gowhatsapp_pidgin_choose_from_list("Forward the message", "To whom, or to which chats? Tick several to forward it to each.",
        labels, details, accounts, list->len, forward_picked, request, forward_request_destroy);
    g_free(labels);
    g_free(details);
    g_free(accounts);
    if (asked) {
        return;
    }
    PurpleRequestFields *fields = purple_request_fields_new();
    PurpleRequestFieldGroup *group = purple_request_field_group_new(NULL);
    PurpleRequestField *field = purple_request_field_list_new("to", "To");
    purple_request_field_list_set_multi_select(field, TRUE);
    // libpurple tells the items by their strings: each made unique
    GHashTable *seen = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    for (guint i = 0; i < list->len; i++) {
        destination *to = g_ptr_array_index(list, i);
        // one line each: the members after the label
        char *label = to->details != NULL ? g_strdup_printf("%s: %s", to->label, to->details) : g_strdup(to->label);
        // GLib 2.24, as bundled for Windows, has neither g_hash_table_contains nor g_hash_table_add
        for (int n = 2; g_hash_table_lookup_extended(seen, label, NULL, NULL); n++) {
            char *numbered = g_strdup_printf("%s (%d)", to->label, n);
            char *full = to->details != NULL ? g_strdup_printf("%s: %s", numbered, to->details) : g_strdup(numbered);
            g_free(numbered);
            g_free(label);
            label = full;
        }
        purple_request_field_list_add(field, label, to);
        g_hash_table_insert(seen, label, label);
    }
    g_hash_table_destroy(seen);
    purple_request_field_group_add_field(group, field);
    purple_request_fields_add_group(fields, group);
    purple_request_fields(purple_connections_get_handle(), "Forward the message", "To whom, or to which chats?",
        "Pick several with Ctrl to forward it to each.", fields,
        "_Forward", G_CALLBACK(forward_chosen), "_Cancel", G_CALLBACK(forward_cancelled),
        account, NULL, find_chat(account, chat), request);
}

/*
 * A file being forwarded, until its transfer ends: one cancelled or failed is told where the
 * forward was asked for. Kept by its transfer, once the transfer is accepted (usually while the
 * file is being handed to the protocol); until then among those waiting, by the file's path and
 * the account it goes from, as the same file forwarded to several gets several transfers. The
 * file itself stays (see forward.go).
 */
typedef struct {
    PurpleAccount *account;    // where the forward was asked for
    char *chat;
    char *label;
    PurpleAccount *to_account; // whose transfer it is
    char *path;
} staged_file;

static GList *staged_waiting = NULL;
static GHashTable *staged = NULL; // by transfer

static void staged_file_free(gpointer data) {
    staged_file *file = data;
    g_free(file->chat);
    g_free(file->label);
    g_free(file->path);
    g_free(file);
}

/*
 * The first forward waiting for a transfer, if one is, is its: bound to it, and returned. Only one
 * whose transfer could not be told at once (see gowhatsapp_forward_file) still waits; given, only
 * that one is looked for.
 */
static staged_file *staged_transfer_bind_to(PurpleXfer *xfer, staged_file *only) {
    const char *path = purple_xfer_get_local_filename(xfer);
    for (GList *w = staged_waiting; w != NULL && path != NULL; w = w->next) {
        staged_file *file = w->data;
        if ((only == NULL || file == only) && file->to_account == purple_xfer_get_account(xfer) && purple_strequal(file->path, path)) {
            staged_waiting = g_list_delete_link(staged_waiting, w);
            if (staged == NULL) {
                staged = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, staged_file_free);
            }
            g_hash_table_replace(staged, xfer, file);
            return file;
        }
    }
    return NULL;
}

static staged_file *staged_transfer_bind(PurpleXfer *xfer) {
    return staged_transfer_bind_to(xfer, NULL);
}

static void staged_transfer_accepted(PurpleXfer *xfer, gpointer data) {
    if (staged == NULL || g_hash_table_lookup(staged, xfer) == NULL) {
        staged_transfer_bind(xfer);
    }
}

// a file given along, libpurple accepts its transfer without a word: bound at its end then
static void staged_transfer_ended(PurpleXfer *xfer, gpointer data) {
    staged_file *file = staged != NULL ? g_hash_table_lookup(staged, xfer) : NULL;
    if (file == NULL) {
        file = staged_transfer_bind(xfer);
    }
    if (file == NULL) {
        return;
    }
    if (!GPOINTER_TO_INT(data) && g_list_find(purple_accounts_get_all(), file->account) != NULL) {
        char *text = g_strdup_printf("The file of the message was not forwarded to %s: its transfer was cancelled or failed.", file->label);
        forward_failed(file->account, file->chat, text);
        g_free(text);
    }
    purple_debug_info(GOWHATSAPP_NAME, "The forwarded file %s %s.\n", file->path, GPOINTER_TO_INT(data) ? "is sent" : "was not sent");
    g_hash_table_remove(staged, xfer);
}

static guint connect_source = 0;

/*
 * Connected once the core is up: a protocol plug-in is loaded before purple's transfers and
 * conversations are, and connecting to their signals then fails.
 */
static gboolean connect_signals(gpointer plugin) {
    connect_source = 0;
    void *handle = purple_xfers_get_handle();
    purple_signal_connect(handle, "file-send-accept", plugin, PURPLE_CALLBACK(staged_transfer_accepted), NULL);
    purple_signal_connect(handle, "file-send-complete", plugin, PURPLE_CALLBACK(staged_transfer_ended), GINT_TO_POINTER(TRUE));
    purple_signal_connect(handle, "file-send-cancel", plugin, PURPLE_CALLBACK(staged_transfer_ended), GINT_TO_POINTER(FALSE));
    purple_signal_connect(purple_conversations_get_handle(), "chat-joined", plugin, PURPLE_CALLBACK(chat_joined), NULL);
    return FALSE;
}

void gowhatsapp_forward_init(PurplePlugin *plugin) {
    if (connect_source == 0) {
        connect_source = g_idle_add(connect_signals, plugin);
    }
}

// the forwards still waiting for chats to be entered are given up, their timeouts with them
void gowhatsapp_forward_uninit(void) {
    if (connect_source) {
        g_source_remove(connect_source);
        connect_source = 0;
    }
    g_list_foreach(entering, (GFunc)entering_chat_free, NULL);
    g_list_free(entering);
    entering = NULL;
    g_list_foreach(staged_waiting, (GFunc)staged_file_free, NULL);
    g_list_free(staged_waiting);
    staged_waiting = NULL;
    if (staged != NULL) {
        g_hash_table_destroy(staged);
        staged = NULL;
    }
}

// the message's strings are freed by the caller
void gowhatsapp_forward_file(gowhatsapp_message_t *gwamsg) {
    PurpleAccount *to_account = gwamsg->blob;
    if (g_list_find(purple_accounts_get_all(), to_account) != NULL && purple_account_is_connected(to_account)) {
        gboolean to_chat = gwamsg->subtype != 0;
        PurpleConversation *chat = to_chat ? purple_find_conversation_with_account(PURPLE_CONV_TYPE_CHAT, gwamsg->senderJid, to_account) : NULL;
        // left meanwhile, or no longer taking files: neither text nor file
        if (to_chat ? !chat_is_open(to_account, gwamsg->senderJid) || !can_send_file_to_chat(to_account, chat) : !can_send_file(to_account, gwamsg->senderJid)) {
            char *text = g_strdup_printf(to_chat ? "The message was not forwarded to %s: the chat was left, or takes no files, while its file was fetched" : "The message was not forwarded to %s: it takes no files now", gwamsg->name);
            forward_failed(gwamsg->account, gwamsg->remoteJid, text);
            g_free(text);
            return;
        }
        if (gwamsg->text != NULL && *gwamsg->text != '\0') {
            send_text_elsewhere(to_account, to_chat, gwamsg->senderJid, gwamsg->text);
        }
        purple_debug_info(GOWHATSAPP_NAME, "Sending %s to %s.\n", gwamsg->filename, gwamsg->senderJid);
        staged_file *file = g_new0(staged_file, 1);
        file->account = gwamsg->account;
        file->chat = g_strdup(gwamsg->remoteJid);
        file->label = g_strdup(gwamsg->name);
        file->to_account = to_account;
        file->path = g_strdup(gwamsg->filename);
        staged_waiting = g_list_append(staged_waiting, file);
        // the transfers before: one the send makes at once is this forward's, bound before
        // another of the same file can end first
        GList *before = g_list_copy(purple_xfers_get_all());
        if (to_chat) {
#if PURPLE_VERSION_CHECK(2, 14, 0)
            serv_chat_send_file(purple_account_get_connection(to_account), purple_conv_chat_get_id(PURPLE_CONV_CHAT(chat)), gwamsg->filename);
#endif
        } else {
            serv_send_file(purple_account_get_connection(to_account), gwamsg->senderJid, gwamsg->filename);
        }
        for (GList *x = purple_xfers_get_all(); x != NULL; x = x->next) {
            if (g_list_find(before, x->data) == NULL && (staged == NULL || g_hash_table_lookup(staged, x->data) == NULL) &&
                staged_transfer_bind_to(x->data, file) != NULL) {
                break;
            }
        }
        g_list_free(before);
    } else {
        char *text = g_strdup_printf("The file of the message was not forwarded to %s: the account is not connected", gwamsg->name);
        forward_failed(gwamsg->account, gwamsg->remoteJid, text);
        g_free(text);
    }
}
