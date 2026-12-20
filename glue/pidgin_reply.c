/*
 * Replying to a message in Pidgin's conversation window: see pidgin_reply.h.
 * Nothing here is WhatsApp's, to move into the Pidgin-UI library shared with tdlib-purple as it
 * is; the plug-in finds the message's sender and text, and sends the reply.
 */

#include "pidgin_reply.h"

#ifdef GOWHATSAPP_PIDGIN_UI
#include <gmodule.h>
#include <string.h>
// Pidgin 2 is built on GTK 2, whose headers use what GLib has deprecated since
G_GNUC_BEGIN_IGNORE_DEPRECATIONS
#include <gtkconv.h>
#include <gdk/gdkkeysyms.h>
G_GNUC_END_IGNORE_DEPRECATIONS

static PurpleConversationUiOps *(*p_pidgin_conversations_get_conv_ui_ops)(void);
static void *(*p_pidgin_conversations_get_handle)(void);
static GtkWidget *(*p_gtk_hbox_new)(gboolean homogeneous, gint spacing);
static GtkWidget *(*p_gtk_label_new)(const gchar *str);
static void (*p_gtk_label_set_markup)(GtkLabel *label, const gchar *str);
static void (*p_gtk_label_set_ellipsize)(GtkLabel *label, PangoEllipsizeMode mode);
static void (*p_gtk_misc_set_alignment)(GtkMisc *misc, gfloat xalign, gfloat yalign);
static GtkWidget *(*p_gtk_button_new_with_label)(const gchar *label);
static void (*p_gtk_button_set_relief)(GtkButton *button, GtkReliefStyle newstyle);
static void (*p_gtk_widget_set_tooltip_text)(GtkWidget *widget, const gchar *text);
static void (*p_gtk_box_pack_start)(GtkBox *box, GtkWidget *child, gboolean expand, gboolean fill, guint padding);
static void (*p_gtk_box_reorder_child)(GtkBox *box, GtkWidget *child, gint position);
static void (*p_gtk_container_child_get)(GtkContainer *container, GtkWidget *child, const gchar *first_prop_name, ...);
static GtkWidget *(*p_gtk_widget_get_parent)(GtkWidget *widget);
static GtkWidget *(*p_gtk_widget_get_toplevel)(GtkWidget *widget);
static GtkWidget *(*p_gtk_window_get_focus)(GtkWindow *window);
static void (*p_gtk_widget_show_all)(GtkWidget *widget);
static void (*p_gtk_widget_destroy)(GtkWidget *widget);
static void (*p_gtk_widget_grab_focus)(GtkWidget *widget);
static GtkWidget *(*p_gtk_separator_menu_item_new)(void);
static GtkWidget *(*p_gtk_menu_item_new_with_mnemonic)(const gchar *label);
static void (*p_gtk_menu_shell_append)(GtkMenuShell *menu_shell, GtkWidget *child);

#define LOOK_UP(module, name) g_module_symbol(module, #name, (gpointer *)&p_##name)

static gboolean ui_available = FALSE;
static pidgin_ui_reply_hook before_reply = NULL;
static guint connect_source = 0;

// with the PurpleConversation: the ID of the message answered, and the bar saying so
#define REPLY_TO_KEY "pidgin-ui-reply-to"
#define REPLY_BAR_KEY "pidgin-ui-reply-bar"
// with a conversation window, once Escape there may take a bar away
#define REPLY_KEYS_KEY "pidgin-ui-reply-keys"
// how much of the text answered the bar shows
#define SNIPPET_LENGTH 60

static PidginConversation *gtkconv_of(PurpleConversation *conv) {
    return ui_available && conv != NULL && purple_conversation_get_ui_ops(conv) == p_pidgin_conversations_get_conv_ui_ops() ? PIDGIN_CONVERSATION(conv) : NULL;
}

// The text's first line, cut short with "…" past SNIPPET_LENGTH characters
static char *snippet_of(const char *text) {
    const char *end = text + strcspn(text, "\r\n");
    char *line = g_strndup(text, end - text);
    if (!g_utf8_validate(line, -1, NULL)) {
        char *valid = g_utf8_make_valid(line, -1);
        g_free(line);
        line = valid;
    }
    if (g_utf8_strlen(line, -1) > SNIPPET_LENGTH || *end != '\0') {
        char *cut = g_utf8_substring(line, 0, MIN(g_utf8_strlen(line, -1), SNIPPET_LENGTH));
        g_free(line);
        line = g_strconcat(cut, "\xe2\x80\xa6", NULL);
        g_free(cut);
    }
    return line;
}

