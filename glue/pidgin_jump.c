/*
 * Links to a message in Pidgin's conversation window: see pidgin_jump.h.
 */

#include "pidgin_jump.h"
#include "gowhatsapp.h"

#ifdef GOWHATSAPP_PIDGIN_UI
#include <gmodule.h>
#include <string.h>
// Pidgin 2 is built on GTK 2, whose headers use what GLib has deprecated since
G_GNUC_BEGIN_IGNORE_DEPRECATIONS
#include <gtkconv.h>
#include <gtkimhtml.h>
G_GNUC_END_IGNORE_DEPRECATIONS

static gboolean (*p_gtk_imhtml_class_register_protocol)(const char *name, gboolean (*activate)(GtkIMHtml *imhtml, GtkIMHtmlLink *link), gboolean (*context_menu)(GtkIMHtml *imhtml, GtkIMHtmlLink *link, GtkWidget *menu));
static const char *(*p_gtk_imhtml_link_get_url)(GtkIMHtmlLink *link);
static GtkTextMark *(*p_gtk_text_buffer_get_mark)(GtkTextBuffer *buffer, const gchar *name);
static void (*p_gtk_text_buffer_get_iter_at_mark)(GtkTextBuffer *buffer, GtkTextIter *iter, GtkTextMark *mark);
static gint (*p_gtk_text_iter_compare)(const GtkTextIter *lhs, const GtkTextIter *rhs);
static void (*p_gtk_text_view_scroll_to_mark)(GtkTextView *text_view, GtkTextMark *mark, gdouble within_margin, gboolean use_align, gdouble xalign, gdouble yalign);

#define LOOK_UP(module, name) g_module_symbol(module, #name, (gpointer *)&p_##name)

// where pidgin_edit.c marks the start and the end of each message it writes
#define MARK_START "gowhatsapp-start-"
#define MARK_END "gowhatsapp-end-"

static gboolean jump_links = FALSE;

int gowhatsapp_pidgin_jump_links(void) {
    return jump_links;
}

// Scrolls the very tab the link is in, as the message it names is shown there, if anywhere
static gboolean jump_link_clicked(GtkIMHtml *imhtml, GtkIMHtmlLink *link) {
    const char *url = p_gtk_imhtml_link_get_url(link);
    const char *last = url != NULL && g_str_has_prefix(url, GOWHATSAPP_JUMP_LINK_SCHEME) ? strrchr(url, '/') : NULL;
    char *id = last != NULL ? g_uri_unescape_string(last + 1, NULL) : NULL;
    if (id == NULL || *id == '\0') {
        purple_debug_warning(GOWHATSAPP_NAME, "Not a link to a message: %s\n", url != NULL ? url : "");
        g_free(id);
        return TRUE;
    }
    char *name = g_strconcat(MARK_START, id, NULL);
    GtkTextMark *mark = p_gtk_text_buffer_get_mark(imhtml->text_buffer, name);
    char *end_name = g_strconcat(MARK_END, id, NULL);
    GtkTextMark *end_mark = p_gtk_text_buffer_get_mark(imhtml->text_buffer, end_name);
    g_free(end_name);
    // the marks stay where the scrollback was cleared, the message between them gone
    GtkTextIter start, end;
    if (mark != NULL && end_mark != NULL) {
        p_gtk_text_buffer_get_iter_at_mark(imhtml->text_buffer, &start, mark);
        p_gtk_text_buffer_get_iter_at_mark(imhtml->text_buffer, &end, end_mark);
    }
    if (end_mark == NULL || (mark != NULL && p_gtk_text_iter_compare(&start, &end) >= 0)) {
        mark = NULL;
    }
    purple_debug_info(GOWHATSAPP_NAME, "Link to message %s clicked: %s.\n", id, mark != NULL ? "scrolled to it" : "not shown");
    if (mark != NULL) {
        p_gtk_text_view_scroll_to_mark((GtkTextView *)(imhtml), mark, 0, TRUE, 0, 0.3);
    } else {
        purple_notify_info(NULL, GOWHATSAPP_NAME, "The message is not shown", "It is no longer in this conversation's window.");
    }
    g_free(name);
    g_free(id);
    return TRUE;
}

void gowhatsapp_pidgin_jump_init(void) {
    if (!purple_strequal(purple_core_get_ui(), "gtk-gaim")) {
        return;
    }
    GModule *self = g_module_open(NULL, 0);
    if (self == NULL) {
        return;
    }
    gboolean found =
        LOOK_UP(self, gtk_imhtml_class_register_protocol) &&
        LOOK_UP(self, gtk_imhtml_link_get_url) &&
        LOOK_UP(self, gtk_text_buffer_get_mark) &&
        LOOK_UP(self, gtk_text_buffer_get_iter_at_mark) &&
        LOOK_UP(self, gtk_text_iter_compare) &&
        LOOK_UP(self, gtk_text_view_scroll_to_mark);
    g_module_close(self);
    jump_links = found && p_gtk_imhtml_class_register_protocol(GOWHATSAPP_JUMP_LINK_SCHEME, jump_link_clicked, NULL);
}

void gowhatsapp_pidgin_jump_uninit(void) {
    if (jump_links) {
        // registering a scheme without a handler removes it
        p_gtk_imhtml_class_register_protocol(GOWHATSAPP_JUMP_LINK_SCHEME, NULL, NULL);
        jump_links = FALSE;
    }
}

#else
// built without Pidgin's headers

void gowhatsapp_pidgin_jump_init(void) {
}

void gowhatsapp_pidgin_jump_uninit(void) {
}

int gowhatsapp_pidgin_jump_links(void) {
    return 0;
}

#endif
