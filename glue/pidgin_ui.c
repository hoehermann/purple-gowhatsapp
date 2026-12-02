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
static gboolean (*p_gtk_text_iter_backward_to_tag_toggle)(GtkTextIter *iter, GtkTextTag *tag);
static GSList *(*p_gtk_text_iter_get_toggled_tags)(const GtkTextIter *iter, gboolean toggled_on);
static gint (*p_gtk_text_iter_compare)(const GtkTextIter *lhs, const GtkTextIter *rhs);
static void (*p_gtk_text_buffer_get_end_iter)(GtkTextBuffer *buffer, GtkTextIter *iter);
static void (*p_gtk_text_buffer_delete_mark)(GtkTextBuffer *buffer, GtkTextMark *mark);
static void (*p_gtk_text_buffer_move_mark)(GtkTextBuffer *buffer, GtkTextMark *mark, const GtkTextIter *where);
static void (*p_gtk_imhtml_delete)(GtkIMHtml *imhtml, GtkTextIter *start, GtkTextIter *end);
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
        LOOK_UP(self, gtk_text_iter_backward_to_tag_toggle) &&
        LOOK_UP(self, gtk_text_iter_get_toggled_tags) &&
        LOOK_UP(self, gtk_text_iter_compare) &&
        LOOK_UP(self, gtk_text_buffer_get_end_iter) &&
        LOOK_UP(self, gtk_text_buffer_delete_mark) &&
        LOOK_UP(self, gtk_text_buffer_move_mark) &&
        LOOK_UP(self, gtk_imhtml_delete) &&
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

static char *mark_name_with(const char *mark_name, const char *suffix) {
    return g_strconcat(mark_name, suffix, NULL);
}

static void put_mark(GtkTextBuffer *buffer, const char *mark_name, const char *suffix, const GtkTextIter *where, gboolean left_gravity) {
    char *name = mark_name_with(mark_name, suffix);
    GtkTextMark *old = p_gtk_text_buffer_get_mark(buffer, name);
    if (old != NULL) {
        p_gtk_text_buffer_delete_mark(buffer, old);
    }
    p_gtk_text_buffer_create_mark(buffer, name, where, left_gravity);
    g_free(name);
}

// so many tag toggles are looked at, back from the end, for a link just shown
#define LINK_SEARCH_TOGGLES 512

// where the last link to the URL starts, among the links GtkIMHtml tags (each tag has its URL as "link_url")
static gboolean find_link(GtkTextBuffer *buffer, const char *url, GtkTextIter *start) {
    GtkTextIter iter;
    p_gtk_text_buffer_get_end_iter(buffer, &iter);
    for (int toggles = 0; toggles < LINK_SEARCH_TOGGLES && p_gtk_text_iter_backward_to_tag_toggle(&iter, NULL); toggles++) {
        GSList *tags = p_gtk_text_iter_get_toggled_tags(&iter, TRUE);
        gboolean found = FALSE;
        for (GSList *tag = tags; tag != NULL && !found; tag = tag->next) {
            found = purple_strequal(g_object_get_data(G_OBJECT(tag->data), "link_url"), url);
        }
        g_slist_free(tags);
        if (found) {
            *start = iter;
            return TRUE;
        }
    }
    return FALSE;
}

/*
 * A message just shown gets marks around what this plug-in wrote, past the header Pidgin wrote
 * (its time and author): "-start" where its picture is, or else its first link, and "-end" at
 * the end of the conversation. Both stay where they are as text is inserted at them, as the next
 * message is, after the end.
 */
