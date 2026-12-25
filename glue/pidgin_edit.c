#include "pidgin_edit.h"
#include "log_time.h"
#include "gowhatsapp.h"
#include "libwhatsmeow.h"

#ifdef GOWHATSAPP_PIDGIN_UI
#include <gmodule.h>
#include <glib/gstdio.h>
#include <unistd.h>
// Pidgin 2 is built on GTK 2, whose headers use what GLib has deprecated since
G_GNUC_BEGIN_IGNORE_DEPRECATIONS
#include <gtkconv.h>
#include <gtkimhtml.h>
#include <gtkutils.h>
#include <gdk/gdkkeysyms.h>
G_GNUC_END_IGNORE_DEPRECATIONS

static void *(*p_pidgin_conversations_get_handle)(void);
static PurpleConversation *(*p_pidgin_conv_window_get_active_conversation)(const PidginWindow *win);
static GType (*p_gtk_text_view_get_type)(void);
static GtkTextMark *(*p_gtk_text_buffer_get_mark)(GtkTextBuffer *buffer, const gchar *name);
static GtkTextMark *(*p_gtk_text_buffer_create_mark)(GtkTextBuffer *buffer, const gchar *mark_name, const GtkTextIter *where, gboolean left_gravity);
static void (*p_gtk_text_buffer_move_mark)(GtkTextBuffer *buffer, GtkTextMark *mark, const GtkTextIter *where);
static void (*p_gtk_text_buffer_delete_mark)(GtkTextBuffer *buffer, GtkTextMark *mark);
static void (*p_gtk_text_buffer_get_iter_at_mark)(GtkTextBuffer *buffer, GtkTextIter *iter, GtkTextMark *mark);
static void (*p_gtk_text_buffer_get_end_iter)(GtkTextBuffer *buffer, GtkTextIter *iter);
static gchar *(*p_gtk_text_buffer_get_text)(GtkTextBuffer *buffer, const GtkTextIter *start, const GtkTextIter *end, gboolean include_hidden_chars);
static void (*p_gtk_text_buffer_set_text)(GtkTextBuffer *buffer, const gchar *text, gint len);
static gint (*p_gtk_text_iter_compare)(const GtkTextIter *lhs, const GtkTextIter *rhs);
static gunichar (*p_gtk_text_iter_get_char)(const GtkTextIter *iter);
static gboolean (*p_gtk_text_iter_forward_char)(GtkTextIter *iter);
static gboolean (*p_gtk_text_iter_backward_char)(GtkTextIter *iter);
static GSList *(*p_gtk_text_iter_get_marks)(const GtkTextIter *iter);
static gboolean (*p_gtk_text_iter_forward_search)(const GtkTextIter *iter, const gchar *str, GtkTextSearchFlags flags, GtkTextIter *match_start, GtkTextIter *match_end, const GtkTextIter *limit);
static const gchar *(*p_gtk_text_mark_get_name)(GtkTextMark *mark);
static void (*p_gtk_text_view_window_to_buffer_coords)(GtkTextView *text_view, GtkTextWindowType win, gint window_x, gint window_y, gint *buffer_x, gint *buffer_y);
static void (*p_gtk_text_view_get_iter_at_location)(GtkTextView *text_view, GtkTextIter *iter, gint x, gint y);
static void (*p_gtk_text_view_get_iter_at_position)(GtkTextView *text_view, GtkTextIter *iter, gint *trailing, gint x, gint y);
static void (*p_gtk_widget_get_pointer)(GtkWidget *widget, gint *x, gint *y);
static void (*p_gtk_widget_modify_base)(GtkWidget *widget, GtkStateType state, const GdkColor *color);
static void (*p_gtk_widget_grab_focus)(GtkWidget *widget);
static void (*p_gtk_widget_show_all)(GtkWidget *widget);
static GtkWidget *(*p_gtk_separator_menu_item_new)(void);
static GtkWidget *(*p_gtk_menu_item_new_with_mnemonic)(const gchar *label);
static void (*p_gtk_menu_shell_append)(GtkMenuShell *menu_shell, GtkWidget *child);
static GtkWidget *(*p_gtk_menu_new)(void);
static void (*p_gtk_menu_item_set_submenu)(GtkMenuItem *menu_item, GtkWidget *submenu);
static GtkTextTagTable *(*p_gtk_text_buffer_get_tag_table)(GtkTextBuffer *buffer);
static GtkTextTag *(*p_gtk_text_tag_table_lookup)(GtkTextTagTable *table, const gchar *name);
static GtkTextTag *(*p_gtk_text_buffer_create_tag)(GtkTextBuffer *buffer, const gchar *tag_name, const gchar *first_property_name, ...);
static void (*p_gtk_text_buffer_apply_tag)(GtkTextBuffer *buffer, GtkTextTag *tag, const GtkTextIter *start, const GtkTextIter *end);
static void (*p_gtk_text_buffer_get_iter_at_offset)(GtkTextBuffer *buffer, GtkTextIter *iter, gint char_offset);
static gint (*p_gtk_text_iter_get_offset)(const GtkTextIter *iter);
static GSList *(*p_gtk_text_iter_get_tags)(const GtkTextIter *iter);
static void (*p_gtk_widget_set_has_tooltip)(GtkWidget *widget, gboolean has_tooltip);
static void (*p_gtk_imhtml_scroll_to_end)(GtkIMHtml *imhtml, gboolean smooth);
static void (*p_gtk_tooltip_set_text)(GtkTooltip *tooltip, const gchar *text);
static void (*p_gtk_text_buffer_apply_tag_by_name)(GtkTextBuffer *buffer, const gchar *name, const GtkTextIter *start, const GtkTextIter *end);
static gint (*p_gtk_text_buffer_get_line_count)(GtkTextBuffer *buffer);
static void (*p_gtk_text_buffer_get_iter_at_line)(GtkTextBuffer *buffer, GtkTextIter *iter, gint line_number);
static void (*p_gtk_text_view_scroll_to_mark)(GtkTextView *text_view, GtkTextMark *mark, gdouble within_margin, gboolean use_align, gdouble xalign, gdouble yalign);
static void (*p_gtk_imhtml_delete)(GtkIMHtml *imhtml, GtkTextIter *start, GtkTextIter *end);
static void (*p_gtk_imhtml_insert_html_at_iter)(GtkIMHtml *imhtml, const gchar *text, GtkIMHtmlOptions options, GtkTextIter *iter);
static void (*p_gtk_imhtml_append_text_with_images)(GtkIMHtml *imhtml, const gchar *text, GtkIMHtmlOptions options, GSList *unused);
static gchar *(*p_gtk_imhtml_get_markup)(GtkIMHtml *imhtml);

/*
 * A list to pick from, as tdlib-purple's: a field above it narrows it to the items that have what
 * is typed in their labels, Enter or a double click takes the one picked, and several can be
 * ticked, those staying ticked while the list shows others. Its functions are looked up apart
 * from the rest: without them, purple's own list of request fields is asked instead.
 */
static gboolean chooser_available = FALSE;
static GtkWidget *(*p_gtk_dialog_new_with_buttons)(const gchar *title, GtkWindow *parent, GtkDialogFlags flags, const gchar *first_button_text, ...);
static void (*p_gtk_dialog_set_default_response)(GtkDialog *dialog, gint response_id);
static void (*p_gtk_dialog_response)(GtkDialog *dialog, gint response_id);
static GtkWidget *(*p_gtk_dialog_get_content_area)(GtkDialog *dialog);
static void (*p_gtk_window_set_default_size)(GtkWindow *window, gint width, gint height);
static GtkListStore *(*p_gtk_list_store_new)(gint n_columns, ...);
static void (*p_gtk_list_store_append)(GtkListStore *list_store, GtkTreeIter *iter);
static void (*p_gtk_list_store_set)(GtkListStore *list_store, GtkTreeIter *iter, ...);
static GtkTreeModel *(*p_gtk_tree_model_filter_new)(GtkTreeModel *child_model, GtkTreePath *root);
static void (*p_gtk_tree_model_filter_set_visible_func)(GtkTreeModelFilter *filter, GtkTreeModelFilterVisibleFunc func, gpointer data, GDestroyNotify destroy);
static void (*p_gtk_tree_model_filter_refilter)(GtkTreeModelFilter *filter);
static gboolean (*p_gtk_tree_model_filter_convert_iter_to_child_iter)(GtkTreeModelFilter *filter, GtkTreeIter *child_iter, GtkTreeIter *filter_iter);
static void (*p_gtk_tree_model_get)(GtkTreeModel *tree_model, GtkTreeIter *iter, ...);
static gboolean (*p_gtk_tree_model_get_iter_first)(GtkTreeModel *tree_model, GtkTreeIter *iter);
static gboolean (*p_gtk_tree_model_iter_next)(GtkTreeModel *tree_model, GtkTreeIter *iter);
static gboolean (*p_gtk_tree_model_get_iter_from_string)(GtkTreeModel *tree_model, GtkTreeIter *iter, const gchar *path_string);
static GtkWidget *(*p_gtk_tree_view_new_with_model)(GtkTreeModel *model);
static void (*p_gtk_tree_view_set_headers_visible)(GtkTreeView *tree_view, gboolean headers_visible);
static gint (*p_gtk_tree_view_append_column)(GtkTreeView *tree_view, GtkTreeViewColumn *column);
static GtkTreeViewColumn *(*p_gtk_tree_view_column_new_with_attributes)(const gchar *title, GtkCellRenderer *cell, ...);
static GtkTreeSelection *(*p_gtk_tree_view_get_selection)(GtkTreeView *tree_view);
static void (*p_gtk_tree_selection_select_iter)(GtkTreeSelection *selection, GtkTreeIter *iter);
static gboolean (*p_gtk_tree_selection_get_selected)(GtkTreeSelection *selection, GtkTreeModel **model, GtkTreeIter *iter);
static GtkCellRenderer *(*p_gtk_cell_renderer_toggle_new)(void);
static GtkCellRenderer *(*p_gtk_cell_renderer_text_new)(void);
static GtkWidget *(*p_gtk_entry_new)(void);
static void (*p_gtk_entry_set_activates_default)(GtkEntry *entry, gboolean setting);
static const gchar *(*p_gtk_entry_get_text)(GtkEntry *entry);
static GtkWidget *(*p_gtk_scrolled_window_new)(GtkAdjustment *hadjustment, GtkAdjustment *vadjustment);
static void (*p_gtk_scrolled_window_set_policy)(GtkScrolledWindow *scrolled_window, GtkPolicyType hscrollbar_policy, GtkPolicyType vscrollbar_policy);
static void (*p_gtk_container_add)(GtkContainer *container, GtkWidget *widget);
static void (*p_gtk_box_pack_start)(GtkBox *box, GtkWidget *child, gboolean expand, gboolean fill, guint padding);
static GtkWidget *(*p_gtk_label_new)(const gchar *str);
static void (*p_gtk_widget_destroy)(GtkWidget *widget);
// the protocols' icons in the list, if these are found too
static gboolean chooser_icons = FALSE;
// for picking one, with the keys of the search's field moving in the list too
static GtkTreePath *(*p_gtk_tree_model_get_path)(GtkTreeModel *tree_model, GtkTreeIter *iter);
static gboolean (*p_gtk_tree_model_get_iter)(GtkTreeModel *tree_model, GtkTreeIter *iter, GtkTreePath *path);
static gboolean (*p_gtk_tree_path_prev)(GtkTreePath *path);
static void (*p_gtk_tree_path_free)(GtkTreePath *path);
static void (*p_gtk_tree_view_scroll_to_cell)(GtkTreeView *tree_view, GtkTreePath *path, GtkTreeViewColumn *column, gboolean use_align, gfloat row_align, gfloat col_align);
static gboolean picker_available = FALSE;
static void (*p_gtk_tree_view_set_model)(GtkTreeView *tree_view, GtkTreeModel *model);
static void (*p_gtk_list_store_clear)(GtkListStore *list_store);
static void (*p_gtk_entry_set_text)(GtkEntry *entry, const gchar *text);
static void (*p_gtk_editable_select_region)(GtkEditable *editable, gint start_pos, gint end_pos);
static void (*p_gtk_label_set_line_wrap)(GtkLabel *label, gboolean wrap); // NULL if not found: not wrapped
static void (*p_gtk_tree_view_columns_autosize)(GtkTreeView *tree_view);   // NULL if not found: lines not wrapped
static void (*p_gtk_tree_view_set_tooltip_column)(GtkTreeView *tree_view, gint column); // NULL if not found: no tooltips
// GTK 2.22 on: an input method's own use of Up and Down told, NULL if not found
static gboolean (*p_gtk_entry_im_context_filter_keypress)(GtkEntry *entry, GdkEventKey *event);
static GdkPixbuf *(*p_pidgin_create_prpl_icon)(PurpleAccount *account, PidginPrplIconSize size);
static GType (*p_gdk_pixbuf_get_type)(void);
static GtkCellRenderer *(*p_gtk_cell_renderer_pixbuf_new)(void);

#define LOOK_UP(module, name) g_module_symbol(module, #name, (gpointer *)&p_##name)

static gboolean ui_available = FALSE;
static guint connect_source = 0;
static guint popup_signal = 0;
static gulong popup_hook = 0;

/*
 * Each message written with its ID gets three marks in the conversation's buffer, named after
 * the ID: where it starts, before Pidgin's header; where its text starts, after the header; and
 * where it ends. Marks, not offsets, as Pidgin takes the oldest lines out of a long conversation.
 */
#define MARK_START "gowhatsapp-start-"
// where the first of a message's parts starts, as a picture and its caption are written apart
#define MARK_FIRST "gowhatsapp-first-"
#define MARK_BODY "gowhatsapp-body-"
#define MARK_END "gowhatsapp-end-"
// the end of the line of its reactions under it, if it has one
#define MARK_REACTIONS "gowhatsapp-reactions-"
/*
 * Each part of a message (a "Forwarded" line, its text, a picture shown once fetched) where it
 * stands, numbered from 0, as other messages may come between them: a deleted message takes them
 * out, not what is between
 */
#define MARK_PART_START "gowhatsapp-part-start-"
#define MARK_PART_END "gowhatsapp-part-end-"
// where the part's text starts, after its header: what a deletion for everyone strikes out
#define MARK_PART_BODY "gowhatsapp-part-body-"
// with the buffer, for a message struck out (deleted for everyone, kept so): its parts written later too
#define STRUCK_KEY "gowhatsapp-struck-"
// put before a message's text as it is written, to find where it starts; gone once found, a word joiner, which shows as nothing, should it stay
#define BODY_MARKER "\xe2\x81\xa0"
// with each edited message's buffer: its latest text, as HTML, against which the next edit is compared
#define EDITED_KEY "gowhatsapp-edited-"
// with the input field, while a message is edited in it
#define ENTRY_EDIT_KEY "gowhatsapp-entry-edit"
// the lines saying a message is being edited, between these marks
#define EDIT_NOTICE "gowhatsapp-edit-notice"

static char *writing_id = NULL; // the message being written
static gboolean writing_log_only = FALSE;

static gboolean is_ours(PurpleConversation *conv) {
    return conv != NULL && purple_strequal(purple_account_get_protocol_id(purple_conversation_get_account(conv)), GOWHATSAPP_PRPL_ID);
}

static GtkIMHtml *get_imhtml(PurpleConversation *conv) {
    PidginConversation *gtkconv = ui_available && is_ours(conv) ? PIDGIN_CONVERSATION(conv) : NULL;
    return gtkconv != NULL ? (GtkIMHtml *)(gtkconv->imhtml) : NULL;
}

static GtkTextMark *get_mark(GtkTextBuffer *buffer, const char *kind, const char *id) {
    char *name = g_strconcat(kind, id, NULL);
    GtkTextMark *mark = p_gtk_text_buffer_get_mark(buffer, name);
    g_free(name);
    return mark;
}

static GtkTextMark *get_part_mark(GtkTextBuffer *buffer, const char *kind, guint part, const char *id) {
    char *name = g_strdup_printf("%s%u-%s", kind, part, id);
    GtkTextMark *mark = p_gtk_text_buffer_get_mark(buffer, name);
    g_free(name);
    return mark;
}

// How many parts the message was given: some may be gone since, trimmed away with their lines
static guint count_parts(GtkTextBuffer *buffer, const char *id) {
    char *key = g_strconcat(MARK_PART_START, id, NULL);
    guint parts = GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(buffer), key));
    g_free(key);
    return parts;
}

/*
 * One more part of the message, from where it starts, by where its text starts, to where it ends.
 * Its text struck out, if the message was already: a part come after the deletion (the caption of
 * a file accepted since), or read from the logs again.
 */
static void add_part(GtkTextBuffer *buffer, const char *id, const GtkTextIter *from, const GtkTextIter *body, const GtkTextIter *to) {
    guint part = count_parts(buffer, id);
    char *key = g_strconcat(MARK_PART_START, id, NULL);
    g_object_set_data_full(G_OBJECT(buffer), key, GUINT_TO_POINTER(part + 1), NULL);
    g_free(key);
    char *start = g_strdup_printf("%s%u-%s", MARK_PART_START, part, id);
    char *end = g_strdup_printf("%s%u-%s", MARK_PART_END, part, id);
    char *text = g_strdup_printf("%s%u-%s", MARK_PART_BODY, part, id);
    // what is written later right before or right after it stays out of it
    p_gtk_text_buffer_create_mark(buffer, start, from, FALSE);
    p_gtk_text_buffer_create_mark(buffer, text, body, TRUE);
    p_gtk_text_buffer_create_mark(buffer, end, to, TRUE);
    g_free(start);
    g_free(text);
    g_free(end);
    char *struck_key = g_strconcat(STRUCK_KEY, id, NULL);
    if (g_object_get_data(G_OBJECT(buffer), struck_key) != NULL && p_gtk_text_iter_compare(body, to) < 0) {
        p_gtk_text_buffer_apply_tag_by_name(buffer, "STRIKE", body, to);
    }
    g_free(struck_key);
}

static void set_mark(GtkTextBuffer *buffer, const char *kind, const char *id, const GtkTextIter *where) {
    GtkTextMark *mark = get_mark(buffer, kind, id);
    if (mark != NULL) {
        p_gtk_text_buffer_move_mark(buffer, mark, where);
    } else {
        char *name = g_strconcat(kind, id, NULL);
        // left gravity: what is written later at the same place goes after the mark
        p_gtk_text_buffer_create_mark(buffer, name, where, TRUE);
        g_free(name);
    }
}

void gowhatsapp_pidgin_writing_message(const char *id) {
    g_free(writing_id);
    writing_id = ui_available ? g_strdup(id) : NULL;
}

void gowhatsapp_pidgin_log_only(gboolean log_only) {
    writing_log_only = log_only;
}

// whether the part being written is a message's first
static gboolean writing_first = FALSE;

// libpurple's echo of an IM sent is written after the sending returns: the ID goes with the next message written only
static gboolean echo_pending = FALSE;

void gowhatsapp_pidgin_echo_message(const char *id) {
    gowhatsapp_pidgin_writing_message(id);
    echo_pending = writing_id != NULL;
}

/*
 * Emitted by Pidgin as it is about to write into a conversation, with the message as it will be
 * written; TRUE writes nothing.
 */
static gboolean history_hides(PurpleConversation *conv, PurpleMessageFlags flags);
static void history_shown(PurpleConversation *conv, PurpleMessageFlags flags);
static void show_unseen(PurpleConversation *conv, PurpleMessageFlags flags);

