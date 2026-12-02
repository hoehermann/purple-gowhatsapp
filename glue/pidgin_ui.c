#include "pidgin_ui.h"
#include "gowhatsapp.h"

#ifdef GOWHATSAPP_PIDGIN_UI
#include <gmodule.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
// Pidgin 2 is built on GTK 2, whose headers use what GLib has deprecated since
G_GNUC_BEGIN_IGNORE_DEPRECATIONS
#include <gtkconv.h>
#include <gtkimhtml.h>
G_GNUC_END_IGNORE_DEPRECATIONS

/*
 * Pidgin's GtkIMHtml keeps a list of its pictures, each with the mark where it is.
 * The element's type is private to gtkimhtml.c; this is its layout in Pidgin 2.
 */
struct scalable_data {
    GtkIMHtmlScalable *scalable;
    GtkTextMark *mark;
};

static gboolean (*p_gtk_imhtml_class_register_protocol)(const char *name, gboolean (*activate)(GtkIMHtml *, GtkIMHtmlLink *), gboolean (*context_menu)(GtkIMHtml *, GtkIMHtmlLink *, GtkWidget *));
static const char *(*p_gtk_imhtml_link_get_url)(GtkIMHtmlLink *link);
static void (*p_gtk_imhtml_image_scale)(GtkIMHtmlScalable *scale, int width, int height);
static void (*p_gtk_image_set_from_pixbuf)(GtkImage *image, GdkPixbuf *pixbuf);
static void (*p_gtk_image_set_from_animation)(GtkImage *image, GdkPixbufAnimation *animation);
static GtkImageType (*p_gtk_image_get_storage_type)(GtkImage *image);
static void (*p_gtk_text_view_get_visible_rect)(GtkTextView *text_view, GdkRectangle *visible_rect);
static gint (*p_gtk_text_view_get_left_margin)(GtkTextView *text_view);
static gint (*p_gtk_text_view_get_right_margin)(GtkTextView *text_view);
static GtkWidget *(*p_gtk_widget_get_parent)(GtkWidget *widget);
static void (*p_gtk_widget_set_tooltip_text)(GtkWidget *widget, const gchar *text);
static void (*p_gtk_imhtml_insert_html_at_iter)(GtkIMHtml *imhtml, const gchar *text, GtkIMHtmlOptions options, GtkTextIter *iter);
static void (*p_gtk_text_buffer_get_iter_at_mark)(GtkTextBuffer *buffer, GtkTextIter *iter, GtkTextMark *mark);
static gboolean (*p_gtk_text_iter_forward_char)(GtkTextIter *iter);
static GtkTextMark *(*p_gtk_text_buffer_create_mark)(GtkTextBuffer *buffer, const gchar *mark_name, const GtkTextIter *where, gboolean left_gravity);
static GtkTextMark *(*p_gtk_text_buffer_get_mark)(GtkTextBuffer *buffer, const gchar *name);
static void (*p_gtk_text_buffer_delete)(GtkTextBuffer *buffer, GtkTextIter *start, GtkTextIter *end);

static gboolean ui_available = FALSE;
static gowhatsapp_link_clicked_cb link_clicked_handler = NULL;

#define LOOK_UP(module, name) g_module_symbol(module, #name, (gpointer *)&p_##name)

static gboolean media_link_activated(GtkIMHtml *imhtml, GtkIMHtmlLink *link) {
    const char *url = p_gtk_imhtml_link_get_url(link);
    if (url != NULL && link_clicked_handler != NULL) {
        link_clicked_handler(url);
    }
    return TRUE;
}

