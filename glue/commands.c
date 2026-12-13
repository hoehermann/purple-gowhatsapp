#include "gowhatsapp.h"
#include "libwhatsmeow.h"
#include "member_mute.h"

/*
 * These functions implement some irc-style commands for advanced use in protocol bridges like Spectrum.
 * 
 * This is a custom feature requested by https://github.com/theassemblerguy.
 */

static const char* command_string_presence = "?presence";

/*
 * Returns a non-zero value if the message looks like a command.
 */
enum gowhatsapp_command is_command(const char *message) {
    if (message[0] == '?') {
        if (g_str_has_prefix(message, "?versions")) {
            return GOWHATSAPP_COMMAND_VERSIONS;
        } else if (g_str_has_prefix(message, "?contacts")) {
            return GOWHATSAPP_COMMAND_CONTACTS;
        } else if (g_str_has_prefix(message, "?participants") || g_str_has_prefix(message, "?members")) {
            return GOWHATSAPP_COMMAND_PARTICIPANTS;
        } else if (g_str_has_prefix(message, command_string_presence)) {
            return GOWHATSAPP_COMMAND_PRESENCE;
        } else if (g_str_has_prefix(message, "?logout")) {
            return GOWHATSAPP_COMMAND_LOGOUT;
        } else if (purple_strequal(message, "?mute") || g_str_has_prefix(message, "?mute ")) {
            return GOWHATSAPP_COMMAND_MUTE;
        } else if (purple_strequal(message, "?unmute") || g_str_has_prefix(message, "?unmute ")) {
            return GOWHATSAPP_COMMAND_UNMUTE;
        }
    }
    return GOWHATSAPP_COMMAND_NONE;
}

/*
 * Populate list of participants for a specific conversation. For group chats only.
 */
static int execute_command_participants(PurpleAccount *account, const gchar *message, const gchar *who, PurpleConversation *conv) {
    PurpleConvChat *conv_chat = NULL;
    if (who == NULL || conv == NULL || (conv_chat = purple_conversation_get_chat_data(conv)) == NULL) {
        purple_debug_warning(GOWHATSAPP_NAME, "Trying to execute command ?participants with incomplete data. who: %s, conv_chat: %p\n", who, conv_chat);
        return -1;
    } else {
        char **participants = gowhatsapp_go_query_group_participants(account, (char *)who);
        gowhatsapp_chat_set_participants(conv_chat, participants);
        g_strfreev(participants);
        return 0;
    }
}

/*
 * Overrides the outgoing presence string.
 * 
 * This means the plug-ins active state can differ from the presence advertised to WhatsApp servers.
 * 
 * This has been requested by Peter Bachmaier.
 */
static int execute_command_presence(PurpleAccount *account, PurpleConnection *pc, const gchar *message) {
    if (g_str_has_prefix(message, command_string_presence)) {
        const char *presence_argument = message+strlen(command_string_presence);
        if (purple_strequal(presence_argument, GOWHATSAPP_STATUS_STR_AVAILABLE)) {
            purple_account_set_string(account, GOWHATSAPP_PRESENCE_OVERRIDE_KEY, GOWHATSAPP_STATUS_STR_AVAILABLE);
        } else if (purple_strequal(presence_argument, GOWHATSAPP_STATUS_STR_AWAY)) {
            purple_account_set_string(account, GOWHATSAPP_PRESENCE_OVERRIDE_KEY, GOWHATSAPP_STATUS_STR_AWAY);
        } else {
            purple_account_set_string(account, GOWHATSAPP_PRESENCE_OVERRIDE_KEY, NULL);
        }
        gowhatsapp_set_presence(account, purple_account_get_active_status(account));
        return 0;
    } else {
        return -1;
    }
}