static gboolean displaying_message(PurpleAccount *account, const char *who, char **message, PurpleConversation *conv, PurpleMessageFlags flags) {
    if (!is_ours(conv)) {
        return FALSE;
    }
    gboolean hidden = !writing_log_only && history_hides(conv, flags);
    if (hidden) {
        show_unseen(conv, flags);
    }
    if (writing_log_only || hidden) {
        // in the log by now; an echo hidden so is done with, as one shown is (see mark_displayed)
        if (echo_pending) {
            echo_pending = FALSE;
            gowhatsapp_pidgin_writing_message(NULL);
        }
        return TRUE;
    }
    // which message it is, for the log only
    char *marker = strstr(*message, GOWHATSAPP_LOG_MARKER_START);
    char *marker_end = marker != NULL ? strstr(marker, GOWHATSAPP_LOG_MARKER_END) : NULL;
    if (marker_end != NULL) {
        memmove(marker, marker_end + strlen(GOWHATSAPP_LOG_MARKER_END), strlen(marker_end + strlen(GOWHATSAPP_LOG_MARKER_END)) + 1);
    }
    GtkIMHtml *imhtml = writing_id != NULL ? get_imhtml(conv) : NULL;
    if (imhtml != NULL) {
        GtkTextIter end;
        p_gtk_text_buffer_get_end_iter(imhtml->text_buffer, &end);
        set_mark(imhtml->text_buffer, MARK_START, writing_id, &end);
        writing_first = get_mark(imhtml->text_buffer, MARK_FIRST, writing_id) == NULL;
        char *marked = g_strconcat(BODY_MARKER, *message, NULL);
        g_free(*message);
        *message = marked;
    }
    return FALSE;
}

// Emitted by Pidgin once it has written into a conversation
static void mark_displayed(PurpleConversation *conv);

static void displayed_message(PurpleAccount *account, const char *who, char *message, PurpleConversation *conv, PurpleMessageFlags flags) {
    mark_displayed(conv);
    if (is_ours(conv)) {
        history_shown(conv, flags);
    }
}

// The message's marks, once it is written
static void mark_displayed(PurpleConversation *conv) {
    GtkIMHtml *imhtml = writing_id != NULL && is_ours(conv) ? get_imhtml(conv) : NULL;
    GtkTextMark *start_mark = imhtml != NULL ? get_mark(imhtml->text_buffer, MARK_START, writing_id) : NULL;
    if (start_mark == NULL) {
        return;
    }
    GtkTextBuffer *buffer = imhtml->text_buffer;
    GtkTextIter start, end, marker, past_marker;
    p_gtk_text_buffer_get_iter_at_mark(buffer, &start, start_mark);
    // Pidgin ends the line before only once it writes the message
    if (p_gtk_text_iter_get_char(&start) == '\n') {
        p_gtk_text_iter_forward_char(&start);
        set_mark(buffer, MARK_START, writing_id, &start);
    }
    if (writing_first) {
        set_mark(buffer, MARK_FIRST, writing_id, &start);
        writing_first = FALSE;
    }
    p_gtk_text_buffer_get_end_iter(buffer, &end);
    // the part's text, after its header, as found now: MARK_BODY may be left from a part before
    gboolean found = p_gtk_text_iter_forward_search(&start, BODY_MARKER, GTK_TEXT_SEARCH_TEXT_ONLY, &marker, &past_marker, &end);
    if (found) {
        p_gtk_imhtml_delete(imhtml, &marker, &past_marker);
        set_mark(buffer, MARK_BODY, writing_id, &marker);
    }
    p_gtk_text_buffer_get_end_iter(buffer, &end);
    set_mark(buffer, MARK_END, writing_id, &end);
    p_gtk_text_buffer_get_iter_at_mark(buffer, &start, get_mark(buffer, MARK_START, writing_id));
    GtkTextIter body = start;
    if (found) {
        p_gtk_text_buffer_get_iter_at_mark(buffer, &body, get_mark(buffer, MARK_BODY, writing_id));
    }
    add_part(buffer, writing_id, &start, &body, &end);
    if (echo_pending) {
        echo_pending = FALSE;
        gowhatsapp_pidgin_writing_message(NULL);
    }
}

static gboolean is_space(char c) {
    return c == ' ' || c == '\n' || c == '\t' || c == '\r';
}

/*
 * The new HTML of an edited message, its words compared with the earlier plain text's: those
 * added on a background of one colour, those removed put back where they were on another.
 * Colours, not strikes or underlines, which may be the sender's own formatting. As tdlib-purple
 * marks them.
 */
static char *mark_changes(const char *previous, const char *html, const char *removed_color, const char *added_color) {
    // the new text as words, and tags and spaces between them, all kept as they are
    GPtrArray *tokens = g_ptr_array_new_with_free_func(g_free);
    GArray *is_word = g_array_new(FALSE, FALSE, sizeof(gboolean));
    GPtrArray *new_words = g_ptr_array_new_with_free_func(g_free); // unescaped, to compare
    for (const char *p = html; *p;) {
        const char *end = p;
        if (*p == '<') {
            end = strchr(p, '>');
            end = end ? end + 1 : p + strlen(p);
        } else if (is_space(*p)) {
            while (*end && is_space(*end)) {
                end++;
            }
        } else {
            while (*end && *end != '<' && !is_space(*end)) {
                end++;
            }
        }
        gboolean word = *p != '<' && !is_space(*p);
        g_ptr_array_add(tokens, g_strndup(p, end - p));
        g_array_append_val(is_word, word);
        if (word) {
            g_ptr_array_add(new_words, purple_unescape_html(g_ptr_array_index(tokens, tokens->len - 1)));
        }
        p = end;
    }
    GPtrArray *old_words = g_ptr_array_new_with_free_func(g_free);
    for (const char *p = previous; *p;) {
        const char *end = p;
        while (*end && !is_space(*end)) {
            end++;
        }
        if (end > p) {
            g_ptr_array_add(old_words, g_strndup(p, end - p));
        }
        p = *end ? end + 1 : end;
    }
#define OLD(i) ((const char *)g_ptr_array_index(old_words, (i)))
#define NEW(j) ((const char *)g_ptr_array_index(new_words, (j)))
    // words alike at either end need no comparing
    gsize old_count = old_words->len, new_count = new_words->len, head = 0, tail = 0;
    while (head < old_count && head < new_count && purple_strequal(OLD(head), NEW(head))) {
        head++;
    }
    while (tail < old_count - head && tail < new_count - head && purple_strequal(OLD(old_count - 1 - tail), NEW(new_count - 1 - tail))) {
        tail++;
    }
    gsize n = old_count - head - tail, m = new_count - head - tail;
    char *result = NULL;
    // nothing but formatting or spacing changed, or too long to compare
    if ((n == 0 && m == 0) || (n + 1) * (m + 1) > 4000000) {
        result = g_strdup(html);
    } else {
        // the longest common subsequence of the words between, from each pair of places on
        guint *common = g_new0(guint, (n + 1) * (m + 1));
#define AT(i, j) ((i) * (m + 1) + (j))
        for (gsize i = n; i-- > 0;) {
            for (gsize j = m; j-- > 0;) {
                common[AT(i, j)] = purple_strequal(OLD(head + i), NEW(head + j)) ? common[AT(i + 1, j + 1)] + 1 : MAX(common[AT(i + 1, j)], common[AT(i, j + 1)]);
            }
        }
        // which new words are added, and which old ones are removed before each new one (or at the end)
        gboolean *added = g_new0(gboolean, new_count + 1);
        GString **removed = g_new0(GString *, new_count + 1);
        for (gsize i = 0; i <= new_count; i++) {
            removed[i] = g_string_new(NULL);
        }
        for (gsize i = 0, j = 0; i < n || j < m;) {
            if (i < n && j < m && purple_strequal(OLD(head + i), NEW(head + j))) {
                i++;
                j++;
            } else if (i < n && (j == m || common[AT(i + 1, j)] >= common[AT(i, j + 1)])) {
                // removed words go before added ones in their place
                GString *before = removed[head + j];
                if (before->len > 0) {
                    g_string_append_c(before, ' ');
                }
                g_string_append(before, OLD(head + i++));
            } else {
                added[head + j++] = TRUE;
            }
        }
#undef AT
        g_free(common);
        GString *out = g_string_new(NULL);
        if (new_count == 0) {
            char *escaped = g_markup_escape_text(removed[0]->str, -1);
            g_string_append_printf(out, "<font back=\"%s\">%s</font> ", removed_color, escaped);
            g_free(escaped);
        }
        // removed words go outside the formatting of the words around them: before the tags opening
        // the next word, after those closing the previous one
        gsize outside = 0;
        for (guint i = 0, word = 0; i < tokens->len; i++) {
            const char *token = g_ptr_array_index(tokens, i);
            if (!g_array_index(is_word, gboolean, i)) {
                g_string_append(out, token);
                if (token[0] != '<' || g_str_has_prefix(token, "</")) {
                    outside = out->len;
                }
                continue;
            }
            if (removed[word]->len > 0) {
                char *escaped = g_markup_escape_text(removed[word]->str, -1);
                char *put_back = g_strdup_printf("<font back=\"%s\">%s</font> ", removed_color, escaped);
                g_string_insert(out, outside, put_back);
                g_free(put_back);
                g_free(escaped);
            }
            if (added[word]) {
                g_string_append_printf(out, "<font back=\"%s\">%s</font>", added_color, token);
            } else {
                g_string_append(out, token);
            }
            outside = out->len;
            word++;
        }
        if (new_count > 0 && removed[new_count]->len > 0) {
            char *escaped = g_markup_escape_text(removed[new_count]->str, -1);
            char *put_back = g_strdup_printf("%s<font back=\"%s\">%s</font>", outside > 0 && is_space(out->str[outside - 1]) ? "" : " ", removed_color, escaped);
            g_string_insert(out, outside, put_back);
            g_free(put_back);
            g_free(escaped);
        }
        for (gsize i = 0; i <= new_count; i++) {
            g_string_free(removed[i], TRUE);
        }
        g_free(removed);
        g_free(added);
        result = g_string_free(out, FALSE);
    }
#undef OLD
#undef NEW
    g_ptr_array_free(old_words, TRUE);
    g_ptr_array_free(new_words, TRUE);
    g_array_free(is_word, TRUE);
    g_ptr_array_free(tokens, TRUE);
    return result;
}

// A third of the way from the theme's own background, light or dark, to the colour, so that the text on it stays as legible
static char *tint_background(GtkWidget *widget, guint16 red, guint16 green, guint16 blue) {
    GdkColor base = widget->style->base[GTK_STATE_NORMAL];
#define MIX(from, to) (((from) / 3 * 2 + (to) / 3) >> 8)
    return g_strdup_printf("#%02x%02x%02x", MIX(base.red, red), MIX(base.green, green), MIX(base.blue, blue));
#undef MIX
}

static char *plain_text(const char *html) {
    char *stripped = purple_markup_strip_html(html);
    char *text = purple_unescape_html(stripped);
    g_free(stripped);
    return text;
}

gboolean gowhatsapp_pidgin_write_edit(PurpleConversation *conv, const char *id, const char *html) {
    GtkIMHtml *imhtml = get_imhtml(conv);
    GtkTextBuffer *buffer = imhtml != NULL ? imhtml->text_buffer : NULL;
    GtkTextMark *body_mark = buffer != NULL ? get_mark(buffer, MARK_BODY, id) : NULL;
    GtkTextMark *end_mark = buffer != NULL ? get_mark(buffer, MARK_END, id) : NULL;
    if (body_mark == NULL || end_mark == NULL) {
        return FALSE;
    }
    GtkTextIter body, end;
    p_gtk_text_buffer_get_iter_at_mark(buffer, &body, body_mark);
    p_gtk_text_buffer_get_iter_at_mark(buffer, &end, end_mark);
    if (p_gtk_text_iter_compare(&body, &end) >= 0) {
        // trimmed away
        return FALSE;
    }
    // compared with the text as last edited, or as the conversation shows it
    char *key = g_strconcat(EDITED_KEY, id, NULL);
    const char *edited = g_object_get_data(G_OBJECT(buffer), key);
    char *previous = edited != NULL ? plain_text(edited) : p_gtk_text_buffer_get_text(buffer, &body, &end, FALSE);
    char *removed_color = tint_background((GtkWidget *)(imhtml), 0xFFFF, 0, 0);
    char *added_color = tint_background((GtkWidget *)(imhtml), 0, 0xC0C0, 0);
    char *marked = mark_changes(previous, html, removed_color, added_color);
    char *written = g_strdup_printf("%s <font size=\"2\"><i>(edited)</i></font>", marked);
    g_object_set_data_full(G_OBJECT(buffer), key, g_strdup(html), g_free);
    p_gtk_imhtml_delete(imhtml, &body, &end);
    // right gravity: after what is written
    p_gtk_text_buffer_get_iter_at_mark(buffer, &body, body_mark);
    GtkTextMark *after = p_gtk_text_buffer_create_mark(buffer, NULL, &body, FALSE);
    p_gtk_imhtml_insert_html_at_iter(imhtml, written, GTK_IMHTML_NO_SCROLL, &body);
    p_gtk_text_buffer_get_iter_at_mark(buffer, &end, after);
    p_gtk_text_buffer_move_mark(buffer, end_mark, &end);
    p_gtk_text_buffer_delete_mark(buffer, after);
    g_free(written);
    g_free(marked);
    g_free(added_color);
    g_free(removed_color);
    g_free(previous);
    g_free(key);
    return TRUE;
}

// A part of a deleted message taken out, with the line break before it
static void delete_part(GtkIMHtml *imhtml, GtkTextIter *from, GtkTextIter *to) {
    if (p_gtk_text_iter_backward_char(from) && p_gtk_text_iter_get_char(from) != '\n') {
        p_gtk_text_iter_forward_char(from);
    }
    if (p_gtk_text_iter_compare(from, to) < 0) {
        p_gtk_imhtml_delete(imhtml, from, to);
    }
}

/*
 * A message deleted for everyone: struck out where it stands, or taken out with the line break
 * before it, which Pidgin put there for it, and anything under it (the line of its reactions).
 */
void gowhatsapp_pidgin_delete_message(PurpleConversation *conv, const char *id, gboolean keep) {
    GtkIMHtml *imhtml = get_imhtml(conv);
    GtkTextBuffer *buffer = imhtml != NULL ? imhtml->text_buffer : NULL;
    GtkTextMark *start_mark = buffer != NULL ? get_mark(buffer, MARK_START, id) : NULL;
    GtkTextMark *body_mark = buffer != NULL ? get_mark(buffer, MARK_BODY, id) : NULL;
    GtkTextMark *end_mark = buffer != NULL ? get_mark(buffer, MARK_END, id) : NULL;
    // its main part may be trimmed away while another (its "Forwarded" line) is still shown
    gboolean whole = start_mark != NULL && body_mark != NULL && end_mark != NULL;
    guint parts = buffer != NULL ? count_parts(buffer, id) : 0;
    if (!whole && parts == 0) {
        return;
    }
    GtkTextIter from, body, to;
    if (whole) {
        p_gtk_text_buffer_get_iter_at_mark(buffer, &body, body_mark);
        p_gtk_text_buffer_get_iter_at_mark(buffer, &to, end_mark);
    }
    if (keep) {
        char *key = g_strconcat(STRUCK_KEY, id, NULL);
        g_object_set_data_full(G_OBJECT(buffer), key, GINT_TO_POINTER(TRUE), NULL);
        g_free(key);
        // GtkIMHtml's own, as for <s>: a tag of ours would need a name, as GtkIMHtml compares the
        // names of all tags when it draws, and crashes on one without (so tdlib-purple found)
        if (whole) {
            p_gtk_text_buffer_apply_tag_by_name(buffer, "STRIKE", &body, &to);
        }
        // the text of each of its parts too (a caption, its "Forwarded" line), the
        // headers left as they are
        for (guint i = 0; i < parts; i++) {
            GtkTextMark *body_of = get_part_mark(buffer, MARK_PART_BODY, i, id);
            GtkTextMark *end_of = get_part_mark(buffer, MARK_PART_END, i, id);
            if (body_of == NULL || end_of == NULL) {
                continue;
            }
            GtkTextIter part_body, part_end;
            p_gtk_text_buffer_get_iter_at_mark(buffer, &part_body, body_of);
            p_gtk_text_buffer_get_iter_at_mark(buffer, &part_end, end_of);
            if (p_gtk_text_iter_compare(&part_body, &part_end) < 0) {
                p_gtk_text_buffer_apply_tag_by_name(buffer, "STRIKE", &part_body, &part_end);
            }
        }
        return;
    }
    const char *after[] = {MARK_REACTIONS, NULL};
    for (const char **kind = after; *kind != NULL; kind++) {
        GtkTextMark *mark = get_mark(buffer, *kind, id);
        GtkTextIter at;
        if (whole && mark != NULL) {
            p_gtk_text_buffer_get_iter_at_mark(buffer, &at, mark);
            if (p_gtk_text_iter_compare(&to, &at) < 0) {
                to = at;
            }
        }
    }
    // all of its parts, each with the line break before it, the last one from the end back
    if (parts == 0) {
        GtkTextMark *first_mark = get_mark(buffer, MARK_FIRST, id);
        p_gtk_text_buffer_get_iter_at_mark(buffer, &from, first_mark != NULL ? first_mark : start_mark);
        delete_part(imhtml, &from, &to);
    } else {
        // the parts in the order they stand, as one shown from the logs may stand before another
        GtkTextIter start;
        if (whole) {
            p_gtk_text_buffer_get_iter_at_mark(buffer, &start, start_mark);
        }
        // the ranges as marks, as each deletion moves the iters of the others
        GPtrArray *ranges = g_ptr_array_new();
        for (guint i = 0; i < parts; i++) {
            GtkTextMark *start_of = get_part_mark(buffer, MARK_PART_START, i, id);
            GtkTextMark *end_of = get_part_mark(buffer, MARK_PART_END, i, id);
            // a part trimmed away, or half of it: nothing of it to take out
            if (start_of == NULL || end_of == NULL) {
                continue;
            }
            GtkTextIter part_start, part_end;
            p_gtk_text_buffer_get_iter_at_mark(buffer, &part_start, start_of);
            p_gtk_text_buffer_get_iter_at_mark(buffer, &part_end, end_of);
            // the part with the message's text takes the line of its reactions under it too
            GtkTextIter *end = whole && p_gtk_text_iter_compare(&part_start, &start) <= 0 && p_gtk_text_iter_compare(&start, &part_end) <= 0 ? &to : &part_end;
            g_ptr_array_add(ranges, p_gtk_text_buffer_create_mark(buffer, NULL, &part_start, TRUE));
            g_ptr_array_add(ranges, p_gtk_text_buffer_create_mark(buffer, NULL, end, TRUE));
        }
        for (guint i = 0; i < ranges->len; i += 2) {
            GtkTextIter a, b;
            p_gtk_text_buffer_get_iter_at_mark(buffer, &a, g_ptr_array_index(ranges, i));
            p_gtk_text_buffer_get_iter_at_mark(buffer, &b, g_ptr_array_index(ranges, i + 1));
            delete_part(imhtml, &a, &b);
        }
        for (guint i = 0; i < ranges->len; i++) {
            p_gtk_text_buffer_delete_mark(buffer, g_ptr_array_index(ranges, i));
        }
        g_ptr_array_free(ranges, TRUE);
        for (guint i = 0; i < parts; i++) {
            const char *kinds[] = {MARK_PART_START, MARK_PART_BODY, MARK_PART_END, NULL};
            for (const char **kind = kinds; *kind != NULL; kind++) {
                GtkTextMark *mark = get_part_mark(buffer, *kind, i, id);
                if (mark != NULL) {
                    p_gtk_text_buffer_delete_mark(buffer, mark);
                }
            }
        }
        char *key = g_strconcat(MARK_PART_START, id, NULL);
        g_object_set_data(G_OBJECT(buffer), key, NULL);
        g_free(key);
    }
    const char *kinds[] = {MARK_FIRST, MARK_START, MARK_BODY, MARK_END, MARK_REACTIONS, NULL};
    for (const char **kind = kinds; *kind != NULL; kind++) {
        GtkTextMark *mark = get_mark(buffer, *kind, id);
        if (mark != NULL) {
            p_gtk_text_buffer_delete_mark(buffer, mark);
        }
    }
    char *struck_key = g_strconcat(STRUCK_KEY, id, NULL);
    g_object_set_data(G_OBJECT(buffer), struck_key, NULL);
    g_free(struck_key);
}