// The bar gone with its tab: the conversation, out of libpurple's list by now, still holds its data
static void bar_destroyed(GtkWidget *bar, gpointer data) {
    PurpleConversation *conv = data;
    if (purple_conversation_get_data(conv, REPLY_BAR_KEY) == bar) {
        purple_conversation_set_data(conv, REPLY_BAR_KEY, NULL);
        g_free(purple_conversation_get_data(conv, REPLY_TO_KEY));
        purple_conversation_set_data(conv, REPLY_TO_KEY, NULL);
    }
}

void pidgin_ui_reply_clear(PurpleConversation *conv) {
    if (conv == NULL) {
        return;
    }
    g_free(purple_conversation_get_data(conv, REPLY_TO_KEY));
    purple_conversation_set_data(conv, REPLY_TO_KEY, NULL);
    GtkWidget *bar = purple_conversation_get_data(conv, REPLY_BAR_KEY);
    purple_conversation_set_data(conv, REPLY_BAR_KEY, NULL);
    if (bar != NULL && ui_available) {
        p_gtk_widget_destroy(bar);
    }
}

char *pidgin_ui_reply_take(PurpleConversation *conv) {
    char *id = conv != NULL ? purple_conversation_get_data(conv, REPLY_TO_KEY) : NULL;
    if (id != NULL) {
        purple_conversation_set_data(conv, REPLY_TO_KEY, NULL);
        pidgin_ui_reply_clear(conv);
    }
    return id;
}

static void unreply_clicked(GtkButton *button, gpointer data) {
    PurpleConversation *conv = data;
    if (g_list_find(purple_get_conversations(), conv) != NULL) {
        pidgin_ui_reply_clear(conv);
        PidginConversation *gtkconv = gtkconv_of(conv);
        if (gtkconv != NULL) {
            p_gtk_widget_grab_focus(gtkconv->entry);
        }
    }
}

// Escape in an input field with a bar over it takes the bar away, before the window's accelerators see it
static gboolean window_key_pressed(GtkWidget *window, GdkEventKey *event, gpointer data) {
    if (event->keyval != GDK_Escape || (event->state & (GDK_CONTROL_MASK | GDK_SHIFT_MASK | GDK_MOD1_MASK))) {
        return FALSE;
    }
    GtkWidget *focus = p_gtk_window_get_focus((GtkWindow *)(window));
    if (focus != NULL && g_object_get_data((GObject *)(focus), PIDGIN_UI_ENTRY_EDIT_KEY) != NULL) {
        // a message edited in the input field: its own Escape first
        return FALSE;
    }
    for (GList *c = purple_get_conversations(); focus != NULL && c != NULL; c = c->next) {
        PidginConversation *gtkconv = gtkconv_of(c->data);
        if (gtkconv != NULL && gtkconv->entry == focus && purple_conversation_get_data(c->data, REPLY_BAR_KEY) != NULL) {
            pidgin_ui_reply_clear(c->data);
            return TRUE;
        }
    }
    return FALSE;
}

// Escape in the window holding the bar reaches window_key_pressed: also in another, a tab dragged there
static void watch_toplevel(GtkWidget *bar) {
    GtkWidget *window = p_gtk_widget_get_toplevel(bar);
    // GTK_WIDGET_TOPLEVEL() would check the type through gtk_object_get_type, not looked up
    if (window == NULL || !(((GtkObject *)(window))->flags & GTK_TOPLEVEL) || g_object_get_data((GObject *)(window), REPLY_KEYS_KEY) != NULL) {
        return;
    }
    g_signal_connect(window, "key-press-event", G_CALLBACK(window_key_pressed), NULL);
    g_object_set_data((GObject *)(window), REPLY_KEYS_KEY, GINT_TO_POINTER(1));
}

static void bar_moved(GtkWidget *bar, GtkWidget *previous, gpointer data) {
    watch_toplevel(bar);
}

