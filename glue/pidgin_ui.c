#include "pidgin_ui.h"
#include "gowhatsapp.h"

void gowhatsapp_fit_size(int *width, int *height, int max_width, int max_height) {
    if (*width <= max_width && *height <= max_height) {
        return;
    }
    double ratio_w = (double)max_width / *width;
    double ratio_h = (double)max_height / *height;
    double ratio = ratio_w < ratio_h ? ratio_w : ratio_h;
    *width = MAX((int)(*width * ratio), 1);
    *height = MAX((int)(*height * ratio), 1);
}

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
static PangoLayout *(*p_gtk_widget_create_pango_layout)(GtkWidget *widget, const gchar *text);
static void (*p_pango_layout_get_pixel_size)(PangoLayout *layout, int *width, int *height);
static void (*p_gtk_imhtml_insert_html_at_iter)(GtkIMHtml *imhtml, const gchar *text, GtkIMHtmlOptions options, GtkTextIter *iter);
static void (*p_gtk_text_buffer_get_iter_at_mark)(GtkTextBuffer *buffer, GtkTextIter *iter, GtkTextMark *mark);
static gboolean (*p_gtk_text_iter_forward_char)(GtkTextIter *iter);
static gboolean (*p_gtk_text_iter_forward_lines)(GtkTextIter *iter, gint count);
static gboolean (*p_gtk_text_iter_forward_to_line_end)(GtkTextIter *iter);
static gboolean (*p_gtk_text_iter_ends_line)(const GtkTextIter *iter);
static GtkTextMark *(*p_gtk_text_buffer_create_mark)(GtkTextBuffer *buffer, const gchar *mark_name, const GtkTextIter *where, gboolean left_gravity);
static GtkTextMark *(*p_gtk_text_buffer_get_mark)(GtkTextBuffer *buffer, const gchar *name);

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
        LOOK_UP(self, gtk_widget_create_pango_layout) &&
        LOOK_UP(self, pango_layout_get_pixel_size) &&
        LOOK_UP(self, gtk_imhtml_insert_html_at_iter) &&
        LOOK_UP(self, gtk_text_buffer_get_iter_at_mark) &&
        LOOK_UP(self, gtk_text_iter_forward_char) &&
        LOOK_UP(self, gtk_text_iter_forward_lines) &&
        LOOK_UP(self, gtk_text_iter_forward_to_line_end) &&
        LOOK_UP(self, gtk_text_iter_ends_line) &&
        LOOK_UP(self, gtk_text_buffer_create_mark) &&
        LOOK_UP(self, gtk_text_buffer_get_mark);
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

// the height of a line of the conversation's text, in its font; 0 if it cannot be told
static int line_height(GtkIMHtml *imhtml) {
    PangoLayout *layout = p_gtk_widget_create_pango_layout((GtkWidget *)imhtml, "Ég");
    int height = 0;
    if (layout != NULL) {
        p_pango_layout_get_pixel_size(layout, NULL, &height);
        g_object_unref(layout);
    }
    return height;
}