// The chat a conversation is with, as Go knows it
static const char *chat_of(PurpleConversation *conv) {
    if (purple_conversation_get_type(conv) == PURPLE_CONV_TYPE_CHAT) {
        return purple_conversation_get_data(conv, "name");
    }
    return purple_conversation_get_name(conv);
}

/*
 * The lines saying a message is being edited, at the end of the conversation, in grey, not
 * logged; between marks of their own, so that what comes after them stays outside.
 */
static void remove_edit_notice(GtkIMHtml *imhtml) {
    GtkTextBuffer *buffer = imhtml->text_buffer;
    GtkTextMark *start = p_gtk_text_buffer_get_mark(buffer, EDIT_NOTICE "-start");
    GtkTextMark *end = p_gtk_text_buffer_get_mark(buffer, EDIT_NOTICE "-end");
    if (start != NULL && end != NULL) {
        GtkTextIter from, to;
        p_gtk_text_buffer_get_iter_at_mark(buffer, &from, start);
        p_gtk_text_buffer_get_iter_at_mark(buffer, &to, end);
        if (p_gtk_text_iter_compare(&from, &to) < 0) {
            p_gtk_imhtml_delete(imhtml, &from, &to);
        }
    }
    if (start != NULL) {
        p_gtk_text_buffer_delete_mark(buffer, start);
    }
    if (end != NULL) {
        p_gtk_text_buffer_delete_mark(buffer, end);
    }
}

static void show_edit_notice(GtkIMHtml *imhtml, const char *html) {
    remove_edit_notice(imhtml);
    GtkTextBuffer *buffer = imhtml->text_buffer;
    GtkTextIter where;
    p_gtk_text_buffer_get_end_iter(buffer, &where);
    // left gravity: before what is written
    p_gtk_text_buffer_create_mark(buffer, EDIT_NOTICE "-start", &where, TRUE);
    char *line = g_strdup_printf("<br><font color=\"#777777\">%s</font>", html);
    p_gtk_imhtml_insert_html_at_iter(imhtml, line, 0, &where);
    g_free(line);
    p_gtk_text_buffer_get_end_iter(buffer, &where);
    p_gtk_text_buffer_create_mark(buffer, EDIT_NOTICE "-end", &where, TRUE);
}

/*
 * A message of ours being edited in a conversation's input field, which is tinted meanwhile.
 * What the field held before comes back once the edit is sent or given up.
 */
typedef struct {
    char *id;
    char *draft;
    gulong key_handler;
} entry_edit;

static void entry_edit_free(gpointer data) {
    entry_edit *edit = data;
    g_free(edit->id);
    g_free(edit->draft);
    g_free(edit);
}

static void tint_entry(GtkWidget *entry, gboolean tint) {
    if (!tint) {
        p_gtk_widget_modify_base(entry, GTK_STATE_NORMAL, NULL);
        return;
    }
    GdkColor base = entry->style->base[GTK_STATE_NORMAL];
    GdkColor tinted = {0, base.red / 4 * 3 + 0xFFFF / 4, base.green / 4 * 3 + 0xC0C0 / 4, base.blue / 4 * 3};
    p_gtk_widget_modify_base(entry, GTK_STATE_NORMAL, &tinted);
}

typedef struct {
    GtkWidget *entry;
    char *draft;
} draft_to_restore;

// Once Pidgin has emptied the field after sending
static gboolean restore_draft(gpointer data) {
    draft_to_restore *restore = data;
    p_gtk_imhtml_delete((GtkIMHtml *)(restore->entry), NULL, NULL); // gtk_imhtml_clear(), a macro
    if (restore->draft != NULL && restore->draft[0]) {
        p_gtk_imhtml_append_text_with_images((GtkIMHtml *)(restore->entry), restore->draft, 0, NULL);
    }
    g_object_unref(restore->entry);
    g_free(restore->draft);
    g_free(restore);
    return FALSE;
}

// Ends the edit in the input field, giving the ID of the message that was edited
static char *end_entry_edit(PurpleConversation *conv) {
    PidginConversation *gtkconv = get_imhtml(conv) != NULL ? PIDGIN_CONVERSATION(conv) : NULL;
    entry_edit *edit = gtkconv != NULL ? g_object_get_data(G_OBJECT(gtkconv->entry), ENTRY_EDIT_KEY) : NULL;
    if (edit == NULL) {
        return NULL;
    }
    char *id = g_strdup(edit->id);
    g_signal_handler_disconnect(gtkconv->entry, edit->key_handler);
    tint_entry(gtkconv->entry, FALSE);
    remove_edit_notice((GtkIMHtml *)(gtkconv->imhtml));
    draft_to_restore *restore = g_new0(draft_to_restore, 1);
    restore->entry = g_object_ref(gtkconv->entry);
    restore->draft = g_strdup(edit->draft);
    g_idle_add(restore_draft, restore);
    g_object_set_data(G_OBJECT(gtkconv->entry), ENTRY_EDIT_KEY, NULL);
    return id;
}

char *gowhatsapp_pidgin_take_edit(PurpleConversation *conv) {
    return ui_available ? end_entry_edit(conv) : NULL;
}

static gboolean entry_key_pressed(GtkWidget *entry, GdkEventKey *event, gpointer data) {
    if (event->keyval != GDK_Escape) {
        return FALSE;
    }
    PurpleConversation *conv = data;
    if (g_list_find(purple_get_conversations(), conv) != NULL) {
        g_free(end_entry_edit(conv));
    }
    return TRUE;
}

static void begin_entry_edit(PurpleConversation *conv, const char *id, const char *text) {
    PidginConversation *gtkconv = PIDGIN_CONVERSATION(conv);
    GtkWidget *entry = gtkconv->entry;
    entry_edit *edit = g_object_get_data(G_OBJECT(entry), ENTRY_EDIT_KEY);
    if (edit == NULL) {
        // another edit begun meanwhile keeps the draft from before the first
        edit = g_new0(entry_edit, 1);
        edit->draft = p_gtk_imhtml_get_markup((GtkIMHtml *)(entry));
        edit->key_handler = g_signal_connect(entry, "key-press-event", G_CALLBACK(entry_key_pressed), conv);
        g_object_set_data_full(G_OBJECT(entry), ENTRY_EDIT_KEY, edit, entry_edit_free);
    }
    g_free(edit->id);
    edit->id = g_strdup(id);
    show_edit_notice((GtkIMHtml *)(gtkconv->imhtml), "Editing a message: send it to change the message, or press Esc to leave it as it was.");
    p_gtk_imhtml_delete((GtkIMHtml *)(entry), NULL, NULL); // gtk_imhtml_clear(), a macro
    p_gtk_text_buffer_set_text(gtkconv->entry_buffer, text, -1);
    tint_entry(entry, TRUE);
    p_gtk_widget_grab_focus(entry);
}

typedef struct {
    PurpleConversation *conv;
    char *id;
    char *text;
} edit_request;

static void edit_request_free(gpointer data, GClosure *closure) {
    edit_request *request = data;
    g_free(request->id);
    g_free(request->text);
    g_free(request);
}

static void edit_request_free_later(gpointer data) {
    edit_request *request = data;
    g_free(request->id);
    g_free(request->text);
    g_free(request);
}

/*
 * Asked first, as it cannot be undone. The request is freed by whichever button is picked; a
 * dialog closed by its window, which calls neither, keeps its few bytes.
 */
static void deletion_confirmed(gpointer data, int action) {
    edit_request *request = data;
    if (g_list_find(purple_get_conversations(), request->conv) != NULL) {
        char *command = g_strdup_printf("?delete %s", request->id);
        purple_debug_info(GOWHATSAPP_NAME, "Deleting message %s.\n", request->id);
        gowhatsapp_go_send_message(purple_conversation_get_account(request->conv), (char *)chat_of(request->conv), command, purple_conversation_get_type(request->conv) == PURPLE_CONV_TYPE_CHAT);
        g_free(command);
    }
    edit_request_free_later(request);
}

static void deletion_cancelled(gpointer data, int action) {
    edit_request_free_later(data);
}

static void delete_chosen(GtkWidget *item, gpointer data) {
    edit_request *chosen = data;
    if (g_list_find(purple_get_conversations(), chosen->conv) == NULL) {
        return;
    }
    // the dialog outlives the menu: its own copy
    edit_request *request = g_new0(edit_request, 1);
    request->conv = chosen->conv;
    request->id = g_strdup(chosen->id);
    void *handle = purple_request_action(chosen->conv, "Delete Message", "Delete the message for everyone?",
        "It is taken out of the chat on every member's device.", 1,
        purple_conversation_get_account(chosen->conv), NULL, chosen->conv, request, 2,
        "_Delete", PURPLE_CALLBACK(deletion_confirmed), "_Cancel", PURPLE_CALLBACK(deletion_cancelled));
    if (handle == NULL) {
        edit_request_free_later(request);
    }
}


static void forward_chosen_from_menu(GtkWidget *item, gpointer data) {
    edit_request *request = data;
    if (g_list_find(purple_get_conversations(), request->conv) != NULL) {
        gowhatsapp_ask_forward(purple_conversation_get_account(request->conv), chat_of(request->conv), request->id);
    }
}

static void edit_chosen(GtkWidget *item, gpointer data) {
    edit_request *request = data;
    if (g_list_find(purple_get_conversations(), request->conv) != NULL) {
        begin_entry_edit(request->conv, request->id, request->text);
    }
}

/*
 * Where a part of a message ends, FALSE if trimmed away. The one with the message's text ends where
 * the message does: that text written anew, as by an edit, has only the message's own end moved.
 */
static gboolean get_part_end(GtkTextBuffer *buffer, guint part, const char *id, GtkTextIter *end) {
    GtkTextMark *end_mark = get_part_mark(buffer, MARK_PART_END, part, id);
    if (end_mark == NULL) {
        return FALSE;
    }
    p_gtk_text_buffer_get_iter_at_mark(buffer, end, end_mark);
    GtkTextMark *part_body = get_part_mark(buffer, MARK_PART_BODY, part, id);
    GtkTextMark *body = get_mark(buffer, MARK_BODY, id);
    GtkTextMark *message_end = get_mark(buffer, MARK_END, id);
    if (part_body != NULL && body != NULL && message_end != NULL) {
        GtkTextIter part_text, text, last;
        p_gtk_text_buffer_get_iter_at_mark(buffer, &part_text, part_body);
        p_gtk_text_buffer_get_iter_at_mark(buffer, &text, body);
        p_gtk_text_buffer_get_iter_at_mark(buffer, &last, message_end);
        if (p_gtk_text_iter_compare(&part_text, &text) == 0 && p_gtk_text_iter_compare(end, &last) < 0) {
            *end = last;
        }
    }
    return TRUE;
}

// The ID of the message written where the iter is, if any
static char *find_message_at(GtkTextBuffer *buffer, const GtkTextIter *where) {
    GtkTextIter iter = *where;
    do {
        GSList *marks = p_gtk_text_iter_get_marks(&iter);
        for (GSList *mark = marks; mark != NULL; mark = mark->next) {
            const char *name = p_gtk_text_mark_get_name(mark->data);
            // its first part's start too: a picture's, before its caption, where MARK_START is
            if (name != NULL && g_str_has_prefix(name, MARK_PART_START)) {
                // within that part only: another message may stand between it and the next
                const char *rest = name + strlen(MARK_PART_START);
                const char *dash = strchr(rest, '-');
                GtkTextIter end;
                char *found = dash != NULL && get_part_end(buffer, atoi(rest), dash + 1, &end) && p_gtk_text_iter_compare(where, &end) < 0 ? g_strdup(dash + 1) : NULL;
                g_slist_free(marks);
                return found;
            }
            gboolean first = name != NULL && g_str_has_prefix(name, MARK_FIRST);
            if (name != NULL && (first || g_str_has_prefix(name, MARK_START))) {
                const char *id = name + strlen(first ? MARK_FIRST : MARK_START);
                GtkTextMark *end_mark = get_mark(buffer, MARK_END, id);
                GtkTextIter end;
                if (end_mark != NULL) {
                    p_gtk_text_buffer_get_iter_at_mark(buffer, &end, end_mark);
                }
                char *found = end_mark != NULL && p_gtk_text_iter_compare(where, &end) < 0 ? g_strdup(id) : NULL;
                g_slist_free(marks);
                // the latest message starting before it is the only one it may be in
                return found;
            }
        }
        g_slist_free(marks);
    } while (p_gtk_text_iter_backward_char(&iter));
    return NULL;
}

/*
 * Reactions: the line under a message lists them, each with its count if more than one, ours in
 * bold, as tdlib-purple does; pointed at, a reaction says who gave it; clicked, it is given as
 * ours, or ours taken back. The line is in the conversation only, not in its log.
 */
#define REACTION_TAG "gowhatsapp-reaction "
#define REACTION_NAMES_KEY "gowhatsapp-reaction-names"
#define REACTION_TIPS_KEY "gowhatsapp-reaction-tips"
// the reactions offered by a message's menu, WhatsApp's own first six
static const char *const quick_reactions[] = {"\xf0\x9f\x91\x8d", "\xe2\x9d\xa4\xef\xb8\x8f", "\xf0\x9f\x98\x82", "\xf0\x9f\x98\xae", "\xf0\x9f\x98\xa2", "\xf0\x9f\x99\x8f"};

// Gives a reaction as ours, or takes ours back (an empty emoji), as ?react does
static void react(PurpleConversation *conv, const char *id, const char *emoji) {
    char *command = g_strdup_printf("?react %s %s", id, emoji);
    gowhatsapp_go_send_message(purple_conversation_get_account(conv), (char *)chat_of(conv), command, purple_conversation_get_type(conv) == PURPLE_CONV_TYPE_CHAT);
    g_free(command);
}

typedef struct {
    PurpleConversation *conv;
    char *id;
    char *emoji;
} reaction_request;

static void reaction_request_free(gpointer data, GClosure *closure) {
    reaction_request *request = data;
    g_free(request->id);
    g_free(request->emoji);
    g_free(request);
}

static void reaction_chosen(GtkWidget *item, gpointer data) {
    reaction_request *request = data;
    if (g_list_find(purple_get_conversations(), request->conv) != NULL) {
        purple_debug_info(GOWHATSAPP_NAME, "Reaction %s to message %s picked.\n", request->emoji[0] ? request->emoji : "taken back", request->id);
        react(request->conv, request->id, request->emoji);
    }
}

static GtkWidget *reaction_item(PurpleConversation *conv, const char *label, const char *id, const char *emoji, GCallback chosen) {
    reaction_request *request = g_new0(reaction_request, 1);
    request->conv = conv;
    request->id = g_strdup(id);
    request->emoji = g_strdup(emoji);
    GtkWidget *item = p_gtk_menu_item_new_with_mnemonic(label);
    g_signal_connect_data(item, "activate", chosen, request, reaction_request_free, 0);
    return item;
}

/*
 * Whether what was typed as a reaction can be one: WhatsApp takes any text, not only an emoji (a
 * flag, a skin tone, a family joined by zero-width joiners), letters and words too, as its server
 * passes them on; not too long, though.
 */
#define REACTION_LENGTH_MAX 64 // bytes

static gboolean reaction_acceptable(const char *text) {
    return text != NULL && *text != '\0' && strlen(text) <= REACTION_LENGTH_MAX && g_utf8_validate(text, -1, NULL);
}

static void other_reaction_typed(gpointer data, const char *typed) {
    reaction_request *request = data;
    char *emoji = g_strstrip(g_strdup(typed != NULL ? typed : ""));
    if (g_list_find(purple_get_conversations(), request->conv) == NULL) {
        // closed meanwhile
    } else if (reaction_acceptable(emoji)) {
        purple_debug_info(GOWHATSAPP_NAME, "Reaction %s to message %s typed.\n", emoji, request->id);
        react(request->conv, request->id, emoji);
    } else if (*emoji != '\0') {
        purple_conversation_write(request->conv, "", "Not sent as a reaction: too long for one.", PURPLE_MESSAGE_SYSTEM | PURPLE_MESSAGE_NO_LOG | PURPLE_MESSAGE_ERROR, time(NULL));
    }
    g_free(emoji);
    reaction_request_free(request, NULL);
}

static void other_reaction_cancelled(gpointer data, const char *typed) {
    reaction_request_free(data, NULL);
}

// Any emoji, as the phone app takes: typed, pasted or picked by the desktop's emoji input
// the emoji the picker offers, by its rows
typedef struct {
    reaction_request *request;
    char **emoji;
} reaction_picker;

static void reaction_picked(int index, const char *typed, gpointer data) {
    reaction_picker *picker = data;
    // the conversation may have closed meanwhile; that checks it
    if (index >= 0) {
        other_reaction_typed(picker->request, picker->emoji[index]);
    } else {
        other_reaction_typed(picker->request, typed);
    }
    picker->request = NULL; // freed there
}

static void reaction_picker_free(gpointer data) {
    reaction_picker *picker = data;
    if (picker->request != NULL) {
        reaction_request_free(picker->request, NULL);
    }
    g_strfreev(picker->emoji);
    g_free(picker);
}

/*
 * The emoji by their names (see emoji_names.go), searched by any word of them, in the user's
 * language or in English; what is typed taken as it is too, as WhatsApp takes any text. FALSE
 * without the picker (not Pidgin), or without names.
 */
static gboolean pick_reaction(reaction_request *request, const char *initial) {
    char *names = gowhatsapp_go_emoji_names();
    char **lines = g_strsplit(names != NULL ? names : "", "\n", -1);
    g_free(names);
    guint count = 0;
    GPtrArray *emoji = g_ptr_array_new();
    GPtrArray *labels = g_ptr_array_new_with_free_func(g_free);
    GPtrArray *details = g_ptr_array_new_with_free_func(g_free);
    GPtrArray *tooltips = g_ptr_array_new_with_free_func(g_free);
    for (char **line = lines; *line != NULL; line++) {
        char **fields = g_strsplit(*line, "\t", 3);
        if (g_strv_length(fields) == 3) {
            g_ptr_array_add(emoji, g_strdup(fields[0]));
            g_ptr_array_add(labels, g_strdup_printf("%s   %s", fields[0], fields[1]));
            g_ptr_array_add(details, g_strdup(fields[2]));
            // pointed at, the emoji as big as the font draws it, with its name
            char *emoji_markup = g_markup_escape_text(fields[0], -1);
            char *name_markup = g_markup_escape_text(fields[1], -1);
            g_ptr_array_add(tooltips, g_strdup_printf("<span size=\"72000\">%s</span>\n%s", emoji_markup, name_markup));
            g_free(name_markup);
            g_free(emoji_markup);
            count++;
        }
        g_strfreev(fields);
    }
    g_strfreev(lines);
    g_ptr_array_add(emoji, NULL);
    if (count == 0) {
        // no names to find any by: the field asks, as without the picker
        g_strfreev((char **)g_ptr_array_free(emoji, FALSE));
        g_ptr_array_free(labels, TRUE);
        g_ptr_array_free(details, TRUE);
        g_ptr_array_free(tooltips, TRUE);
        return FALSE;
    }
    reaction_picker *picker = g_new0(reaction_picker, 1);
    picker->request = request;
    picker->emoji = (char **)g_ptr_array_free(emoji, FALSE);
    gboolean asked = gowhatsapp_pidgin_choose_one("React", "Find an emoji by a word of it, or type what to react with, as WhatsApp takes any text:",
        (const char *const *)labels->pdata, (const char *const *)details->pdata, (const char *const *)tooltips->pdata, count,
        "React with \xc2\xab<b>%s</b>\xc2\xbb, as typed", initial, reaction_picked, picker, reaction_picker_free);
    if (!asked) {
        picker->request = NULL; // the caller's still
        reaction_picker_free(picker);
    }
    g_ptr_array_free(labels, TRUE);
    g_ptr_array_free(details, TRUE);
    g_ptr_array_free(tooltips, TRUE);
    return asked;
}