void pidgin_ui_reply_set(PurpleConversation *conv, const char *id, const char *sender, const char *text) {
    PidginConversation *gtkconv = gtkconv_of(conv);
    GtkWidget *pane = gtkconv != NULL ? p_gtk_widget_get_parent(gtkconv->lower_hbox) : NULL;
    if (pane == NULL || id == NULL) {
        return;
    }
    // one bar to a pane: a contact's buddies may share one tab, its input field and all
    for (GList *c = purple_get_conversations(); c != NULL; c = c->next) {
        PidginConversation *other = gtkconv_of(c->data);
        if (other != NULL && other->entry == gtkconv->entry) {
            pidgin_ui_reply_clear(c->data);
        }
    }
    // the next message sent would be an edit's new text otherwise
    if (before_reply != NULL) {
        before_reply(conv);
    }
    purple_conversation_set_data(conv, REPLY_TO_KEY, g_strdup(id));

    char *snippet = snippet_of(text != NULL ? text : "");
    char *markup = g_markup_printf_escaped("Replying to <b>%s</b>: %s", sender != NULL ? sender : "", snippet);
    GtkWidget *bar = p_gtk_hbox_new(FALSE, 6);
    GtkWidget *label = p_gtk_label_new(NULL);
    p_gtk_label_set_markup((GtkLabel *)(label), markup);
    p_gtk_label_set_ellipsize((GtkLabel *)(label), PANGO_ELLIPSIZE_END);
    p_gtk_misc_set_alignment((GtkMisc *)(label), 0, 0.5);
    p_gtk_box_pack_start((GtkBox *)(bar), label, TRUE, TRUE, 0);
    GtkWidget *close = p_gtk_button_new_with_label("\xe2\x9c\x95");
    p_gtk_button_set_relief((GtkButton *)(close), GTK_RELIEF_NONE);
    p_gtk_widget_set_tooltip_text(close, "Don't reply");
    g_signal_connect(close, "clicked", G_CALLBACK(unreply_clicked), conv);
    p_gtk_box_pack_start((GtkBox *)(bar), close, FALSE, FALSE, 0);
    g_free(markup);
    g_free(snippet);

    // just over the input field and its toolbar
    gint position = 0;
    p_gtk_container_child_get((GtkContainer *)(pane), gtkconv->lower_hbox, "position", &position, NULL);
    p_gtk_box_pack_start((GtkBox *)(pane), bar, FALSE, FALSE, 0);
    p_gtk_box_reorder_child((GtkBox *)(pane), bar, position);
    g_signal_connect(bar, "destroy", G_CALLBACK(bar_destroyed), conv);
    purple_conversation_set_data(conv, REPLY_BAR_KEY, bar);
    p_gtk_widget_show_all(bar);

    watch_toplevel(bar);
    g_signal_connect(bar, "hierarchy-changed", G_CALLBACK(bar_moved), NULL);
    p_gtk_widget_grab_focus(gtkconv->entry);
}

typedef struct {
    PurpleConversation *conv;
    char *id;
    char *sender;
    char *text;
} reply_request;

static void reply_request_free(gpointer data, GClosure *closure) {
    reply_request *request = data;
    g_free(request->id);
    g_free(request->sender);
    g_free(request->text);
    g_free(request);
}

static void reply_chosen(GtkMenuItem *item, gpointer data) {
    reply_request *request = data;
    if (g_list_find(purple_get_conversations(), request->conv) != NULL) {
        pidgin_ui_reply_set(request->conv, request->id, request->sender, request->text);
    }
}

void pidgin_ui_reply_menu_item(PurpleConversation *conv, void *menu, const char *id, const char *sender, const char *text) {
    if (gtkconv_of(conv) == NULL || menu == NULL || id == NULL) {
        return;
    }
    reply_request *request = g_new0(reply_request, 1);
    request->conv = conv;
    request->id = g_strdup(id);
    request->sender = g_strdup(sender);
    request->text = g_strdup(text);
    GtkWidget *item = p_gtk_menu_item_new_with_mnemonic("_Reply");
    g_signal_connect_data(item, "activate", G_CALLBACK(reply_chosen), request, reply_request_free, 0);
    p_gtk_menu_shell_append((GtkMenuShell *)(menu), p_gtk_separator_menu_item_new());
    p_gtk_menu_shell_append((GtkMenuShell *)(menu), item);
    p_gtk_widget_show_all(menu);
}

// A conversation gone, maybe from a tab that stays with another's: its bar goes now, while it is still there
// A tab shared by a contact's buddies switched to another of them: the bar over its input field was the other's, given up
static void conversation_switched(PurpleConversation *conv, gpointer data) {
    PidginConversation *gtkconv = gtkconv_of(conv);
    for (GList *c = purple_get_conversations(); gtkconv != NULL && c != NULL; c = c->next) {
        PidginConversation *other = c->data != conv ? gtkconv_of(c->data) : NULL;
        if (other != NULL && other->entry == gtkconv->entry) {
            pidgin_ui_reply_clear(c->data);
        }
    }
}

