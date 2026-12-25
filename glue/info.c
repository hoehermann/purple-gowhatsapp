#include "gowhatsapp.h"
#include "libwhatsmeow.h"
#include "pidgin_edit.h"

/*
 * What is known of a contact or a group: Pidgin's "Get Info" (Ctrl+O in a conversation), and,
 * for a group, the same item in its menu in the buddy list. In Pidgin, our window of information
 * (pidgin_edit.c), whose first tab asks; Pidgin has already opened its own, saying "Retrieving...",
 * which would stay so: given nothing, it is closed. Elsewhere, the Go part asks WhatsApp in the
 * background, and the answer replaces "Retrieving...".
 */
void gowhatsapp_get_info(PurpleConnection *pc, const char *who) {
    PurpleAccount *account = purple_connection_get_account(pc);
    if (gowhatsapp_pidgin_open_info(account, who)) {
        PurpleNotifyUserInfo *info = purple_notify_user_info_new();
        void *retrieving = purple_notify_userinfo(pc, who, info, NULL, NULL);
        purple_notify_user_info_destroy(info);
        if (retrieving != NULL) {
            purple_notify_close(PURPLE_NOTIFY_USERINFO, retrieving);
        }
        return;
    }
    gowhatsapp_go_get_info(account, (char *)who); // cgo does not support const
}

/*
 * The answer: lines of a label and a value (HTML), a tab apart; a line with no label breaks the
 * section, one labelled "#" heads one (see info.go). The picture, if any, comes first.
 */
void gowhatsapp_show_info(gowhatsapp_message_t *gwamsg) {
    PurpleConnection *pc = purple_account_get_connection(gwamsg->account);
    if (pc == NULL) {
        g_free(gwamsg->blob);
        gwamsg->blob = NULL;
        return;
    }
    PurpleNotifyUserInfo *info = purple_notify_user_info_new();
    int image_id = 0;
    if (gwamsg->blob != NULL && gwamsg->blobsize > 0) {
        // the image store takes the picture's bytes
        image_id = purple_imgstore_add_with_id(gwamsg->blob, gwamsg->blobsize, NULL);
        gwamsg->blob = NULL;
        char *html = g_strdup_printf("<img id=\"%d\">", image_id);
        purple_notify_user_info_add_pair(info, NULL, html);
        g_free(html);
    } else {
        g_free(gwamsg->blob);
        gwamsg->blob = NULL;
    }
    char **lines = g_strsplit(gwamsg->text != NULL ? gwamsg->text : "", "\n", -1);
    for (int i = 0; lines[i] != NULL; i++) {
        char **fields = g_strsplit(lines[i], "\t", 2);
        if (g_strv_length(fields) == 2) {
            if (purple_strequal(fields[0], "#")) {
                purple_notify_user_info_add_section_header(info, fields[1]);
            } else if (fields[0][0] == '\0' && fields[1][0] == '\0') {
                purple_notify_user_info_add_section_break(info);
            } else {
                purple_notify_user_info_add_pair(info, fields[0][0] != '\0' ? fields[0] : NULL, fields[1]);
            }
        }
        g_strfreev(fields);
    }
    g_strfreev(lines);
    if (!gwamsg->isGroup) {
        // what the plug-in keeps of a buddy, as its tooltip shows
        PurpleBuddy *buddy = purple_find_buddy(gwamsg->account, gwamsg->remoteJid);
        int last_seen = buddy != NULL ? purple_blist_node_get_int(&buddy->node, "last_seen") : 0;
        if (last_seen != 0) {
            time_t t = last_seen;
            purple_notify_user_info_add_pair_plaintext(info, "Last seen", purple_date_format_long(localtime(&t)));
        }
    }
    // into the window of information, if it is asking, else Pidgin's own
    char *html = purple_notify_user_info_get_text_with_newline(info, "<br>");
    if (html == NULL || !gowhatsapp_pidgin_info_answer(gwamsg->account, gwamsg->remoteJid, html)) {
        purple_notify_userinfo(pc, gwamsg->remoteJid, info, NULL, NULL);
    }
    g_free(html);
    purple_notify_user_info_destroy(info);
    if (image_id != 0) {
        // the window holds its own by now
        purple_imgstore_unref_by_id(image_id);
    }
}

static void chat_get_info(PurpleBlistNode *node, gpointer data) {
    PurpleChat *chat = PURPLE_CHAT(node);
    PurpleAccount *account = purple_chat_get_account(chat);
    const char *jid = g_hash_table_lookup(purple_chat_get_components(chat), "name");
    PurpleConnection *pc = purple_account_get_connection(account);
    if (jid != NULL && pc != NULL && !gowhatsapp_pidgin_open_info(account, jid)) {
        gowhatsapp_go_get_info(account, (char *)jid);
    }
}

// "Get Info" in a group's menu, as a buddy's has it from Pidgin
static void extended_menu(PurpleBlistNode *node, GList **menu, gpointer data) {
    if (!PURPLE_BLIST_NODE_IS_CHAT(node)) {
        return;
    }
    PurpleAccount *account = purple_chat_get_account(PURPLE_CHAT(node));
    if (!purple_strequal(purple_account_get_protocol_id(account), GOWHATSAPP_PRPL_ID) || !purple_account_is_connected(account)) {
        return;
    }
    *menu = g_list_append(*menu, purple_menu_action_new("Get Info", PURPLE_CALLBACK(chat_get_info), NULL, NULL));
}

void gowhatsapp_info_init(PurplePlugin *plugin) {
    purple_signal_connect(purple_blist_get_handle(), "blist-node-extended-menu", plugin, PURPLE_CALLBACK(extended_menu), NULL);
}
