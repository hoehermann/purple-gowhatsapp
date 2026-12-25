#include "pidgin_tab_menu.h"
#include "gowhatsapp.h"

#ifdef GOWHATSAPP_PIDGIN_UI

#include <gmodule.h>
#include <gtkconv.h>
#include <gtkconvwin.h>

/*
 * Pidgin's menu of a window's tabs is the notebook's own popup, which GTK opens on the right
 * button pressed on a tab: an item for each tab, then Pidgin's (Close other tabs, ...), which it
 * adds the first time, just after this. Pressed so, ahead of Pidgin and GTK, the items of the
 * conversation under the pointer are put right after the tabs' items, after a separator, so as to
 * be in the same place each time: made anew each time, as the conversation and its menu change.
 * Opened from the keyboard instead, the menu gets those of the tab in front. Picking one finds the
 * buddy or chat and its menu again, and the item by its labels, as either may have changed or gone
 * meanwhile.
 */

static GList *(*p_pidgin_conv_windows_get_list)(void);
static int (*p_pidgin_conv_get_tab_at_xy)(PidginWindow *win, int x, int y, gboolean *to_right);
static PidginConversation *(*p_pidgin_conv_window_get_gtkconv_at_index)(const PidginWindow *win, int index);
static PidginConversation *(*p_pidgin_conv_window_get_active_gtkconv)(const PidginWindow *win);
static GType (*p_gtk_widget_get_type)(void);
static GtkWidget *(*p_gtk_widget_get_parent)(GtkWidget *widget);
static void (*p_gtk_widget_show_all)(GtkWidget *widget);
static void (*p_gtk_widget_destroy)(GtkWidget *widget);
static void (*p_gtk_widget_set_sensitive)(GtkWidget *widget, gboolean sensitive);
static gint (*p_gtk_notebook_page_num)(GtkNotebook *notebook, GtkWidget *child);
static GtkWidget *(*p_gtk_menu_new)(void);
static GtkWidget *(*p_gtk_menu_item_new_with_label)(const gchar *label);
static GtkWidget *(*p_gtk_separator_menu_item_new)(void);
static void (*p_gtk_menu_item_set_submenu)(GtkMenuItem *menu_item, GtkWidget *submenu);
static void (*p_gtk_menu_shell_append)(GtkMenuShell *menu_shell, GtkWidget *child);
static void (*p_gtk_menu_shell_insert)(GtkMenuShell *menu_shell, GtkWidget *child, gint position);
static gint (*p_gtk_notebook_get_n_pages)(GtkNotebook *notebook);

#define LOOK_UP(module, name) g_module_symbol(module, #name, (gpointer *)&p_##name)

static guint press_signal = 0;
static gulong press_hook = 0;
static guint menu_signal = 0;
static gulong menu_hook = 0;

// the items put into a notebook's menu, to be taken out before it opens again
#define TAB_ITEMS_KEY "gowhatsapp-tab-items"

// a pick: which conversation, and the item's labels from the top of its menu
typedef struct {
    PurpleAccount *account;
    char *name;
    gboolean is_chat;
    GList *path; // of char *
} tab_pick;

static void tab_pick_free(gpointer data, GClosure *closure) {
    tab_pick *pick = data;
    g_free(pick->name);
    g_list_foreach(pick->path, (GFunc)g_free, NULL);
    g_list_free(pick->path);
    g_free(pick);
}

static void menu_free(GList *menu) {
    for (GList *m = menu; m != NULL; m = m->next) {
        PurpleMenuAction *action = m->data;
        if (action != NULL) {
            menu_free(action->children);
            purple_menu_action_free(action);
        }
    }
    g_list_free(menu);
}

// the buddy or chat of the conversation, whose menu the tab gets
static PurpleBlistNode *conversation_node(PurpleAccount *account, const char *name, gboolean is_chat) {
    if (is_chat) {
        return (PurpleBlistNode *)purple_blist_find_chat(account, name);
    }
    return (PurpleBlistNode *)purple_find_buddy(account, name);
}