static void deleting_conversation(PurpleConversation *conv, gpointer data) {
    pidgin_ui_reply_clear(conv);
}

// libpurple loads protocol plug-ins before it registers its conversations' signals, and Pidgin its own after
static gboolean connect_signals(gpointer plugin) {
    connect_source = 0;
    purple_signal_connect(purple_conversations_get_handle(), "deleting-conversation", plugin, PURPLE_CALLBACK(deleting_conversation), NULL);
    purple_signal_connect(p_pidgin_conversations_get_handle(), "conversation-switched", plugin, PURPLE_CALLBACK(conversation_switched), NULL);
    return FALSE;
}

void pidgin_ui_reply_init(void *plugin, pidgin_ui_reply_hook before) {
    if (!purple_strequal(purple_core_get_ui(), "gtk-gaim")) {
        return;
    }
    GModule *self = g_module_open(NULL, 0);
    if (self == NULL) {
        return;
    }
    ui_available =
        LOOK_UP(self, pidgin_conversations_get_conv_ui_ops) &&
        LOOK_UP(self, pidgin_conversations_get_handle) &&
        LOOK_UP(self, gtk_hbox_new) &&
        LOOK_UP(self, gtk_label_new) &&
        LOOK_UP(self, gtk_label_set_markup) &&
        LOOK_UP(self, gtk_label_set_ellipsize) &&
        LOOK_UP(self, gtk_misc_set_alignment) &&
        LOOK_UP(self, gtk_button_new_with_label) &&
        LOOK_UP(self, gtk_button_set_relief) &&
        LOOK_UP(self, gtk_widget_set_tooltip_text) &&
        LOOK_UP(self, gtk_box_pack_start) &&
        LOOK_UP(self, gtk_box_reorder_child) &&
        LOOK_UP(self, gtk_container_child_get) &&
        LOOK_UP(self, gtk_widget_get_parent) &&
        LOOK_UP(self, gtk_widget_get_toplevel) &&
        LOOK_UP(self, gtk_window_get_focus) &&
        LOOK_UP(self, gtk_widget_show_all) &&
        LOOK_UP(self, gtk_widget_destroy) &&
        LOOK_UP(self, gtk_widget_grab_focus) &&
        LOOK_UP(self, gtk_separator_menu_item_new) &&
        LOOK_UP(self, gtk_menu_item_new_with_mnemonic) &&
        LOOK_UP(self, gtk_menu_shell_append);
    g_module_close(self);
    if (ui_available) {
        before_reply = before;
        connect_source = g_idle_add(connect_signals, plugin);
    }
}

void pidgin_ui_reply_uninit(void) {
    if (!ui_available) {
        return;
    }
    for (GList *c = purple_get_conversations(); c != NULL; c = c->next) {
        PidginConversation *gtkconv = gtkconv_of(c->data);
        pidgin_ui_reply_clear(c->data);
        GtkWidget *window = gtkconv != NULL ? p_gtk_widget_get_toplevel(gtkconv->entry) : NULL;
        if (window != NULL && g_object_get_data((GObject *)(window), REPLY_KEYS_KEY) != NULL) {
            g_signal_handlers_disconnect_by_func(window, G_CALLBACK(window_key_pressed), NULL);
            g_object_set_data((GObject *)(window), REPLY_KEYS_KEY, NULL);
        }
    }
    if (connect_source) {
        g_source_remove(connect_source);
        connect_source = 0;
    }
    // the signals are disconnected with the plug-in's others
    before_reply = NULL;
    ui_available = FALSE;
}

#else
// built without Pidgin's headers

void pidgin_ui_reply_init(void *plugin, pidgin_ui_reply_hook before) {
}

void pidgin_ui_reply_uninit(void) {
}

void pidgin_ui_reply_menu_item(PurpleConversation *conv, void *menu, const char *id, const char *sender, const char *text) {
}

void pidgin_ui_reply_set(PurpleConversation *conv, const char *id, const char *sender, const char *text) {
}

char *pidgin_ui_reply_take(PurpleConversation *conv) {
    return NULL;
}

void pidgin_ui_reply_clear(PurpleConversation *conv) {
}

#endif