static void other_reaction_chosen(GtkWidget *item, gpointer data) {
    reaction_request *picked = data;
    if (g_list_find(purple_get_conversations(), picked->conv) == NULL) {
        return;
    }
    reaction_request *request = g_new0(reaction_request, 1);
    request->conv = picked->conv;
    request->id = g_strdup(picked->id);
    if (pick_reaction(request, picked->emoji)) {
        return;
    }
    purple_request_input(picked->conv, "React", "React with any emoji, or any text",
        "Type or paste what to react with: an emoji (a flag or a skin tone counts as one), or any text, as WhatsApp takes it.",
        picked->emoji, FALSE, FALSE, NULL,
        "_React", G_CALLBACK(other_reaction_typed), "_Cancel", G_CALLBACK(other_reaction_cancelled),
        purple_conversation_get_account(picked->conv), NULL, picked->conv, request);
}

/*
 * "React" with WhatsApp's quick reactions, then ours if it is none of them, ours marked, and
 * "Other Emoji..." for any; and "Take Back Reaction" if we gave one.
 */
static void add_reaction_items(PurpleConversation *conv, GtkWidget *menu, const char *id, const char *own) {
    GtkWidget *submenu = p_gtk_menu_new();
    gboolean own_listed = own[0] == '\0';
    for (gsize i = 0; i < G_N_ELEMENTS(quick_reactions); i++) {
        own_listed = own_listed || purple_strequal(own, quick_reactions[i]);
        char *label = purple_strequal(own, quick_reactions[i]) ? g_strdup_printf("%s \xe2\x9c\x93", quick_reactions[i]) : g_strdup(quick_reactions[i]);
        p_gtk_menu_shell_append((GtkMenuShell *)submenu, reaction_item(conv, label, id, quick_reactions[i], G_CALLBACK(reaction_chosen)));
        g_free(label);
    }
    if (!own_listed) {
        char *label = g_strdup_printf("%s \xe2\x9c\x93", own);
        p_gtk_menu_shell_append((GtkMenuShell *)submenu, reaction_item(conv, label, id, own, G_CALLBACK(reaction_chosen)));
        g_free(label);
    }
    GtkWidget *other = reaction_item(conv, "_Other Emoji\xe2\x80\xa6", id, own, G_CALLBACK(other_reaction_chosen));
    p_gtk_menu_shell_append((GtkMenuShell *)submenu, p_gtk_separator_menu_item_new());
    p_gtk_menu_shell_append((GtkMenuShell *)submenu, other);
    GtkWidget *item = p_gtk_menu_item_new_with_mnemonic("_React");
    p_gtk_menu_item_set_submenu((GtkMenuItem *)item, submenu);
    p_gtk_menu_shell_append((GtkMenuShell *)menu, p_gtk_separator_menu_item_new());
    p_gtk_menu_shell_append((GtkMenuShell *)menu, item);
    if (own[0]) {
        p_gtk_menu_shell_append((GtkMenuShell *)menu, reaction_item(conv, "_Take Back Reaction", id, "", G_CALLBACK(reaction_chosen)));
    }
    p_gtk_widget_show_all(menu);
}

// The message and the emoji a reaction's tag is for, from its name
static gboolean reaction_of_tag(GtkTextTag *tag, char **id, char **emoji) {
    char *name = NULL;
    g_object_get(G_OBJECT(tag), "name", &name, NULL);
    gboolean found = name != NULL && g_str_has_prefix(name, REACTION_TAG);
    if (found) {
        char **parts = g_strsplit(name + strlen(REACTION_TAG), "\t", 2);
        found = parts[0] != NULL && parts[1] != NULL;
        if (found) {
            *id = g_strdup(parts[0]);
            *emoji = g_strdup(parts[1]);
        }
        g_strfreev(parts);
    }
    g_free(name);
    return found;
}

static GtkTextTag *reaction_tag_at(const GtkTextIter *where) {
    GSList *tags = p_gtk_text_iter_get_tags(where);
    GtkTextTag *found = NULL;
    for (GSList *tag = tags; tag != NULL && found == NULL; tag = tag->next) {
        if (g_object_get_data(G_OBJECT(tag->data), REACTION_NAMES_KEY) != NULL) {
            found = tag->data;
        }
    }
    g_slist_free(tags);
    return found;
}

// Clicked: given as ours, or ours taken back if it is the one
static gboolean reaction_event(GtkTextTag *tag, GObject *view, GdkEvent *event, GtkTextIter *where, gpointer data) {
    PurpleConversation *conv = data;
    if (event->type != GDK_BUTTON_RELEASE || event->button.button != 1 || g_list_find(purple_get_conversations(), conv) == NULL) {
        return FALSE;
    }
    char *id = NULL, *emoji = NULL;
    if (reaction_of_tag(tag, &id, &emoji)) {
        char *own = gowhatsapp_go_own_reaction(purple_conversation_get_account(conv), (char *)chat_of(conv), id);
        if (own != NULL) {
            gboolean ours = purple_strequal(own, emoji);
            purple_debug_info(GOWHATSAPP_NAME, "Reaction %s to message %s clicked: %s.\n", emoji, id, ours ? "taking it back" : "giving it");
            react(conv, id, ours ? "" : emoji);
            g_free(own);
        }
    }
    g_free(id);
    g_free(emoji);
    // not taken for the start of a selection
    return TRUE;
}

// Pointed at: who gave it
static gboolean querying_tooltip(GtkWidget *view, gint x, gint y, gboolean keyboard, GtkTooltip *tooltip, gpointer data) {
    if (keyboard) {
        return FALSE;
    }
    gint buffer_x, buffer_y;
    GtkTextIter where;
    p_gtk_text_view_window_to_buffer_coords((GtkTextView *)view, GTK_TEXT_WINDOW_WIDGET, x, y, &buffer_x, &buffer_y);
    p_gtk_text_view_get_iter_at_location((GtkTextView *)view, &where, buffer_x, buffer_y);
    GtkTextTag *tag = reaction_tag_at(&where);
    const char *names = tag != NULL ? g_object_get_data(G_OBJECT(tag), REACTION_NAMES_KEY) : NULL;
    if (names == NULL) {
        return FALSE;
    }
    p_gtk_tooltip_set_text(tooltip, names);
    return TRUE;
}

// Writes the line of a message's reactions under it anew, the view left as it is
static void place_reactions(PurpleConversation *conv, GtkIMHtml *imhtml, const char *id, const char *text) {
    GtkTextBuffer *buffer = imhtml->text_buffer;
    GtkTextMark *start_mark = get_mark(buffer, MARK_START, id);
    GtkTextMark *end_mark = get_mark(buffer, MARK_END, id);
    if (start_mark == NULL || end_mark == NULL) {
        return;
    }
    GtkTextIter start;
    p_gtk_text_buffer_get_iter_at_mark(buffer, &start, start_mark);
    // the line as it was goes
    GtkTextIter end, line_end;
    p_gtk_text_buffer_get_iter_at_mark(buffer, &end, end_mark);
    if (p_gtk_text_iter_compare(&start, &end) >= 0) {
        // trimmed away by Pidgin, its marks left at the top: no line for it
        return;
    }
    GtkTextMark *line_mark = get_mark(buffer, MARK_REACTIONS, id);
    if (line_mark != NULL) {
        p_gtk_text_buffer_get_iter_at_mark(buffer, &line_end, line_mark);
        if (p_gtk_text_iter_compare(&end, &line_end) < 0) {
            p_gtk_imhtml_delete(imhtml, &end, &line_end);
            p_gtk_text_buffer_get_iter_at_mark(buffer, &end, end_mark);
        }
        p_gtk_text_buffer_delete_mark(buffer, line_mark);
    }
    if (text == NULL || text[0] == '\0') {
        return;
    }
    // right gravity only while the line goes in: kept so at the end of the conversation, it would go past the next message too
    GtkTextMark *after = p_gtk_text_buffer_create_mark(buffer, NULL, &end, FALSE);
    char **lines = g_strsplit(text, "\n", -1);
    for (int i = 0; lines[i] != NULL; i++) {
        char **fields = g_strsplit(lines[i], "\t", 4);
        if (g_strv_length(fields) == 4) {
            const char *emoji = fields[0], *count = fields[1], *names = fields[3];
            gboolean ours = purple_strequal(fields[2], "1");
            p_gtk_imhtml_insert_html_at_iter(imhtml, i > 0 ? "<font size=\"2\">&nbsp;&nbsp;&nbsp;</font>" : "<br>", GTK_IMHTML_NO_SCROLL, &end);
            p_gtk_text_buffer_get_iter_at_mark(buffer, &end, after);
            gint start = p_gtk_text_iter_get_offset(&end);
            char *escaped = g_markup_escape_text(emoji, -1);
            // a number, as reactions_text writes it
            int how_many = atoi(count);
            char *counted = how_many > 1 ? g_strdup_printf(" %d", how_many) : g_strdup("");
            char *html = g_strdup_printf("<font size=\"2\">%s%s%s%s</font>", ours ? "<b>" : "", escaped, counted, ours ? "</b>" : "");
            g_free(counted);
            p_gtk_imhtml_insert_html_at_iter(imhtml, html, GTK_IMHTML_NO_SCROLL, &end);
            p_gtk_text_buffer_get_iter_at_mark(buffer, &end, after);
            g_free(html);
            g_free(escaped);
            // tagged as this message's reaction, for the tooltip and the click
            char *tag_name = g_strdup_printf(REACTION_TAG "%s\t%s", id, emoji);
            GtkTextTag *tag = p_gtk_text_tag_table_lookup(p_gtk_text_buffer_get_tag_table(buffer), tag_name);
            if (tag == NULL) {
                tag = p_gtk_text_buffer_create_tag(buffer, tag_name, NULL);
                g_signal_connect(tag, "event", G_CALLBACK(reaction_event), conv);
            }
            g_free(tag_name);
            g_object_set_data_full(G_OBJECT(tag), REACTION_NAMES_KEY, g_strdup(names), g_free);
            GtkTextIter from;
            p_gtk_text_buffer_get_iter_at_offset(buffer, &from, start);
            p_gtk_text_buffer_apply_tag(buffer, tag, &from, &end);
        }
        g_strfreev(fields);
    }
    g_strfreev(lines);
    set_mark(buffer, MARK_REACTIONS, id, &end);
    p_gtk_text_buffer_delete_mark(buffer, after);
    if (g_object_get_data(G_OBJECT(imhtml), REACTION_TIPS_KEY) == NULL) {
        g_signal_connect(imhtml, "query-tooltip", G_CALLBACK(querying_tooltip), NULL);
        g_object_set_data(G_OBJECT(imhtml), REACTION_TIPS_KEY, GINT_TO_POINTER(1));
        p_gtk_widget_set_has_tooltip((GtkWidget *)imhtml, TRUE);
    }
}

void gowhatsapp_pidgin_show_reactions(PurpleConversation *conv, const char *id, const char *text) {
    GtkIMHtml *imhtml = get_imhtml(conv);
    if (imhtml == NULL) {
        return;
    }
    // shown at the bottom, the conversation stays there with the line under its last message
    GtkAdjustment *adjustment = ((GtkTextView *)imhtml)->vadjustment;
    gboolean at_bottom = adjustment != NULL && adjustment->value >= adjustment->upper - adjustment->page_size - 1;
    place_reactions(conv, imhtml, id, text);
    if (at_bottom) {
        p_gtk_imhtml_scroll_to_end(imhtml, FALSE);
    }
}

/*
 * The menu of a conversation's text, as Pidgin opens it with the right button, gets "Edit
 * Message" on a message of ours that can still be edited.
 */
static gboolean populating_popup(GSignalInvocationHint *hint, guint count, const GValue *params, gpointer data) {
    GtkWidget *view = count > 1 ? g_value_get_object(&params[0]) : NULL;
    GtkWidget *menu = view != NULL ? g_value_get_object(&params[1]) : NULL;
    PurpleConversation *conv = NULL;
    for (GList *c = purple_get_conversations(); view != NULL && c != NULL && conv == NULL; c = c->next) {
        GtkIMHtml *imhtml = get_imhtml(c->data);
        if (imhtml != NULL && (GtkWidget *)(imhtml) == view) {
            conv = c->data;
        }
    }
    if (conv == NULL || menu == NULL || chat_of(conv) == NULL) {
        return TRUE;
    }
    gint x, y, buffer_x, buffer_y;
    GtkTextIter where;
    p_gtk_widget_get_pointer(view, &x, &y);
    p_gtk_text_view_window_to_buffer_coords((GtkTextView *)(view), GTK_TEXT_WINDOW_WIDGET, x, y, &buffer_x, &buffer_y);
    // the character under the pointer, or the last of its line, if past it: not the place after,
    // which for the last of a message is past its end
    gint trailing;
    p_gtk_text_view_get_iter_at_position((GtkTextView *)(view), &where, &trailing, buffer_x, buffer_y);
    char *id = find_message_at(((GtkIMHtml *)view)->text_buffer, &where);
    char *text = id != NULL ? gowhatsapp_go_editable_text(purple_conversation_get_account(conv), (char *)chat_of(conv), id) : NULL;
    char *own = id != NULL ? gowhatsapp_go_own_reaction(purple_conversation_get_account(conv), (char *)chat_of(conv), id) : NULL;
    if (own != NULL) {
        add_reaction_items(conv, menu, id, own);
        g_free(own);
    }
    if (id != NULL && gowhatsapp_go_forwardable(purple_conversation_get_account(conv), (char *)chat_of(conv), id)) {
        edit_request *request = g_new0(edit_request, 1);
        request->conv = conv;
        request->id = g_strdup(id);
        GtkWidget *item = p_gtk_menu_item_new_with_mnemonic("_Forward...");
        g_signal_connect_data(item, "activate", G_CALLBACK(forward_chosen_from_menu), request, edit_request_free, 0);
        p_gtk_menu_shell_append((GtkMenuShell *)(menu), item);
        p_gtk_widget_show_all(menu);
    }
    if (id != NULL && gowhatsapp_go_deletable(purple_conversation_get_account(conv), (char *)chat_of(conv), id)) {
        edit_request *request = g_new0(edit_request, 1);
        request->conv = conv;
        request->id = g_strdup(id);
        GtkWidget *item = p_gtk_menu_item_new_with_mnemonic("_Delete Message...");
        g_signal_connect_data(item, "activate", G_CALLBACK(delete_chosen), request, edit_request_free, 0);
        p_gtk_menu_shell_append((GtkMenuShell *)(menu), p_gtk_separator_menu_item_new());
        p_gtk_menu_shell_append((GtkMenuShell *)(menu), item);
        p_gtk_widget_show_all(menu);
    }
    if (text != NULL) {
        edit_request *request = g_new0(edit_request, 1);
        request->conv = conv;
        request->id = id;
        request->text = text;
        id = NULL;
        GtkWidget *item = p_gtk_menu_item_new_with_mnemonic("_Edit Message");
        g_signal_connect_data(item, "activate", G_CALLBACK(edit_chosen), request, edit_request_free, 0);
        p_gtk_menu_shell_append((GtkMenuShell *)(menu), p_gtk_separator_menu_item_new());
        p_gtk_menu_shell_append((GtkMenuShell *)(menu), item);
        p_gtk_widget_show_all(menu);
    }
    g_free(id);
    // kept for every menu
    return TRUE;
}

/*
 * A conversation opened is filled with its latest lines from its logs, as tdlib-purple fills one
 * from Telegram and its log: as logged, pictures and all, not logged again; a message the log
 * marks with its ID gets its marks, to be edited, reacted to and deleted as one shown since.
 * Only logs in HTML are read.
 */
#define HISTORY_LINES 50
#define LOG_HEADER_END "</b></span> "

// A log's lines of messages and notices, oldest first; its document's own lines left out, and
// libpurple's notice of each time the account disconnected, which would crowd out the messages.
// A message of several lines is logged over as many, the time on the first only and the message's
// marker at the end of the last: they are one line, as they were one message.
static GPtrArray *logged_lines(const char *content) {
    GPtrArray *lines = g_ptr_array_new_with_free_func(g_free);
    char *disconnected = g_markup_escape_text(g_dgettext("pidgin", "The account has disconnected and you are no longer in this chat. You will automatically rejoin the chat when the account reconnects."), -1);
    char **all = g_strsplit(content, "\n", -1);
    GString *entry = NULL;
    for (char **line = all; ; line++) {
        const char *time_start = *line != NULL ? strstr(*line, LOG_TIME_START) : NULL;
        const char *time_end = time_start != NULL ? strstr(time_start, LOG_TIME_END) : NULL;
        gboolean timed = time_start != NULL && time_start - *line <= 40 && time_end != NULL;
        // or nothing after the last line's end, in a log still written to
        gboolean document_end = *line == NULL || (**line == '\0' && line[1] == NULL) || g_str_has_prefix(*line, "</p>") || g_str_has_prefix(*line, "</body>") || g_str_has_prefix(*line, "</html>");
        if (entry != NULL && !timed && !document_end) {
            // the message's next line
            g_string_append_printf(entry, "<br>%s", *line);
            continue;
        }
        if (entry != NULL) {
            gsize length = entry->len;
            if (length >= 4 && g_ascii_strcasecmp(entry->str + length - 4, "<br>") == 0) {
                g_string_truncate(entry, length - 4);
            }
            g_ptr_array_add(lines, g_string_free(entry, FALSE));
            entry = NULL;
        }
        if (*line == NULL) {
            break;
        }
        if (!timed) {
            continue;
        }
        // as libpurple logs a notice: "(time)</span><b> notice</b>"
        const char *notice = time_end + strlen(LOG_TIME_END);
        if (time_start == *line && g_str_has_prefix(notice, "<b> ") && g_str_has_prefix(notice + strlen("<b> "), disconnected)) {
            continue;
        }
        entry = g_string_new(*line);
    }
    g_strfreev(all);
    g_free(disconnected);
    return lines;
}

// "<img src='name'>": the file beside the log, put into the image store, by its id; the ids to unreference once written
static char *load_logged_images(const char *html, const char *directory, GArray *image_ids) {
    GString *out = g_string_new(NULL);
    const char *p = html;
    const char *img;
    while ((img = strstr(p, "<img src=")) != NULL) {
        const char *name_start = img + strlen("<img src=");
        char quote = *name_start;
        const char *name_end = (quote == '\'' || quote == '"') ? strchr(name_start + 1, quote) : NULL;
        if (name_end == NULL) {
            break;
        }
        char *name = g_strndup(name_start + 1, name_end - name_start - 1);
        char *base = g_path_get_basename(name);
        char *path = g_build_filename(directory, base, NULL);
        gchar *data = NULL;
        gsize size = 0;
        g_string_append_len(out, p, img - p);
        if (purple_strequal(base, name) && g_file_get_contents(path, &data, &size, NULL)) {
            // the store takes the data
            int id = purple_imgstore_add_with_id(data, size, base);
            g_array_append_val(image_ids, id);
            g_string_append_printf(out, "<img id=\"%d\"", id);
        } else {
            g_string_append(out, "<img alt=\"\"");
        }
        g_free(path);
        g_free(base);
        g_free(name);
        p = name_end + 1;
    }
    g_string_append(out, p);
    char *shown = g_string_free(out, FALSE);
    // links in the message, as Pidgin makes them of one shown as it comes: logged as it came
    char *body = strstr(shown, LOG_HEADER_END);
    body = body != NULL ? body + strlen(LOG_HEADER_END) : strstr(shown, LOG_TIME_END);
    if (body != NULL) {
        char *linked = purple_markup_linkify(body);
        *body = '\0';
        char *joined = g_strconcat(shown, linked, NULL);
        g_free(linked);
        g_free(shown);
        shown = joined;
    }
    return shown;
}

// Inserts HTML at the mark, of right gravity, which stays after it
static void insert_at(GtkIMHtml *imhtml, GtkTextMark *at, const char *html) {
    GtkTextIter where;
    p_gtk_text_buffer_get_iter_at_mark(imhtml->text_buffer, &where, at);
    p_gtk_imhtml_insert_html_at_iter(imhtml, html, GTK_IMHTML_NO_SCROLL, &where);
}

