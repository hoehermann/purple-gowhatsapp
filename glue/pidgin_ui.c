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
#include <glib/gstdio.h>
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
static GSList *(*p_gtk_text_iter_get_marks)(const GtkTextIter *iter);
static gboolean (*p_gtk_text_mark_get_deleted)(GtkTextMark *mark);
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

static void look_up_actions(GModule *self);
static void hook_menus(void);
static void unhook_menus(void);
static gboolean actions_available;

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
        LOOK_UP(self, gtk_text_iter_get_marks) &&
        LOOK_UP(self, gtk_text_mark_get_deleted) &&
        LOOK_UP(self, gtk_imhtml_delete) &&
        LOOK_UP(self, gtk_text_buffer_create_mark) &&
        LOOK_UP(self, gtk_text_buffer_get_mark);
    if (found) {
        look_up_actions(self);
    }
    g_module_close(self);
    if (!found) {
        purple_debug_warning(GOWHATSAPP_NAME, "Pidgin's functions not found, media are shown as links.\n");
        return FALSE;
    }
    link_clicked_handler = link_clicked;
    if (actions_available) {
        hook_menus();
    }
    ui_available = p_gtk_imhtml_class_register_protocol(GOWHATSAPP_MEDIA_LINK_SCHEME, media_link_activated, NULL);
    return ui_available;
}

