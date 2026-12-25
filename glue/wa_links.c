#include "gowhatsapp.h"
#include "libwhatsmeow.h"

/*
 * WhatsApp's links, handed to the running libpurple program over D-Bus by
 * purple-gowhatsapp-wa-link, as the desktop's handler of whatsapp: links, as tdlib-purple does with
 * Telegram's: whatsapp://send?phone=...&text=... opens the conversation with the number, the text,
 * in Pidgin, in its input field; whatsapp://chat?code=... asks to join the group invited to.
 */

#ifdef GOWHATSAPP_PIDGIN_UI
#include <gmodule.h>
// Pidgin 2 is built on GTK 2, whose headers use what GLib has deprecated since
G_GNUC_BEGIN_IGNORE_DEPRECATIONS
#include <gtkconv.h>
#include <gtkconvwin.h>
G_GNUC_END_IGNORE_DEPRECATIONS

/*
 * Pidgin switches to a conversation's tab only if a key or a button caused it, which a link handed
 * over D-Bus did not: switched to here, then, as tdlib-purple does.
 */
static void present(PurpleConversation *conv) {
    static void (*p_pidgin_conv_window_switch_gtkconv)(PidginWindow *win, PidginConversation *gtkconv) = NULL;
    purple_conversation_present(conv);
    if (!purple_strequal(purple_core_get_ui(), "gtk-gaim")) {
        return;
    }
    if (p_pidgin_conv_window_switch_gtkconv == NULL) {
        GModule *self = g_module_open(NULL, 0);
        if (self == NULL || !g_module_symbol(self, "pidgin_conv_window_switch_gtkconv", (gpointer *)&p_pidgin_conv_window_switch_gtkconv)) {
            p_pidgin_conv_window_switch_gtkconv = NULL;
        }
        if (self != NULL) {
            g_module_close(self);
        }
    }
    PidginConversation *gtkconv = PIDGIN_CONVERSATION(conv);
    if (p_pidgin_conv_window_switch_gtkconv != NULL && gtkconv != NULL && gtkconv->win != NULL) {
        p_pidgin_conv_window_switch_gtkconv(gtkconv->win, gtkconv);
    }
}

// The text goes into the conversation's input field, in Pidgin
static void suggest_text(PurpleConversation *conv, const char *text) {
    static void (*p_gtk_text_buffer_insert_at_cursor)(GtkTextBuffer *buffer, const gchar *text, gint len) = NULL;
    if (!purple_strequal(purple_core_get_ui(), "gtk-gaim")) {
        return;
    }
    if (p_gtk_text_buffer_insert_at_cursor == NULL) {
        GModule *self = g_module_open(NULL, 0);
        if (self == NULL || !g_module_symbol(self, "gtk_text_buffer_insert_at_cursor", (gpointer *)&p_gtk_text_buffer_insert_at_cursor)) {
            p_gtk_text_buffer_insert_at_cursor = NULL;
        }
        if (self != NULL) {
            g_module_close(self);
        }
    }
    PidginConversation *gtkconv = PIDGIN_CONVERSATION(conv);
    if (p_gtk_text_buffer_insert_at_cursor != NULL && gtkconv != NULL) {
        p_gtk_text_buffer_insert_at_cursor(gtkconv->entry_buffer, text, -1);
    }
}
#else
static void present(PurpleConversation *conv) {
    purple_conversation_present(conv);
}

static void suggest_text(PurpleConversation *conv, const char *text) {
}
#endif

// The first WhatsApp account connected, as a link names none
static PurpleAccount *connected_account(void) {
    for (GList *a = purple_accounts_get_all_active(); a != NULL; a = a->next) {
        PurpleAccount *account = a->data;
        if (purple_strequal(purple_account_get_protocol_id(account), GOWHATSAPP_PRPL_ID) && purple_account_is_connected(account)) {
            return account;
        }
    }
    return NULL;
}

static char *param(GHashTable *params, const char *name) {
    const char *value = params != NULL ? g_hash_table_lookup(params, name) : NULL;
    return value != NULL ? g_uri_unescape_string(value, NULL) : NULL;
}