static void conversation_write_versions(PurpleAccount *account, const gchar *who, PurpleConversation *conv) {
    if (NULL == conv) {
        conv = purple_find_conversation_with_account(PURPLE_CONV_TYPE_IM, who, account);
    }
    const gchar *version = purple_plugin_get_version(purple_find_prpl(purple_account_get_protocol_id(account)));
    GHashTable *ui_info = purple_core_get_ui_info();
    const gchar *ui_version = g_hash_table_lookup(ui_info, "version");
    const gchar *ui_name = g_hash_table_lookup(ui_info, "name");
    char *msg = g_strdup_printf("This is %s %s built against purple %d.%d.%d running on purple %d.%d.%d. Host application is %s %s.", GOWHATSAPP_PRPL_ID, version, PURPLE_MAJOR_VERSION, PURPLE_MINOR_VERSION, PURPLE_MICRO_VERSION, purple_major_version, purple_minor_version, purple_micro_version, ui_name, ui_version);
    PurpleMessageFlags flags = PURPLE_MESSAGE_RECV|PURPLE_MESSAGE_NO_LOG;
    purple_conversation_write(conv, who, msg, flags, time(NULL));
    g_free(msg);
}

// writes plain text, names in it included, as a notice
static void write_notice(PurpleConversation *conv, const gchar *text) {
    if (conv != NULL) {
        gchar *escaped = g_markup_escape_text(text, -1);
        gchar *html = purple_strdup_withhtml(escaped);
        purple_conversation_write(conv, NULL, html, PURPLE_MESSAGE_SYSTEM | PURPLE_MESSAGE_NO_LOG, time(NULL));
        g_free(html);
        g_free(escaped);
    }
}

// a name compared as people write it: in any case, spaces or not
static gchar *name_key(const char *name) {
    gchar *folded = g_utf8_casefold(name, -1);
    GString *key = g_string_new(NULL);
    for (const gchar *c = folded; *c != '\0'; c = g_utf8_next_char(c)) {
        gunichar u = g_utf8_get_char(c);
        if (!g_unichar_isspace(u)) {
            g_string_append_unichar(key, u);
        }
    }
    g_free(folded);
    return g_string_free(key, FALSE);
}

static gboolean names_match(const char *alias, const char *name) {
    if (alias == NULL) {
        return FALSE;
    }
    gchar *a = name_key(alias);
    gchar *b = name_key(name);
    gboolean same = purple_strequal(a, b);
    g_free(a);
    g_free(b);
    return same;
}

// a group's member by name: as listed, or by number, first; else by alias (any case, spaces or not)
static const gchar *find_member(PurpleConversation *conv, const gchar *name) {
    PurpleConvChat *chat = purple_conversation_get_chat_data(conv);
    GList *members = chat != NULL ? purple_conv_chat_get_users(chat) : NULL;
    PurpleAccount *account = purple_conversation_get_account(conv);
    for (GList *m = members; m != NULL; m = m->next) {
        PurpleConvChatBuddy *member = m->data;
        // a hidden member listed before WhatsApp told the number: by that number too
        char *id = gowhatsapp_go_member_id(account, member->name);
        gchar *number = g_strndup(member->name, strcspn(member->name, "@"));
        gchar *id_number = g_strndup(id, strcspn(id, "@"));
        gboolean found = purple_strequal(member->name, name) || purple_strequal(number, name) ||
                         purple_strequal(id, name) || purple_strequal(id_number, name) ||
                         purple_strequal(member->alias, name);
        g_free(id_number);
        g_free(number);
        free(id);
        if (found) {
            return member->name;
        }
    }
    for (GList *m = members; m != NULL; m = m->next) {
        PurpleConvChatBuddy *member = m->data;
        PurpleBuddy *buddy = gowhatsapp_member_buddy(account, member->name);
        const char *alias = buddy != NULL ? purple_buddy_get_contact_alias(buddy) : member->alias;
        if (names_match(alias, name) || names_match(member->alias, name)) {
            return member->name;
        }
    }
    return NULL;
}

// what a mute is, or is no longer
static const char *mute_described(member_mute mute, gboolean on) {
    switch (mute) {
    case MEMBER_MUTED: return on ? "muted everywhere" : "no longer muted everywhere";
    case MEMBER_MUTED_HERE: return on ? "muted in this group" : "no longer muted in this group";
    case MEMBER_MENTIONS_MUTED: return on ? "mentions muted everywhere" : "mentions no longer muted everywhere";
    case MEMBER_MENTIONS_MUTED_HERE: return on ? "mentions muted in this group" : "mentions no longer muted in this group";
    }
    return "";
}

