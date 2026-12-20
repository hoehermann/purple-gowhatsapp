#include <purple.h>
//#include "glib/gstdio.h"
//#include <ft.h>

// TODO: have this separate for inclusion in cooperating plug-ins
typedef struct {
    uint32_t magic;
    size_t struct_size;
    GHashTable *metadata;
    void *data;
} PurpleFileTransferExtraData;
#define PURPLE_FILETRANSFER_EXTRADATA_MAGIC 0xF7ED4AD1 // File 7ransfer Extended Data 4 AutoDown1oader

#define PLUGIN_ID			"autodownload"
#define PLUGIN_NAME			"Autodownload"

/*
static void auto_accept_complete_cb(PurpleXfer *xfer, PurpleXfer *my) {
	char *message = g_strdup_printf("Autoaccepted file transfer of \"%s\" from \"%s\" completed.", xfer->filename, xfer->who);
	purple_notify_info(NULL, ("Autoaccept complete"), message, NULL);
	g_free(message);
}
*/

static void replace_placeholder(gpointer key, gpointer value, gpointer user_data) {
    char **text = user_data;
    // A NULL replacement value (e.g. an unset alias, filename or extension) must NOT reach
    // purple_strreplace: it asserts 'replacement != NULL', returns NULL, nulls *text, and the
    // resulting NULL path later crashes g_path_get_dirname. Coalesce NULL to "" and skip once
    // *text is NULL.
    if (*text == NULL) {
        return;
    }
    // the template uses the syntax $key, but key is without dollar
    char * dollarkey = g_strdup_printf("$%s", key);
    // NOTE: I am not using g_string_replace here since the GLib shipped with win32 Pidgin is ancient
    char *replaced = purple_strreplace(*text, dollarkey, value ? (const char *)value : "");
    g_free(dollarkey);
    g_free(*text);
    *text = replaced;
}

char * fill_template(const char *template, GHashTable *replacements) {
    time_t timestamp = time(NULL);
    char * timestamp_ms_str = g_hash_table_lookup(replacements, "timestamp_ms");
    if (timestamp_ms_str) {
        int64_t timestamp_ms = 0;
        if (sscanf(timestamp_ms_str, "%ld", &timestamp_ms) == 1) {
            timestamp = timestamp_ms/1000;
        }
    }
    // strfrtime first
    char *replaced = g_strdup(purple_utf8_strftime(template, localtime(&timestamp)));
    // TODO: it would be better to replace all $placeholer, not just those present in the hash table
    // if the table does not contain a key, use a default value
    // maybe offer some extended syntax, e.g. ${key:default}?
    g_hash_table_foreach(replacements, replace_placeholder, &replaced);
    g_hash_table_destroy(replacements);
    return replaced;
}

/*
#ifndef WIN32
#include <unistd.h> // for symlink
// TODO: for a cross-platform-solution, check out https://github.com/nyaosorg/go-windows-junction
void create_symlinks_recurse(char *path, char *aliased_path) {
    //purple_debug_info(GOWHATSAPP_NAME, "create_symlinks_recurse(%s, %s)…\n", aliased_path, path);
    if (path == NULL || aliased_path == NULL || strlen(path) <= 1 || strlen(aliased_path) <= 1) {
        // we reached / or . – stop recursion
        return;
    }
    char *parent_directory = g_path_get_dirname(path);
    char *aliased_parent_directory = g_path_get_dirname(aliased_path);
    create_symlinks_recurse(parent_directory, aliased_parent_directory);
    g_free(parent_directory);
    g_free(aliased_parent_directory);
    if (symlink(path, aliased_path) == 0) {
        purple_debug_info(PLUGIN_NAME, "Created symlink „%s“ → „%s“.\n", aliased_path, path);
        // TODO: return aliased path, show that in conversation window
    }
}

void create_symlinks(PurpleAccount *account, const char *template, time_t timestamp, const char *hash, const char *filename, const char *extension, const char *remote, const char *sender, const char *chat_alias, const char *buddy_alias, const char *messageid, PurpleMessageFlags flags) {
    // TODO: always store files with their hash, then provide symlink with the filename?
    char *aliased_path = gowhatsapp_attachment_fill_template(template, timestamp, hash, filename, extension, chat_alias, buddy_alias, chat_alias, buddy_alias, messageid, flags);
    char *path = gowhatsapp_attachment_fill_template(template, timestamp, hash, filename, extension, remote, sender, chat_alias, buddy_alias, messageid, flags);
    create_symlinks_recurse(path, aliased_path);
    g_free(aliased_path);
    g_free(path);
}
#endif
*/