// the protocol's items, then those plug-ins add, as the buddy list shows them
static GList *node_menu(PurpleAccount *account, PurpleBlistNode *node) {
    PurpleConnection *gc = purple_account_get_connection(account);
    PurplePlugin *prpl = gc != NULL ? purple_connection_get_prpl(gc) : NULL;
    PurplePluginProtocolInfo *info = prpl != NULL ? PURPLE_PLUGIN_PROTOCOL_INFO(prpl) : NULL;
    if (node == NULL) {
        return NULL;
    }
    GList *menu = info != NULL && info->blist_node_menu != NULL ? info->blist_node_menu(node) : NULL;
    purple_signal_emit(purple_blist_get_handle(), "blist-node-extended-menu", node, &menu);
    return menu;
}

static void tab_item_picked(GtkWidget *item, gpointer data) {
    tab_pick *pick = data;
    if (g_list_find(purple_accounts_get_all(), pick->account) == NULL) {
        return;
    }
    PurpleBlistNode *node = conversation_node(pick->account, pick->name, pick->is_chat);
    GList *menu = node_menu(pick->account, node);
    GList *level = menu;
    PurpleMenuAction *found = NULL;
    for (GList *p = pick->path; p != NULL; p = p->next) {
        found = NULL;
        for (GList *m = level; m != NULL; m = m->next) {
            PurpleMenuAction *action = m->data;
            if (action != NULL && purple_strequal(action->label, p->data)) {
                found = action;
                break;
            }
        }
        if (found == NULL) {
            break;
        }
        level = found->children;
    }
    if (found != NULL && found->callback != NULL) {
        ((void (*)(PurpleBlistNode *, gpointer))found->callback)(node, found->data);
    }
    menu_free(menu);
}

// into the GTK menu at the position, moved on, or at its end if NULL
static void put_item(GtkWidget *gtk_menu, GtkWidget *item, gint *position) {
    if (position != NULL) {
        p_gtk_menu_shell_insert((GtkMenuShell *)gtk_menu, item, (*position)++);
    } else {
        p_gtk_menu_shell_append((GtkMenuShell *)gtk_menu, item);
    }
}

/*
 * The items of the menu, into the GTK menu at the position (at its end if NULL), and each item made
 * kept in ours if given; labels said twice at one level are put once, the first.
 */
static void add_items(GtkWidget *gtk_menu, gint *position, GList *menu, PurpleConversation *conv, GList *path, GPtrArray *ours) {
    GHashTable *seen = g_hash_table_new(g_str_hash, g_str_equal);
    for (GList *m = menu; m != NULL; m = m->next) {
        PurpleMenuAction *action = m->data;
        if (action == NULL) {
            GtkWidget *separator = p_gtk_separator_menu_item_new();
            put_item(gtk_menu, separator, position);
            if (ours != NULL) {
                g_ptr_array_add(ours, separator);
            }
            continue;
        }
        // GLib 2.24, as bundled for Windows, has no g_hash_table_contains, add, nor g_list_copy_deep
        if (action->label == NULL || g_hash_table_lookup_extended(seen, action->label, NULL, NULL)) {
            continue;
        }
        g_hash_table_insert(seen, action->label, action->label);
        GtkWidget *item = p_gtk_menu_item_new_with_label(action->label);
        GList *item_path = NULL;
        for (GList *p = path; p != NULL; p = p->next) {
            item_path = g_list_append(item_path, g_strdup(p->data));
        }
        item_path = g_list_append(item_path, g_strdup(action->label));
        if (action->children != NULL) {
            GtkWidget *submenu = p_gtk_menu_new();
            add_items(submenu, NULL, action->children, conv, item_path, NULL);
            p_gtk_menu_item_set_submenu((GtkMenuItem *)item, submenu);
            g_list_foreach(item_path, (GFunc)g_free, NULL);
            g_list_free(item_path);
        } else if (action->callback != NULL) {
            tab_pick *pick = g_new0(tab_pick, 1);
            pick->account = purple_conversation_get_account(conv);
            pick->name = g_strdup(purple_conversation_get_name(conv));
            pick->is_chat = purple_conversation_get_type(conv) == PURPLE_CONV_TYPE_CHAT;
            pick->path = item_path;
            g_signal_connect_data(G_OBJECT(item), "activate", G_CALLBACK(tab_item_picked), pick, tab_pick_free, 0);
        } else {
            p_gtk_widget_set_sensitive(item, FALSE);
            g_list_foreach(item_path, (GFunc)g_free, NULL);
            g_list_free(item_path);
        }
        put_item(gtk_menu, item, position);
        if (ours != NULL) {
            g_ptr_array_add(ours, item);
        }
    }
    g_hash_table_destroy(seen);
}