/*
 * A conversation's text, as tdlib-purple keeps a tab: filled from its logs, and going back as it
 * is scrolled to its top; kept to half of the lines Pidgin keeps (its preference
 * "scrollback_lines"), trimmed by whole messages: the newest taken off as earlier ones come above,
 * written back from the logs as it is scrolled to its end, the earliest then taken off. While it
 * stops short of the newest, what comes is logged and not shown, until it is scrolled there, or a
 * message is sent.
 *
 * Each line read back has a mark where it starts, with its place in the logs: the log's path, and
 * the line's number among those logged_lines() gives of it.
 */
#define HISTORY_KEY "gowhatsapp-history"
#define SCROLLBACK_PREF "/pidgin/conversations/scrollback_lines"
#define LATER_LINES 50

typedef struct {
    char *path; // NULL: before all logs
    gint line;  // G_MAXINT: after the log's last line
} log_place;

typedef struct {
    GtkTextMark *mark;
    log_place place;
} line_mark;

typedef struct {
    GtkTextBuffer *buffer;
    GPtrArray *lines;       // of line_mark
    log_place live;         // where what is shown as it comes starts in the logs
    GtkTextMark *live_mark; // and in the text; NULL while it stops short of the newest
    gboolean stops_short;
    log_place end;          // the first line not shown, where it stops short
    guint idle;
    GHashTable *written;    // the IDs of the messages written from the logs, whichever batch
    gboolean unlogged;      // a message shown that came while not logged: the logs cannot give it back
} history_state;

typedef struct {
    char *html;
    char *directory;
    log_place place;
} taken_line;

static void line_mark_free(gpointer data) {
    line_mark *line = data;
    g_free(line->place.path);
    g_free(line);
}

static void taken_line_free(gpointer data) {
    taken_line *line = data;
    g_free(line->html);
    g_free(line->directory);
    g_free(line->place.path);
    g_free(line);
}

static void set_place(log_place *place, const char *path, gint line) {
    char *copy = g_strdup(path);
    g_free(place->path);
    place->path = copy;
    place->line = line;
}

// logs by their names, which start with the time they were opened
// When a log was begun, as libpurple reads its name (2026-11-01.011000-0500EST.html): the instant, its zone counted; 0 if not so named
static time_t log_begun(const char *base) {
    const char *rest = NULL;
    long zone = PURPLE_NO_TZ_OFF;
    time_t when = purple_str_to_time(base, FALSE, NULL, &zone, &rest);
    return rest != NULL && zone != PURPLE_NO_TZ_OFF ? when : 0;
}

// Logs in the order they were begun, their zones counted (a clock set back makes names of later ones sort first), then by name
static gint compare_paths(const char *a, const char *b) {
    if (a == NULL || b == NULL) {
        return a == NULL ? (b == NULL ? 0 : -1) : 1;
    }
    char *x = g_path_get_basename(a);
    char *y = g_path_get_basename(b);
    time_t x_begun = log_begun(x), y_begun = log_begun(y);
    gint result = x_begun != 0 && y_begun != 0 && x_begun != y_begun ? (x_begun > y_begun) - (x_begun < y_begun) : strcmp(x, y);
    g_free(x);
    g_free(y);
    return result;
}

static gint compare_places(const log_place *a, const log_place *b) {
    gint by_path = compare_paths(a->path, b->path);
    return by_path != 0 ? by_path : (a->line > b->line) - (a->line < b->line);
}

static gint by_path(gconstpointer a, gconstpointer b) {
    return compare_paths(*(const char *const *)a, *(const char *const *)b);
}

// The conversation's logs in HTML, oldest first: by when they were begun, as places in them are compared
static GPtrArray *list_logs(PurpleConversation *conv) {
    PurpleLogType type = purple_conversation_get_type(conv) == PURPLE_CONV_TYPE_CHAT ? PURPLE_LOG_CHAT : PURPLE_LOG_IM;
    GList *logs = purple_log_get_logs(type, purple_conversation_get_name(conv), purple_conversation_get_account(conv));
    GPtrArray *paths = g_ptr_array_new_with_free_func(g_free);
    for (GList *l = logs; l != NULL; l = l->next) {
        PurpleLogCommonLoggerData *data = ((PurpleLog *)l->data)->logger_data;
        if (data != NULL && data->path != NULL && g_str_has_suffix(data->path, ".html")) {
            g_ptr_array_add(paths, g_strdup(data->path));
        }
    }
    g_list_foreach(logs, (GFunc)purple_log_free, NULL);
    g_list_free(logs);
    g_ptr_array_sort(paths, by_path);
    return paths;
}

// NULL: not read, the lines from it on to be read another time
static GPtrArray *read_log(const char *path) {
    gchar *content = NULL;
    GPtrArray *lines = g_file_get_contents(path, &content, NULL, NULL) ? logged_lines(content) : NULL;
    g_free(content);
    return lines;
}

static void take(GPtrArray *taken, GPtrArray *logged, const char *path, gint line) {
    taken_line *one = g_new0(taken_line, 1);
    one->html = g_strdup(g_ptr_array_index(logged, line));
    one->directory = g_path_get_dirname(path);
    set_place(&one->place, path, line);
    g_ptr_array_add(taken, one);
}

// Up to so many lines of the logs before the place, newest first
static GPtrArray *take_older(PurpleConversation *conv, const log_place *from, guint count) {
    GPtrArray *taken = g_ptr_array_new_with_free_func(taken_line_free);
    if (from->path == NULL) {
        return taken;
    }
    GPtrArray *paths = list_logs(conv);
    // the log it is in, or, gone, the last one before it
    gint file = -1;
    gint end = G_MAXINT;
    for (guint i = 0; i < paths->len; i++) {
        gint order = compare_paths(g_ptr_array_index(paths, i), from->path);
        if (order < 0) {
            file = i;
        } else {
            if (order == 0) {
                file = i;
                end = from->line;
            }
            break;
        }
    }
    for (; file >= 0 && taken->len < count; file--, end = G_MAXINT) {
        const char *path = g_ptr_array_index(paths, file);
        GPtrArray *logged = read_log(path);
        if (logged == NULL) {
            break;
        }
        gint line = MIN(end, (gint)logged->len);
        while (line > 0 && taken->len < count) {
            line--;
            take(taken, logged, path, line);
        }
        g_ptr_array_free(logged, TRUE);
    }
    g_ptr_array_free(paths, TRUE);
    return taken;
}

// Up to so many lines of the logs from the place on, oldest first; where the next would be, and whether there are more
static GPtrArray *take_newer(PurpleConversation *conv, const log_place *from, guint count, log_place *next, gboolean *more) {
    GPtrArray *taken = g_ptr_array_new_with_free_func(taken_line_free);
    GPtrArray *paths = list_logs(conv);
    set_place(next, from->path, from->line);
    *more = FALSE;
    guint file = 0;
    gint start = 0;
    while (file < paths->len) {
        gint order = compare_paths(g_ptr_array_index(paths, file), from->path);
        if (order >= 0) {
            start = order == 0 ? from->line : 0;
            break;
        }
        file++;
    }
    for (; file < paths->len; file++, start = 0) {
        const char *path = g_ptr_array_index(paths, file);
        GPtrArray *logged = read_log(path);
        if (logged == NULL) {
            set_place(next, path, start);
            *more = TRUE;
            break;
        }
        gint line = start;
        while (line < (gint)logged->len && taken->len < count) {
            take(taken, logged, path, line);
            line++;
        }
        // the log may grow: past its end is where its next line will be
        set_place(next, path, line);
        gboolean full = taken->len >= count;
        *more = line < (gint)logged->len || (full && file + 1 < paths->len);
        g_ptr_array_free(logged, TRUE);
        if (full) {
            break;
        }
    }
    g_ptr_array_free(paths, TRUE);
    return taken;
}

/*
 * A line of the log written at the mark (of right gravity, so after what goes in), with a line
 * break before it or after it, its marks set where the log says which message it is, and its
 * place in the logs marked where it starts
 */
// Each part of a message written here (its "Forwarded" line, its body), in this batch of lines or
// another, is marked as a part of it; the latest part takes its marks, as when shown live
// Returns the ID of the message written, if it got its marks here, for its reactions; the caller frees it
static char *write_logged_line(GtkIMHtml *imhtml, history_state *state, const taken_line *line, GtkTextMark *at, const char *before, const char *after, GArray *image_ids, GHashTable *written) {
    GtkTextBuffer *buffer = imhtml->text_buffer;
    char *html = load_logged_images(line->html, line->directory, image_ids);
    char *id = NULL;
    char *marker = strstr(html, GOWHATSAPP_LOG_MARKER_START);
    char *marker_end = marker != NULL ? strstr(marker, GOWHATSAPP_LOG_MARKER_END) : NULL;
    if (marker_end != NULL) {
        id = g_strndup(marker + strlen(GOWHATSAPP_LOG_MARKER_START), marker_end - marker - strlen(GOWHATSAPP_LOG_MARKER_START));
        memmove(marker, marker_end + strlen(GOWHATSAPP_LOG_MARKER_END), strlen(marker_end + strlen(GOWHATSAPP_LOG_MARKER_END)) + 1);
    }
    if (before != NULL) {
        insert_at(imhtml, at, before);
    }
    GtkTextIter where;
    p_gtk_text_buffer_get_iter_at_mark(buffer, &where, at);
    line_mark *placed = g_new0(line_mark, 1);
    // left gravity: the line goes after it
    placed->mark = p_gtk_text_buffer_create_mark(buffer, NULL, &where, TRUE);
    set_place(&placed->place, line->place.path, line->place.line);
    g_object_set_data(G_OBJECT(placed->mark), HISTORY_KEY, placed);
    g_ptr_array_add(state->lines, placed);
    char *header_end = strstr(html, LOG_HEADER_END);
    gboolean marked = FALSE;
    GtkTextMark *start_mark = id != NULL ? get_mark(buffer, MARK_START, id) : NULL;
    gboolean later_part = start_mark != NULL && g_hash_table_lookup_extended(written, id, NULL, NULL);
    // a message shown already, as one come since, keeps its marks there
    if (id != NULL && header_end != NULL && (start_mark == NULL || later_part)) {
        GtkTextIter start;
        if (start_mark != NULL) {
            p_gtk_text_buffer_get_iter_at_mark(buffer, &start, start_mark);
        }
        // an earlier part, from an older batch of lines, stands before the part with the marks
        // (written at its start, as the older lines go before the newer)
        gboolean earlier_part = later_part && p_gtk_text_iter_compare(&where, &start) <= 0;
        marked = !later_part;
        // a later part takes the marks: the line of reactions under the part before goes, to be
        // written again under this one
        GtkTextMark *reactions_mark = later_part && !earlier_part ? get_mark(buffer, MARK_REACTIONS, id) : NULL;
        if (reactions_mark != NULL) {
            GtkTextIter old_end, line_end;
            p_gtk_text_buffer_get_iter_at_mark(buffer, &old_end, get_mark(buffer, MARK_END, id));
            p_gtk_text_buffer_get_iter_at_mark(buffer, &line_end, reactions_mark);
            if (p_gtk_text_iter_compare(&old_end, &line_end) < 0) {
                p_gtk_imhtml_delete(imhtml, &old_end, &line_end);
            }
            p_gtk_text_buffer_delete_mark(buffer, reactions_mark);
            p_gtk_text_buffer_get_iter_at_mark(buffer, &where, at);
            marked = TRUE;
        }
        if (earlier_part || (later_part && get_mark(buffer, MARK_FIRST, id) == NULL)) {
            if (later_part) {
                // found again, as the line of reactions taken out leaves no place in the text valid
                p_gtk_text_buffer_get_iter_at_mark(buffer, &start, start_mark);
            }
            set_mark(buffer, MARK_FIRST, id, earlier_part ? &where : &start);
        }
        g_hash_table_insert(written, g_strdup(id), NULL);
        GtkTextMark *part_start = p_gtk_text_buffer_create_mark(buffer, NULL, &where, TRUE);
        if (!earlier_part) {
            set_mark(buffer, MARK_START, id, &where);
        }
        // the body after the sender's name, or after a header of the message's own (a reply's quote),
        // which ends with the marker for it, as displaying_message takes it
        char *body = header_end + strlen(LOG_HEADER_END);
        char *marker = strstr(body, BODY_MARKER);
        char *header = g_strndup(html, (marker != NULL ? marker : body) - html);
        insert_at(imhtml, at, header);
        g_free(header);
        p_gtk_text_buffer_get_iter_at_mark(buffer, &where, at);
        if (!earlier_part) {
            set_mark(buffer, MARK_BODY, id, &where);
        }
        GtkTextMark *part_body = p_gtk_text_buffer_create_mark(buffer, NULL, &where, TRUE);
        insert_at(imhtml, at, marker != NULL ? marker + strlen(BODY_MARKER) : body);
        p_gtk_text_buffer_get_iter_at_mark(buffer, &where, at);
        if (!earlier_part) {
            set_mark(buffer, MARK_END, id, &where);
        }
        GtkTextIter from, text_start;
        p_gtk_text_buffer_get_iter_at_mark(buffer, &from, part_start);
        p_gtk_text_buffer_get_iter_at_mark(buffer, &text_start, part_body);
        add_part(buffer, id, &from, &text_start, &where);
        p_gtk_text_buffer_delete_mark(buffer, part_start);
        p_gtk_text_buffer_delete_mark(buffer, part_body);
    } else {
        insert_at(imhtml, at, html);
    }
    if (after != NULL) {
        insert_at(imhtml, at, after);
    }
    g_free(html);
    if (!marked) {
        g_free(id);
        return NULL;
    }
    return id;
}

// The lines, newest first, written at the mark, oldest first, line breaks between
static void write_lines(PurpleConversation *conv, GtkIMHtml *imhtml, history_state *state, GPtrArray *lines, gboolean newest_first_order, GtkTextMark *at, gboolean break_before_first, gboolean break_after_last) {
    if (break_after_last && lines->len > 0) {
        // written first: a sender's name right before another in the same color would be one with
        // it, and the text that goes in between them would take the color too
        GtkTextIter where;
        insert_at(imhtml, at, "<br>");
        p_gtk_text_buffer_get_iter_at_mark(imhtml->text_buffer, &where, at);
        p_gtk_text_iter_backward_char(&where);
        p_gtk_text_buffer_move_mark(imhtml->text_buffer, at, &where);
        break_after_last = FALSE;
    }
    GArray *image_ids = g_array_new(FALSE, FALSE, sizeof(int));
    GPtrArray *ids = g_ptr_array_new_with_free_func(g_free);
    for (guint n = 0; n < lines->len; n++) {
        guint i = newest_first_order ? lines->len - 1 - n : n;
        gboolean first = n == 0;
        gboolean last = n == lines->len - 1;
        char *id = write_logged_line(imhtml, state, g_ptr_array_index(lines, i), at, !first || break_before_first ? "<br>" : NULL, last && break_after_last ? "<br>" : NULL, image_ids, state->written);
        if (id != NULL) {
            g_ptr_array_add(ids, id);
        }
    }
    // the reactions the plug-in keeps, under the messages they are to: the logs have none
    for (guint i = 0; i < ids->len; i++) {
        char *reactions = gowhatsapp_go_reactions_text(purple_conversation_get_account(conv), g_ptr_array_index(ids, i));
        if (reactions != NULL) {
            place_reactions(conv, imhtml, g_ptr_array_index(ids, i), reactions);
            g_free(reactions);
        }
    }
    g_ptr_array_free(ids, TRUE);
    // GtkIMHtml holds its own references by now
    for (guint i = 0; i < image_ids->len; i++) {
        purple_imgstore_unref_by_id(g_array_index(image_ids, int, i));
    }
    g_array_free(image_ids, TRUE);
}

static line_mark *line_mark_of(GtkTextMark *mark) {
    return g_object_get_data(G_OBJECT(mark), HISTORY_KEY);
}

static gboolean is_message_start(history_state *state, const GtkTextIter *iter) {
    gboolean found = FALSE;
    GSList *marks = p_gtk_text_iter_get_marks(iter);
    for (GSList *m = marks; m != NULL && !found; m = m->next) {
        const char *name = p_gtk_text_mark_get_name(m->data);
        found = m->data == state->live_mark || line_mark_of(m->data) != NULL || (name != NULL && g_str_has_prefix(name, MARK_START));
    }
    g_slist_free(marks);
    return found;
}

// The first line from this one on that starts a message, or -1
static gint find_start_line(history_state *state, gint line) {
    gint lines = p_gtk_text_buffer_get_line_count(state->buffer);
    for (; line < lines; line++) {
        GtkTextIter iter;
        p_gtk_text_buffer_get_iter_at_line(state->buffer, &iter, line);
        if (line > 0 && is_message_start(state, &iter)) {
            return line;
        }
    }
    return -1;
}

static void delete_line_mark(history_state *state, line_mark *line) {
    p_gtk_text_buffer_delete_mark(state->buffer, line->mark);
    g_ptr_array_remove(state->lines, line);
}

// Text taken out, and the marks of ours in it with it, which would otherwise stay where it was
static void take_out(GtkIMHtml *imhtml, history_state *state, GtkTextIter *from, GtkTextIter *to) {
    GPtrArray *gone = g_ptr_array_new();
    GtkTextIter iter = *from, end;
    p_gtk_text_buffer_get_end_iter(state->buffer, &end);
    // those where the text kept starts are its own
    gboolean to_end = p_gtk_text_iter_compare(to, &end) >= 0;
    while (p_gtk_text_iter_compare(&iter, to) < 0 || (to_end && p_gtk_text_iter_compare(&iter, to) == 0)) {
        GSList *marks = p_gtk_text_iter_get_marks(&iter);
        gboolean at_cut = p_gtk_text_iter_compare(&iter, from) == 0 && p_gtk_text_iter_get_offset(from) > 0;
        for (GSList *m = marks; m != NULL; m = m->next) {
            const char *name = p_gtk_text_mark_get_name(m->data);
            // where the cut starts, the end of the message kept before it, and its reactions', are its own
            if (at_cut && name != NULL && (g_str_has_prefix(name, MARK_END) || g_str_has_prefix(name, MARK_PART_END) || g_str_has_prefix(name, MARK_REACTIONS))) {
                continue;
            }
            if (line_mark_of(m->data) != NULL || m->data == state->live_mark || (name != NULL && g_str_has_prefix(name, "gowhatsapp-") && !g_str_has_prefix(name, EDIT_NOTICE))) {
                g_ptr_array_add(gone, m->data);
            }
        }
        g_slist_free(marks);
        if (p_gtk_text_iter_compare(&iter, &end) >= 0) {
            break;
        }
        p_gtk_text_iter_forward_char(&iter);
    }
    p_gtk_imhtml_delete(imhtml, from, to);
    for (guint i = 0; i < gone->len; i++) {
        GtkTextMark *mark = g_ptr_array_index(gone, i);
        line_mark *line = line_mark_of(mark);
        if (mark == state->live_mark) {
            state->live_mark = NULL;
            p_gtk_text_buffer_delete_mark(state->buffer, mark);
        } else if (line != NULL) {
            delete_line_mark(state, line);
        } else {
            const char *name = p_gtk_text_mark_get_name(mark);
            if (g_str_has_prefix(name, MARK_START)) {
                // read back, it is as logged first: the next edit is compared with that
                char *key = g_strconcat(EDITED_KEY, name + strlen(MARK_START), NULL);
                g_object_set_data(G_OBJECT(state->buffer), key, NULL);
                g_free(key);
            }
            p_gtk_text_buffer_delete_mark(state->buffer, mark);
        }
    }
    g_ptr_array_free(gone, TRUE);
}

// The lines a conversation is kept to; none if Pidgin keeps all
static gint window_lines(void) {
    gint lines = purple_prefs_exists(SCROLLBACK_PREF) ? purple_prefs_get_int(SCROLLBACK_PREF) : 0;
    return lines > 0 ? MAX(lines / 2, 2 * HISTORY_LINES) : 0;
}

// the window kept to, where what is taken out can be read back from the logs: none if not
static gboolean is_replayable(PurpleConversation *conv) {
    return purple_conversation_is_logging(conv) && purple_strequal(purple_prefs_get_string("/purple/logging/format"), "html");
}