gboolean gowhatsapp_pidgin_ui_init(gowhatsapp_link_clicked_cb link_clicked) {
    if (!purple_strequal(purple_core_get_ui(), "gtk-gaim")) {
        return FALSE;
    }
    GModule *self = g_module_open(NULL, 0);
    if (self == NULL) {
        return FALSE;
    }
    gboolean found =
        LOOK_UP(self, gtk_imhtml_class_register_protocol) &&
        LOOK_UP(self, gtk_imhtml_link_get_url) &&
        LOOK_UP(self, gtk_imhtml_image_scale) &&
        LOOK_UP(self, gtk_image_set_from_pixbuf) &&
        LOOK_UP(self, gtk_image_set_from_animation) &&
        LOOK_UP(self, gtk_image_get_storage_type) &&
        LOOK_UP(self, gtk_text_view_get_visible_rect) &&
        LOOK_UP(self, gtk_text_view_get_left_margin) &&
        LOOK_UP(self, gtk_text_view_get_right_margin) &&
        LOOK_UP(self, gtk_widget_get_parent) &&
        LOOK_UP(self, gtk_widget_set_tooltip_text) &&
        LOOK_UP(self, gtk_imhtml_insert_html_at_iter) &&
        LOOK_UP(self, gtk_text_buffer_get_iter_at_mark) &&
        LOOK_UP(self, gtk_text_iter_forward_char) &&
        LOOK_UP(self, gtk_text_buffer_create_mark) &&
        LOOK_UP(self, gtk_text_buffer_get_mark) &&
        LOOK_UP(self, gtk_text_buffer_delete);
    g_module_close(self);
    if (!found) {
        purple_debug_warning(GOWHATSAPP_NAME, "Pidgin's functions not found, media are shown as links.\n");
        return FALSE;
    }
    link_clicked_handler = link_clicked;
    ui_available = p_gtk_imhtml_class_register_protocol(GOWHATSAPP_MEDIA_LINK_SCHEME, media_link_activated, NULL);
    return ui_available;
}

void gowhatsapp_pidgin_ui_uninit(void) {
    if (ui_available) {
        // registering without a handler unregisters
        p_gtk_imhtml_class_register_protocol(GOWHATSAPP_MEDIA_LINK_SCHEME, NULL, NULL);
        ui_available = FALSE;
    }
}

gboolean gowhatsapp_pidgin_ui_available(void) {
    return ui_available;
}

static GtkIMHtml *get_imhtml(PurpleConversation *conv) {
    if (!ui_available || conv == NULL) {
        return NULL;
    }
    PidginConversation *gtkconv = PIDGIN_CONVERSATION(conv);
    return gtkconv ? (GtkIMHtml *)gtkconv->imhtml : NULL;
}

/*
 * The room GtkIMHtml gives a picture, as it reckons it when the window is resized:
 * a bigger one is shown shrunk to fit.
 */
static gboolean get_room(GtkIMHtml *imhtml, int *width, int *height) {
    GdkRectangle rect;
    p_gtk_text_view_get_visible_rect((GtkTextView *)imhtml, &rect);
    *width = rect.width - p_gtk_text_view_get_left_margin((GtkTextView *)imhtml) - p_gtk_text_view_get_right_margin((GtkTextView *)imhtml);
    *height = rect.height;
    return *width > 1 && *height > 1;
}

gboolean gowhatsapp_pidgin_picture_room(PurpleConversation *conv, int *width, int *height) {
    GtkIMHtml *imhtml = get_imhtml(conv);
    return imhtml != NULL && get_room(imhtml, width, height);
}

static const char ANIMATION_KEY[] = "gowhatsapp-animation";

static void scale_animated(GtkIMHtmlScalable *scalable, int width, int height);

// where GtkIMHtml shows the picture for the image store's id; its animations are pictures of another type, unless written over a stand-in here
static struct scalable_data *find_scalable(GtkIMHtml *imhtml, int image_id) {
    for (GList *iter = imhtml->scalables; iter != NULL; iter = iter->next) {
        struct scalable_data *sd = iter->data;
        GtkIMHtmlScalable *scalable = sd ? sd->scalable : NULL;
        if (scalable != NULL && (scalable->scale == p_gtk_imhtml_image_scale || scalable->scale == scale_animated) && ((GtkIMHtmlImage *)scalable)->id == image_id) {
            return sd;
        }
    }
    return NULL;
}

static GtkIMHtmlImage *find_picture(GtkIMHtml *imhtml, int image_id) {
    struct scalable_data *sd = find_scalable(imhtml, image_id);
    return sd ? (GtkIMHtmlImage *)sd->scalable : NULL;
}

static char *mark_name_with(const char *mark_name, const char *end) {
    return g_strconcat(mark_name, end, NULL);
}

gboolean gowhatsapp_pidgin_insert_after_picture(PurpleConversation *conv, int image_id, const char *html, const char *mark_name) {
    GtkIMHtml *imhtml = get_imhtml(conv);
    struct scalable_data *sd = imhtml ? find_scalable(imhtml, image_id) : NULL;
    if (sd == NULL || sd->mark == NULL) {
        return FALSE;
    }
    GtkTextBuffer *buffer = imhtml->text_buffer;
    GtkTextIter iter;
    // GtkIMHtml's mark is right before the picture
    p_gtk_text_buffer_get_iter_at_mark(buffer, &iter, sd->mark);
    p_gtk_text_iter_forward_char(&iter);
    char *start = mark_name_with(mark_name, "-start");
    char *end = mark_name_with(mark_name, "-end");
    // what is inserted goes between them: the start stays before it, the end moves after it
    p_gtk_text_buffer_create_mark(buffer, start, &iter, TRUE);
    p_gtk_text_buffer_create_mark(buffer, end, &iter, FALSE);
    p_gtk_imhtml_insert_html_at_iter(imhtml, html, GTK_IMHTML_NO_SCROLL, &iter);
    g_free(start);
    g_free(end);
    return TRUE;
}