// a member as the group lists them: the buddy's alias, else the member's own
static const char *member_label(PurpleAccount *account, PurpleConversation *conv, const char *member) {
    PurpleBuddy *buddy = gowhatsapp_member_buddy(account, member);
    if (buddy != NULL) {
        return purple_buddy_get_contact_alias(buddy);
    }
    PurpleConvChat *chat = conv != NULL && purple_conversation_get_type(conv) == PURPLE_CONV_TYPE_CHAT ? purple_conversation_get_chat_data(conv) : NULL;
    PurpleConvChatBuddy *cb = chat != NULL ? purple_conv_chat_cb_find(chat, member) : NULL;
    return cb != NULL && cb->alias != NULL ? cb->alias : member;
}

/*
 * ?mute [mentions] [MEMBER] [here], and ?unmute so: in a group, the member (by name or number), or
 * the member's mentions of the user, muted everywhere (a buddy only), or with "here" in this group
 * only; in a buddy's conversation, the buddy, everywhere. ?mute alone tells what is muted there.
 */
static int execute_command_mute(PurpleAccount *account, const gchar *message, const gchar *who, PurpleConversation *conv, gboolean on) {
    gboolean is_group = conv != NULL && purple_conversation_get_type(conv) == PURPLE_CONV_TYPE_CHAT;
    if (conv == NULL) {
        conv = purple_find_conversation_with_account(PURPLE_CONV_TYPE_IM, who, account);
    }
    gchar *rest = g_strstrip(g_strdup(strchr(message, ' ') != NULL ? strchr(message, ' ') : ""));
    gboolean mentions = FALSE;
    gboolean here = FALSE;
    if (g_str_has_prefix(rest, "mentions") && (rest[8] == '\0' || rest[8] == ' ')) {
        mentions = TRUE;
        memmove(rest, rest + 8, strlen(rest + 8) + 1);
        g_strstrip(rest);
    }
    if (is_group && (purple_strequal(rest, "here") || g_str_has_suffix(rest, " here"))) {
        here = TRUE;
        rest[strlen(rest) - 4] = '\0';
        g_strstrip(rest);
    }
    const gchar *chat = is_group ? who : NULL;
    const gchar *member = is_group ? (*rest != '\0' ? find_member(conv, rest) : NULL) : who;
    gchar *notice = NULL;
    if (on && !mentions && !here && *rest == '\0' && is_group) {
        // what is muted in the group
        GString *muted = g_string_new(NULL);
        PurpleConvChat *conv_chat = purple_conversation_get_chat_data(conv);
        for (GList *m = conv_chat != NULL ? purple_conv_chat_get_users(conv_chat) : NULL; m != NULL; m = m->next) {
            PurpleConvChatBuddy *cb = m->data;
            for (member_mute mute = MEMBER_MUTED; mute <= MEMBER_MENTIONS_MUTED_HERE; mute++) {
                if (gowhatsapp_member_mute_get(account, chat, cb->name, mute)) {
                    g_string_append_printf(muted, "\n%s: %s", member_label(account, conv, cb->name), mute_described(mute, TRUE));
                }
            }
        }
        notice = muted->len > 0 ? g_strdup_printf("Muted here:%s", muted->str) : g_strdup("Nobody is muted here.");
        g_string_free(muted, TRUE);
    } else if (member == NULL) {
        notice = g_strdup_printf("No member \"%s\" here. Write ?mute [mentions] MEMBER [here], or ?unmute so.", rest);
    } else {
        member_mute mute = mentions ? (here ? MEMBER_MENTIONS_MUTED_HERE : MEMBER_MENTIONS_MUTED) : (here ? MEMBER_MUTED_HERE : MEMBER_MUTED);
        if (!gowhatsapp_member_mute_possible(account, chat, member, mute)) {
            notice = g_strdup_printf(here ? "%s cannot be muted here: the group is not in the buddy list." : "%s is not a buddy: write \"here\" to mute in this group only.", rest);
        } else {
            gowhatsapp_member_mute_set(account, chat, member, mute, on);
            notice = g_strdup_printf("%s: %s.", member_label(account, conv, member), mute_described(mute, on));
        }
    }
    write_notice(conv, notice);
    g_free(notice);
    g_free(rest);
    return 0;
}