void gowhatsapp_pidgin_ui_uninit(void) {
    if (ui_available) {
        // registering without a handler unregisters
        p_gtk_imhtml_class_register_protocol(GOWHATSAPP_MEDIA_LINK_SCHEME, NULL, NULL);
        ui_available = FALSE;
    }
    if (actions_available) {
        unhook_menus();
        actions_available = FALSE;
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
    /*
     * Other marks at its end, as the end of the whole message other code keeps, stay at its end:
     * left where the text is deleted, they would be before what is inserted.
     */
    GSList *at_end = p_gtk_text_iter_get_marks(&end);
    for (GSList *m = at_end; m != NULL; m = m->next) {
        g_object_ref(m->data);
    }
    p_gtk_imhtml_delete(imhtml, &start, &end);
    p_gtk_text_buffer_get_iter_at_mark(buffer, &start, start_mark);
    // what is inserted goes after the start, and the end after it
    GtkTextMark *after = p_gtk_text_buffer_create_mark(buffer, NULL, &start, FALSE);
    p_gtk_imhtml_insert_html_at_iter(imhtml, html, GTK_IMHTML_NO_SCROLL, &start);
    p_gtk_text_buffer_get_iter_at_mark(buffer, &end, after);
    p_gtk_text_buffer_move_mark(buffer, end_mark, &end);
    for (GSList *m = at_end; m != NULL; m = m->next) {
        GtkTextMark *mark = m->data;
        if (mark != end_mark && mark != start_mark && !p_gtk_text_mark_get_deleted(mark)) {
            p_gtk_text_buffer_move_mark(buffer, mark, &end);
        }
        g_object_unref(mark);
    }
    g_slist_free(at_end);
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
    gboolean shrink; // to the size it is shown in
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
    } else if (!load->shrink) {
        // in its own size, within the limits
        load->shown_width = width;
        load->shown_height = height;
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
gboolean gowhatsapp_pidgin_load_picture(PurpleConversation *conv, const char *path, const char *mimetype, gboolean shrink, GdkPixbuf **still, GdkPixbufAnimation **animation) {
    *still = NULL;
    *animation = NULL;
    FILE *file = path != NULL && mimetype != NULL ? g_fopen(path, "rb") : NULL;
    if (file == NULL) {
        return FALSE;
    }
    gboolean animated_type = purple_strequal(mimetype, "image/gif") || purple_strequal(mimetype, "image/webp");
    GError *error = NULL;
    GdkPixbufLoader *loader = gdk_pixbuf_loader_new_with_mime_type(mimetype, &error);
    if (loader == NULL) {
        purple_debug_warning(GOWHATSAPP_NAME, "Not showing %s: %s\n", path, error ? error->message : mimetype);
        g_clear_error(&error);
        fclose(file);
        return FALSE;
    }
    guchar *chunk = g_malloc(GOWHATSAPP_PICTURE_CHUNK);
    gsize length = 0, got;
    picture_load load = {conv, shrink, 0, 0, 0, 0, FALSE};
    g_signal_connect(loader, "size-prepared", G_CALLBACK(picture_size_prepared), &load);
    gboolean fine = TRUE;
    // read so much at a time: a file too big for an animation is refused before it is all read
    while (fine && (got = fread(chunk, 1, GOWHATSAPP_PICTURE_CHUNK, file)) > 0) {
        length += got;
        if (animated_type && length > GOWHATSAPP_ANIMATION_BYTES_MAX) {
            purple_debug_warning(GOWHATSAPP_NAME, "Not showing %s, of more than %d bytes: too many for %s.\n", path, GOWHATSAPP_ANIMATION_BYTES_MAX, mimetype);
            fine = FALSE;
            break;
        }
        fine = gdk_pixbuf_loader_write(loader, chunk, got, NULL) && !load.refused;
        GdkPixbufAnimation *so_far = fine ? gdk_pixbuf_loader_get_animation(loader) : NULL;
        if (so_far != NULL && !gdk_pixbuf_animation_is_static_image(so_far) && count_frames(so_far, GOWHATSAPP_ANIMATION_FRAMES_MAX) > GOWHATSAPP_ANIMATION_FRAMES_MAX) {
            purple_debug_warning(GOWHATSAPP_NAME, "Not showing %s: more than %d frames.\n", path, GOWHATSAPP_ANIMATION_FRAMES_MAX);
            fine = FALSE;
        }
    }
    fine = fine && !ferror(file);
    g_free(chunk);
    fclose(file);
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
 * A picture decoded here, and its animation if any, written over the stand-in shown with the image
 * store's id, which holds stand-ins only; FALSE if there is none such. The medium's own file is
 * what its menu and drag give (see below), not this.
 */
gboolean gowhatsapp_pidgin_show_picture(PurpleConversation *conv, int image_id, GdkPixbuf *still, GdkPixbufAnimation *animation, const char *name) {
    GtkIMHtml *imhtml = get_imhtml(conv);
    GtkIMHtmlImage *image = imhtml ? find_picture(imhtml, image_id) : NULL;
    if (image == NULL || still == NULL) {
        return FALSE;
    }
    set_picture(imhtml, image, still, animation, name);
    return TRUE;
}

G_GNUC_END_IGNORE_DEPRECATIONS

/*
 * What is done with a picture of this plug-in's own, each with the medium's own file, not the
 * picture shown: a click opens it, the items added to Pidgin's own menu of the picture open, save
 * or copy it, and it can be dragged out. The plug-in fetches the file first, if need be, and
 * hands it back (gowhatsapp_pidgin_save_file and the others below).
 */
static GtkWidget *(*p_gtk_menu_new)(void);
static GtkWidget *(*p_gtk_menu_item_new_with_mnemonic)(const gchar *label);
static void (*p_gtk_menu_shell_append)(GtkMenuShell *menu_shell, GtkWidget *child);
static void (*p_gtk_widget_show_all)(GtkWidget *widget);
static void (*p_gtk_menu_popup)(GtkMenu *menu, GtkWidget *parent_menu_shell, GtkWidget *parent_menu_item, GtkMenuPositionFunc func, gpointer data, guint button, guint32 activate_time);
static GtkWidget *(*p_gtk_file_chooser_dialog_new)(const gchar *title, GtkWindow *parent, GtkFileChooserAction action, const gchar *first_button_text, ...);
static void (*p_gtk_file_chooser_set_current_name)(GtkFileChooser *chooser, const gchar *name);
static void (*p_gtk_file_chooser_set_do_overwrite_confirmation)(GtkFileChooser *chooser, gboolean do_overwrite_confirmation);
static gchar *(*p_gtk_file_chooser_get_filename)(GtkFileChooser *chooser);
static gint (*p_gtk_dialog_run)(GtkDialog *dialog);
static void (*p_gtk_widget_destroy)(GtkWidget *widget);
static GtkClipboard *(*p_gtk_clipboard_get)(GdkAtom selection);
static gboolean (*p_gtk_clipboard_set_with_data)(GtkClipboard *clipboard, const GtkTargetEntry *targets, guint n_targets, GtkClipboardGetFunc get_func, GtkClipboardClearFunc clear_func, gpointer user_data);
static void (*p_gtk_clipboard_set_can_store)(GtkClipboard *clipboard, const GtkTargetEntry *targets, gint n_targets);
static GtkTargetList *(*p_gtk_target_list_new)(const GtkTargetEntry *targets, guint ntargets);
static void (*p_gtk_target_list_add)(GtkTargetList *list, GdkAtom target, guint flags, guint info);
static void (*p_gtk_target_list_add_uri_targets)(GtkTargetList *list, guint info);
static void (*p_gtk_target_list_add_image_targets)(GtkTargetList *list, guint info, gboolean writable);
static void (*p_gtk_target_list_add_text_targets)(GtkTargetList *list, guint info);
static void (*p_gtk_target_list_unref)(GtkTargetList *list);
static GtkTargetEntry *(*p_gtk_target_table_new_from_list)(GtkTargetList *list, gint *n_targets);
static void (*p_gtk_target_table_free)(GtkTargetEntry *targets, gint n_targets);
static void (*p_gtk_selection_data_set)(GtkSelectionData *selection_data, GdkAtom type, gint format, const guchar *data, gint length);
static gboolean (*p_gtk_selection_data_set_uris)(GtkSelectionData *selection_data, gchar **uris);
static gboolean (*p_gtk_selection_data_set_text)(GtkSelectionData *selection_data, const gchar *str, gint len);
static gboolean (*p_gtk_selection_data_set_pixbuf)(GtkSelectionData *selection_data, GdkPixbuf *pixbuf);
static GdkAtom (*p_gdk_atom_intern)(const gchar *atom_name, gboolean only_if_exists);
static void (*p_gtk_drag_source_set)(GtkWidget *widget, GdkModifierType start_button_mask, const GtkTargetEntry *targets, gint n_targets, GdkDragAction actions);
static void (*p_gtk_drag_source_set_target_list)(GtkWidget *widget, GtkTargetList *target_list);
static void (*p_gtk_drag_set_icon_pixbuf)(GdkDragContext *context, GdkPixbuf *pixbuf, gint hot_x, gint hot_y);
static GtkWidget *(*p_gtk_bin_get_child)(GtkBin *bin);
static GdkPixbuf *(*p_gtk_image_get_pixbuf)(GtkImage *image);
static GType (*p_gtk_widget_get_type)(void);
static GType (*p_gtk_menu_get_type)(void);
static GtkWidget *(*p_gtk_separator_menu_item_new)(void);

static gboolean actions_available = FALSE;

static void look_up_actions(GModule *self) {
    actions_available =
        LOOK_UP(self, gtk_menu_new) && LOOK_UP(self, gtk_menu_item_new_with_mnemonic) && LOOK_UP(self, gtk_menu_shell_append) &&
        LOOK_UP(self, gtk_widget_show_all) && LOOK_UP(self, gtk_menu_popup) && LOOK_UP(self, gtk_file_chooser_dialog_new) &&
        LOOK_UP(self, gtk_file_chooser_set_current_name) && LOOK_UP(self, gtk_file_chooser_set_do_overwrite_confirmation) &&
        LOOK_UP(self, gtk_file_chooser_get_filename) && LOOK_UP(self, gtk_dialog_run) && LOOK_UP(self, gtk_widget_destroy) &&
        LOOK_UP(self, gtk_clipboard_get) && LOOK_UP(self, gtk_clipboard_set_with_data) && LOOK_UP(self, gtk_clipboard_set_can_store) &&
        LOOK_UP(self, gtk_target_list_new) && LOOK_UP(self, gtk_target_list_add) && LOOK_UP(self, gtk_target_list_add_uri_targets) &&
        LOOK_UP(self, gtk_target_list_add_image_targets) && LOOK_UP(self, gtk_target_list_add_text_targets) &&
        LOOK_UP(self, gtk_target_list_unref) && LOOK_UP(self, gtk_target_table_new_from_list) && LOOK_UP(self, gtk_target_table_free) &&
        LOOK_UP(self, gtk_selection_data_set) && LOOK_UP(self, gtk_selection_data_set_uris) && LOOK_UP(self, gtk_selection_data_set_text) &&
        LOOK_UP(self, gtk_selection_data_set_pixbuf) && LOOK_UP(self, gdk_atom_intern) && LOOK_UP(self, gtk_drag_source_set) &&
        LOOK_UP(self, gtk_drag_source_set_target_list) && LOOK_UP(self, gtk_drag_set_icon_pixbuf) && LOOK_UP(self, gtk_bin_get_child) &&
        LOOK_UP(self, gtk_image_get_pixbuf) && LOOK_UP(self, gtk_widget_get_type) && LOOK_UP(self, gtk_menu_get_type) &&
        LOOK_UP(self, gtk_separator_menu_item_new);
    if (!actions_available) {
        purple_debug_warning(GOWHATSAPP_NAME, "Some of GTK is not found: pictures have no menu of their own, and cannot be dragged out.\n");
    }
}

typedef struct {
    gowhatsapp_picture_cb act;
    gpointer data;
    GDestroyNotify destroy;
    gboolean dragged; // since the button was pressed: no click then
} picture_actions;

static const char ACTIONS_KEY[] = "gowhatsapp-actions";

static void picture_actions_free(gpointer data) {
    picture_actions *actions = data;
    if (actions->destroy != NULL) {
        actions->destroy(actions->data);
    }
    g_free(actions);
}

static void act(GtkWidget *box, gowhatsapp_picture_action action) {
    picture_actions *actions = g_object_get_data(G_OBJECT(box), ACTIONS_KEY);
    if (actions != NULL) {
        actions->act(actions->data, action);
    }
}

static void menu_opened(GtkWidget *item, gpointer box) {
    act(box, GOWHATSAPP_PICTURE_OPEN);
}

static void menu_saved(GtkWidget *item, gpointer box) {
    act(box, GOWHATSAPP_PICTURE_SAVE);
}

static void menu_copied(GtkWidget *item, gpointer box) {
    act(box, GOWHATSAPP_PICTURE_COPY);
}

/*
 * Pidgin's menu of a picture is built by the picture's event box as the right button is let go
 * over it, with no signal to add to it: the picture is noted then, by a hook on all widgets'
 * events, and the plug-in's items go into the menu shown next, before the main loop is idle again.
 */
static GtkWidget *menu_box = NULL;
static guint menu_box_source = 0;
static guint event_signal = 0, show_signal = 0;
static gulong event_hook = 0, show_hook = 0;

static gboolean forget_menu_box(gpointer data) {
    if (menu_box != NULL) {
        g_object_unref(menu_box);
        menu_box = NULL;
    }
    menu_box_source = 0;
    return FALSE;
}

// forgets the picture before the main loop is idle, its own forgetting not left to come later
static void drop_menu_box(void) {
    if (menu_box_source) {
        g_source_remove(menu_box_source);
    }
    forget_menu_box(NULL);
}

static gboolean picture_event_seen(GSignalInvocationHint *hint, guint count, const GValue *params, gpointer data) {
    GtkWidget *box = count > 1 ? g_value_get_object(&params[0]) : NULL;
    GdkEvent *event = box ? g_value_get_boxed(&params[1]) : NULL;
    if (event != NULL && event->type == GDK_BUTTON_RELEASE && event->button.button == 3 && g_object_get_data(G_OBJECT(box), ACTIONS_KEY) != NULL) {
        drop_menu_box();
        menu_box = g_object_ref(box);
        menu_box_source = g_idle_add(forget_menu_box, NULL);
    }
    // kept for every event
    return TRUE;
}

static gboolean menu_shown(GSignalInvocationHint *hint, guint count, const GValue *params, gpointer data) {
    GtkWidget *menu = count > 0 ? g_value_get_object(&params[0]) : NULL;
    if (menu_box == NULL || menu == NULL || !g_type_check_instance_is_a((GTypeInstance *)menu, p_gtk_menu_get_type())) {
        return TRUE;
    }
    GtkWidget *box = menu_box;
    // Opened as the right button is let go, the menu would take that button for the one that
    // picks, and so would hand a click of any other on to the menu, closing it with nothing picked
    ((GtkMenuShell *)menu)->button = 0;
    struct {
        const char *label;
        GCallback activated;
    } items[] = {
        {"_Open File", G_CALLBACK(menu_opened)},
        {"Save _File...", G_CALLBACK(menu_saved)},
        {"_Copy File", G_CALLBACK(menu_copied)},
    };
    GtkWidget *separator = p_gtk_separator_menu_item_new();
    p_gtk_menu_shell_append((GtkMenuShell *)menu, separator);
    for (size_t i = 0; i < G_N_ELEMENTS(items); i++) {
        GtkWidget *item = p_gtk_menu_item_new_with_mnemonic(items[i].label);
        // the box outlives the menu, which goes once it is closed
        g_signal_connect_object(G_OBJECT(item), "activate", items[i].activated, box, 0);
        p_gtk_menu_shell_append((GtkMenuShell *)menu, item);
    }
    p_gtk_widget_show_all(menu);
    drop_menu_box();
    return TRUE;
}

static void hook_menus(void) {
    event_signal = g_signal_lookup("event", p_gtk_widget_get_type());
    show_signal = g_signal_lookup("show", p_gtk_widget_get_type());
    event_hook = event_signal ? g_signal_add_emission_hook(event_signal, 0, picture_event_seen, NULL, NULL) : 0;
    show_hook = show_signal ? g_signal_add_emission_hook(show_signal, 0, menu_shown, NULL, NULL) : 0;
}

static void unhook_menus(void) {
    if (event_hook) {
        g_signal_remove_emission_hook(event_signal, event_hook);
    }
    if (show_hook) {
        g_signal_remove_emission_hook(show_signal, show_hook);
    }
    event_hook = show_hook = 0;
    drop_menu_box();
}

static gboolean picture_pressed(GtkWidget *box, GdkEventButton *event, gpointer data) {
    picture_actions *actions = g_object_get_data(G_OBJECT(box), ACTIONS_KEY);
    if (actions != NULL && event->type == GDK_BUTTON_PRESS) {
        actions->dragged = FALSE;
    }
    // left to GTK, which starts a drag from it
    return FALSE;
}

static gboolean picture_released(GtkWidget *box, GdkEventButton *event, gpointer data) {
    picture_actions *actions = g_object_get_data(G_OBJECT(box), ACTIONS_KEY);
    if (actions == NULL) {
        return FALSE;
    }
    if (event->button == 1 && !actions->dragged) {
        actions->act(actions->data, GOWHATSAPP_PICTURE_OPEN);
        return TRUE;
    }
    // the right button's menu is Pidgin's, with the plug-in's items added
    return FALSE;
}

/*
 * A file given to another program, by the clipboard or a drop: most programs take the first form
 * they know, the file itself, then the picture, if it is one, then its path. File managers take
 * files copied in a form of their own.
 */
typedef struct {
    char *path;
    char *mimetype;
} given_file;

enum { GIVEN_URIS, GIVEN_GNOME_FILES, GIVEN_PICTURE, GIVEN_TEXT };
static const char GNOME_COPIED_FILES[] = "x-special/gnome-copied-files";

static void given_file_free(given_file *file) {
    if (file != NULL) {
        g_free(file->path);
        g_free(file->mimetype);
        g_free(file);
    }
}

static GtkTargetList *given_forms(gboolean clipboard) {
    GtkTargetList *forms = p_gtk_target_list_new(NULL, 0);
    p_gtk_target_list_add_uri_targets(forms, GIVEN_URIS);
    if (clipboard) {
        p_gtk_target_list_add(forms, p_gdk_atom_intern(GNOME_COPIED_FILES, FALSE), 0, GIVEN_GNOME_FILES);
    }
    p_gtk_target_list_add_image_targets(forms, GIVEN_PICTURE, TRUE);
    p_gtk_target_list_add_text_targets(forms, GIVEN_TEXT);
    return forms;
}

static void give_file(const given_file *file, GtkSelectionData *data, guint form) {
    char *uri = file && file->path ? g_filename_to_uri(file->path, NULL, NULL) : NULL;
    if (uri == NULL) {
        return;
    }
    switch (form) {
    case GIVEN_URIS: {
        gchar *uris[] = {uri, NULL};
        p_gtk_selection_data_set_uris(data, uris);
        break;
    }
    case GIVEN_GNOME_FILES: {
        // as Nautilus, and other file managers after it, put files copied there
        char *list = g_strconcat("copy\n", uri, NULL);
        p_gtk_selection_data_set(data, data->target, 8, (const guchar *)list, strlen(list));
        g_free(list);
        break;
    }
    case GIVEN_PICTURE: {
        // decoded as the type it is said to be, within the limits, in its own size
        GdkPixbuf *still = NULL;
        GdkPixbufAnimation *animation = NULL;
        if (gowhatsapp_pidgin_load_picture(NULL, file->path, file->mimetype, FALSE, &still, &animation)) {
            p_gtk_selection_data_set_pixbuf(data, still);
        }
        if (still != NULL) {
            g_object_unref(still);
        }
        if (animation != NULL) {
            g_object_unref(animation);
        }
        break;
    }
    case GIVEN_TEXT: {
        gchar *text = g_filename_to_utf8(file->path, -1, NULL, NULL, NULL);
        p_gtk_selection_data_set_text(data, text ? text : uri, -1);
        g_free(text);
        break;
    }
    }
    g_free(uri);
}

static void getting_copied_file(GtkClipboard *clipboard, GtkSelectionData *data, guint form, gpointer owner) {
    give_file(owner, data, form);
}

static void clearing_copied_file(GtkClipboard *clipboard, gpointer owner) {
    given_file_free(owner);
}

void gowhatsapp_pidgin_copy_file(const char *path, const char *mimetype) {
    if (!actions_available || path == NULL) {
        return;
    }
    given_file *file = g_new0(given_file, 1);
    file->path = g_strdup(path);
    file->mimetype = g_strdup(mimetype);
    GtkTargetList *forms = given_forms(TRUE);
    gint count = 0;
    GtkTargetEntry *table = p_gtk_target_table_new_from_list(forms, &count);
    GtkClipboard *clipboard = p_gtk_clipboard_get(GDK_SELECTION_CLIPBOARD);
    if (p_gtk_clipboard_set_with_data(clipboard, table, count, getting_copied_file, clearing_copied_file, file)) {
        // kept by a clipboard manager, if there is one, after Pidgin quits
        p_gtk_clipboard_set_can_store(clipboard, NULL, 0);
    } else {
        given_file_free(file);
    }
    p_gtk_target_table_free(table, count);
    p_gtk_target_list_unref(forms);
}

void gowhatsapp_pidgin_save_file(const char *path, const char *name) {
    if (!actions_available || path == NULL) {
        return;
    }
    GtkWidget *dialog = p_gtk_file_chooser_dialog_new("Save File", NULL, GTK_FILE_CHOOSER_ACTION_SAVE,
        GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL, GTK_STOCK_SAVE, GTK_RESPONSE_ACCEPT, NULL);
    p_gtk_file_chooser_set_do_overwrite_confirmation((GtkFileChooser *)dialog, TRUE);
    char *suggested = g_path_get_basename(name && name[0] ? name : path);
    p_gtk_file_chooser_set_current_name((GtkFileChooser *)dialog, suggested);
    g_free(suggested);
    char *target = p_gtk_dialog_run((GtkDialog *)dialog) == GTK_RESPONSE_ACCEPT ? p_gtk_file_chooser_get_filename((GtkFileChooser *)dialog) : NULL;
    p_gtk_widget_destroy(dialog);
    if (target == NULL) {
        return;
    }
    gchar *contents = NULL;
    gsize length = 0;
    GError *error = NULL;
    if (!g_file_get_contents(path, &contents, &length, &error) || !g_file_set_contents(target, contents, length, &error)) {
        purple_notify_error(NULL, "WhatsApp", "Cannot save the file", error ? error->message : target);
    }
    g_clear_error(&error);
    g_free(contents);
    g_free(target);
}

/*
 * A picture dragged out: its file is fetched as the drag begins, and waited for, a while, as the
 * drop asks for it.
 */
#define DRAG_WAIT_SECONDS 5
#define DRAG_ICON_SIZE 128

static struct {
    GtkWidget *box;
    char *key; // the picture's, as its data names it: a file for another picture, dragged before, is not this drag's
    gboolean ready; // fetched, or not to be had
    given_file *file;
} dragged = {NULL, NULL, FALSE, NULL};

void gowhatsapp_pidgin_drag_file(const char *key, const char *path, const char *mimetype) {
    if (dragged.key == NULL || !purple_strequal(key, dragged.key)) {
        return;
    }
    given_file_free(dragged.file);
    dragged.file = NULL;
    if (path != NULL) {
        dragged.file = g_new0(given_file, 1);
        dragged.file->path = g_strdup(path);
        dragged.file->mimetype = g_strdup(mimetype);
    }
    dragged.ready = TRUE;
}

static void drag_began(GtkWidget *box, GdkDragContext *context, gpointer data) {
    picture_actions *actions = g_object_get_data(G_OBJECT(box), ACTIONS_KEY);
    if (actions == NULL) {
        return;
    }
    actions->dragged = TRUE;
    given_file_free(dragged.file);
    dragged.file = NULL;
    dragged.box = box;
    g_free(dragged.key);
    dragged.key = g_strdup(actions->data);
    dragged.ready = FALSE;
    // the picture shown, smaller
    GtkWidget *image = p_gtk_bin_get_child((GtkBin *)box);
    GdkPixbuf *pixbuf = image && p_gtk_image_get_storage_type((GtkImage *)image) == GTK_IMAGE_PIXBUF ? p_gtk_image_get_pixbuf((GtkImage *)image) : NULL;
    if (pixbuf != NULL) {
        int width = gdk_pixbuf_get_width(pixbuf), height = gdk_pixbuf_get_height(pixbuf);
        gowhatsapp_fit_size(&width, &height, DRAG_ICON_SIZE, DRAG_ICON_SIZE);
        GdkPixbuf *icon = gdk_pixbuf_scale_simple(pixbuf, width, height, GDK_INTERP_BILINEAR);
        if (icon != NULL) {
            p_gtk_drag_set_icon_pixbuf(context, icon, width / 2, height / 2);
            g_object_unref(icon);
        }
    }
    actions->act(actions->data, GOWHATSAPP_PICTURE_DRAG);
}

static gboolean drag_wait_expired(gpointer data) {
    *(gboolean *)data = TRUE;
    return FALSE;
}

static void drag_data_getting(GtkWidget *box, GdkDragContext *context, GtkSelectionData *data, guint form, guint time, gpointer user_data) {
    if (dragged.box != box) {
        return;
    }
    if (!dragged.ready) {
        gboolean expired = FALSE;
        guint timer = g_timeout_add_seconds(DRAG_WAIT_SECONDS, drag_wait_expired, &expired);
        while (!dragged.ready && !expired) {
            g_main_context_iteration(NULL, TRUE);
        }
        if (!expired) {
            g_source_remove(timer);
        }
    }
    if (dragged.file == NULL) {
        purple_debug_info(GOWHATSAPP_NAME, "Nothing dropped: the file is not here%s.\n", dragged.ready ? "" : " yet");
        return;
    }
    give_file(dragged.file, data, form);
}

static void drag_ended(GtkWidget *box, GdkDragContext *context, gpointer data) {
    if (dragged.box == box) {
        dragged.box = NULL;
    }
}

static GtkWidget *picture_box(PurpleConversation *conv, int image_id) {
    GtkIMHtml *imhtml = get_imhtml(conv);
    GtkIMHtmlImage *image = imhtml ? find_picture(imhtml, image_id) : NULL;
    // the event box GtkIMHtml puts the picture in, which takes its clicks
    return image ? p_gtk_widget_get_parent((GtkWidget *)image->image) : NULL;
}

gboolean gowhatsapp_pidgin_picture_actions(PurpleConversation *conv, int image_id, const char *tooltip, gowhatsapp_picture_cb act_on, gpointer data, GDestroyNotify destroy) {
    GtkWidget *box = picture_box(conv, image_id);
    if (box == NULL) {
        // the data goes with the picture, and there is none
        if (destroy != NULL) {
            destroy(data);
        }
        return FALSE;
    }
    picture_actions *actions = g_new0(picture_actions, 1);
    actions->act = act_on;
    actions->data = data;
    actions->destroy = destroy;
    // goes with the picture, when the conversation is closed or cleared
    g_object_set_data_full(G_OBJECT(box), ACTIONS_KEY, actions, picture_actions_free);
    g_signal_connect(G_OBJECT(box), "button-press-event", G_CALLBACK(picture_pressed), NULL);
    g_signal_connect(G_OBJECT(box), "button-release-event", G_CALLBACK(picture_released), NULL);
    if (actions_available) {
        p_gtk_drag_source_set(box, GDK_BUTTON1_MASK, NULL, 0, GDK_ACTION_COPY);
        GtkTargetList *forms = given_forms(FALSE);
        p_gtk_drag_source_set_target_list(box, forms);
        p_gtk_target_list_unref(forms);
        g_signal_connect(G_OBJECT(box), "drag-begin", G_CALLBACK(drag_began), NULL);
        g_signal_connect(G_OBJECT(box), "drag-data-get", G_CALLBACK(drag_data_getting), NULL);
        g_signal_connect(G_OBJECT(box), "drag-end", G_CALLBACK(drag_ended), NULL);
    }
    p_gtk_widget_set_tooltip_text(box, tooltip);
    return TRUE;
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

gboolean gowhatsapp_pidgin_load_picture(PurpleConversation *conv, const char *path, const char *mimetype, gboolean shrink, struct _GdkPixbuf **still, struct _GdkPixbufAnimation **animation) {
    *still = NULL;
    *animation = NULL;
    return FALSE;
}

gboolean gowhatsapp_pidgin_show_picture(PurpleConversation *conv, int image_id, struct _GdkPixbuf *still, struct _GdkPixbufAnimation *animation, const char *name) {
    return FALSE;
}

void gowhatsapp_pidgin_save_file(const char *path, const char *name) {
}

void gowhatsapp_pidgin_copy_file(const char *path, const char *mimetype) {
}

void gowhatsapp_pidgin_drag_file(const char *key, const char *path, const char *mimetype) {
}

gboolean gowhatsapp_pidgin_picture_actions(PurpleConversation *conv, int image_id, const char *tooltip, gowhatsapp_picture_cb act_on, gpointer data, GDestroyNotify destroy) {
    if (destroy != NULL) {
        destroy(data);
    }
    return FALSE;
}

void gowhatsapp_pidgin_picture_set_tooltip(PurpleConversation *conv, int image_id, const char *tooltip) {
}
#endif