// The items in the menu of the window's tabs made anew: those of the conversation, none if it is not ours
static void refill_menu(PidginWindow *win, PidginConversation *gtkconv) {
    GtkNotebook *tabs = (GtkNotebook *)win->notebook;
    GtkWidget *menu = tabs->menu;
    if (menu == NULL) {
        return;
    }
    GPtrArray *ours = g_object_get_data(G_OBJECT(menu), TAB_ITEMS_KEY);
    if (ours == NULL) {
        ours = g_ptr_array_new();
        g_object_set_data_full(G_OBJECT(menu), TAB_ITEMS_KEY, ours, (GDestroyNotify)g_ptr_array_unref);
    }
    for (guint i = 0; i < ours->len; i++) {
        p_gtk_widget_destroy(g_ptr_array_index(ours, i));
    }
    g_ptr_array_set_size(ours, 0);
    PurpleConversation *conv = gtkconv != NULL ? gtkconv->active_conv : NULL;
    PurpleAccount *account = conv != NULL ? purple_conversation_get_account(conv) : NULL;
    if (account == NULL || !purple_strequal(purple_account_get_protocol_id(account), GOWHATSAPP_PRPL_ID)) {
        return;
    }
    GList *items = node_menu(account, conversation_node(account, purple_conversation_get_name(conv), purple_conversation_get_type(conv) == PURPLE_CONV_TYPE_CHAT));
    if (items != NULL) {
        // after the tabs' items, one for each page
        gint position = p_gtk_notebook_get_n_pages(tabs);
        GtkWidget *separator = p_gtk_separator_menu_item_new();
        put_item(menu, separator, &position);
        g_ptr_array_add(ours, separator);
        add_items(menu, &position, items, conv, NULL, ours);
        for (guint i = 0; i < ours->len; i++) {
            p_gtk_widget_show_all(g_ptr_array_index(ours, i));
        }
    }
    menu_free(items);
}

// The conversation whose page is child, if widget is in its name bar
static PidginConversation *bar_pressed(PidginWindow *win, GtkWidget *child, GtkWidget *widget) {
    for (GList *c = win->gtkconvs; c != NULL; c = c->next) {
        PidginConversation *gtkconv = c->data;
        if (gtkconv->tab_cont != child || gtkconv->infopane_hbox == NULL) {
            continue;
        }
        // the event box around the bar
        GtkWidget *bar = p_gtk_widget_get_parent(gtkconv->infopane_hbox);
        for (GtkWidget *w = widget; w != NULL && w != child; w = p_gtk_widget_get_parent(w)) {
            if (w == bar || w == gtkconv->infopane_hbox) {
                return gtkconv;
            }
        }
        return NULL;
    }
    return NULL;
}

// The right button pressed on a window's tabs: ahead of Pidgin and of GTK, which opens the menu
static gboolean tabs_pressed(GSignalInvocationHint *hint, guint count, const GValue *params, gpointer data) {
    GtkWidget *widget = count > 1 ? g_value_get_object(&params[0]) : NULL;
    GdkEventButton *event = widget != NULL ? g_value_get_boxed(&params[1]) : NULL;
    if (event == NULL || event->type != GDK_BUTTON_PRESS || event->button != 3) {
        return TRUE;
    }
    // pressed on a tab's label or the icon beside it, the label's own widget has it first, and
    // the notebook only after; the close button keeps it, and no menu opens there, as in Pidgin
    for (GList *w = p_pidgin_conv_windows_get_list(); w != NULL; w = w->next) {
        PidginWindow *win = w->data;
        GtkNotebook *tabs = (GtkNotebook *)win->notebook;
        GtkWidget *child = NULL;
        GtkWidget *within = widget;
        while (within != NULL && within != win->notebook) {
            child = within;
            within = p_gtk_widget_get_parent(within);
        }
        if (within == NULL) {
            continue;
        }
        // a press in a tab's page has the page's own menu, but for the bar with the conversation's
        // name: a window of one conversation shows it instead of the tabs, and a chat's passes the
        // press on to the tabs, for their menu
        PidginConversation *in_bar = child != NULL ? bar_pressed(win, child, widget) : NULL;
        if (in_bar == NULL && (child != NULL ? p_gtk_notebook_page_num(tabs, child) >= 0 : event->window != tabs->event_window)) {
            break;
        }
        refill_menu(win, in_bar != NULL ? in_bar : p_pidgin_conv_window_get_gtkconv_at_index(win, p_pidgin_conv_get_tab_at_xy(win, event->x_root, event->y_root, NULL)));
        break;
    }
    return TRUE;
}