gboolean gowhatsapp_pidgin_replace_marked(PurpleConversation *conv, const char *mark_name, const char *html) {
    GtkIMHtml *imhtml = get_imhtml(conv);
    if (imhtml == NULL) {
        return FALSE;
    }
    GtkTextBuffer *buffer = imhtml->text_buffer;
    char *start_name = mark_name_with(mark_name, "-start");
    char *end_name = mark_name_with(mark_name, "-end");
    GtkTextMark *start = p_gtk_text_buffer_get_mark(buffer, start_name);
    GtkTextMark *end = p_gtk_text_buffer_get_mark(buffer, end_name);
    g_free(start_name);
    g_free(end_name);
    if (start == NULL || end == NULL) {
        return FALSE;
    }
    GtkTextIter from, to;
    p_gtk_text_buffer_get_iter_at_mark(buffer, &from, start);
    p_gtk_text_buffer_get_iter_at_mark(buffer, &to, end);
    p_gtk_text_buffer_delete(buffer, &from, &to);
    p_gtk_text_buffer_get_iter_at_mark(buffer, &from, start);
    p_gtk_imhtml_insert_html_at_iter(imhtml, html, GTK_IMHTML_NO_SCROLL, &from);
    return TRUE;
}

/*
 * GtkIMHtmlImage scales its still picture to the window; a picture written over its stand-in
 * may be an animation, which is shown as such whenever it fits.
 */
static void scale_animated(GtkIMHtmlScalable *scalable, int width, int height) {
    GtkIMHtmlImage *image = (GtkIMHtmlImage *)scalable;
    GdkPixbufAnimation *animation = g_object_get_data(G_OBJECT(image->image), ANIMATION_KEY);
    if (animation != NULL && image->width <= width && image->height <= height) {
        if (p_gtk_image_get_storage_type(image->image) != GTK_IMAGE_ANIMATION) {
            p_gtk_image_set_from_animation(image->image, animation);
        }
        return;
    }
    if (p_gtk_image_get_storage_type(image->image) != GTK_IMAGE_PIXBUF) {
        // Pidgin's scaling looks at the pixbuf shown
        p_gtk_image_set_from_pixbuf(image->image, image->pixbuf);
    }
    p_gtk_imhtml_image_scale(scalable, width, height);
}

// GdkPixbufAnimation is deprecated, but it is what Pidgin 2 shows animations with
G_GNUC_BEGIN_IGNORE_DEPRECATIONS
static GdkPixbufAnimation *load_animation(const char *path, const void *data, size_t size) {
    if (path != NULL && path[0]) {
        return gdk_pixbuf_animation_new_from_file(path, NULL);
    }
    if (data == NULL || size == 0) {
        return NULL;
    }
    GdkPixbufLoader *loader = gdk_pixbuf_loader_new();
    GdkPixbufAnimation *animation = NULL;
    gboolean written = gdk_pixbuf_loader_write(loader, data, size, NULL);
    if (gdk_pixbuf_loader_close(loader, NULL) && written) {
        animation = gdk_pixbuf_loader_get_animation(loader);
        if (animation != NULL) {
            g_object_ref(animation);
        }
    }
    g_object_unref(loader);
    return animation;
}

gboolean gowhatsapp_pidgin_replace_picture(PurpleConversation *conv, int image_id, const char *path, const void *data, size_t size, const char *name) {
    GtkIMHtml *imhtml = get_imhtml(conv);
    GtkIMHtmlImage *image = imhtml ? find_picture(imhtml, image_id) : NULL;
    if (image == NULL) {
        return FALSE;
    }
    GdkPixbufAnimation *animation = load_animation(path, data, size);
    if (animation == NULL) {
        return FALSE;
    }
    GdkPixbuf *still = gdk_pixbuf_animation_get_static_image(animation);
    g_object_ref(still);
    g_object_unref(image->pixbuf);
    image->pixbuf = still;
    image->width = gdk_pixbuf_get_width(still);
    image->height = gdk_pixbuf_get_height(still);
    // "Save Image..." suggests this name
    g_free(image->filename);
    image->filename = g_strdup(name);
    p_gtk_image_set_from_pixbuf(image->image, still);
    if (!gdk_pixbuf_animation_is_static_image(animation)) {
        g_object_set_data_full(G_OBJECT(image->image), ANIMATION_KEY, g_object_ref(animation), g_object_unref);
        image->scalable.scale = scale_animated;
    }
    g_object_unref(animation);
    int width, height;
    if (get_room(imhtml, &width, &height)) {
        image->scalable.scale(&image->scalable, width, height);
    }
    return TRUE;
}