static gint trim_window(history_state *state, PurpleConversation *conv) {
    return is_replayable(conv) && !state->unlogged ? window_lines() : 0;
}

/*
 * The first line read back, by its mark: of those where the text starts, as Pidgin trimming it
 * leaves the marks of the lines it took out there, the latest, the others forgotten
 */
static line_mark *first_line(history_state *state) {
    line_mark *first = NULL;
    gint first_offset = 0;
    for (guint i = 0; i < state->lines->len; i++) {
        line_mark *line = g_ptr_array_index(state->lines, i);
        GtkTextIter iter;
        p_gtk_text_buffer_get_iter_at_mark(state->buffer, &iter, line->mark);
        gint offset = p_gtk_text_iter_get_offset(&iter);
        if (first == NULL || offset < first_offset || (offset == first_offset && compare_places(&line->place, &first->place) > 0)) {
            first = line;
            first_offset = offset;
        }
    }
    for (guint i = 0; first != NULL && i < state->lines->len;) {
        line_mark *line = g_ptr_array_index(state->lines, i);
        GtkTextIter iter;
        p_gtk_text_buffer_get_iter_at_mark(state->buffer, &iter, line->mark);
        if (line != first && p_gtk_text_iter_get_offset(&iter) == first_offset) {
            delete_line_mark(state, line);
        } else {
            i++;
        }
    }
    return first;
}

// The newest lines taken off, down to the window's size, by whole messages: what came since the logs were read all of it
static void trim_end(GtkIMHtml *imhtml, history_state *state, gint window) {
    if (window <= 0 || p_gtk_text_buffer_get_line_count(state->buffer) <= window) {
        return;
    }
    gint line = find_start_line(state, window);
    if (line < 0) {
        return;
    }
    GtkTextIter cut;
    p_gtk_text_buffer_get_iter_at_line(state->buffer, &cut, line);
    log_place end = {NULL, 0};
    if (state->live_mark != NULL) {
        GtkTextIter live;
        p_gtk_text_buffer_get_iter_at_mark(state->buffer, &live, state->live_mark);
        if (p_gtk_text_iter_compare(&cut, &live) >= 0) {
            cut = live;
            set_place(&end, state->live.path, state->live.line);
        }
    }
    if (end.path == NULL && !(state->live_mark != NULL && state->live.path == NULL)) {
        // the first line read back from the cut on
        line_mark *next = NULL;
        gint next_offset = 0;
        gint cut_offset = p_gtk_text_iter_get_offset(&cut);
        for (guint i = 0; i < state->lines->len; i++) {
            line_mark *one = g_ptr_array_index(state->lines, i);
            GtkTextIter iter;
            p_gtk_text_buffer_get_iter_at_mark(state->buffer, &iter, one->mark);
            gint offset = p_gtk_text_iter_get_offset(&iter);
            if (offset >= cut_offset && (next == NULL || offset < next_offset)) {
                next = one;
                next_offset = offset;
            }
        }
        if (next == NULL) {
            return;
        }
        set_place(&end, next->place.path, next->place.line);
    }
    GtkTextIter from = cut, to;
    // with the line break before it, not the last character of what stays
    if (p_gtk_text_iter_backward_char(&from) && p_gtk_text_iter_get_char(&from) != '\n') {
        p_gtk_text_iter_forward_char(&from);
    }
    p_gtk_text_buffer_get_end_iter(state->buffer, &to);
    purple_debug_info(GOWHATSAPP_NAME, "Taking the lines from %d of %d off the conversation's end.\n", line, p_gtk_text_buffer_get_line_count(state->buffer));
    take_out(imhtml, state, &from, &to);
    state->stops_short = TRUE;
    set_place(&state->end, end.path, end.line);
    g_free(end.path);
}

// The earliest lines taken off, down to the window's size, by whole messages; with only_read, of those read back only
static void trim_start(GtkIMHtml *imhtml, history_state *state, gint window, gboolean only_read) {
    gint lines = p_gtk_text_buffer_get_line_count(state->buffer);
    if (window <= 0 || lines <= window) {
        return;
    }
    gint line = find_start_line(state, lines - window);
    if (line < 0) {
        return;
    }
    GtkTextIter from, to;
    p_gtk_text_buffer_get_iter_at_offset(state->buffer, &from, 0);
    p_gtk_text_buffer_get_iter_at_line(state->buffer, &to, line);
    if (only_read) {
        // what came since, without places in the logs, is Pidgin's to trim: up to the line it starts on
        GtkTextIter live;
        if (state->live_mark == NULL) {
            return;
        }
        p_gtk_text_buffer_get_iter_at_mark(state->buffer, &live, state->live_mark);
        if (p_gtk_text_iter_compare(&live, &to) < 0) {
            if (p_gtk_text_iter_get_offset(&live) == 0 || p_gtk_text_iter_get_char(&live) != '\n') {
                return;
            }
            p_gtk_text_iter_forward_char(&live);
            to = live;
        }
    }
    purple_debug_info(GOWHATSAPP_NAME, "Taking the lines up to %d of %d off the conversation's start.\n", line, lines);
    take_out(imhtml, state, &from, &to);
}

static history_state *history_of(PurpleConversation *conv, GtkIMHtml **imhtml) {
    *imhtml = g_list_find(purple_get_conversations(), conv) != NULL ? get_imhtml(conv) : NULL;
    return *imhtml != NULL ? g_object_get_data(G_OBJECT(*imhtml), HISTORY_KEY) : NULL;
}

/*
 * Scrolled to the top, the conversation gets the next older lines of its logs above, the view
 * kept where it was; the newest go, beyond its window
 */
static gboolean load_later(gpointer data);

static gboolean load_earlier(gpointer data) {
    PurpleConversation *conv = data;
    GtkIMHtml *imhtml;
    history_state *state = history_of(conv, &imhtml);
    if (state == NULL) {
        return FALSE;
    }
    state->idle = 0;
    GtkAdjustment *adjustment = ((GtkTextView *)imhtml)->vadjustment;
    if (adjustment != NULL && adjustment->value > adjustment->lower) {
        // scrolled away from the top meanwhile: to the end, stopping short, the later lines asked for instead
        if (state->stops_short && adjustment->value + adjustment->page_size >= adjustment->upper) {
            state->idle = g_idle_add(load_later, conv);
        }
        return FALSE;
    }
    line_mark *first = first_line(state);
    const log_place *from = first != NULL ? &first->place : state->live_mark != NULL ? &state->live : &state->end;
    GPtrArray *lines = take_older(conv, from, HISTORY_LINES);
    if (lines->len > 0) {
        GtkTextBuffer *buffer = imhtml->text_buffer;
        GtkTextIter top;
        p_gtk_text_buffer_get_iter_at_offset(buffer, &top, 0);
        // marks of left gravity at the top would stay before what goes in: moved after it
        GSList *at_top = p_gtk_text_iter_get_marks(&top);
        // where the view was: the line at the top, after what goes in above it
        GtkTextMark *kept = p_gtk_text_buffer_create_mark(buffer, NULL, &top, FALSE);
        GtkTextMark *at = p_gtk_text_buffer_create_mark(buffer, NULL, &top, FALSE);
        // a message's own marks there held at the end meanwhile, so that its parts in what goes in
        // are told by them as earlier ones, as they are
        GtkTextIter end;
        p_gtk_text_buffer_get_end_iter(buffer, &end);
        for (GSList *m = at_top; m != NULL; m = m->next) {
            const char *name = p_gtk_text_mark_get_name(m->data);
            if (name != NULL && g_str_has_prefix(name, "gowhatsapp-")) {
                p_gtk_text_buffer_move_mark(buffer, m->data, &end);
            }
        }
        write_lines(conv, imhtml, state, lines, TRUE, at, FALSE, TRUE);
        GtkTextIter old_top;
        p_gtk_text_buffer_get_iter_at_mark(buffer, &old_top, kept);
        p_gtk_text_buffer_get_end_iter(buffer, &end);
        for (GSList *m = at_top; m != NULL; m = m->next) {
            const char *name = p_gtk_text_mark_get_name(m->data);
            gboolean ours = name != NULL && g_str_has_prefix(name, "gowhatsapp-");
            GtkTextIter held;
            p_gtk_text_buffer_get_iter_at_mark(buffer, &held, m->data);
            // one of ours moved meanwhile, as a part's first mark, stays where it was moved to
            if (line_mark_of(m->data) != NULL || m->data == state->live_mark || (ours && p_gtk_text_iter_compare(&held, &end) == 0)) {
                p_gtk_text_buffer_move_mark(buffer, m->data, &old_top);
            }
        }
        g_slist_free(at_top);
        trim_end(imhtml, state, trim_window(state, conv));
        p_gtk_text_view_scroll_to_mark((GtkTextView *)imhtml, kept, 0, TRUE, 0, 0);
        p_gtk_text_buffer_delete_mark(buffer, at);
        p_gtk_text_buffer_delete_mark(buffer, kept);
        purple_debug_info(GOWHATSAPP_NAME, "Filled the conversation with %s with %u earlier lines of its log.\n", purple_conversation_get_name(conv), lines->len);
    }
    g_ptr_array_free(lines, TRUE);
    return FALSE;
}

/*
 * The next lines of the logs written at the end, where it stops short of the newest; the earliest
 * go, beyond the window. Once at the newest, what comes is shown again. The view is kept with the
 * line that was at the bottom, unless told to go to the end.
 */
static void write_later(GtkIMHtml *imhtml, history_state *state, PurpleConversation *conv, guint count, gboolean keep_view) {
    log_place next = {NULL, 0};
    gboolean more = FALSE;
    GPtrArray *lines = take_newer(conv, &state->end, count, &next, &more);
    GtkTextBuffer *buffer = imhtml->text_buffer;
    GtkTextIter end;
    p_gtk_text_buffer_get_end_iter(buffer, &end);
    GtkTextMark *seen = p_gtk_text_buffer_create_mark(buffer, NULL, &end, TRUE);
    GtkTextMark *at = p_gtk_text_buffer_create_mark(buffer, NULL, &end, FALSE);
    write_lines(conv, imhtml, state, lines, FALSE, at, p_gtk_text_iter_get_offset(&end) > 0, FALSE);
    set_place(&state->end, next.path, next.line);
    if (!more) {
        state->stops_short = FALSE;
        set_place(&state->live, next.path, next.line);
        p_gtk_text_buffer_get_end_iter(buffer, &end);
        state->live_mark = p_gtk_text_buffer_create_mark(buffer, NULL, &end, TRUE);
    }
    trim_start(imhtml, state, trim_window(state, conv), FALSE);
    if (keep_view) {
        p_gtk_text_view_scroll_to_mark((GtkTextView *)imhtml, seen, 0, TRUE, 0, 1.0);
    } else {
        p_gtk_text_view_scroll_to_mark((GtkTextView *)imhtml, at, 0, TRUE, 0, 1.0);
    }
    p_gtk_text_buffer_delete_mark(buffer, at);
    p_gtk_text_buffer_delete_mark(buffer, seen);
    purple_debug_info(GOWHATSAPP_NAME, "Filled the conversation with %s with %u later lines of its log%s.\n", purple_conversation_get_name(conv), lines->len, more ? "" : ", up to the newest");
    g_ptr_array_free(lines, TRUE);
    g_free(next.path);
}

static gboolean load_later(gpointer data) {
    PurpleConversation *conv = data;
    GtkIMHtml *imhtml;
    history_state *state = history_of(conv, &imhtml);
    if (state == NULL) {
        return FALSE;
    }
    state->idle = 0;
    GtkAdjustment *adjustment = ((GtkTextView *)imhtml)->vadjustment;
    if (adjustment != NULL && adjustment->value + adjustment->page_size < adjustment->upper) {
        // scrolled away from the end meanwhile: the view stays there; at the top, the earlier lines asked for instead
        if (adjustment->value <= adjustment->lower) {
            state->idle = g_idle_add(load_earlier, conv);
        }
        return FALSE;
    }
    if (state->stops_short) {
        write_later(imhtml, state, conv, LATER_LINES, TRUE);
    }
    return FALSE;
}

/*
 * While it stops short of the newest, a message is logged and not shown; one sent takes the
 * conversation to the newest, itself among them, as read from the log.
 */
static GPtrArray *take_newest(PurpleConversation *conv);
static void write_newest(GtkIMHtml *imhtml, history_state *state, PurpleConversation *conv, GPtrArray *lines);

// whether the newest log can be read back, the one a message just written is in
static gboolean newest_log_readable(PurpleConversation *conv) {
    // whether it can be opened, not read through: this is asked of each message while behind
    GPtrArray *paths = list_logs(conv);
    gboolean readable = paths->len > 0 && g_access(g_ptr_array_index(paths, paths->len - 1), R_OK) == 0;
    g_ptr_array_free(paths, TRUE);
    return readable;
}

static gboolean history_hides(PurpleConversation *conv, PurpleMessageFlags flags) {
    GtkIMHtml *imhtml;
    history_state *state = history_of(conv, &imhtml);
    if (state == NULL || !state->stops_short) {
        return FALSE;
    }
    if ((flags & PURPLE_MESSAGE_NO_LOG) || !is_replayable(conv) || !newest_log_readable(conv)) {
        // not to be read back (a notice not logged, or the newest log not to be read, say): shown as it comes, the view kept
        return FALSE;
    }
    // one sent from the phone leaves the tab where it is
    if ((flags & PURPLE_MESSAGE_SEND) && !(flags & PURPLE_MESSAGE_REMOTE_SEND)) {
        if (trim_window(state, conv) > 0) {
            // the newest only, as when the conversation opened, not all those in between: read
            // before what is shown goes, which stays if they cannot be
            GPtrArray *lines = take_newest(conv);
            if (lines->len == 0) {
                g_ptr_array_free(lines, TRUE);
                return FALSE;
            }
            GtkTextIter from, to;
            p_gtk_text_buffer_get_iter_at_offset(state->buffer, &from, 0);
            p_gtk_text_buffer_get_end_iter(state->buffer, &to);
            take_out(imhtml, state, &from, &to);
            write_newest(imhtml, state, conv, lines);
            p_gtk_text_buffer_get_end_iter(state->buffer, &to);
            GtkTextMark *end = p_gtk_text_buffer_create_mark(state->buffer, NULL, &to, FALSE);
            p_gtk_text_view_scroll_to_mark((GtkTextView *)imhtml, end, 0, TRUE, 0, 1.0);
            p_gtk_text_buffer_delete_mark(state->buffer, end);
        } else {
            write_later(imhtml, state, conv, G_MAXUINT, FALSE);
            if (state->stops_short) {
                // a log not to be read on the way: the message is shown as it comes
                return FALSE;
            }
        }
    }
    return TRUE;
}

/*
 * A message not shown marks its tab as unseen all the same, as Pidgin does after showing one: as
 * its gtkconv_set_unseen() does it, which it does not export.
 */
static void show_unseen(PurpleConversation *conv, PurpleMessageFlags flags) {
    PidginConversation *gtkconv = get_imhtml(conv) != NULL ? PIDGIN_CONVERSATION(conv) : NULL;
    if (gtkconv == NULL || (flags & PURPLE_MESSAGE_SEND)) {
        return;
    }
    gboolean focused = FALSE;
    g_object_get(G_OBJECT(gtkconv->win->window), "has-toplevel-focus", &focused, NULL);
    if (focused && p_pidgin_conv_window_get_active_conversation(gtkconv->win) == conv) {
        return;
    }
    PidginUnseenState unseen = (flags & PURPLE_MESSAGE_NICK) ? PIDGIN_UNSEEN_NICK : (flags & (PURPLE_MESSAGE_SYSTEM | PURPLE_MESSAGE_ERROR)) ? PIDGIN_UNSEEN_EVENT : PIDGIN_UNSEEN_TEXT;
    if (unseen >= PIDGIN_UNSEEN_TEXT) {
        gtkconv->unseen_count++;
    }
    gtkconv->unseen_state = MAX(gtkconv->unseen_state, unseen);
    purple_conversation_set_data(gtkconv->active_conv, "unseen-count", GINT_TO_POINTER(gtkconv->unseen_count));
    purple_conversation_set_data(gtkconv->active_conv, "unseen-state", GINT_TO_POINTER(gtkconv->unseen_state));
    purple_conversation_update(gtkconv->active_conv, PURPLE_CONV_UPDATE_UNSEEN);
}

// Caught up, the lines read back go as messages come, beyond the window
static void history_shown(PurpleConversation *conv, PurpleMessageFlags flags) {
    GtkIMHtml *imhtml;
    history_state *state = history_of(conv, &imhtml);
    if (state != NULL && !(flags & PURPLE_MESSAGE_NO_LOG) && !is_replayable(conv)) {
        // nothing shown is taken out from now on, also with logging turned on again
        state->unlogged = TRUE;
    }
    if (state != NULL && !state->stops_short) {
        trim_start(imhtml, state, trim_window(state, conv), TRUE);
    }
}

static void load_later_idle(PurpleConversation *conv, history_state *state, GSourceFunc load) {
    if (state->idle == 0) {
        state->idle = g_idle_add(load, conv);
    }
}

// the scrollbar at its top or its end
static void scrolled(GtkAdjustment *adjustment, gpointer data) {
    PurpleConversation *conv = data;
    GtkIMHtml *imhtml;
    history_state *state = history_of(conv, &imhtml);
    if (state == NULL || adjustment->upper <= adjustment->page_size) {
        return;
    }
    if (adjustment->value <= adjustment->lower) {
        load_later_idle(conv, state, load_earlier);
    } else if (state->stops_short && adjustment->value + adjustment->page_size >= adjustment->upper) {
        load_later_idle(conv, state, load_later);
    }
}

// the mouse wheel turned at the top or the end, where the scrollbar moves no further
static gboolean wheel_turned(GtkWidget *view, GdkEventScroll *event, gpointer data) {
    PurpleConversation *conv = data;
    GtkIMHtml *imhtml;
    history_state *state = history_of(conv, &imhtml);
    GtkAdjustment *adjustment = ((GtkTextView *)view)->vadjustment;
    if (state == NULL || adjustment == NULL) {
        return FALSE;
    }
    if (event->direction == GDK_SCROLL_UP && adjustment->value <= adjustment->lower) {
        load_later_idle(conv, state, load_earlier);
    } else if (event->direction == GDK_SCROLL_DOWN && state->stops_short && adjustment->value + adjustment->page_size >= adjustment->upper) {
        load_later_idle(conv, state, load_later);
    }
    return FALSE;
}

static void history_state_free(gpointer data) {
    history_state *state = data;
    if (state->idle) {
        g_source_remove(state->idle);
    }
    g_ptr_array_free(state->lines, TRUE);
    g_hash_table_destroy(state->written);
    g_free(state->live.path);
    g_free(state->end.path);
    g_free(state);
}

// The newest lines of the logs, newest first; none if the newest log cannot be read
static GPtrArray *take_newest(PurpleConversation *conv) {
    log_place after = {NULL, 0};
    GPtrArray *paths = list_logs(conv);
    if (paths->len > 0) {
        set_place(&after, g_ptr_array_index(paths, paths->len - 1), G_MAXINT);
    }
    g_ptr_array_free(paths, TRUE);
    GPtrArray *lines = take_older(conv, &after, HISTORY_LINES);
    g_free(after.path);
    return lines;
}

