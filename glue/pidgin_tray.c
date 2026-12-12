#include "pidgin_tray.h"
#include "gowhatsapp.h"

#ifdef GOWHATSAPP_PIDGIN_UI

#include <gmodule.h>
#include <gtkconv.h>

/*
 * Pidgin's tray icon (the docklet) blinks for, and a click on it opens, the conversations whose
 * unseen state is "text" for a buddy, but only "nick" (the user named) for a chat. A group's tab
 * newly marked "text" is raised to "nick" so: its tab is then coloured as one naming the user is.
 * Told again as updated, so the docklet, listening, looks anew. Seeing the tab clears it.
 */

static PurpleConversationUiOps *(*p_pidgin_conversations_get_conv_ui_ops)(void);

#define LOOK_UP(module, name) g_module_symbol(module, #name, (gpointer *)&p_##name)

static void *tray_handle = NULL;

static void conversation_updated(PurpleConversation *conv, PurpleConvUpdateType type, gpointer data) {
    if (type != PURPLE_CONV_UPDATE_UNSEEN ||
        purple_conversation_get_type(conv) != PURPLE_CONV_TYPE_CHAT ||
        purple_conversation_get_ui_ops(conv) != p_pidgin_conversations_get_conv_ui_ops()) {
        return;
    }
    PurpleAccount *account = purple_conversation_get_account(conv);
    if (!purple_strequal(purple_account_get_protocol_id(account), GOWHATSAPP_PRPL_ID)) {
        return;
    }
    PidginConversation *gtkconv = PIDGIN_CONVERSATION(conv);
    if (gtkconv == NULL || gtkconv->unseen_state != PIDGIN_UNSEEN_TEXT) {
        return;
    }
    gtkconv->unseen_state = PIDGIN_UNSEEN_NICK;
    purple_conversation_update(conv, PURPLE_CONV_UPDATE_UNSEEN);
}

void gowhatsapp_pidgin_tray_init(PurplePlugin *plugin) {
    if (!purple_strequal(purple_core_get_ui(), "gtk-gaim") || tray_handle != NULL) {
        return;
    }
    GModule *self = g_module_open(NULL, 0);
    if (self == NULL) {
        return;
    }
    gboolean found = LOOK_UP(self, pidgin_conversations_get_conv_ui_ops);
    g_module_close(self);
    if (!found) {
        purple_debug_warning(GOWHATSAPP_NAME, "Cannot alert the tray of groups' messages: some of Pidgin is not found\n");
        return;
    }
    tray_handle = plugin;
    purple_signal_connect(purple_conversations_get_handle(), "conversation-updated", plugin, PURPLE_CALLBACK(conversation_updated), NULL);
}

void gowhatsapp_pidgin_tray_uninit(void) {
    if (tray_handle != NULL) {
        purple_signal_disconnect(purple_conversations_get_handle(), "conversation-updated", tray_handle, PURPLE_CALLBACK(conversation_updated));
        tray_handle = NULL;
    }
}

#else

void gowhatsapp_pidgin_tray_init(PurplePlugin *plugin) {
}

void gowhatsapp_pidgin_tray_uninit(void) {
}

#endif