gboolean gowhatsapp_pidgin_mark_message(PurpleConversation *conv, int image_id, const char *first_url, const char *mark_name) {
    GtkIMHtml *imhtml = get_imhtml(conv);
    if (imhtml == NULL) {
        return FALSE;
    }
    GtkTextBuffer *buffer = imhtml->text_buffer;
    GtkTextIter start, end;
    struct scalable_data *sd = image_id ? find_scalable(imhtml, image_id) : NULL;
    if (sd != NULL && sd->mark != NULL) {
        // GtkIMHtml's mark is right before the picture
        p_gtk_text_buffer_get_iter_at_mark(buffer, &start, sd->mark);
    } else if (first_url == NULL || !find_link(buffer, first_url, &start)) {
        return FALSE;
    }
    p_gtk_text_buffer_get_end_iter(buffer, &end);
    put_mark(buffer, mark_name, "-start", &start, TRUE);
    put_mark(buffer, mark_name, "-end", &end, TRUE);
    return TRUE;
}

/*
 * Writes the message again, between its marks, as the html says now: its picture come, a note
 * on a file, a link come later. Pidgin's own pictures in what is written over go with it.
 */
gboolean gowhatsapp_pidgin_replace_message(PurpleConversation *conv, const char *mark_name, const char *html) {
    GtkIMHtml *imhtml = get_imhtml(conv);
    if (imhtml == NULL) {
        return FALSE;
    }
    GtkTextBuffer *buffer = imhtml->text_buffer;
    char *start_name = mark_name_with(mark_name, "-start");
    char *end_name = mark_name_with(mark_name, "-end");
    GtkTextMark *start_mark = p_gtk_text_buffer_get_mark(buffer, start_name);
    GtkTextMark *end_mark = p_gtk_text_buffer_get_mark(buffer, end_name);
    g_free(start_name);
    g_free(end_name);
    if (start_mark == NULL || end_mark == NULL) {
        return FALSE;
    }
    GtkTextIter start, end;
    p_gtk_text_buffer_get_iter_at_mark(buffer, &start, start_mark);
    p_gtk_text_buffer_get_iter_at_mark(buffer, &end, end_mark);
    if (p_gtk_text_iter_compare(&start, &end) >= 0) {
        // gone, as when Pidgin trimmed the conversation's oldest lines
        return FALSE;
    }
    p_gtk_imhtml_delete(imhtml, &start, &end);
    p_gtk_text_buffer_get_iter_at_mark(buffer, &start, start_mark);
    // what is inserted goes after the start, and the end after it
    GtkTextMark *after = p_gtk_text_buffer_create_mark(buffer, NULL, &start, FALSE);
    p_gtk_imhtml_insert_html_at_iter(imhtml, html, GTK_IMHTML_NO_SCROLL, &start);
    p_gtk_text_buffer_get_iter_at_mark(buffer, &end, after);
    p_gtk_text_buffer_move_mark(buffer, end_mark, &end);
    p_gtk_text_buffer_delete_mark(buffer, after);
    return TRUE;
}

/*
 * GtkIMHtmlImage scales its still picture to the window; an animation swapped in for it is
 * shown as such whenever it fits.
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
 * The size a picture is shown in; FALSE if it is too big for the font to be decoded, as its
 * header says, before anything of it is decoded.
 */
static gboolean shown_size(PurpleConversation *conv, int width, int height, int *shown_width, int *shown_height) {
    int max_width, max_height;
    gowhatsapp_pidgin_picture_limits(conv, &max_width, &max_height);
    *shown_width = width;
    *shown_height = height;
    gowhatsapp_fit_size(shown_width, shown_height, max_width, max_height);
    return width > 0 && height > 0 &&
        (gint64)height <= (gint64)GOWHATSAPP_PICTURE_SHRINK_MAX * max_height &&
        (gint64)width <= (gint64)GOWHATSAPP_PICTURE_SHRINK_MAX * GOWHATSAPP_PICTURE_UNMEASURED_WIDTH * max_height;
}

typedef struct {
    PurpleConversation *conv;
    int width, height; // as the picture's header says
    int shown_width, shown_height;
    gboolean refused;
} picture_load;