/*
 * Execute a command in the context of a conversation.
 */
int execute_command(PurpleConnection *pc, const gchar *message, const gchar *who, PurpleConversation *conv) {
    PurpleAccount *account = purple_connection_get_account(pc);
    switch (is_command(message)) {
        case GOWHATSAPP_COMMAND_VERSIONS: {
            conversation_write_versions(account, who, conv);
        } break;
        case GOWHATSAPP_COMMAND_CONTACTS: {
            gowhatsapp_go_get_contacts(account, TRUE);
        } break;
        case GOWHATSAPP_COMMAND_PARTICIPANTS: {
            return execute_command_participants(account, message, who, conv);
        } break;
        case GOWHATSAPP_COMMAND_PRESENCE: {
            execute_command_presence(account, pc, message);
        } break;
        case GOWHATSAPP_COMMAND_LOGOUT: {
            gowhatsapp_go_logout(account);
        } break;
        case GOWHATSAPP_COMMAND_MUTE:
        case GOWHATSAPP_COMMAND_UNMUTE: {
            // written as markup, unlike /mute's argument
            gchar *text = purple_markup_strip_html(message);
            int ret = execute_command_mute(account, text, who, conv, is_command(message) == GOWHATSAPP_COMMAND_MUTE);
            g_free(text);
            return ret;
        } break;
        default:
            // not a command – that is an error
            return -1;
    }
    return 0;
}

/*
 * /mute and /unmute, as libpurple's commands (as tdlib-purple has them): the same as ?mute and
 * ?unmute, which stay for front-ends passing text only, as protocol bridges do.
 */
static PurpleCmdId mute_cmd = 0;
static PurpleCmdId unmute_cmd = 0;

static PurpleCmdRet mute_command(PurpleConversation *conv, const gchar *cmd, gchar **args, gchar **error, void *data) {
    PurpleAccount *account = purple_conversation_get_account(conv);
    gboolean is_group = purple_conversation_get_type(conv) == PURPLE_CONV_TYPE_CHAT;
    const gchar *who = is_group ? purple_conversation_get_data(conv, "name") : purple_conversation_get_name(conv);
    if (who == NULL) {
        return PURPLE_CMD_RET_FAILED;
    }
    gchar *message = g_strdup_printf("?%s %s", cmd, args != NULL && args[0] != NULL ? args[0] : "");
    g_strstrip(message);
    execute_command_mute(account, message, who, conv, GPOINTER_TO_INT(data));
    g_free(message);
    return PURPLE_CMD_RET_OK;
}

void gowhatsapp_mute_commands_init(void) {
    PurpleCmdFlag flags = PURPLE_CMD_FLAG_CHAT | PURPLE_CMD_FLAG_IM | PURPLE_CMD_FLAG_PRPL_ONLY | PURPLE_CMD_FLAG_ALLOW_WRONG_ARGS;
    mute_cmd = purple_cmd_register("mute", "s", PURPLE_CMD_P_PRPL, flags, GOWHATSAPP_PRPL_ID, mute_command,
        "mute [mentions] [MEMBER] [here]: mutes a member of the group, or the member's mentions of you, everywhere or here only; alone, tells who is muted here. In a buddy's conversation, mutes the buddy.", GINT_TO_POINTER(TRUE));
    unmute_cmd = purple_cmd_register("unmute", "s", PURPLE_CMD_P_PRPL, flags, GOWHATSAPP_PRPL_ID, mute_command,
        "unmute [mentions] [MEMBER] [here]: undoes /mute.", GINT_TO_POINTER(FALSE));
}

void gowhatsapp_mute_commands_uninit(void) {
    if (mute_cmd != 0) {
        purple_cmd_unregister(mute_cmd);
        mute_cmd = 0;
    }
    if (unmute_cmd != 0) {
        purple_cmd_unregister(unmute_cmd);
        unmute_cmd = 0;
    }
}