// Those lines written at the end, what comes shown after them; frees them
static void write_newest(GtkIMHtml *imhtml, history_state *state, PurpleConversation *conv, GPtrArray *lines) {
    // what comes from now on: after the newest line read, as the log it is in may grow
    if (lines->len > 0) {
        const taken_line *newest = g_ptr_array_index(lines, 0);
        set_place(&state->live, newest->place.path, newest->place.line + 1);
    } else {
        // nothing in it yet, or not to be read now: all that it will have
        GPtrArray *paths = list_logs(conv);
        set_place(&state->live, paths->len > 0 ? g_ptr_array_index(paths, paths->len - 1) : NULL, 0);
        g_ptr_array_free(paths, TRUE);
    }
    GtkTextIter end;
    p_gtk_text_buffer_get_end_iter(imhtml->text_buffer, &end);
    GtkTextMark *at = p_gtk_text_buffer_create_mark(imhtml->text_buffer, NULL, &end, FALSE);
    write_lines(conv, imhtml, state, lines, TRUE, at, p_gtk_text_iter_get_offset(&end) > 0, FALSE);
    p_gtk_text_buffer_delete_mark(imhtml->text_buffer, at);
    p_gtk_text_buffer_get_end_iter(imhtml->text_buffer, &end);
    state->live_mark = p_gtk_text_buffer_create_mark(imhtml->text_buffer, NULL, &end, TRUE);
    state->stops_short = FALSE;
    if (lines->len > 0) {
        purple_debug_info(GOWHATSAPP_NAME, "Filled the conversation with %s with %u lines of its log.\n", purple_conversation_get_name(conv), lines->len);
    }
    g_ptr_array_free(lines, TRUE);
}

static void fill_newest(GtkIMHtml *imhtml, history_state *state, PurpleConversation *conv) {
    write_newest(imhtml, state, conv, take_newest(conv));
}

static void fill_history(PurpleConversation *conv) {
    GtkIMHtml *imhtml = get_imhtml(conv);
    if (imhtml == NULL) {
        return;
    }
    history_state *state = g_new0(history_state, 1);
    state->buffer = imhtml->text_buffer;
    state->lines = g_ptr_array_new_with_free_func(line_mark_free);
    state->written = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    fill_newest(imhtml, state, conv);
    g_object_set_data_full(G_OBJECT(imhtml), HISTORY_KEY, state, history_state_free);
    /*
     * Opened at its newest: GtkIMHtml scrolls to what comes only from the bottom, which a window
     * still being laid out is not at, so that it showed the top of the lines written. Scrolled
     * from an idle callback, after the text is laid out.
     */
    p_gtk_imhtml_scroll_to_end(imhtml, FALSE);
    GtkAdjustment *adjustment = ((GtkTextView *)imhtml)->vadjustment;
    if (adjustment != NULL) {
        g_signal_connect(adjustment, "value-changed", G_CALLBACK(scrolled), conv);
    }
    g_signal_connect(imhtml, "scroll-event", G_CALLBACK(wheel_turned), conv);
}

static void conversation_created(PurpleConversation *conv, gpointer data) {
    if (is_ours(conv)) {
        fill_history(conv);
    }
}

// Pidgin registers its conversation window's signals after protocol plug-ins are loaded
static gboolean connect_signals(gpointer plugin) {
    connect_source = 0;
    void *handle = p_pidgin_conversations_get_handle();
    purple_signal_connect(handle, "displaying-im-msg", plugin, PURPLE_CALLBACK(displaying_message), NULL);
    purple_signal_connect(handle, "displaying-chat-msg", plugin, PURPLE_CALLBACK(displaying_message), NULL);
    purple_signal_connect(handle, "displayed-im-msg", plugin, PURPLE_CALLBACK(displayed_message), NULL);
    purple_signal_connect(handle, "displayed-chat-msg", plugin, PURPLE_CALLBACK(displayed_message), NULL);
    purple_signal_connect(purple_conversations_get_handle(), "conversation-created", plugin, PURPLE_CALLBACK(conversation_created), NULL);
    popup_signal = g_signal_lookup("populate-popup", p_gtk_text_view_get_type());
    popup_hook = popup_signal ? g_signal_add_emission_hook(popup_signal, 0, populating_popup, NULL, NULL) : 0;
    return FALSE;
}

void gowhatsapp_pidgin_edit_init(PurplePlugin *plugin) {
    if (!purple_strequal(purple_core_get_ui(), "gtk-gaim")) {
        return;
    }
    GModule *self = g_module_open(NULL, 0);
    if (self == NULL) {
        return;
    }
    ui_available =
        LOOK_UP(self, pidgin_conversations_get_handle) &&
        LOOK_UP(self, pidgin_conv_window_get_active_conversation) &&
        LOOK_UP(self, gtk_text_view_get_type) &&
        LOOK_UP(self, gtk_text_buffer_get_mark) &&
        LOOK_UP(self, gtk_text_buffer_create_mark) &&
        LOOK_UP(self, gtk_text_buffer_move_mark) &&
        LOOK_UP(self, gtk_text_buffer_delete_mark) &&
        LOOK_UP(self, gtk_text_buffer_get_iter_at_mark) &&
        LOOK_UP(self, gtk_text_buffer_get_end_iter) &&
        LOOK_UP(self, gtk_text_buffer_get_text) &&
        LOOK_UP(self, gtk_text_buffer_set_text) &&
        LOOK_UP(self, gtk_text_iter_compare) &&
        LOOK_UP(self, gtk_text_iter_get_char) &&
        LOOK_UP(self, gtk_text_iter_forward_char) &&
        LOOK_UP(self, gtk_text_iter_backward_char) &&
        LOOK_UP(self, gtk_text_iter_get_marks) &&
        LOOK_UP(self, gtk_text_iter_forward_search) &&
        LOOK_UP(self, gtk_text_mark_get_name) &&
        LOOK_UP(self, gtk_text_view_window_to_buffer_coords) &&
        LOOK_UP(self, gtk_text_view_get_iter_at_location) &&
        LOOK_UP(self, gtk_text_view_get_iter_at_position) &&
        LOOK_UP(self, gtk_widget_get_pointer) &&
        LOOK_UP(self, gtk_widget_modify_base) &&
        LOOK_UP(self, gtk_widget_grab_focus) &&
        LOOK_UP(self, gtk_widget_show_all) &&
        LOOK_UP(self, gtk_separator_menu_item_new) &&
        LOOK_UP(self, gtk_menu_item_new_with_mnemonic) &&
        LOOK_UP(self, gtk_menu_shell_append) &&
        LOOK_UP(self, gtk_imhtml_delete) &&
        LOOK_UP(self, gtk_imhtml_insert_html_at_iter) &&
        LOOK_UP(self, gtk_imhtml_append_text_with_images) &&
        LOOK_UP(self, gtk_imhtml_get_markup) &&
        LOOK_UP(self, gtk_menu_new) &&
        LOOK_UP(self, gtk_menu_item_set_submenu) &&
        LOOK_UP(self, gtk_text_buffer_get_tag_table) &&
        LOOK_UP(self, gtk_text_tag_table_lookup) &&
        LOOK_UP(self, gtk_text_buffer_create_tag) &&
        LOOK_UP(self, gtk_text_buffer_apply_tag) &&
        LOOK_UP(self, gtk_text_buffer_get_iter_at_offset) &&
        LOOK_UP(self, gtk_text_iter_get_offset) &&
        LOOK_UP(self, gtk_text_iter_get_tags) &&
        LOOK_UP(self, gtk_widget_set_has_tooltip) &&
        LOOK_UP(self, gtk_imhtml_scroll_to_end) &&
        LOOK_UP(self, gtk_tooltip_set_text) &&
        LOOK_UP(self, gtk_text_buffer_apply_tag_by_name) &&
        LOOK_UP(self, gtk_text_buffer_get_line_count) &&
        LOOK_UP(self, gtk_text_buffer_get_iter_at_line) &&
        LOOK_UP(self, gtk_text_view_scroll_to_mark);
    chooser_available = ui_available &&
        LOOK_UP(self, gtk_dialog_new_with_buttons) &&
        LOOK_UP(self, gtk_dialog_set_default_response) &&
        LOOK_UP(self, gtk_dialog_response) &&
        LOOK_UP(self, gtk_dialog_get_content_area) &&
        LOOK_UP(self, gtk_window_set_default_size) &&
        LOOK_UP(self, gtk_list_store_new) &&
        LOOK_UP(self, gtk_list_store_append) &&
        LOOK_UP(self, gtk_list_store_set) &&
        LOOK_UP(self, gtk_tree_model_filter_new) &&
        LOOK_UP(self, gtk_tree_model_filter_set_visible_func) &&
        LOOK_UP(self, gtk_tree_model_filter_refilter) &&
        LOOK_UP(self, gtk_tree_model_filter_convert_iter_to_child_iter) &&
        LOOK_UP(self, gtk_tree_model_get) &&
        LOOK_UP(self, gtk_tree_model_get_iter_first) &&
        LOOK_UP(self, gtk_tree_model_iter_next) &&
        LOOK_UP(self, gtk_tree_model_get_iter_from_string) &&
        LOOK_UP(self, gtk_tree_view_new_with_model) &&
        LOOK_UP(self, gtk_tree_view_set_headers_visible) &&
        LOOK_UP(self, gtk_tree_view_append_column) &&
        LOOK_UP(self, gtk_tree_view_column_new_with_attributes) &&
        LOOK_UP(self, gtk_tree_view_get_selection) &&
        LOOK_UP(self, gtk_tree_selection_select_iter) &&
        LOOK_UP(self, gtk_tree_selection_get_selected) &&
        LOOK_UP(self, gtk_cell_renderer_toggle_new) &&
        LOOK_UP(self, gtk_cell_renderer_text_new) &&
        LOOK_UP(self, gtk_entry_new) &&
        LOOK_UP(self, gtk_entry_set_activates_default) &&
        LOOK_UP(self, gtk_entry_get_text) &&
        LOOK_UP(self, gtk_scrolled_window_new) &&
        LOOK_UP(self, gtk_scrolled_window_set_policy) &&
        LOOK_UP(self, gtk_container_add) &&
        LOOK_UP(self, gtk_box_pack_start) &&
        LOOK_UP(self, gtk_label_new) &&
        LOOK_UP(self, gtk_widget_destroy);
    picker_available = chooser_available &&
        LOOK_UP(self, gtk_tree_model_get_path) &&
        LOOK_UP(self, gtk_tree_model_get_iter) &&
        LOOK_UP(self, gtk_tree_path_prev) &&
        LOOK_UP(self, gtk_tree_path_free) &&
        LOOK_UP(self, gtk_tree_view_scroll_to_cell) &&
        LOOK_UP(self, gtk_tree_view_set_model) &&
        LOOK_UP(self, gtk_list_store_clear) &&
        LOOK_UP(self, gtk_entry_set_text) &&
        LOOK_UP(self, gtk_editable_select_region);
    if (!LOOK_UP(self, gtk_label_set_line_wrap)) {
        p_gtk_label_set_line_wrap = NULL;
    }
    if (!LOOK_UP(self, gtk_tree_view_columns_autosize)) {
        p_gtk_tree_view_columns_autosize = NULL;
    }
    if (!LOOK_UP(self, gtk_tree_view_set_tooltip_column)) {
        p_gtk_tree_view_set_tooltip_column = NULL;
    }
    chooser_icons = chooser_available &&
        LOOK_UP(self, pidgin_create_prpl_icon) &&
        LOOK_UP(self, gdk_pixbuf_get_type) &&
        LOOK_UP(self, gtk_cell_renderer_pixbuf_new);
    if (!LOOK_UP(self, gtk_entry_im_context_filter_keypress)) {
        p_gtk_entry_im_context_filter_keypress = NULL;
    }
    g_module_close(self);
    if (!ui_available) {
        purple_debug_warning(GOWHATSAPP_NAME, "Pidgin's functions not found, edits are shown as notices.\n");
        return;
    }
    connect_source = g_idle_add(connect_signals, plugin);
}

void gowhatsapp_pidgin_edit_uninit(void) {
    // the signals are disconnected with the plug-in's others
    if (connect_source) {
        g_source_remove(connect_source);
        connect_source = 0;
    }
    if (popup_hook) {
        g_signal_remove_emission_hook(popup_signal, popup_hook);
        popup_hook = 0;
    }
    gowhatsapp_pidgin_writing_message(NULL);
    ui_available = FALSE;
}

// the label as shown is its markup, with any details on a line of their own, in grey
// and what the search looks in: the label and its details, shown or not
// and what the row's tooltip shows (markup), if anything
enum { COLUMN_LABEL, COLUMN_INDEX, COLUMN_TICKED, COLUMN_MARKUP, COLUMN_ICON, COLUMN_SEARCHED, COLUMN_TOOLTIP };

// the row of what was typed, picking one: its index
#define TYPED_INDEX -2
// the button taking what was typed as it is, whatever is picked in the list
#define RESPONSE_TYPED 1
// a row not matching what is searched (see list_rank)
#define RANK_NONE 7
// picking one, the most rows shown, and the row saying there are more
#define PICKER_ROWS_MAX 600
#define MORE_INDEX -3

typedef struct {
    GtkListStore *store;
    GtkTreeModel *filter;
    GtkTreeModel *shown;                   // what the view shows: the filter, or, picking one, it sorted (see list_rank)
    GtkWidget *dialog;
    GtkWidget *view;
    GtkWidget *entry;
    gchar *needle;
    guint count;
    char **searched;                       // each row's label and details, case-folded, by index
    int *ranks;                            // how well each row matches what is searched (see list_rank), by index
    char **labels;                         // picking one, each row's label, markup and tooltip, by index: the list
    char **markups;                        // shown is filled anew from them as the search changes (see list_fill)
    char **tooltips;
    gowhatsapp_chosen_func chosen;
    gowhatsapp_chosen_one_func chosen_one; // picking one: no ticks
    GtkCellRenderer *text;                 // of the labels, wrapped to the list's width
    int wrap_width;                        // as it is, or is to be
    guint wrap_source;                     // wrapping anew, once its size is settled
    char *typed_format;                    // picking one, the label of the row of what was typed ("%s"), if any
    gpointer data;
    GDestroyNotify destroy;
} list_chooser;

static gboolean list_item_visible(GtkTreeModel *model, GtkTreeIter *iter, gpointer data) {
    list_chooser *chooser = data;
    int index = -1;
    p_gtk_tree_model_get(model, iter, COLUMN_INDEX, &index, -1);
    if (index == TYPED_INDEX) {
        // there once something is typed
        return chooser->needle != NULL && *chooser->needle != '\0';
    }
    if (chooser->needle == NULL || *chooser->needle == '\0') {
        return TRUE;
    }
    // the details too: a group is found by a member's name, an emoji by its keywords
    return index >= 0 && (guint)index < chooser->count && chooser->ranks[index] < RANK_NONE;
}

/*
 * The labels wrapped to the list's width, as the window is sized: not as it is being sized, which
 * would size it again (GtkIMHtml's pictures did so endlessly), but once it is
 */
static gboolean list_wrap(gpointer data) {
    list_chooser *chooser = data;
    chooser->wrap_source = 0;
    g_object_set(chooser->text, "wrap-width", chooser->wrap_width, NULL);
    // the rows' heights measured anew
    p_gtk_tree_view_columns_autosize((GtkTreeView *)chooser->view);
    return FALSE;
}

static void list_resized(GtkWidget *scrolled, GtkAllocation *allocation, gpointer data) {
    list_chooser *chooser = data;
    // less the scroll bar and the other columns (ticks, icons), roughly
    int width = MAX(allocation->width - 64, 100);
    if (width != chooser->wrap_width) {
        chooser->wrap_width = width;
        if (chooser->wrap_source == 0) {
            chooser->wrap_source = g_idle_add(list_wrap, chooser);
        }
    }
}

/*
 * How well a row matches what is searched: a word of its label (an emoji's name) being it, then a
 * word of the label starting with it, then the label having it, then its details (keywords) the
 * same way; what was typed first of all
 */
// the character before at, not before the start of the text, is none of a word's
static gboolean word_starts(const char *text, const char *at) {
    const char *before = at > text ? g_utf8_find_prev_char(text, at) : NULL;
    return before == NULL || !g_unichar_isalnum(g_utf8_get_char(before));
}

static int list_rank(const char *searched, const char *needle) {
    if (searched == NULL || needle == NULL || *needle == '\0') {
        return 0;
    }
    int rank = RANK_NONE;
    const char *newline = strchr(searched, '\n');
    // the label past the emoji and the spaces after it, then the details
    const char *name = searched;
    while (*name != '\0' && *name != '\n' && !g_unichar_isalnum(g_utf8_get_char(name))) {
        name = g_utf8_next_char(name);
    }
    for (const char *at = strstr(searched, needle); at != NULL && rank > 0; at = strstr(at + 1, needle)) {
        gboolean in_details = newline != NULL && at > newline;
        if (!in_details && at < name) {
            // in the emoji itself, before its name: as good as it gets
            rank = 0;
            break;
        }
        const char *text = in_details ? newline + 1 : name;
        // a word of its own, a word's start, inside a word
        gboolean starts = at == text || word_starts(text, at);
        const char *after = at + strlen(needle);
        gboolean ends = *after == '\0' || !g_unichar_isalnum(g_utf8_get_char(after));
        int here = (in_details ? 3 : 0) + (starts && ends ? 0 : starts ? 1 : 2);
        rank = MIN(rank, here);
    }
    return rank;
}

// best first, else as listed
static gint list_compare_indices(gconstpointer a, gconstpointer b, gpointer data) {
    list_chooser *chooser = data;
    int index_a = *(const int *)a, index_b = *(const int *)b;
    int rank_a = chooser->ranks[index_a], rank_b = chooser->ranks[index_b];
    return rank_a != rank_b ? rank_a - rank_b : index_a - index_b;
}

/*
 * Picking one, the list shown filled anew: what was typed first, then what is found, best first,
 * PICKER_ROWS_MAX at most. Filled while the view does not show it, as a filter's and a sorting's
 * models, inserting and taking out thousands of rows one by one, lagged seconds behind the typing.
 */
static void list_fill(list_chooser *chooser, const char *typed) {
    GArray *found = g_array_sized_new(FALSE, FALSE, sizeof(int), chooser->count);
    for (guint i = 0; i < chooser->count; i++) {
        if (chooser->ranks[i] < RANK_NONE) {
            int index = (int)i;
            g_array_append_val(found, index);
        }
    }
    g_array_sort_with_data(found, list_compare_indices, chooser);
    GtkTreeModel *model = (GtkTreeModel *)chooser->store;
    g_object_ref(model);
    p_gtk_tree_view_set_model((GtkTreeView *)chooser->view, NULL);
    p_gtk_list_store_clear(chooser->store);
    GtkTreeIter iter;
    char *trimmed = g_strstrip(g_strdup(typed));
    if (chooser->typed_format != NULL && *trimmed != '\0') {
        // the first row says what was typed, to be picked as it is
        char *escaped = g_markup_escape_text(trimmed, -1);
        char *markup = g_strdup_printf(chooser->typed_format, escaped);
        p_gtk_list_store_append(chooser->store, &iter);
        p_gtk_list_store_set(chooser->store, &iter, COLUMN_LABEL, trimmed, COLUMN_INDEX, TYPED_INDEX, COLUMN_TICKED, FALSE, COLUMN_MARKUP, markup, -1);
        g_free(markup);
        g_free(escaped);
    }
    g_free(trimmed);
    for (guint n = 0; n < found->len && n < PICKER_ROWS_MAX; n++) {
        int index = g_array_index(found, int, n);
        p_gtk_list_store_append(chooser->store, &iter);
        p_gtk_list_store_set(chooser->store, &iter, COLUMN_LABEL, chooser->labels[index], COLUMN_INDEX, index, COLUMN_TICKED, FALSE,
            COLUMN_MARKUP, chooser->markups[index], COLUMN_TOOLTIP, chooser->tooltips[index], -1);
    }
    if (found->len > PICKER_ROWS_MAX) {
        char *more = g_strdup_printf("<i>\xe2\x80\xa6 and %u more: type to find them</i>", found->len - PICKER_ROWS_MAX);
        p_gtk_list_store_append(chooser->store, &iter);
        p_gtk_list_store_set(chooser->store, &iter, COLUMN_LABEL, "", COLUMN_INDEX, MORE_INDEX, COLUMN_TICKED, FALSE, COLUMN_MARKUP, more, -1);
        g_free(more);
    }
    p_gtk_tree_view_set_model((GtkTreeView *)chooser->view, model);
    g_object_unref(model);
    g_array_free(found, TRUE);
}