static void picture_size_prepared(GdkPixbufLoader *loader, int width, int height, gpointer data) {
    picture_load *load = data;
    load->width = width;
    load->height = height;
    if (!shown_size(load->conv, width, height, &load->shown_width, &load->shown_height)) {
        // stopped before anything is decoded, as gdk_pixbuf_get_file_info() stops it
        load->refused = TRUE;
        gdk_pixbuf_loader_set_size(loader, 0, 0);
    } else if (load->shown_width != width || load->shown_height != height) {
        // the JPEG loader scales as it decodes: what is not shown is not held either
        gdk_pixbuf_loader_set_size(loader, load->shown_width, load->shown_height);
    }
}

// so many frames of an animation are decoded at most, counted as they come
static int count_frames(GdkPixbufAnimation *animation, int most) {
    GTimeVal time = {0, 0};
    GdkPixbufAnimationIter *iter = gdk_pixbuf_animation_get_iter(animation, &time);
    GdkPixbuf *first = gdk_pixbuf_animation_iter_get_pixbuf(iter);
    int frames = 1;
    while (frames <= most && !gdk_pixbuf_animation_iter_on_currently_loading_frame(iter)) {
        int delay = gdk_pixbuf_animation_iter_get_delay_time(iter);
        if (delay < 0) {
            break;
        }
        g_time_val_add(&time, (glong)MAX(delay, 10) * 1000);
        gdk_pixbuf_animation_iter_advance(iter, &time);
        if (gdk_pixbuf_animation_iter_get_pixbuf(iter) == first) {
            // round again
            break;
        }
        frames++;
    }
    g_object_unref(iter);
    return frames;
}

/*
 * The picture in the file, decoded only by the loader of the type its sender says it is: a file
 * of another type fails, never reaching another loader. Its size is read from its header first,
 * and a picture beyond the limits is not decoded at all; one shown smaller than it is is decoded
 * in that size, a still. An animation shown in its own size stays one, within limits on its file
 * and its frames: their number is not in any header.
 */
gboolean gowhatsapp_pidgin_load_picture(PurpleConversation *conv, const char *path, const char *mimetype, GdkPixbuf **still, GdkPixbufAnimation **animation) {
    *still = NULL;
    *animation = NULL;
    gchar *contents = NULL;
    gsize length = 0;
    if (path == NULL || mimetype == NULL || !g_file_get_contents(path, &contents, &length, NULL)) {
        return FALSE;
    }
    gboolean animated_type = purple_strequal(mimetype, "image/gif") || purple_strequal(mimetype, "image/webp");
    if (animated_type && length > GOWHATSAPP_ANIMATION_BYTES_MAX) {
        purple_debug_warning(GOWHATSAPP_NAME, "Not showing %s, of %" G_GSIZE_FORMAT " bytes: too many for %s.\n", path, length, mimetype);
        g_free(contents);
        return FALSE;
    }
    GError *error = NULL;
    GdkPixbufLoader *loader = gdk_pixbuf_loader_new_with_mime_type(mimetype, &error);
    if (loader == NULL) {
        purple_debug_warning(GOWHATSAPP_NAME, "Not showing %s: %s\n", path, error ? error->message : mimetype);
        g_clear_error(&error);
        g_free(contents);
        return FALSE;
    }
    picture_load load = {conv, 0, 0, 0, 0, FALSE};
    g_signal_connect(loader, "size-prepared", G_CALLBACK(picture_size_prepared), &load);
    gboolean fine = TRUE;
    for (gsize at = 0; fine && at < length; at += GOWHATSAPP_PICTURE_CHUNK) {
        fine = gdk_pixbuf_loader_write(loader, (const guchar *)contents + at, MIN(GOWHATSAPP_PICTURE_CHUNK, length - at), NULL) && !load.refused;
        GdkPixbufAnimation *so_far = fine ? gdk_pixbuf_loader_get_animation(loader) : NULL;
        if (so_far != NULL && !gdk_pixbuf_animation_is_static_image(so_far) && count_frames(so_far, GOWHATSAPP_ANIMATION_FRAMES_MAX) > GOWHATSAPP_ANIMATION_FRAMES_MAX) {
            purple_debug_warning(GOWHATSAPP_NAME, "Not showing %s: more than %d frames.\n", path, GOWHATSAPP_ANIMATION_FRAMES_MAX);
            fine = FALSE;
        }
    }
    g_free(contents);
    // closed even when given up on, as a loader must be
    fine = gdk_pixbuf_loader_close(loader, fine ? &error : NULL) && fine;
    if (!fine) {
        purple_debug_warning(GOWHATSAPP_NAME, "Not showing %s, said to be %s, of %d×%d%s%s\n", path, mimetype, load.width, load.height,
            error ? ": " : ".", error ? error->message : "");
        g_clear_error(&error);
        g_object_unref(loader);
        return FALSE;
    }
    GdkPixbufAnimation *decoded = gdk_pixbuf_loader_get_animation(loader);
    if (decoded != NULL && !gdk_pixbuf_animation_is_static_image(decoded) &&
        load.shown_width == load.width && load.shown_height == load.height) {
        *animation = g_object_ref(decoded);
        *still = g_object_ref(gdk_pixbuf_animation_get_static_image(decoded));
    } else if (gdk_pixbuf_loader_get_pixbuf(loader) != NULL) {
        *still = g_object_ref(gdk_pixbuf_loader_get_pixbuf(loader));
    }
    g_object_unref(loader);
    return *still != NULL;
}