// The menu asked for by the keyboard, with the tabs focused: GTK opens it for the tab in front
static gboolean tabs_menu_asked(GSignalInvocationHint *hint, guint count, const GValue *params, gpointer data) {
    GtkWidget *widget = count > 0 ? g_value_get_object(&params[0]) : NULL;
    for (GList *w = p_pidgin_conv_windows_get_list(); w != NULL && widget != NULL; w = w->next) {
        PidginWindow *win = w->data;
        if (win->notebook == widget) {
            refill_menu(win, p_pidgin_conv_window_get_active_gtkconv(win));
            break;
        }
    }
    return TRUE;
}

void gowhatsapp_pidgin_tab_menu_init(PurplePlugin *plugin) {
    if (!purple_strequal(purple_core_get_ui(), "gtk-gaim") || press_hook != 0) {
        return;
    }
    GModule *self = g_module_open(NULL, 0);
    if (self == NULL) {
        return;
    }
    gboolean found =
        LOOK_UP(self, pidgin_conv_windows_get_list) &&
        LOOK_UP(self, pidgin_conv_get_tab_at_xy) &&
        LOOK_UP(self, pidgin_conv_window_get_gtkconv_at_index) &&
        LOOK_UP(self, pidgin_conv_window_get_active_gtkconv) &&
        LOOK_UP(self, gtk_widget_get_type) &&
        LOOK_UP(self, gtk_widget_get_parent) &&
        LOOK_UP(self, gtk_widget_show_all) &&
        LOOK_UP(self, gtk_widget_destroy) &&
        LOOK_UP(self, gtk_widget_set_sensitive) &&
        LOOK_UP(self, gtk_notebook_page_num) &&
        LOOK_UP(self, gtk_menu_new) &&
        LOOK_UP(self, gtk_menu_item_new_with_label) &&
        LOOK_UP(self, gtk_separator_menu_item_new) &&
        LOOK_UP(self, gtk_menu_item_set_submenu) &&
        LOOK_UP(self, gtk_menu_shell_append) &&
        LOOK_UP(self, gtk_menu_shell_insert) &&
        LOOK_UP(self, gtk_notebook_get_n_pages);
    g_module_close(self);
    if (!found) {
        purple_debug_warning(GOWHATSAPP_NAME, "Cannot add to the menu of tabs: some of Pidgin or GTK is not found\n");
        return;
    }
    press_signal = g_signal_lookup("button-press-event", p_gtk_widget_get_type());
    press_hook = press_signal ? g_signal_add_emission_hook(press_signal, 0, tabs_pressed, NULL, NULL) : 0;
    menu_signal = g_signal_lookup("popup-menu", p_gtk_widget_get_type());
    menu_hook = menu_signal ? g_signal_add_emission_hook(menu_signal, 0, tabs_menu_asked, NULL, NULL) : 0;
}

void gowhatsapp_pidgin_tab_menu_uninit(void) {
    if (press_hook != 0) {
        g_signal_remove_emission_hook(press_signal, press_hook);
        press_hook = 0;
    }
    if (menu_hook != 0) {
        g_signal_remove_emission_hook(menu_signal, menu_hook);
        menu_hook = 0;
    }
}

#else

void gowhatsapp_pidgin_tab_menu_init(PurplePlugin *plugin) {
}

void gowhatsapp_pidgin_tab_menu_uninit(void) {
}

#endif