void gowhatsapp_pidgin_picture_limits(PurpleConversation *conv, int *width, int *height) {
    GtkIMHtml *imhtml = get_imhtml(conv);
    int line = imhtml ? line_height(imhtml) : 0;
    int room_height;
    *height = GOWHATSAPP_PICTURE_LINES * (line > 0 ? line : GOWHATSAPP_DEFAULT_LINE_HEIGHT);
    if (imhtml == NULL || !get_room(imhtml, width, &room_height)) {
        *width = GOWHATSAPP_PICTURE_UNMEASURED_WIDTH * *height;
    }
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

static void insert_marked(GtkIMHtml *imhtml, GtkTextIter *at, const char *html, const char *mark_name);

gboolean gowhatsapp_pidgin_insert_after_picture(PurpleConversation *conv, int image_id, int lines, const char *html, const char *mark_name) {
    GtkIMHtml *imhtml = get_imhtml(conv);
    struct scalable_data *sd = imhtml ? find_scalable(imhtml, image_id) : NULL;
    if (sd == NULL || sd->mark == NULL) {
        return FALSE;
    }
    GtkTextIter iter;
    // GtkIMHtml's mark is right before the picture
    p_gtk_text_buffer_get_iter_at_mark(imhtml->text_buffer, &iter, sd->mark);
    p_gtk_text_iter_forward_char(&iter);
    if (lines > 0) {
        // to the end of the last of the lines below the picture
        p_gtk_text_iter_forward_lines(&iter, lines);
        if (!p_gtk_text_iter_ends_line(&iter)) {
            p_gtk_text_iter_forward_to_line_end(&iter);
        }
    }
    insert_marked(imhtml, &iter, html, mark_name);
    return TRUE;
}

gboolean gowhatsapp_pidgin_insert_after_marked(PurpleConversation *conv, const char *after_mark_name, const char *html, const char *mark_name) {
    GtkIMHtml *imhtml = get_imhtml(conv);
    char *end_name = imhtml ? mark_name_with(after_mark_name, "-end") : NULL;
    GtkTextMark *end = end_name ? p_gtk_text_buffer_get_mark(imhtml->text_buffer, end_name) : NULL;
    g_free(end_name);
    if (end == NULL) {
        return FALSE;
    }
    GtkTextIter iter;
    p_gtk_text_buffer_get_iter_at_mark(imhtml->text_buffer, &iter, end);
    insert_marked(imhtml, &iter, html, mark_name);
    return TRUE;
}

static void insert_marked(GtkIMHtml *imhtml, GtkTextIter *at, const char *html, const char *mark_name) {
    GtkTextBuffer *buffer = imhtml->text_buffer;
    GtkTextIter iter = *at;
    char *start = mark_name_with(mark_name, "-start");
    char *end = mark_name_with(mark_name, "-end");
    // what is inserted goes between them: the start stays before it, the end moves after it
    p_gtk_text_buffer_create_mark(buffer, start, &iter, TRUE);
    p_gtk_text_buffer_create_mark(buffer, end, &iter, FALSE);
    p_gtk_imhtml_insert_html_at_iter(imhtml, html, GTK_IMHTML_NO_SCROLL, &iter);
    g_free(start);
    g_free(end);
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
/*
 * The picture in the file, decoded in the size it is shown in: what the file says its size is, read
 * before anything is decoded, cut down to the limits. One fitting them as it is may be an animation.
 * One whose size is beyond belief is not decoded.
 */
// The size a picture is shown in; FALSE if it would be shrunk so much it is not to be decoded
static gboolean shown_size(PurpleConversation *conv, int width, int height, int *shown_width, int *shown_height) {
    int max_width, max_height;
    gowhatsapp_pidgin_picture_limits(conv, &max_width, &max_height);
    *shown_width = width;
    *shown_height = height;
    gowhatsapp_fit_size(shown_width, shown_height, max_width, max_height);
    return width > 0 && height > 0 && (gint64)width * height <= GOWHATSAPP_PICTURE_PIXELS_MAX &&
        (gint64)width <= (gint64)*shown_width * GOWHATSAPP_PICTURE_SHRINK_MAX && (gint64)height <= (gint64)*shown_height * GOWHATSAPP_PICTURE_SHRINK_MAX;
}

static gboolean load_picture(PurpleConversation *conv, const char *path, GdkPixbuf **still, GdkPixbufAnimation **animation) {
    *still = NULL;
    *animation = NULL;
    int width = 0, height = 0;
    int shown_width, shown_height;
    if (path == NULL || gdk_pixbuf_get_file_info(path, &width, &height) == NULL || !shown_size(conv, width, height, &shown_width, &shown_height)) {
        purple_debug_warning(GOWHATSAPP_NAME, "Not showing %s, of %d×%d.\n", path ? path : "nothing", width, height);
        return FALSE;
    }
    if (shown_width == width && shown_height == height) {
        *animation = gdk_pixbuf_animation_new_from_file(path, NULL);
        if (*animation == NULL) {
            return FALSE;
        }
        *still = g_object_ref(gdk_pixbuf_animation_get_static_image(*animation));
        if (gdk_pixbuf_animation_is_static_image(*animation)) {
            g_object_unref(*animation);
            *animation = NULL;
        }
        return TRUE;
    }
    // the JPEG loader scales as it decodes: what is not shown is not held either
    *still = gdk_pixbuf_new_from_file_at_scale(path, shown_width, shown_height, TRUE, NULL);
    return *still != NULL;
}

static void set_picture(GtkIMHtml *imhtml, GtkIMHtmlImage *image, GdkPixbuf *still, GdkPixbufAnimation *animation, const char *name);

gboolean gowhatsapp_pidgin_replace_picture(PurpleConversation *conv, int image_id, const char *path, const char *name) {
    GtkIMHtml *imhtml = get_imhtml(conv);
    GtkIMHtmlImage *image = imhtml ? find_picture(imhtml, image_id) : NULL;
    if (image == NULL) {
        return FALSE;
    }
    GdkPixbuf *still;
    GdkPixbufAnimation *animation;
    if (!load_picture(conv, path, &still, &animation)) {
        return FALSE;
    }
    set_picture(imhtml, image, still, animation, name);
    return TRUE;
}

gboolean gowhatsapp_pidgin_replace_picture_pixbuf(PurpleConversation *conv, int image_id, GdkPixbuf *pixbuf, const char *name) {
    GtkIMHtml *imhtml = get_imhtml(conv);
    GtkIMHtmlImage *image = imhtml ? find_picture(imhtml, image_id) : NULL;
    if (image == NULL || pixbuf == NULL) {
        return FALSE;
    }
    int width = gdk_pixbuf_get_width(pixbuf), height = gdk_pixbuf_get_height(pixbuf);
    int max_width, max_height;
    gowhatsapp_pidgin_picture_limits(conv, &max_width, &max_height);
    gowhatsapp_fit_size(&width, &height, max_width, max_height);
    GdkPixbuf *shown = (width == gdk_pixbuf_get_width(pixbuf) && height == gdk_pixbuf_get_height(pixbuf))
        ? g_object_ref(pixbuf) : gdk_pixbuf_scale_simple(pixbuf, width, height, GDK_INTERP_BILINEAR);
    if (shown == NULL) {
        return FALSE;
    }
    set_picture(imhtml, image, shown, NULL, name);
    return TRUE;
}

// Writes the picture over the one shown, which it takes the references of
static void set_picture(GtkIMHtml *imhtml, GtkIMHtmlImage *image, GdkPixbuf *still, GdkPixbufAnimation *animation, const char *name) {
    g_object_unref(image->pixbuf);
    image->pixbuf = still;
    image->width = gdk_pixbuf_get_width(still);
    image->height = gdk_pixbuf_get_height(still);
    // "Save Image..." suggests this name
    g_free(image->filename);
    image->filename = g_strdup(name);
    p_gtk_image_set_from_pixbuf(image->image, still);
    if (animation != NULL) {
        // the image's widget holds the animation from now on
        g_object_set_data_full(G_OBJECT(image->image), ANIMATION_KEY, animation, g_object_unref);
        image->scalable.scale = scale_animated;
    }
    int width, height;
    if (get_room(imhtml, &width, &height)) {
        image->scalable.scale(&image->scalable, width, height);
    }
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
        // the data goes with the picture, and there is none
        if (destroy != NULL) {
            destroy(data);
        }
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

gboolean gowhatsapp_pidgin_insert_after_picture(PurpleConversation *conv, int image_id, int lines, const char *html, const char *mark_name) {
    return FALSE;
}

gboolean gowhatsapp_pidgin_insert_after_marked(PurpleConversation *conv, const char *after_mark_name, const char *html, const char *mark_name) {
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

void gowhatsapp_pidgin_picture_limits(PurpleConversation *conv, int *width, int *height) {
    *height = GOWHATSAPP_PICTURE_LINES * GOWHATSAPP_DEFAULT_LINE_HEIGHT;
    *width = GOWHATSAPP_PICTURE_UNMEASURED_WIDTH * *height;
}

gboolean gowhatsapp_pidgin_replace_picture(PurpleConversation *conv, int image_id, const char *path, const char *name) {
    return FALSE;
}

gboolean gowhatsapp_pidgin_replace_picture_pixbuf(PurpleConversation *conv, int image_id, struct _GdkPixbuf *pixbuf, const char *name) {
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