// Writes the picture over the one shown, keeping its own references
static void set_picture(GtkIMHtml *imhtml, GtkIMHtmlImage *image, GdkPixbuf *still, GdkPixbufAnimation *animation, const char *name) {
    g_object_unref(image->pixbuf);
    image->pixbuf = g_object_ref(still);
    image->width = gdk_pixbuf_get_width(still);
    image->height = gdk_pixbuf_get_height(still);
    // "Save Image..." suggests this name
    g_free(image->filename);
    image->filename = g_strdup(name);
    p_gtk_image_set_from_pixbuf(image->image, still);
    if (animation != NULL) {
        // the image's widget holds the animation from now on
        g_object_set_data_full(G_OBJECT(image->image), ANIMATION_KEY, g_object_ref(animation), g_object_unref);
        image->scalable.scale = scale_animated;
    }
    int width, height;
    if (get_room(imhtml, &width, &height)) {
        image->scalable.scale(&image->scalable, width, height);
    }
}

/*
 * An animation, which the image store cannot hold as such, written over the picture shown with
 * the image store's id; FALSE if there is none such.
 */
gboolean gowhatsapp_pidgin_show_animation(PurpleConversation *conv, int image_id, GdkPixbuf *still, GdkPixbufAnimation *animation, const char *name) {
    GtkIMHtml *imhtml = get_imhtml(conv);
    GtkIMHtmlImage *image = imhtml ? find_picture(imhtml, image_id) : NULL;
    if (image == NULL || still == NULL) {
        return FALSE;
    }
    set_picture(imhtml, image, still, animation, name);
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

gboolean gowhatsapp_pidgin_mark_message(PurpleConversation *conv, int image_id, const char *first_url, const char *mark_name) {
    return FALSE;
}

gboolean gowhatsapp_pidgin_replace_message(PurpleConversation *conv, const char *mark_name, const char *html) {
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

gboolean gowhatsapp_pidgin_load_picture(PurpleConversation *conv, const char *path, const char *mimetype, struct _GdkPixbuf **still, struct _GdkPixbufAnimation **animation) {
    *still = NULL;
    *animation = NULL;
    return FALSE;
}

gboolean gowhatsapp_pidgin_show_animation(PurpleConversation *conv, int image_id, struct _GdkPixbuf *still, struct _GdkPixbufAnimation *animation, const char *name) {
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