G_GNUC_END_IGNORE_DEPRECATIONS

typedef struct {
    gowhatsapp_picture_clicked_cb clicked;
    gpointer data;
    GDestroyNotify destroy;
} picture_click;

static const char CLICK_KEY[] = "gowhatsapp-click";

static void picture_click_free(gpointer data) {
    picture_click *click = data;
    if (click->destroy != NULL) {
        click->destroy(click->data);
    }
    g_free(click);
}

static gboolean picture_pressed(GtkWidget *widget, GdkEventButton *event, gpointer data) {
    if (event->type != GDK_BUTTON_PRESS || event->button != 1) {
        // the right button is for Pidgin's own menu
        return FALSE;
    }
    picture_click *click = g_object_get_data(G_OBJECT(widget), CLICK_KEY);
    if (click != NULL) {
        click->clicked(click->data);
    }
    return TRUE;
}

static GtkWidget *picture_box(PurpleConversation *conv, int image_id) {
    GtkIMHtml *imhtml = get_imhtml(conv);
    GtkIMHtmlImage *image = imhtml ? find_picture(imhtml, image_id) : NULL;
    // the event box GtkIMHtml puts the picture in, which takes its clicks
    return image ? p_gtk_widget_get_parent((GtkWidget *)image->image) : NULL;
}

gboolean gowhatsapp_pidgin_picture_on_click(PurpleConversation *conv, int image_id, const char *tooltip, gowhatsapp_picture_clicked_cb clicked, gpointer data, GDestroyNotify destroy) {
    GtkWidget *box = picture_box(conv, image_id);
    if (box == NULL) {
        return FALSE;
    }
    picture_click *click = g_new0(picture_click, 1);
    click->clicked = clicked;
    click->data = data;
    click->destroy = destroy;
    // goes with the picture, when the conversation is closed or cleared
    g_object_set_data_full(G_OBJECT(box), CLICK_KEY, click, picture_click_free);
    g_signal_connect(G_OBJECT(box), "button-press-event", G_CALLBACK(picture_pressed), NULL);
    p_gtk_widget_set_tooltip_text(box, tooltip);
    return TRUE;
}

void gowhatsapp_pidgin_picture_set_tooltip(PurpleConversation *conv, int image_id, const char *tooltip) {
    GtkWidget *box = picture_box(conv, image_id);
    if (box != NULL) {
        p_gtk_widget_set_tooltip_text(box, tooltip);
    }
}

#else
// built without Pidgin's headers

gboolean gowhatsapp_pidgin_insert_after_picture(PurpleConversation *conv, int image_id, const char *html, const char *mark_name) {
    return FALSE;
}

gboolean gowhatsapp_pidgin_replace_marked(PurpleConversation *conv, const char *mark_name, const char *html) {
    return FALSE;
}

gboolean gowhatsapp_pidgin_ui_init(gowhatsapp_link_clicked_cb link_clicked) {
    return FALSE;
}

void gowhatsapp_pidgin_ui_uninit(void) {
}

gboolean gowhatsapp_pidgin_ui_available(void) {
    return FALSE;
}

gboolean gowhatsapp_pidgin_picture_room(PurpleConversation *conv, int *width, int *height) {
    return FALSE;
}

gboolean gowhatsapp_pidgin_replace_picture(PurpleConversation *conv, int image_id, const char *path, const void *data, size_t size, const char *name) {
    return FALSE;
}

gboolean gowhatsapp_pidgin_picture_on_click(PurpleConversation *conv, int image_id, const char *tooltip, gowhatsapp_picture_clicked_cb clicked, gpointer data, GDestroyNotify destroy) {
    if (destroy != NULL) {
        destroy(data);
    }
    return FALSE;
}

void gowhatsapp_pidgin_picture_set_tooltip(PurpleConversation *conv, int image_id, const char *tooltip) {
}
#endif