/*
void download_to_templated_destination(gowhatsapp_message_t *gwamsg, const char *local_path_template) {
    const char *chat_alias = gwamsg->remoteJid;
    const char *buddy_alias = gwamsg->senderJid;
    PurpleBuddy *buddy = purple_blist_find_buddy(gwamsg->account, gwamsg->senderJid);
    if (buddy) {
        const char *alias = purple_buddy_get_alias(buddy);
        // do not use alias if it is NULL, empty or containing directory separator (characters unfit for use in file-system are not checked or escaped)
        if (alias != NULL && *alias != 0 && strchr(alias, '/') == NULL) {
            buddy_alias = alias;
        }
    }
    PurpleChat *chat = purple_blist_find_chat(gwamsg->account, gwamsg->remoteJid);
    if (chat) {
        const char *alias = purple_chat_get_name(chat);
        // do not use alias if it is NULL, empty or containing directory separator (characters unfit for use in file-system are not checked or escaped)
        if (alias != NULL && *alias != 0 && strchr(alias, '/') == NULL) {
            chat_alias = alias;
        }
    }
    if (purple_strequal(gwamsg->remoteJid, gwamsg->senderJid)) {
        // chat is contact (direct message)
        chat_alias = buddy_alias;
    } else {
        // group chat
    }
    // assume a contact sent this file
    PurpleMessageFlags flags = PURPLE_MESSAGE_RECV;
    if (purple_strequal(purple_account_get_username(gwamsg->account), gwamsg->senderJid)) {
        // we actually sent this file (from a different device)
        flags = PURPLE_MESSAGE_SEND | PURPLE_MESSAGE_REMOTE_SEND;
    }
    char *local_path = gowhatsapp_attachment_fill_template(local_path_template, gwamsg->timestamp, gwamsg->hash_hex, gwamsg->filename, gwamsg->extension, gwamsg->remoteJid, gwamsg->senderJid, chat_alias, buddy_alias, gwamsg->messageId, flags);
    char *error = gowhatsapp_go_download_attachment(gwamsg->account, local_path, gwamsg->download_handle);
    gowhatsapp_go_delete_handle(gwamsg->download_handle);
    if (error && error[0]) {
        gowhatsapp_display_text_message(gwamsg->account, gwamsg->senderJid, gwamsg->remoteJid, error, gwamsg->timestamp, gwamsg->isGroup, gwamsg->isOutgoing, gwamsg->name, PURPLE_MESSAGE_ERROR, gwamsg->messageId);
    } else {
        #ifndef WIN32
            // TODO: make configurable
            create_symlinks(gwamsg->account, local_path_template, gwamsg->timestamp, gwamsg->hash_hex, gwamsg->filename, gwamsg->extension, gwamsg->remoteJid, gwamsg->senderJid, chat_alias, buddy_alias, gwamsg->messageId, flags);
        #endif
		// TODO: make configurable
		// TODO
		/*
        const char *url_template = "$purple/autodownload/$remote/$filename$hash$extension";
        char *url = url_from_local_path(local_path);
        if (url_template && url_template[0]) {
            url = attachment_fill_template(url_template, gwamsg->timestamp, gwamsg->hash_hex, gwamsg->filename, gwamsg->extension, gwamsg->remoteJid, gwamsg->senderJid, chat_alias, buddy_alias, gwamsg->messageId, flags);
        }
        g_free(url);
		* /
    }
    g_free(error);
    g_free(local_path);
}
*/

static void file_recv_request_cb(PurpleXfer *xfer, gpointer handle) {
	PurpleAccount *account = xfer->account;
    if (xfer->data != NULL) {
        // NOTE: at this point, I do not actually know whether the data pointed to actually is a PurpleFileTransferExtendedData struct
        PurpleFileTransferExtraData *fted = xfer->data;
        if (fted->magic == PURPLE_FILETRANSFER_EXTRADATA_MAGIC) {
            const char * prpl_id = purple_account_get_protocol_id(account);
            g_hash_table_insert(fted->metadata, "protocolid", g_strdup(prpl_id));
            
	        PurplePlugin *prpl = purple_find_prpl(prpl_id);
            if (prpl && prpl->info && prpl->info->extra_info) {
                PurplePluginProtocolInfo * extra_info = prpl->info->extra_info;
                const char * list_icon = extra_info->list_icon(account, NULL);
                if (list_icon) {
                    g_hash_table_insert(fted->metadata, "icon", g_strdup(list_icon));
                }
            }

            {            
                // setup alias (this should be a separate function)
                // NOTE: compared to the original implementation specific to WhatsApp, this loses the contact/group/participant distinction
                const char *alias = xfer->who;
                PurpleBuddy *buddy = purple_find_buddy(account, xfer->who);
                if (buddy) {
                    const char *buddy_alias = purple_buddy_get_alias(buddy);
                    // do not use alias if it is NULL or empty; problematic characters are expected to be taken care of by download mechanism
                    if (buddy_alias != NULL && *buddy_alias != 0) {
                        alias = buddy_alias;
                    }
                }
                // NOTE: xfer->who can also refer to a chat
                // TODO: move away form purple_blist_find_chat – it returns NULL if account is not yet connected, but files can totally arrive during the catch-up phase
                PurpleChat *chat = purple_blist_find_chat(account, xfer->who);
                if (chat) {
                    const char *chat_alias = purple_chat_get_name(chat);
                    // do not use alias if it is NULL or empty; problematic characters are expected to be taken care of by download mechanism
                    if (chat_alias != NULL && *chat_alias != 0) {
                        alias = chat_alias;
                    }
                }
                g_hash_table_insert(fted->metadata, "alias", g_strdup(alias));
                g_hash_table_insert(fted->metadata, "who", g_strdup(xfer->who));
            }
            // TODO: this should be user-configurable, obviously
            char * template = "";
            char * filepath = fill_template(template, fted->metadata);
            purple_xfer_request_accepted(xfer, filepath);
            g_free(filepath);
        }
    }
}