static void list_select(list_chooser *chooser, GtkTreeIter *shown) {
    p_gtk_tree_selection_select_iter(p_gtk_tree_view_get_selection((GtkTreeView *)chooser->view), shown);
    if (picker_available) {
        GtkTreePath *path = p_gtk_tree_model_get_path(chooser->shown, shown);
        p_gtk_tree_view_scroll_to_cell((GtkTreeView *)chooser->view, path, NULL, FALSE, 0, 0);
        p_gtk_tree_path_free(path);
    }
}

static void list_search_changed(GtkEditable *editable, gpointer data) {
    list_chooser *chooser = data;
    const char *typed = p_gtk_entry_get_text((GtkEntry *)chooser->entry);
    g_free(chooser->needle);
    chooser->needle = g_utf8_casefold(typed, -1);
    // each row's rank, once, for the filter and the sorting
    for (guint i = 0; i < chooser->count; i++) {
        chooser->ranks[i] = list_rank(chooser->searched[i], chooser->needle);
    }
    GtkTreeIter first;
    if (chooser->chosen_one != NULL) {
        list_fill(chooser, typed);
    } else {
        p_gtk_tree_model_filter_refilter((GtkTreeModelFilter *)chooser->filter);
    }
    // the first of what is left is what Enter takes: what was found, else what was typed
    if (p_gtk_tree_model_get_iter_first(chooser->shown, &first)) {
        GtkTreeIter found = first;
        int index = -1;
        p_gtk_tree_model_get(chooser->shown, &first, COLUMN_INDEX, &index, -1);
        if (index != TYPED_INDEX || !p_gtk_tree_model_iter_next(chooser->shown, &found)) {
            found = first;
        }
        if (picker_available) {
            /* from the top, the row of what was typed in sight above what was found, the second
             * row: selected only, as a tree view keeps one scroll asked for, the last */
            GtkTreePath *top = p_gtk_tree_model_get_path(chooser->shown, &first);
            p_gtk_tree_view_scroll_to_cell((GtkTreeView *)chooser->view, top, NULL, TRUE, 0, 0);
            p_gtk_tree_path_free(top);
            p_gtk_tree_selection_select_iter(p_gtk_tree_view_get_selection((GtkTreeView *)chooser->view), &found);
        } else {
            list_select(chooser, &found);
        }
    }
}

/*
 * Up and Down in the field of the search move in the list as narrowed down, what is typed staying
 * where it is, as Enter there takes what is picked; Ctrl+Enter takes what was typed.
 */
static gboolean list_search_key(GtkWidget *widget, GdkEventKey *event, gpointer data) {
    list_chooser *chooser = data;
    if (chooser->typed_format != NULL && (event->keyval == GDK_Return || event->keyval == GDK_KP_Enter) && (event->state & GDK_CONTROL_MASK)) {
        p_gtk_dialog_response((GtkDialog *)chooser->dialog, RESPONSE_TYPED);
        return TRUE;
    }
    gboolean up = event->keyval == GDK_Up || event->keyval == GDK_KP_Up;
    gboolean down = event->keyval == GDK_Down || event->keyval == GDK_KP_Down;
    if (!picker_available || (!up && !down) || (event->state & (GDK_SHIFT_MASK | GDK_CONTROL_MASK | GDK_MOD1_MASK))) {
        return FALSE;
    }
    // an input method choosing among its candidates by them keeps them
    if (p_gtk_entry_im_context_filter_keypress != NULL && p_gtk_entry_im_context_filter_keypress((GtkEntry *)widget, event)) {
        return TRUE;
    }
    GtkTreeModel *model = NULL;
    GtkTreeIter shown;
    if (!p_gtk_tree_selection_get_selected(p_gtk_tree_view_get_selection((GtkTreeView *)chooser->view), &model, &shown)) {
        if (p_gtk_tree_model_get_iter_first(chooser->shown, &shown)) {
            list_select(chooser, &shown);
        }
        return TRUE;
    }
    if (down) {
        if (p_gtk_tree_model_iter_next(chooser->shown, &shown)) {
            list_select(chooser, &shown);
        }
    } else {
        GtkTreePath *path = p_gtk_tree_model_get_path(chooser->shown, &shown);
        if (p_gtk_tree_path_prev(path) && p_gtk_tree_model_get_iter(chooser->shown, &shown, path)) {
            list_select(chooser, &shown);
        }
        p_gtk_tree_path_free(path);
    }
    return TRUE;
}

static void list_item_activated(GtkTreeView *view, GtkTreePath *path, GtkTreeViewColumn *column, gpointer dialog) {
    p_gtk_dialog_response((GtkDialog *)dialog, GTK_RESPONSE_OK);
}

// the path is of the list as narrowed down; the tick goes into the whole one
static void list_item_toggled(GtkCellRendererToggle *cell, gchar *path, gpointer data) {
    list_chooser *chooser = data;
    GtkTreeIter shown, item;
    gboolean ticked = FALSE;
    if (!p_gtk_tree_model_get_iter_from_string(chooser->filter, &shown, path)) {
        return;
    }
    p_gtk_tree_model_filter_convert_iter_to_child_iter((GtkTreeModelFilter *)chooser->filter, &item, &shown);
    p_gtk_tree_model_get((GtkTreeModel *)chooser->store, &item, COLUMN_TICKED, &ticked, -1);
    p_gtk_list_store_set(chooser->store, &item, COLUMN_TICKED, !ticked, -1);
}

static void list_chooser_response(GtkDialog *dialog, gint response, gpointer data);

// picking one: what was picked, or typed, if anything
static void list_picker_response(GtkDialog *dialog, gint response, gpointer data) {
    list_chooser *chooser = data;
    int index = -1;
    char *label = NULL;
    GtkTreeModel *model = NULL;
    GtkTreeIter iter;
    if (response == GTK_RESPONSE_OK &&
        p_gtk_tree_selection_get_selected(p_gtk_tree_view_get_selection((GtkTreeView *)chooser->view), &model, &iter)) {
        p_gtk_tree_model_get(model, &iter, COLUMN_INDEX, &index, COLUMN_LABEL, &label, -1);
    } else if (response == RESPONSE_TYPED) {
        // as typed, whatever is picked
        index = TYPED_INDEX;
        label = g_strstrip(g_strdup(p_gtk_entry_get_text((GtkEntry *)chooser->entry)));
    }
    gowhatsapp_chosen_one_func chosen = chooser->chosen_one;
    gpointer chosen_data = chooser->data;
    GDestroyNotify destroy = chooser->destroy;
    chooser->destroy = NULL;
    p_gtk_widget_destroy((GtkWidget *)dialog);
    if (index >= 0) {
        chosen(index, NULL, chosen_data);
    } else if (index == TYPED_INDEX && label != NULL && *label != '\0') {
        chosen(-1, label, chosen_data);
    }
    g_free(label);
    if (destroy != NULL) {
        destroy(chosen_data);
    }
}

static void list_chooser_response(GtkDialog *dialog, gint response, gpointer data) {
    list_chooser *chooser = data;
    GArray *indices = g_array_new(FALSE, FALSE, sizeof(int));
    GtkTreeModel *store = (GtkTreeModel *)chooser->store;
    GtkTreeIter iter;
    for (gboolean more = response == GTK_RESPONSE_OK && p_gtk_tree_model_get_iter_first(store, &iter); more; more = p_gtk_tree_model_iter_next(store, &iter)) {
        gboolean ticked = FALSE;
        int index = -1;
        p_gtk_tree_model_get(store, &iter, COLUMN_TICKED, &ticked, COLUMN_INDEX, &index, -1);
        if (ticked) {
            g_array_append_val(indices, index);
        }
    }
    // none ticked: the one picked
    GtkTreeModel *model = NULL;
    if (response == GTK_RESPONSE_OK && indices->len == 0 &&
        p_gtk_tree_selection_get_selected(p_gtk_tree_view_get_selection((GtkTreeView *)chooser->view), &model, &iter)) {
        int index = -1;
        p_gtk_tree_model_get(model, &iter, COLUMN_INDEX, &index, -1);
        if (index >= 0) {
            g_array_append_val(indices, index);
        }
    }
    gowhatsapp_chosen_func chosen = chooser->chosen;
    gpointer chosen_data = chooser->data;
    GDestroyNotify destroy = chooser->destroy;
    chooser->destroy = NULL;
    p_gtk_widget_destroy((GtkWidget *)dialog);
    if (indices->len > 0) {
        chosen(indices, chosen_data);
    }
    g_array_free(indices, TRUE);
    if (destroy != NULL) {
        destroy(chosen_data);
    }
}

static void list_chooser_free(gpointer data) {
    list_chooser *chooser = data;
    if (chooser->destroy != NULL) {
        // closed by its window: nothing chosen
        chooser->destroy(chooser->data);
    }
    if (chooser->store != NULL) {
        g_object_unref(chooser->store);
    }
    if (chooser->wrap_source != 0) {
        g_source_remove(chooser->wrap_source);
    }
    g_free(chooser->needle);
    g_free(chooser->typed_format);
    g_strfreev(chooser->searched);
    g_free(chooser->ranks);
    if (chooser->labels != NULL) {
        for (guint i = 0; i < chooser->count; i++) {
            g_free(chooser->labels[i]);
            g_free(chooser->markups[i]);
            g_free(chooser->tooltips[i]);
        }
        g_free(chooser->labels);
        g_free(chooser->markups);
        g_free(chooser->tooltips);
    }
    g_free(chooser);
}

static void open_chooser(list_chooser *chooser, const char *title, const char *prompt, const char *const *labels, const char *const *details, const char *const *tooltips, PurpleAccount *const *accounts, guint count);

gboolean gowhatsapp_pidgin_choose_from_list(const char *title, const char *prompt, const char *const *labels, const char *const *details, PurpleAccount *const *accounts, guint count, gowhatsapp_chosen_func chosen, gpointer data, GDestroyNotify destroy) {
    if (!chooser_available) {
        return FALSE;
    }
    list_chooser *chooser = g_new0(list_chooser, 1);
    chooser->chosen = chosen;
    chooser->data = data;
    chooser->destroy = destroy;
    open_chooser(chooser, title, prompt, labels, details, NULL, accounts, count);
    return TRUE;
}

gboolean gowhatsapp_pidgin_choose_one(const char *title, const char *prompt, const char *const *labels, const char *const *details, const char *const *tooltips, guint count, const char *typed_format, const char *typed, gowhatsapp_chosen_one_func chosen, gpointer data, GDestroyNotify destroy) {
    if (!picker_available) {
        return FALSE;
    }
    list_chooser *chooser = g_new0(list_chooser, 1);
    chooser->chosen_one = chosen;
    chooser->typed_format = g_strdup(typed_format);
    chooser->data = data;
    chooser->destroy = destroy;
    open_chooser(chooser, title, prompt, labels, details, tooltips, NULL, count);
    if (typed != NULL && *typed != '\0') {
        // to be changed, selected all: what is typed replaces it
        p_gtk_entry_set_text((GtkEntry *)chooser->entry, typed);
        p_gtk_editable_select_region((GtkEditable *)chooser->entry, 0, -1);
    }
    return TRUE;
}

static void open_chooser(list_chooser *chooser, const char *title, const char *prompt, const char *const *labels, const char *const *details, const char *const *tooltips, PurpleAccount *const *accounts, guint count) {
    GtkWidget *dialog = chooser->typed_format != NULL
        ? p_gtk_dialog_new_with_buttons(title, NULL, 0, GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL, "As _Typed", RESPONSE_TYPED, GTK_STOCK_OK, GTK_RESPONSE_OK, NULL)
        : p_gtk_dialog_new_with_buttons(title, NULL, 0, GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL, GTK_STOCK_OK, GTK_RESPONSE_OK, NULL);
    chooser->dialog = dialog;
    p_gtk_dialog_set_default_response((GtkDialog *)dialog, GTK_RESPONSE_OK);
    p_gtk_window_set_default_size((GtkWindow *)dialog, 500, 500);
    // let go with the dialog
    g_object_set_data_full(G_OBJECT(dialog), "gowhatsapp-chooser", chooser, list_chooser_free);
    // kept with the chooser, for the ticks of the items not shown
    chooser->count = count;
    chooser->searched = g_new0(char *, count + 1);
    chooser->ranks = g_new0(int, count + 1);
    chooser->store = p_gtk_list_store_new(7, G_TYPE_STRING, G_TYPE_INT, G_TYPE_BOOLEAN, G_TYPE_STRING, chooser_icons ? p_gdk_pixbuf_get_type() : G_TYPE_OBJECT, G_TYPE_STRING, G_TYPE_STRING);
    if (chooser->chosen_one != NULL) {
        // the rows are kept apart, the list filled from them (see list_fill)
        chooser->labels = g_new0(char *, count + 1);
        chooser->markups = g_new0(char *, count + 1);
        chooser->tooltips = g_new0(char *, count + 1);
    }
    for (guint i = 0; i < count; i++) {
        GtkTreeIter iter;
        char *label = g_markup_escape_text(labels[i], -1);
        // picking one (an emoji), the details (its keywords) are searched only, not shown
        char *more = details != NULL && details[i] != NULL && chooser->chosen_one == NULL ? g_markup_escape_text(details[i], -1) : NULL;
        char *markup = more != NULL ? g_strdup_printf("%s\n<small><span foreground=\"#888888\">%s</span></small>", label, more) : g_strdup(label);
        char *both = g_strconcat(labels[i], "\n", details != NULL && details[i] != NULL ? details[i] : "", NULL);
        chooser->searched[i] = g_utf8_casefold(both, -1);
        g_free(both);
        if (chooser->chosen_one != NULL) {
            chooser->labels[i] = g_strdup(labels[i]);
            chooser->markups[i] = markup;
            chooser->tooltips[i] = g_strdup(tooltips != NULL ? tooltips[i] : NULL);
            g_free(more);
            g_free(label);
            continue;
        }
        p_gtk_list_store_append(chooser->store, &iter);
        GdkPixbuf *icon = chooser_icons && accounts != NULL && accounts[i] != NULL ? p_pidgin_create_prpl_icon(accounts[i], PIDGIN_PRPL_ICON_SMALL) : NULL;
        p_gtk_list_store_set(chooser->store, &iter, COLUMN_LABEL, labels[i], COLUMN_INDEX, (int)i, COLUMN_TICKED, FALSE, COLUMN_MARKUP, markup, COLUMN_ICON, icon, COLUMN_TOOLTIP, tooltips != NULL ? tooltips[i] : NULL, -1);
        if (icon != NULL) {
            g_object_unref(icon);
        }
        g_free(markup);
        g_free(more);
        g_free(label);
    }
    if (chooser->chosen_one != NULL) {
        // the list itself shown, filled as searched (see list_fill)
        chooser->shown = (GtkTreeModel *)chooser->store;
        chooser->view = p_gtk_tree_view_new_with_model(chooser->shown);
    } else {
        chooser->filter = p_gtk_tree_model_filter_new((GtkTreeModel *)chooser->store, NULL);
        p_gtk_tree_model_filter_set_visible_func((GtkTreeModelFilter *)chooser->filter, list_item_visible, chooser, NULL);
        chooser->shown = chooser->filter;
        chooser->view = p_gtk_tree_view_new_with_model(chooser->shown);
        g_object_unref(chooser->shown);
    }
    p_gtk_tree_view_set_headers_visible((GtkTreeView *)chooser->view, FALSE);
    if (chooser->chosen_one == NULL) {
        GtkCellRenderer *toggle = p_gtk_cell_renderer_toggle_new();
        g_signal_connect(toggle, "toggled", G_CALLBACK(list_item_toggled), chooser);
        p_gtk_tree_view_append_column((GtkTreeView *)chooser->view, p_gtk_tree_view_column_new_with_attributes("", toggle, "active", COLUMN_TICKED, NULL));
    }
    if (chooser_icons) {
        p_gtk_tree_view_append_column((GtkTreeView *)chooser->view, p_gtk_tree_view_column_new_with_attributes("", p_gtk_cell_renderer_pixbuf_new(), "pixbuf", COLUMN_ICON, NULL));
    }
    // long lines (an emoji's keywords) wrapped to the window, as wide as it is (see list_wrap)
    chooser->text = p_gtk_cell_renderer_text_new();
    g_object_set(chooser->text, "wrap-mode", PANGO_WRAP_WORD_CHAR, NULL);
    p_gtk_tree_view_append_column((GtkTreeView *)chooser->view, p_gtk_tree_view_column_new_with_attributes("", chooser->text, "markup", COLUMN_MARKUP, NULL));
    g_signal_connect(chooser->view, "row-activated", G_CALLBACK(list_item_activated), dialog);
    if (tooltips != NULL && p_gtk_tree_view_set_tooltip_column != NULL) {
        p_gtk_tree_view_set_tooltip_column((GtkTreeView *)chooser->view, COLUMN_TOOLTIP);
    }
    chooser->entry = p_gtk_entry_new();
    p_gtk_entry_set_activates_default((GtkEntry *)chooser->entry, TRUE);
    g_signal_connect(chooser->entry, "changed", G_CALLBACK(list_search_changed), chooser);
    g_signal_connect(chooser->entry, "key-press-event", G_CALLBACK(list_search_key), chooser);
    GtkWidget *scrolled = p_gtk_scrolled_window_new(NULL, NULL);
    // narrower than its lines, for a moment: they are wrapped to it then
    p_gtk_scrolled_window_set_policy((GtkScrolledWindow *)scrolled, p_gtk_tree_view_columns_autosize != NULL ? GTK_POLICY_AUTOMATIC : GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    if (p_gtk_tree_view_columns_autosize != NULL) {
        g_signal_connect(scrolled, "size-allocate", G_CALLBACK(list_resized), chooser);
    }
    p_gtk_container_add((GtkContainer *)scrolled, chooser->view);
    GtkWidget *content = p_gtk_dialog_get_content_area((GtkDialog *)dialog);
    GtkWidget *label = p_gtk_label_new(prompt);
    if (p_gtk_label_set_line_wrap != NULL) {
        // wrapped to the window, not widening it
        p_gtk_label_set_line_wrap((GtkLabel *)label, TRUE);
    }
    p_gtk_box_pack_start((GtkBox *)content, label, FALSE, FALSE, 4);
    p_gtk_box_pack_start((GtkBox *)content, chooser->entry, FALSE, FALSE, 4);
    p_gtk_box_pack_start((GtkBox *)content, scrolled, TRUE, TRUE, 4);
    g_signal_connect(dialog, "response", G_CALLBACK(chooser->chosen_one != NULL ? list_picker_response : list_chooser_response), chooser);
    list_search_changed(NULL, chooser);
    p_gtk_widget_show_all(dialog);
}

#else
// built without Pidgin's headers

void gowhatsapp_pidgin_edit_init(PurplePlugin *plugin) {
}

void gowhatsapp_pidgin_edit_uninit(void) {
}

void gowhatsapp_pidgin_writing_message(const char *id) {
}

void gowhatsapp_pidgin_log_only(gboolean log_only) {
}

void gowhatsapp_pidgin_echo_message(const char *id) {
}

gboolean gowhatsapp_pidgin_write_edit(PurpleConversation *conv, const char *id, const char *html) {
    return FALSE;
}

char *gowhatsapp_pidgin_take_edit(PurpleConversation *conv) {
    return NULL;
}

void gowhatsapp_pidgin_show_reactions(PurpleConversation *conv, const char *id, const char *text) {
}

void gowhatsapp_pidgin_delete_message(PurpleConversation *conv, const char *id, gboolean keep) {
}

gboolean gowhatsapp_pidgin_choose_from_list(const char *title, const char *prompt, const char *const *labels, const char *const *details, PurpleAccount *const *accounts, guint count, gowhatsapp_chosen_func chosen, gpointer data, GDestroyNotify destroy) {
    return FALSE;
}

gboolean gowhatsapp_pidgin_choose_one(const char *title, const char *prompt, const char *const *labels, const char *const *details, const char *const *tooltips, guint count, const char *typed_format, const char *typed, gowhatsapp_chosen_one_func chosen, gpointer data, GDestroyNotify destroy) {
    return FALSE;
}

#endif