static gboolean uri_handler(const char *proto, const char *cmd, GHashTable *params, gpointer data) {
    if (proto == NULL || g_ascii_strcasecmp(proto, "whatsapp") != 0 || cmd == NULL) {
        return FALSE;
    }
    // whatsapp://send comes as "//send": libpurple splits at the colon only
    while (*cmd == '/') {
        cmd++;
    }
    PurpleAccount *account = connected_account();
    if (account == NULL) {
        purple_notify_error(NULL, "WhatsApp", "Cannot follow the link", "No WhatsApp account is connected.");
        return TRUE;
    }
    if (g_ascii_strcasecmp(cmd, "send") == 0) {
        char *phone = param(params, "phone");
        char *text = param(params, "text");
        // the number's digits, as WhatsApp has them, without "+" or spaces
        GString *digits = g_string_new(NULL);
        for (const char *c = phone; c != NULL && *c; c++) {
            if (g_ascii_isdigit(*c)) {
                g_string_append_c(digits, *c);
            }
        }
        if (digits->len > 0) {
            char *jid = g_strdup_printf("%s@s.whatsapp.net", digits->str);
            PurpleConversation *conv = purple_find_conversation_with_account(PURPLE_CONV_TYPE_IM, jid, account);
            if (conv == NULL) {
                conv = purple_conversation_new(PURPLE_CONV_TYPE_IM, account, jid);
            }
            present(conv);
            if (text != NULL && text[0]) {
                suggest_text(conv, text);
            }
            g_free(jid);
        } else {
            purple_notify_error(NULL, "WhatsApp", "Cannot follow the link", "The link names no phone number.");
        }
        g_string_free(digits, TRUE);
        g_free(text);
        g_free(phone);
    } else if (g_ascii_strcasecmp(cmd, "chat") == 0) {
        char *code = param(params, "code");
        if (code != NULL && code[0]) {
            gowhatsapp_go_follow_invite(account, code);
        } else {
            purple_notify_error(NULL, "WhatsApp", "Cannot follow the link", "The link has no invitation.");
        }
        g_free(code);
    } else {
        purple_notify_error(NULL, "WhatsApp", "Cannot follow the link", "Only links to a phone number (send) or to a group's invitation (chat) are followed.");
    }
    return TRUE;
}

typedef struct {
    PurpleAccount *account;
    char *code;
} invite_request;

static void invite_accepted(gpointer data, int action) {
    invite_request *request = data;
    if (g_list_find(purple_accounts_get_all(), request->account) != NULL) {
        gowhatsapp_go_join_invite(request->account, request->code);
    }
    g_free(request->code);
    g_free(request);
}

static void invite_declined(gpointer data, int action) {
    invite_request *request = data;
    g_free(request->code);
    g_free(request);
}

/*
 * An invitation's progress: asked about once looked up, its group's conversation entered once
 * joined, or told that it is asked for, or what went wrong.
 */
void gowhatsapp_handle_invite(PurpleConnection *pc, gowhatsapp_message_t *gwamsg) {
    if (gwamsg->subtype == 0 || gwamsg->subtype == 3) {
        // as tdlib-purple asks: the members under the question, Cancel the default
        invite_request *request = g_new0(invite_request, 1);
        request->account = gwamsg->account;
        request->code = g_strdup(gwamsg->text);
        char *question = g_strdup_printf("Join %s?", gwamsg->name ? gwamsg->name : gwamsg->remoteJid);
        char *members = gwamsg->messageId != NULL ? g_strdup_printf("%s members", gwamsg->messageId) : NULL;
        if (purple_request_action(pc, "WhatsApp", question, members, 1, gwamsg->account, NULL, NULL,
                                  request, 2, gwamsg->subtype == 3 ? "_Ask to join" : "_Join", PURPLE_CALLBACK(invite_accepted),
                                  "_Cancel", PURPLE_CALLBACK(invite_declined)) == NULL) {
            invite_declined(request, 1);
        }
        g_free(members);
        g_free(question);
    } else if (gwamsg->subtype == 1) {
        // the participants as the join found them: else looked up
        gowhatsapp_enter_group_chat(pc, gwamsg->remoteJid, gwamsg->participants);
    } else if (gwamsg->subtype == 4) {
        purple_notify_info(pc, "WhatsApp", "Asked to join the group", gwamsg->text);
    } else {
        purple_notify_error(pc, "WhatsApp", "Cannot follow the link", gwamsg->text);
    }
}

void gowhatsapp_links_init(PurplePlugin *plugin) {
    purple_signal_connect(purple_get_core(), "uri-handler", plugin, PURPLE_CALLBACK(uri_handler), NULL);
}