static gboolean plugin_load(PurplePlugin *plugin) {
	purple_signal_connect(purple_xfers_get_handle(), "file-recv-request", plugin, PURPLE_CALLBACK(file_recv_request_cb), plugin);
	return TRUE;
}

static gboolean plugin_unload(PurplePlugin *plugin) {
	return TRUE;
}

static PurplePluginPrefFrame * get_plugin_pref_frame(PurplePlugin *plugin) {
	PurplePluginPrefFrame *frame = purple_plugin_pref_frame_new();
	// TODO
	/*
	PurplePluginPref *pref = purple_plugin_pref_new_with_name_and_label(PREF_PATH, _("Path to save the files in\n"
								"(Please provide the full path)"));
	purple_plugin_pref_frame_add(frame, pref);

	pref = purple_plugin_pref_new_with_name_and_label(PREF_STRANGER,
					_("When a file-transfer request arrives from a user who is\n"
                      "*not* on your buddy list:"));
	purple_plugin_pref_set_type(pref, PURPLE_PLUGIN_PREF_CHOICE);
	purple_plugin_pref_add_choice(pref, _("Ask"), GINT_TO_POINTER(FT_ASK));
	purple_plugin_pref_add_choice(pref, _("Auto Accept"), GINT_TO_POINTER(FT_ACCEPT));
	purple_plugin_pref_add_choice(pref, _("Auto Reject"), GINT_TO_POINTER(FT_REJECT));
	purple_plugin_pref_frame_add(frame, pref);

	pref = purple_plugin_pref_new_with_name_and_label(PREF_NOTIFY,
					_("Notify with a popup when an autoaccepted file transfer is complete\n"
					  "(only when there's no conversation with the sender)"));
	purple_plugin_pref_frame_add(frame, pref);

	pref = purple_plugin_pref_new_with_name_and_label(PREF_NEWDIR,
			_("Create a new directory for each user"));
	purple_plugin_pref_frame_add(frame, pref);

	pref = purple_plugin_pref_new_with_name_and_label(PREF_ESCAPE,
			_("Escape the filenames"));
	purple_plugin_pref_frame_add(frame, pref);
	*/

	return frame;
}

static PurplePluginUiInfo prefs_info = {
	.get_plugin_pref_frame = get_plugin_pref_frame
};

static PurplePluginInfo info = {
	PURPLE_PLUGIN_MAGIC,			/* Magic				*/
	PURPLE_MAJOR_VERSION,			/* Purple Major Version	*/
	PURPLE_MINOR_VERSION,			/* Purple Minor Version	*/
	.type = PURPLE_PLUGIN_STANDARD,			/* plugin type			*/
	.priority = PURPLE_PRIORITY_DEFAULT,			/* priority				*/

	.id = PLUGIN_ID,				/* plugin id			*/
	.name = PLUGIN_NAME,				/* name					*/
	.version = "TODO: version",			/* version				*/
	.summary = "TODO: summary",				/* summary				*/
	.description = "TODO: description",			/* description			*/
	.author = "Hermann Höhne <hoehermann@gmx.de>",				/* author				*/
	.homepage = "TODO: website",				/* website				*/

	.load = plugin_load,				/* load					*/
	.unload = plugin_unload,				/* unload				*/
	.prefs_info = &prefs_info,				/* prefs_info			*/
};

static void init_plugin(PurplePlugin *plugin) {
	// TODO
	//purple_prefs_add_none(PREF_PREFIX);
	//purple_prefs_add_string(PREF_PATH, dirname);
	//purple_prefs_add_bool(PREF_NOTIFY, TRUE);
}

PURPLE_INIT_PLUGIN(PLUGIN_STATIC_NAME, init_plugin, info)
