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
#include <gdk/gdkkeysyms.h>
G_GNUC_END_IGNORE_DEPRECATIONS

static void *(*p_pidgin_conversations_get_handle)(void);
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
static void history_shown(PurpleConversation *conv);

/*
 * Emitted by libpurple before a message is logged, with its text: one of ours being written, an
 * echo of what was sent among them, gets its ID as the comment after it, as display_message gives
 * those received, so that its line can be found again in the log.
 */
static gboolean writing_message(PurpleAccount *account, const char *who, char **message, PurpleConversation *conv, PurpleMessageFlags flags) {
    if (is_ours(conv) && writing_id != NULL && *message != NULL && strstr(*message, GOWHATSAPP_LOG_MARKER_START) == NULL) {
        char *marked = g_strdup_printf("%s" GOWHATSAPP_LOG_MARKER_START "%s" GOWHATSAPP_LOG_MARKER_END, *message, writing_id);
        g_free(*message);
        *message = marked;
    }
    return FALSE;
}

static gboolean displaying_message(PurpleAccount *account, const char *who, char **message, PurpleConversation *conv, PurpleMessageFlags flags) {
    if (!is_ours(conv)) {
        return FALSE;
    }
    if (writing_id != NULL && !writing_log_only) {
        // in the log by now: where its line ends, for the store of messages
        gowhatsapp_store_logged_conv(conv, writing_id, FALSE);
    }
    if (writing_log_only || history_hides(conv, flags)) {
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
        history_shown(conv);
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
    if (p_gtk_text_iter_forward_search(&start, BODY_MARKER, GTK_TEXT_SEARCH_TEXT_ONLY, &marker, &past_marker, &end)) {
        p_gtk_imhtml_delete(imhtml, &marker, &past_marker);
        set_mark(buffer, MARK_BODY, writing_id, &marker);
    }
    p_gtk_text_buffer_get_end_iter(buffer, &end);
    set_mark(buffer, MARK_END, writing_id, &end);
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

// The words of HTML as mark_changes takes the new text's: each tag a break between them, dropped,
// not purple_markup_strip_html's, which writes a link as "text (URL)"
static char *plain_text(const char *html) {
    GString *stripped = g_string_sized_new(strlen(html));
    for (const char *p = html; *p;) {
        if (*p == '<') {
            const char *end = strchr(p, '>');
            p = end != NULL ? end + 1 : p + strlen(p);
            g_string_append_c(stripped, ' ');
        } else {
            g_string_append_c(stripped, *p++);
        }
    }
    char *text = purple_unescape_html(stripped->str);
    g_string_free(stripped, TRUE);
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
    if (start_mark == NULL || body_mark == NULL || end_mark == NULL) {
        return;
    }
    GtkTextIter from, body, to;
    p_gtk_text_buffer_get_iter_at_mark(buffer, &body, body_mark);
    p_gtk_text_buffer_get_iter_at_mark(buffer, &to, end_mark);
    if (keep) {
        // GtkIMHtml's own, as for <s>: a tag of ours would need a name, as GtkIMHtml compares the
        // names of all tags when it draws, and crashes on one without (so tdlib-purple found)
        p_gtk_text_buffer_apply_tag_by_name(buffer, "STRIKE", &body, &to);
        return;
    }
    const char *after[] = {MARK_REACTIONS, NULL};
    for (const char **kind = after; *kind != NULL; kind++) {
        GtkTextMark *mark = get_mark(buffer, *kind, id);
        GtkTextIter at;
        if (mark != NULL) {
            p_gtk_text_buffer_get_iter_at_mark(buffer, &at, mark);
            if (p_gtk_text_iter_compare(&to, &at) < 0) {
                to = at;
            }
        }
    }
    // all of its parts
    GtkTextMark *first_mark = get_mark(buffer, MARK_FIRST, id);
    p_gtk_text_buffer_get_iter_at_mark(buffer, &from, first_mark != NULL ? first_mark : start_mark);
    if (p_gtk_text_iter_backward_char(&from) && p_gtk_text_iter_get_char(&from) != '\n') {
        p_gtk_text_iter_forward_char(&from);
    }
    p_gtk_imhtml_delete(imhtml, &from, &to);
    const char *kinds[] = {MARK_FIRST, MARK_START, MARK_BODY, MARK_END, MARK_REACTIONS, NULL};
    for (const char **kind = kinds; *kind != NULL; kind++) {
        GtkTextMark *mark = get_mark(buffer, *kind, id);
        if (mark != NULL) {
            p_gtk_text_buffer_delete_mark(buffer, mark);
        }
    }
}

// The chat a conversation is with, as Go knows it
static const char *chat_of(PurpleConversation *conv) {
    if (purple_conversation_get_type(conv) == PURPLE_CONV_TYPE_CHAT) {
        /*
         * the group's JID, which a conversation of a group is named by too: only that name is
         * set yet while its history is being filled, as the conversation is created
         */
        const char *name = purple_conversation_get_data(conv, "name");
        if (name != NULL) {
            return name;
        }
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


static void edit_chosen(GtkWidget *item, gpointer data) {
    edit_request *request = data;
    if (g_list_find(purple_get_conversations(), request->conv) != NULL) {
        begin_entry_edit(request->conv, request->id, request->text);
    }
}

// The ID of the message written where the iter is, if any
static char *find_message_at(GtkTextBuffer *buffer, const GtkTextIter *where) {
    GtkTextIter iter = *where;
    do {
        GSList *marks = p_gtk_text_iter_get_marks(&iter);
        for (GSList *mark = marks; mark != NULL; mark = mark->next) {
            const char *name = p_gtk_text_mark_get_name(mark->data);
            // its first part's start too: a picture's, before its caption, where MARK_START is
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
 * Whether what was typed as a reaction can be one: WhatsApp takes any emoji, of one or more
 * characters (a flag, a skin tone, a family joined by zero-width joiners), but no words and no
 * spaces.
 */
static gboolean emoji_acceptable(const char *text) {
    if (text == NULL || *text == '\0' || strlen(text) > 64 || !g_utf8_validate(text, -1, NULL)) {
        return FALSE;
    }
    gboolean pictured = FALSE;
    for (const char *p = text; *p != '\0'; p = g_utf8_next_char(p)) {
        gunichar c = g_utf8_get_char(p);
        if (g_unichar_isspace(c) || g_unichar_isalpha(c)) {
            return FALSE;
        }
        pictured = pictured || c >= 0xa9;
    }
    return pictured;
}

static void other_reaction_typed(gpointer data, const char *typed) {
    reaction_request *request = data;
    char *emoji = g_strstrip(g_strdup(typed != NULL ? typed : ""));
    if (g_list_find(purple_get_conversations(), request->conv) == NULL) {
        // closed meanwhile
    } else if (emoji_acceptable(emoji)) {
        purple_debug_info(GOWHATSAPP_NAME, "Reaction %s to message %s typed.\n", emoji, request->id);
        react(request->conv, request->id, emoji);
    } else if (*emoji != '\0') {
        purple_conversation_write(request->conv, "", "Not sent as a reaction: a reaction is an emoji, with no letters or spaces.", PURPLE_MESSAGE_SYSTEM | PURPLE_MESSAGE_NO_LOG | PURPLE_MESSAGE_ERROR, time(NULL));
    }
    g_free(emoji);
    reaction_request_free(request, NULL);
}

static void other_reaction_cancelled(gpointer data, const char *typed) {
    reaction_request_free(data, NULL);
}

// Any emoji, as the phone app takes: typed, pasted or picked by the desktop's emoji input
static void other_reaction_chosen(GtkWidget *item, gpointer data) {
    reaction_request *picked = data;
    if (g_list_find(purple_get_conversations(), picked->conv) == NULL) {
        return;
    }
    reaction_request *request = g_new0(reaction_request, 1);
    request->conv = picked->conv;
    request->id = g_strdup(picked->id);
    purple_request_input(picked->conv, "React", "React with any emoji",
        "Type or paste the emoji to react with: one, as a flag or a skin tone counts as one.",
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
        gboolean document_end = *line == NULL || g_str_has_prefix(*line, "</p>") || g_str_has_prefix(*line, "</body>") || g_str_has_prefix(*line, "</html>");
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
    return g_string_free(out, FALSE);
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
    gboolean taken_out; // its message deleted for us, as the store has it: not shown
} line_mark;

typedef struct {
    GtkTextBuffer *buffer;
    GPtrArray *lines;       // of line_mark
    log_place live;         // where what is shown as it comes starts in the logs
    GtkTextMark *live_mark; // and in the text; NULL while it stops short of the newest
    gboolean stops_short;
    log_place end;          // the first line not shown, where it stops short
    guint idle;
    gboolean cut;           // Pidgin's trim of its scrollback ended inside a line read back, the rest of it at the top
    gboolean reread;        // that line taken out: the logs read on from before where it was followed
    log_place after_cut;    // (see take_out_cut)
    gboolean asked_phone;   // past the oldest log, the phone was asked for what came before
    time_t awaiting_phone;  // since when its answer is awaited; 0 if answered
    guint64 phone_token;    // the request awaited, as the Go part counts them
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
    gboolean cleared = FALSE;
    for (; file >= 0 && taken->len < count && !cleared; file--, end = G_MAXINT) {
        const char *path = g_ptr_array_index(paths, file);
        GPtrArray *logged = read_log(path);
        if (logged == NULL) {
            break;
        }
        // taken from a cleared chat's notice, the first line shown: nothing before it
        if (end != G_MAXINT && end < (gint)logged->len && strstr(g_ptr_array_index(logged, end), GOWHATSAPP_CLEARED_MARKER) != NULL) {
            g_ptr_array_free(logged, TRUE);
            break;
        }
        gint line = MIN(end, (gint)logged->len);
        while (line > 0 && taken->len < count && !cleared) {
            line--;
            take(taken, logged, path, line);
            // cleared on another device: what came before is not shown again
            cleared = strstr(g_ptr_array_index(logged, line), GOWHATSAPP_CLEARED_MARKER) != NULL;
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

// The text of an edit's HTML, to tell edits apart by: a line break kept as one, other tags spaces
static char *edit_text(const char *html) {
    GString *text = g_string_sized_new(strlen(html));
    for (const char *p = html; *p;) {
        if (*p == '<') {
            gboolean line_break = g_ascii_strncasecmp(p + 1, "br", 2) == 0 && !g_ascii_isalnum(p[3]);
            const char *end = strchr(p, '>');
            p = end != NULL ? end + 1 : p + strlen(p);
            g_string_append_c(text, line_break ? '\n' : ' ');
        } else {
            g_string_append_c(text, *p++);
        }
    }
    char *plain = purple_unescape_html(text->str);
    g_string_free(text, TRUE);
    return plain;
}

/*
 * An edit's text by its shape: each run of white space as the line breaks in it, as many, or, with
 * none, as one space between words (none at either end)
 */
static char *text_shape(const char *text) {
    GString *shape = g_string_sized_new(strlen(text));
    while (*text != '\0') {
        if (!g_ascii_isspace(*text)) {
            g_string_append_c(shape, *text++);
            continue;
        }
        guint breaks = 0;
        while (g_ascii_isspace(*text)) {
            breaks += *text++ == '\n';
        }
        if (breaks > 0) {
            for (guint i = 0; i < breaks; i++) {
                g_string_append_c(shape, '\n');
            }
        } else if (shape->len > 0 && *text != '\0') {
            g_string_append_c(shape, ' ');
        }
    }
    return g_string_free(shape, FALSE);
}

// Whether two texts of edits are the same, words and line breaks (where and how many), however spaced
static gboolean same_text(const char *a, const char *b) {
    char *a_shape = text_shape(a);
    char *b_shape = text_shape(b);
    gboolean same = strcmp(a_shape, b_shape) == 0;
    g_free(a_shape);
    g_free(b_shape);
    return same;
}

/*
 * A line of the log written at the mark (of right gravity, so after what goes in), with a line
 * break before it or after it, its marks set where the log says which message it is, and its
 * place in the logs marked where it starts
 */
// Returns the ID of the message written, if it got its marks here, for its reactions; the caller frees it
static char *write_logged_line(PurpleConversation *conv, GtkIMHtml *imhtml, history_state *state, const taken_line *line, GtkTextMark *at, const char *before, const char *after, GArray *image_ids, GHashTable *edited) {
    GtkTextBuffer *buffer = imhtml->text_buffer;
    char *html = load_logged_images(line->html, line->directory, image_ids);
    char *id = NULL;
    char *marker = strstr(html, GOWHATSAPP_LOG_MARKER_START);
    char *marker_end = marker != NULL ? strstr(marker, GOWHATSAPP_LOG_MARKER_END) : NULL;
    if (marker_end != NULL) {
        id = g_strndup(marker + strlen(GOWHATSAPP_LOG_MARKER_START), marker_end - marker - strlen(GOWHATSAPP_LOG_MARKER_START));
        memmove(marker, marker_end + strlen(GOWHATSAPP_LOG_MARKER_END), strlen(marker_end + strlen(GOWHATSAPP_LOG_MARKER_END)) + 1);
    }
    /*
     * An edit's notice, with the new text (see edit.c): the edit made again where the message is,
     * if shown, the notice then saying only that it was edited, as it did when the edit came;
     * else the notice has the new text. Its marks are for the log only.
     */
    char *text = strstr(html, GOWHATSAPP_TEXT_MARKER);
    char *edit = text != NULL ? strstr(text, GOWHATSAPP_EDIT_MARKER_START) : NULL;
    char *edit_end = edit != NULL ? strstr(edit, GOWHATSAPP_LOG_MARKER_END) : NULL;
    if (edit_end != NULL) {
        char *edited_id = g_strndup(edit + strlen(GOWHATSAPP_EDIT_MARKER_START), edit_end - edit - strlen(GOWHATSAPP_EDIT_MARKER_START));
        char *new_text = g_strndup(text + strlen(GOWHATSAPP_TEXT_MARKER), edit - text - strlen(GOWHATSAPP_TEXT_MARKER));
        char *rest = edit_end + strlen(GOWHATSAPP_LOG_MARKER_END);
        // a message deleted since keeps no text in its edit's notice either
        gboolean deleted = gowhatsapp_go_message_deleted(purple_conversation_get_account(conv), edited_id) != 0;
        if (deleted || gowhatsapp_pidgin_write_edit(conv, edited_id, new_text)) {
            // a deleted one too (with no text), so that its edit is not made from the store below
            // either; else the text made, for a later edit to be made from there (see write_lines)
            g_hash_table_insert(edited, g_strdup(edited_id), deleted ? NULL : edit_text(new_text));
            // from the ": " before the new text
            char *from = text - html >= 2 && g_str_has_prefix(text - 2, ": ") ? text - 2 : text;
            memmove(from, rest, strlen(rest) + 1);
        } else {
            memmove(edit, rest, strlen(rest) + 1);
            memmove(text, text + strlen(GOWHATSAPP_TEXT_MARKER), strlen(text + strlen(GOWHATSAPP_TEXT_MARKER)) + 1);
        }
        g_free(new_text);
        g_free(edited_id);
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
    // a message shown already, as one come since, keeps its marks there
    if (id != NULL && header_end != NULL && get_mark(buffer, MARK_START, id) == NULL) {
        marked = TRUE;
        set_mark(buffer, MARK_START, id, &where);
        // the body after the sender's name, or after a header of the message's own (a reply's quote),
        // which ends with the marker for it, as displaying_message takes it
        char *body = header_end + strlen(LOG_HEADER_END);
        char *marker = strstr(body, BODY_MARKER);
        char *header = g_strndup(html, (marker != NULL ? marker : body) - html);
        insert_at(imhtml, at, header);
        g_free(header);
        p_gtk_text_buffer_get_iter_at_mark(buffer, &where, at);
        set_mark(buffer, MARK_BODY, id, &where);
        insert_at(imhtml, at, marker != NULL ? marker + strlen(BODY_MARKER) : body);
        p_gtk_text_buffer_get_iter_at_mark(buffer, &where, at);
        set_mark(buffer, MARK_END, id, &where);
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
    GArray *image_ids = g_array_new(FALSE, FALSE, sizeof(int));
    GPtrArray *ids = g_ptr_array_new_with_free_func(g_free);
    GPtrArray *placed = g_ptr_array_new(); // each one's line mark, the last one written
    GHashTable *edited = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    for (guint n = 0; n < lines->len; n++) {
        guint i = newest_first_order ? lines->len - 1 - n : n;
        gboolean first = n == 0;
        gboolean last = n == lines->len - 1;
        char *id = write_logged_line(conv, imhtml, state, g_ptr_array_index(lines, i), at, !first || break_before_first ? "<br>" : NULL, last && break_after_last ? "<br>" : NULL, image_ids, edited);
        if (id != NULL) {
            g_ptr_array_add(ids, id);
            g_ptr_array_add(placed, g_ptr_array_index(state->lines, state->lines->len - 1));
        }
    }
    /*
     * The messages edited since, whose latest edit's notice was not among these lines (it is newer,
     * and was written already, the message not yet; or none was logged): the edit made where the
     * message is, as the store of messages has it, unless that is the text made already
     */
    GPtrArray *reconciled = g_ptr_array_new();
    GHashTable *marked_here = g_hash_table_new(g_str_hash, g_str_equal);
    for (guint i = 0; i < ids->len; i++) {
        g_ptr_array_add(reconciled, g_ptr_array_index(ids, i));
        g_hash_table_add(marked_here, g_ptr_array_index(ids, i));
    }
    // and those shown before, which notices among them edited (to an older edit, it may be)
    GHashTableIter each;
    gpointer key, value;
    g_hash_table_iter_init(&each, edited);
    while (g_hash_table_iter_next(&each, &key, &value)) {
        if (value != NULL && !g_hash_table_contains(marked_here, key) && get_mark(imhtml->text_buffer, MARK_START, key) != NULL) {
            g_ptr_array_add(reconciled, key);
        }
    }
    for (guint i = 0; i < reconciled->len; i++) {
        const char *id = g_ptr_array_index(reconciled, i);
        gpointer made = NULL;
        gboolean found = g_hash_table_lookup_extended(edited, id, NULL, &made);
        if (found && made == NULL) {
            continue;
        }
        char *text = gowhatsapp_go_edited_text(purple_conversation_get_account(conv), (char *)id);
        if (text != NULL) {
            char *plain = edit_text(text);
            if (!found || !same_text(plain, made)) {
                gowhatsapp_pidgin_write_edit(conv, id, text);
            }
            g_free(plain);
            g_free(text);
        }
    }
    g_ptr_array_free(reconciled, TRUE);
    g_hash_table_destroy(marked_here);
    g_hash_table_destroy(edited);
    /*
     * The messages deleted since they were logged, as the store of messages has them: struck out
     * or taken out, as when the deletion came (the log has only a notice of it)
     */
    PurpleAccount *account = purple_conversation_get_account(conv);
    for (guint i = 0; i < ids->len; i++) {
        int deleted = gowhatsapp_go_message_deleted(account, g_ptr_array_index(ids, i));
        if (deleted != 0) {
            gboolean keep = deleted == 1 && gowhatsapp_keeps_deleted(account, chat_of(conv), purple_conversation_get_type(conv) == PURPLE_CONV_TYPE_CHAT);
            gowhatsapp_pidgin_delete_message(conv, g_ptr_array_index(ids, i), keep);
            if (!keep) {
                // gone, with nothing to put reactions under, nor to read the logs on from
                ((line_mark *)g_ptr_array_index(placed, i))->taken_out = TRUE;
                g_ptr_array_remove_index(placed, i);
                g_ptr_array_remove_index(ids, i--);
            }
        }
    }
    // the reactions the plug-in keeps, under the messages they are to: the logs have none
    for (guint i = 0; i < ids->len; i++) {
        char *reactions = gowhatsapp_go_reactions_text(account, g_ptr_array_index(ids, i));
        if (reactions != NULL) {
            place_reactions(conv, imhtml, g_ptr_array_index(ids, i), reactions);
            g_free(reactions);
        }
    }
    g_ptr_array_free(ids, TRUE);
    g_ptr_array_free(placed, TRUE);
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
            if (at_cut && name != NULL && (g_str_has_prefix(name, MARK_END) || g_str_has_prefix(name, MARK_REACTIONS))) {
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
static gint trim_window(PurpleConversation *conv) {
    gboolean replayable = purple_conversation_is_logging(conv) && purple_strequal(purple_prefs_get_string("/purple/logging/format"), "html");
    return replayable ? window_lines() : 0;
}

// Of the marks at the offset, the latest before the place (of all, with none)
static line_mark *latest_at(history_state *state, gint offset, const log_place *before) {
    line_mark *latest = NULL;
    for (guint i = 0; i < state->lines->len; i++) {
        line_mark *line = g_ptr_array_index(state->lines, i);
        GtkTextIter iter;
        p_gtk_text_buffer_get_iter_at_mark(state->buffer, &iter, line->mark);
        if (p_gtk_text_iter_get_offset(&iter) == offset && (before == NULL || compare_places(&line->place, before) < 0) &&
            (latest == NULL || compare_places(&line->place, &latest->place) > 0)) {
            latest = line;
        }
    }
    return latest;
}

// Where the first of the lines read back starts, by their marks: FALSE if none is marked
static gboolean top_offset(history_state *state, gint *top) {
    gboolean any = FALSE;
    for (guint i = 0; i < state->lines->len; i++) {
        line_mark *line = g_ptr_array_index(state->lines, i);
        GtkTextIter iter;
        p_gtk_text_buffer_get_iter_at_mark(state->buffer, &iter, line->mark);
        gint offset = p_gtk_text_iter_get_offset(&iter);
        if (!any || offset < *top) {
            *top = offset;
            any = TRUE;
        }
    }
    return any;
}

/*
 * Pidgin trims its scrollback by lines of the buffer, which may cut into a message of several: once
 * it has (the marks of lines read back it took out left at the top), the line shown at the top,
 * read back, is taken out, to be read back whole with those before it; one it did not cut into
 * shows the same again. Up to where the next line starts, with the line break before that.
 */
static gboolean take_out_cut(PurpleConversation *conv, GtkIMHtml *imhtml, history_state *state) {
    // known cut so as Pidgin trimmed (see trimming), as when the line at the top was the only one it cut
    gboolean trimmed = state->cut;
    // known now, unless it cannot be read back yet
    state->cut = FALSE;
    gint top;
    if (!top_offset(state, &top)) {
        return TRUE;
    }
    gint live = G_MAXINT;
    if (state->live_mark != NULL) {
        GtkTextIter iter;
        p_gtk_text_buffer_get_iter_at_mark(state->buffer, &iter, state->live_mark);
        live = p_gtk_text_iter_get_offset(&iter);
    }
    // what came as it did shown at the top: nothing of it to read back
    if (live <= top) {
        return TRUE;
    }
    line_mark *shown = latest_at(state, top, NULL);
    gint next = G_MAXINT;
    for (guint i = 0; i < state->lines->len; i++) {
        line_mark *line = g_ptr_array_index(state->lines, i);
        GtkTextIter iter;
        p_gtk_text_buffer_get_iter_at_mark(state->buffer, &iter, line->mark);
        gint offset = p_gtk_text_iter_get_offset(&iter);
        if (offset == top && line != shown && !line->taken_out) {
            trimmed = TRUE;
        } else if (offset > top && offset < next) {
            next = offset;
        }
    }
    if (shown == NULL || shown->taken_out || !trimmed) {
        return TRUE;
    }
    /*
     * read back first, from the line after it in the logs: the rest of it is kept, should the log
     * fail to give it (the line after: the earliest marked after it, else what came as it did, or
     * where it stops short)
     */
    const log_place *after = NULL;
    for (guint i = 0; i < state->lines->len; i++) {
        line_mark *line = g_ptr_array_index(state->lines, i);
        if (compare_places(&line->place, &shown->place) > 0 && (after == NULL || compare_places(&line->place, after) < 0)) {
            after = &line->place;
        }
    }
    if (after == NULL) {
        after = state->live_mark != NULL ? &state->live : state->stops_short ? &state->end : NULL;
    }
    GPtrArray *again = after != NULL ? take_older(conv, after, 1) : NULL;
    gboolean readable = again != NULL && again->len == 1 && compare_places(&((const taken_line *)g_ptr_array_index(again, 0))->place, &shown->place) == 0;
    if (again != NULL) {
        g_ptr_array_free(again, TRUE);
    }
    if (!readable) {
        // tried again as it is scrolled up again, nothing read on meanwhile; given up with its log gone
        gboolean gone = shown->place.path == NULL || !g_file_test(shown->place.path, G_FILE_TEST_EXISTS);
        purple_debug_warning(GOWHATSAPP_NAME, "The line cut at the top of the conversation with %s is not read back: left as it is%s.\n", purple_conversation_get_name(conv), gone ? ", its log gone" : " for now");
        state->cut = !gone;
        return gone;
    }
    GtkTextIter from, to;
    p_gtk_text_buffer_get_iter_at_offset(state->buffer, &from, top);
    if (live <= next) {
        // what came as it did starts with a line break of its own, after the mark
        p_gtk_text_buffer_get_iter_at_offset(state->buffer, &to, live);
        if (p_gtk_text_iter_get_char(&to) == '\n') {
            p_gtk_text_iter_forward_char(&to);
        }
    } else if (next != G_MAXINT) {
        p_gtk_text_buffer_get_iter_at_offset(state->buffer, &to, next);
    } else {
        p_gtk_text_buffer_get_end_iter(state->buffer, &to);
    }
    // read on from the line after it, which reads it again: not from a line taken out above it (see first_line)
    state->reread = TRUE;
    set_place(&state->after_cut, after->path, after->line);
    delete_line_mark(state, shown);
    p_gtk_imhtml_delete(imhtml, &from, &to);
    return TRUE;
}

/*
 * The first line read back, by its mark. The marks of the lines Pidgin trims away (its own
 * scrollback) stay where the text starts now, as do those of the lines taken out (deleted for us).
 * Of the marks there, the latest is of the line shown there, unless what is shown there came as it
 * did (the mark of where that starts there too, the lines read back all trimmed away). The logs are
 * read on from before the line shown; or, those just before it having been taken out, from before
 * the earliest of them, which need no reading again (else a run of them as long as what is read at
 * once would be read again and again); a line trimmed away is never passed over so. NULL: read on
 * from before what came as it did (lines of it trimmed away have no marks to read them back by).
 */
static line_mark *first_line(history_state *state) {
    gint first_offset;
    if (!top_offset(state, &first_offset)) {
        return NULL;
    }
    line_mark *latest = latest_at(state, first_offset, NULL);
    gboolean came_there = FALSE;
    if (state->live_mark != NULL) {
        GtkTextIter live;
        p_gtk_text_buffer_get_iter_at_mark(state->buffer, &live, state->live_mark);
        came_there = p_gtk_text_iter_get_offset(&live) <= first_offset;
    }
    // the line shown there keeps its mark too, as Pidgin may yet trim it away
    line_mark *shown = came_there ? NULL : latest;
    line_mark *first = shown;
    for (line_mark *next = came_there ? latest : latest_at(state, first_offset, &shown->place); next != NULL && next->taken_out;
         next = latest_at(state, first_offset, &next->place)) {
        first = next;
    }
    for (guint i = 0; i < state->lines->len;) {
        line_mark *line = g_ptr_array_index(state->lines, i);
        GtkTextIter iter;
        p_gtk_text_buffer_get_iter_at_mark(state->buffer, &iter, line->mark);
        if (line != first && line != shown && p_gtk_text_iter_get_offset(&iter) == first_offset) {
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
static gboolean load_earlier(gpointer data);

/*
 * Past the oldest of the logs, the phone is asked for what came before (when the account says how
 * much: fetch-history-on-open), the oldest message of the logs the anchor. Its answer is written to
 * a log of its own, dated by its first message, so that it takes its place among the logs, and the
 * scrolling back goes on into it, as into any other (gowhatsapp_pidgin_history_logged).
 */
#define LOG_OURS_COLOR "#16569E" // as libpurple's HTML logger writes what was sent

/*
 * The oldest message of the logs with an ID: the ID, whether ours, when; FALSE if there is none.
 * And when the logs start, with their oldest line, an ID or not (lines logged before IDs were):
 * what the phone tells from then on, the logs have already; of that very second, only the
 * messages with the IDs given, spaces between them (NULL if a line there has none).
 */
static gboolean oldest_logged(PurpleConversation *conv, char **id, gboolean *ours, time_t *when, time_t *start, char **start_ids) {
    GPtrArray *paths = list_logs(conv);
    GString *ids = g_string_new(NULL);
    gboolean found = FALSE, all_known = TRUE;
    // the second of the start, as a line of that time has it: the minute depends on the log's time zone
    char *second = NULL;
    *start = 0;
    // to the end: a file accepted later is logged late, with the time it was sent
    for (guint p = 0; p < paths->len; p++) {
        const char *path = g_ptr_array_index(paths, p);
        GPtrArray *lines = read_log(path);
        if (lines == NULL) {
            // of that second too, for all that is known
            all_known = FALSE;
        }
        for (guint i = 0; lines != NULL && i < lines->len; i++) {
            const char *line = g_ptr_array_index(lines, i);
            const char *marker = strstr(line, GOWHATSAPP_LOG_MARKER_START);
            const char *end = marker != NULL ? strstr(marker, GOWHATSAPP_LOG_MARKER_END) : NULL;
            // a message's line, its time in its header: not a notice's, which starts with its time
            const char *line_time = strstr(line, LOG_TIME_START);
            if (line_time != NULL && line_time != line) {
                if (*start == 0) {
                    *start = gowhatsapp_logged_time(path, line);
                    second = g_strdup(purple_utf8_strftime("%S", localtime(start)));
                }
                // the time read only where it can be that one, there being many lines
                const char *time_end = strstr(line_time, LOG_TIME_END);
                gssize length = time_end != NULL ? time_end - line_time : -1;
                if (g_strstr_len(line_time, length, second) == NULL || gowhatsapp_logged_time(path, line) != *start) {
                    // of another time
                } else if (end == NULL) {
                    all_known = FALSE;
                } else {
                    const char *logged = marker + strlen(GOWHATSAPP_LOG_MARKER_START);
                    g_string_append_len(ids, logged, end - logged);
                    g_string_append_c(ids, ' ');
                }
            }
            if (end == NULL || found) {
                continue;
            }
            *id = g_strndup(marker + strlen(GOWHATSAPP_LOG_MARKER_START), end - marker - strlen(GOWHATSAPP_LOG_MARKER_START));
            // ours as the logger colors the header, before the time; not the text's own colors
            const char *color = strstr(line, LOG_OURS_COLOR);
            const char *time_start = strstr(line, LOG_TIME_START);
            *ours = color != NULL && time_start != NULL && color < time_start;
            *when = gowhatsapp_logged_time(path, line);
            found = TRUE;
        }
        if (lines != NULL) {
            g_ptr_array_free(lines, TRUE);
        }
    }
    g_ptr_array_free(paths, TRUE);
    g_free(second);
    *start_ids = g_string_free(ids, !all_known);
    return found;
}

// whether the chat was cleared or deleted on another device, as its logs note: 1 if so, 0 if not, -1 if a log could not be read
static int logs_cleared(PurpleConversation *conv) {
    GPtrArray *paths = list_logs(conv);
    int cleared = 0;
    for (guint p = 0; p < paths->len && cleared == 0; p++) {
        gchar *content = NULL;
        if (g_file_get_contents(g_ptr_array_index(paths, p), &content, NULL, NULL)) {
            cleared = strstr(content, GOWHATSAPP_CLEARED_MARKER) != NULL ? 1 : 0;
        } else {
            cleared = -1;
        }
        g_free(content);
    }
    g_ptr_array_free(paths, TRUE);
    return cleared;
}

#define PHONE_ANSWER_WAIT 120 // seconds

// whether logs are written as HTML, the only ones read back (see list_logs)
static gboolean phone_log_readable(void) {
    return purple_strequal(purple_prefs_get_string("/purple/logging/format"), "html");
}

static void ask_phone(PurpleConversation *conv, history_state *state) {
    PurpleAccount *account = purple_conversation_get_account(conv);
    int count = purple_account_get_int(account, GOWHATSAPP_FETCH_HISTORY_OPTION, 0);
    // unanswered so long, the phone is asked again (it answers asynchronously or not at all)
    gboolean unanswered = state->awaiting_phone != 0 && time(NULL) - state->awaiting_phone >= PHONE_ANSWER_WAIT;
    if (count <= 0 || (state->asked_phone && !unanswered) || !purple_account_is_connected(account)) {
        return;
    }
    if (!purple_conversation_is_logging(conv) || !phone_log_readable()) {
        // the answer goes into the logs, which this conversation is not to have, or not as read back
        return;
    }
    int cleared = logs_cleared(conv);
    if (cleared < 0) {
        // where the logs start is not known: asked when they can be read
        return;
    }
    if (cleared > 0) {
        // what the phone was told to forget is not asked of it
        state->asked_phone = TRUE;
        return;
    }
    state->asked_phone = TRUE;
    state->awaiting_phone = time(NULL);
    char *id = NULL, *start_ids = NULL;
    gboolean ours = FALSE;
    time_t when = 0, start = 0;
    oldest_logged(conv, &id, &ours, &when, &start, &start_ids);
    purple_debug_info(GOWHATSAPP_NAME, "Asking the phone for %d messages of %s before %s.\n", count, purple_conversation_get_name(conv), id != NULL ? id : "the newest it knows");
    state->phone_token = gowhatsapp_go_request_history_before(account, (char *)purple_conversation_get_name(conv), id != NULL ? id : "", ours, (long)when, (long)start, start_ids, count);
    if (state->phone_token == 0) {
        // not asked at all: nothing will come, asked again as scrolled to the top again
        state->awaiting_phone = 0;
        state->asked_phone = FALSE;
    }
    g_free(start_ids);
    g_free(id);
}

/*
 * An answer of the phone being written to a log of its own, and where in it each message's line
 * ends: told to the store of messages, which may keep that instead of the message's text, only once
 * the answer is whole, as one cut off is taken back (see gowhatsapp_pidgin_history_forget)
 */
typedef struct {
    PurpleLog *log;
    GPtrArray *ids;
    GArray *ends; // of longs
} phone_answer;

static void phone_answer_free(phone_answer *answer) {
    purple_log_free(answer->log);
    g_ptr_array_free(answer->ids, TRUE);
    g_array_free(answer->ends, TRUE);
    g_free(answer);
}

static GHashTable *phone_logs = NULL; // the phone_answer being written, by account and chat
static GHashTable *phone_skipped = NULL; // the answers, by account and chat, of which messages were not written

// whether the chat is logged: as its conversation has it, else as libpurple logs those of its kind
static gboolean phone_log_wanted(gowhatsapp_message_t *gwamsg) {
    PurpleConversation *conv = purple_find_conversation_with_account(gwamsg->isGroup ? PURPLE_CONV_TYPE_CHAT : PURPLE_CONV_TYPE_IM, gwamsg->remoteJid, gwamsg->account);
    if (conv != NULL) {
        return purple_conversation_is_logging(conv);
    }
    return purple_prefs_get_bool(gwamsg->isGroup ? "/purple/logging/log_chats" : "/purple/logging/log_ims");
}

/*
 * When the log of an answer starting then is to say it began: before all the logs there are, as
 * the answer is, or it could be written into one of the same second, or read after it
 */
static time_t phone_log_time(PurpleLogType type, const char *name, PurpleAccount *account, time_t starts) {
    GList *logs = purple_log_get_logs(type, name, account);
    for (GList *l = logs; l != NULL; l = l->next) {
        starts = MIN(starts, ((PurpleLog *)l->data)->time - 1);
    }
    g_list_foreach(logs, (GFunc)purple_log_free, NULL);
    g_list_free(logs);
    return starts;
}

/*
 * The time of an answer's line, always with its date: libpurple leaves that out of a message of the
 * last minutes, and the log may be said to begin on an earlier day (see phone_log_time)
 */
static char *phone_line_time(PurpleLog *log, time_t when, gboolean show_date, gpointer data) {
    return log == data ? g_strdup(purple_date_format_long(localtime(&when))) : NULL;
}

// the file a log is written to, NULL if none could be opened
static const char *phone_log_path(PurpleLog *log) {
    PurpleLogCommonLoggerData *data = log != NULL ? log->logger_data : NULL;
    return data != NULL && data->file != NULL ? data->path : NULL;
}

/*
 * A message of the phone's answer, written to a log of its own; with no ID, the answer's end:
 * the log is closed, and the conversation, scrolled back to its top, goes on into it.
 */
void gowhatsapp_pidgin_history_logged(gowhatsapp_message_t *gwamsg) {
    if (phone_logs == NULL) {
        phone_logs = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, (GDestroyNotify)phone_answer_free);
        phone_skipped = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    }
    PurpleLogType type = gwamsg->isGroup ? PURPLE_LOG_CHAT : PURPLE_LOG_IM;
    char *key = g_strdup_printf("%s\t%s", purple_account_get_username(gwamsg->account), gwamsg->remoteJid);
    if (gwamsg->messageId != NULL && gwamsg->messageId[0] != '\0') {
        /*
         * Kept or not as a whole, as decided at its first message: logging turned off, or to other
         * than HTML, since the phone was asked, the answer is not kept, and may be asked for again,
         * with no gap left in what is kept
         */
        phone_answer *answer = g_hash_table_lookup(phone_logs, key);
        if (answer == NULL && g_hash_table_contains(phone_skipped, key)) {
            g_free(key);
            return;
        }
        if (answer == NULL && (!phone_log_wanted(gwamsg) || !phone_log_readable())) {
            g_hash_table_add(phone_skipped, key);
            return;
        }
        if (answer == NULL) {
            answer = g_new0(phone_answer, 1);
            answer->log = purple_log_new(type, gwamsg->remoteJid, gwamsg->account, NULL, phone_log_time(type, gwamsg->remoteJid, gwamsg->account, gwamsg->timestamp), NULL);
            answer->ids = g_ptr_array_new_with_free_func(g_free);
            answer->ends = g_array_new(FALSE, FALSE, sizeof(long));
            g_hash_table_insert(phone_logs, g_strdup(key), answer);
        }
        char *html = g_strdup_printf("%s" GOWHATSAPP_LOG_MARKER_START "%s" GOWHATSAPP_LOG_MARKER_END, gwamsg->text != NULL ? gwamsg->text : "", gwamsg->messageId);
        const char *from = gwamsg->name != NULL && gwamsg->name[0] != '\0' ? gwamsg->name : gwamsg->senderJid;
        if (gwamsg->isOutgoing) {
            // ours named as libpurple names them (purple_conversation_write): the account's alias, our buddy's, the connection's name
            const char *username = purple_account_get_username(gwamsg->account);
            PurpleBuddy *own_buddy = purple_find_buddy(gwamsg->account, username);
            PurpleConnection *pc = purple_account_get_connection(gwamsg->account);
            if (purple_account_get_alias(gwamsg->account) != NULL && purple_account_get_alias(gwamsg->account)[0] != '\0') {
                from = purple_account_get_alias(gwamsg->account);
            } else if (own_buddy != NULL && !purple_strequal(purple_buddy_get_name(own_buddy), purple_buddy_get_contact_alias(own_buddy))) {
                from = purple_buddy_get_contact_alias(own_buddy);
            } else if (pc != NULL && purple_connection_get_display_name(pc) != NULL) {
                from = purple_connection_get_display_name(pc);
            } else {
                from = username;
            }
        }
        static int handle; // for the signal, connected for this line only
        purple_signal_connect(purple_log_get_handle(), "log-timestamp", &handle, PURPLE_CALLBACK(phone_line_time), answer->log);
        purple_log_write(answer->log, gwamsg->isOutgoing ? PURPLE_MESSAGE_SEND : PURPLE_MESSAGE_RECV, from, gwamsg->timestamp, html);
        purple_signals_disconnect_by_handle(&handle);
        const char *path = NULL;
        long end = gowhatsapp_log_place(answer->log, &path);
        if (end > 0) {
            g_ptr_array_add(answer->ids, g_strdup(gwamsg->messageId));
            g_array_append_val(answer->ends, end);
        }
        g_free(html);
        g_free(key);
        return;
    }
    /*
     * The end of an answer not had (the phone could not be asked), or not kept (its log not
     * opened, or not to be written): asked for again when scrolled to the top again; an answer
     * with no messages is the end of what the phone has
     */
    gboolean send_failed = gwamsg->text != NULL && gwamsg->text[0] != '\0';
    char *path = NULL;
    gboolean opened = FALSE, skipped = FALSE;
    if (!send_failed) {
        // written to a file, or not (it could not be opened): its path, as the log closes; a
        // request not sent has no answer, and leaves that of one made since as it is
        phone_answer *answer = g_hash_table_lookup(phone_logs, key);
        path = answer != NULL ? g_strdup(phone_log_path(answer->log)) : NULL;
        for (guint i = 0; path != NULL && i < answer->ids->len; i++) {
            // whole, as each line is flushed: cgo does not support const
            gowhatsapp_go_message_logged(gwamsg->account, g_ptr_array_index(answer->ids, i), path, g_array_index(answer->ends, long, i), FALSE);
        }
        opened = g_hash_table_remove(phone_logs, key); // closes the log
        skipped = g_hash_table_remove(phone_skipped, key);
    }
    g_free(key);
    gboolean failed = send_failed || (opened && path == NULL) || skipped;
    PurpleConversation *conv = purple_find_conversation_with_account(gwamsg->isGroup ? PURPLE_CONV_TYPE_CHAT : PURPLE_CONV_TYPE_IM, gwamsg->remoteJid, gwamsg->account);
    GtkIMHtml *imhtml = NULL;
    history_state *state = conv != NULL ? history_of(conv, &imhtml) : NULL;
    purple_debug_info(GOWHATSAPP_NAME, "The phone's answer for %s %s.\n", gwamsg->remoteJid, failed ? "was not had" : path != NULL ? "is logged" : "has nothing more");
    if (state != NULL && send_failed && g_ascii_strtoull(gwamsg->senderJid != NULL ? gwamsg->senderJid : "", NULL, 10) != state->phone_token) {
        // a request given up on, failing after the conversation asked anew: that one is still awaited
        purple_debug_info(GOWHATSAPP_NAME, "An earlier request for %s failed; a later one is awaited.\n", gwamsg->remoteJid);
        g_free(path);
        return;
    }
    if (state != NULL) {
        state->awaiting_phone = 0;
    }
    if (state != NULL && failed) {
        // asked again when scrolled to the top again
        state->asked_phone = FALSE;
    }
    if (state != NULL && path != NULL) {
        // asked again when scrolled past this answer too
        state->asked_phone = FALSE;
        if (first_line(state) == NULL && (state->live_mark != NULL ? state->live.path : state->end.path) == NULL) {
            // a conversation with no logs read back starts before all logs: now after this one, older than what it shows
            set_place(state->live_mark != NULL ? &state->live : &state->end, path, G_MAXINT);
        }
        // at once, in place of a scroll's call queued, if any, which this does
        if (state->idle) {
            g_source_remove(state->idle);
            state->idle = 0;
        }
        load_earlier(conv);
    }
    g_free(path);
}

gboolean gowhatsapp_pidgin_history_available(void) {
    return ui_available;
}

/*
 * An answer's log taken back: deleted, or, where libpurple appended it to a log of the same name
 * (begun the same second), cut back to the documents before it, each begun with its own header.
 * Cut in place, which needs no room on the disk, nor the folder to be writable.
 */
static void take_back_log(const char *path) {
    char *content = NULL;
    gsize length = 0;
    if (!g_file_get_contents(path, &content, &length, NULL)) {
        purple_debug_warning(GOWHATSAPP_NAME, "Could not read %s to take a cut-off answer of the phone out of it.\n", path);
        return;
    }
    const char *first = strstr(content, "<html>");
    const char *last = first;
    for (const char *at = first; at != NULL; at = strstr(at + 1, "<html>")) {
        last = at;
    }
    if (first == NULL) {
        // not a log as libpurple writes one: left be
    } else if (last == first && g_unlink(path) == 0) {
        // nothing else in it
    } else if (truncate(path, last == first ? 0 : last - content) != 0) {
        purple_debug_warning(GOWHATSAPP_NAME, "Could not take a cut-off answer of the phone out of %s.\n", path);
    }
    g_free(content);
}

static gboolean of_account(gpointer key, gpointer value, gpointer prefix) {
    return g_str_has_prefix(key, prefix);
}

/*
 * The answers of the phone an account was getting as its connection closed: their ends will not
 * come (the bridge drops what comes for no connection), and an answer after connecting anew
 * decides for itself whether it is kept. An answer written in part is taken back from its log:
 * its oldest messages, kept, would be where the next request starts, and the rest of it, newer,
 * would never be asked for again.
 */
void gowhatsapp_pidgin_history_forget(PurpleAccount *account) {
    // its open conversations no longer wait for those answers: asked again when scrolled back
    for (GList *c = purple_get_conversations(); c != NULL; c = c->next) {
        PurpleConversation *conv = c->data;
        GtkIMHtml *imhtml = NULL;
        history_state *state = purple_conversation_get_account(conv) == account ? history_of(conv, &imhtml) : NULL;
        if (state != NULL && state->awaiting_phone != 0) {
            state->awaiting_phone = 0;
            state->asked_phone = FALSE;
        }
    }
    if (phone_logs == NULL) {
        return;
    }
    char *prefix = g_strdup_printf("%s\t", purple_account_get_username(account));
    GHashTableIter iter;
    gpointer key, answer;
    g_hash_table_iter_init(&iter, phone_logs);
    while (g_hash_table_iter_next(&iter, &key, &answer)) {
        if (g_str_has_prefix(key, prefix)) {
            char *path = g_strdup(phone_log_path(((phone_answer *)answer)->log));
            g_hash_table_iter_remove(&iter); // closes the log
            if (path != NULL) {
                purple_debug_info(GOWHATSAPP_NAME, "The phone's answer was cut off; it is taken out of %s, to be asked for again.\n", path);
                take_back_log(path);
            }
            g_free(path);
        }
    }
    g_hash_table_foreach_remove(phone_skipped, of_account, prefix);
    g_free(prefix);
}

/*
 * The marks of the messages Pidgin trimmed away (its own scrollback), left at the top with nothing
 * between the start and the end of each: taken out, with the text it was last edited to, so that
 * such a message read back is marked again, and made as the store of messages has it (see
 * write_lines), compared with the text read back
 */
static void forget_trimmed(GtkTextBuffer *buffer, const GtkTextIter *top) {
    GPtrArray *gone = g_ptr_array_new_with_free_func(g_free);
    GSList *marks = p_gtk_text_iter_get_marks(top);
    for (GSList *m = marks; m != NULL; m = m->next) {
        const char *name = p_gtk_text_mark_get_name(m->data);
        if (name != NULL && g_str_has_prefix(name, MARK_START)) {
            const char *id = name + strlen(MARK_START);
            GtkTextMark *end = get_mark(buffer, MARK_END, id);
            GtkTextIter at;
            if (end != NULL) {
                p_gtk_text_buffer_get_iter_at_mark(buffer, &at, end);
                if (p_gtk_text_iter_compare(&at, top) <= 0) {
                    g_ptr_array_add(gone, g_strdup(id));
                }
            }
        }
    }
    g_slist_free(marks);
    const char *kinds[] = {MARK_FIRST, MARK_START, MARK_BODY, MARK_END, MARK_REACTIONS, NULL};
    for (guint i = 0; i < gone->len; i++) {
        for (const char **kind = kinds; *kind != NULL; kind++) {
            GtkTextMark *mark = get_mark(buffer, *kind, g_ptr_array_index(gone, i));
            if (mark != NULL) {
                p_gtk_text_buffer_delete_mark(buffer, mark);
            }
        }
        char *key = g_strconcat(EDITED_KEY, (char *)g_ptr_array_index(gone, i), NULL);
        g_object_set_data(G_OBJECT(buffer), key, NULL);
        g_free(key);
    }
    g_ptr_array_free(gone, TRUE);
}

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
    // logged out: not before it logs in again, which a scroll then asks for
    if (!gowhatsapp_go_store_ready(purple_conversation_get_account(conv))) {
        return FALSE;
    }
    if (!take_out_cut(conv, imhtml, state)) {
        return FALSE;
    }
    line_mark *first = first_line(state);
    const log_place *from = state->reread ? &state->after_cut : first != NULL ? &first->place : state->live_mark != NULL ? &state->live : &state->end;
    GPtrArray *lines = take_older(conv, from, HISTORY_LINES);
    // the line taken out read back, or read from there again as it is scrolled up again
    if (lines->len > 0) {
        state->reread = FALSE;
    }
    GtkTextIter had;
    p_gtk_text_buffer_get_end_iter(imhtml->text_buffer, &had);
    gint length = p_gtk_text_iter_get_offset(&had);
    gboolean none_shown = FALSE;
    if (lines->len > 0) {
        GtkTextBuffer *buffer = imhtml->text_buffer;
        GtkTextIter top;
        p_gtk_text_buffer_get_iter_at_offset(buffer, &top, 0);
        forget_trimmed(buffer, &top);
        // marks of left gravity at the top would stay before what goes in: moved after it
        GSList *at_top = p_gtk_text_iter_get_marks(&top);
        // where the view was: the line at the top, after what goes in above it
        GtkTextMark *kept = p_gtk_text_buffer_create_mark(buffer, NULL, &top, FALSE);
        GtkTextMark *at = p_gtk_text_buffer_create_mark(buffer, NULL, &top, FALSE);
        write_lines(conv, imhtml, state, lines, TRUE, at, FALSE, TRUE);
        GtkTextIter old_top;
        p_gtk_text_buffer_get_iter_at_mark(buffer, &old_top, kept);
        for (GSList *m = at_top; m != NULL; m = m->next) {
            const char *name = p_gtk_text_mark_get_name(m->data);
            if (line_mark_of(m->data) != NULL || m->data == state->live_mark || (name != NULL && g_str_has_prefix(name, "gowhatsapp-"))) {
                p_gtk_text_buffer_move_mark(buffer, m->data, &old_top);
            }
        }
        g_slist_free(at_top);
        /*
         * all of them taken out, as deleted for us: the line break after them too, which was put
         * there for the line before which they went (the lines to read on from are told by their
         * marks, see first_line)
         */
        GtkTextIter grown;
        p_gtk_text_buffer_get_end_iter(buffer, &grown);
        none_shown = p_gtk_text_iter_get_offset(&grown) - length <= 1;
        if (none_shown && p_gtk_text_iter_get_offset(&old_top) == 1) {
            p_gtk_text_buffer_get_iter_at_offset(buffer, &top, 0);
            p_gtk_imhtml_delete(imhtml, &top, &old_top);
        }
        trim_end(imhtml, state, trim_window(conv));
        p_gtk_text_view_scroll_to_mark((GtkTextView *)imhtml, kept, 0, TRUE, 0, 0);
        p_gtk_text_buffer_delete_mark(buffer, at);
        p_gtk_text_buffer_delete_mark(buffer, kept);
        purple_debug_info(GOWHATSAPP_NAME, "Filled the conversation with %s with %u earlier lines of its log.\n", purple_conversation_get_name(conv), lines->len);
    } else {
        // the logs have no more
        ask_phone(conv, state);
    }
    g_ptr_array_free(lines, TRUE);
    // nothing come to scroll by: the earlier ones at once
    if (none_shown && state->idle == 0) {
        state->idle = g_idle_add(load_earlier, conv);
    }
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
    trim_start(imhtml, state, trim_window(conv), FALSE);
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
    if (state->stops_short && gowhatsapp_go_store_ready(purple_conversation_get_account(conv))) {
        write_later(imhtml, state, conv, LATER_LINES, TRUE);
    }
    return FALSE;
}

/*
 * While it stops short of the newest, a message is logged and not shown; one sent takes the
 * conversation to the newest, itself among them, as read from the log.
 */
static void fill_newest(GtkIMHtml *imhtml, history_state *state, PurpleConversation *conv);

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
    if (!purple_conversation_is_logging(conv) || !purple_strequal(purple_prefs_get_string("/purple/logging/format"), "html") || !newest_log_readable(conv)) {
        // not to be read back (the newest log not to be read, say): shown as it comes, the view kept
        return FALSE;
    }
    // one sent from the phone leaves the tab where it is
    if ((flags & PURPLE_MESSAGE_SEND) && !(flags & PURPLE_MESSAGE_REMOTE_SEND)) {
        gint window = window_lines();
        if (window > 0) {
            // the newest only, as when the conversation opened, not all those in between
            GtkTextIter from, to;
            p_gtk_text_buffer_get_iter_at_offset(state->buffer, &from, 0);
            p_gtk_text_buffer_get_end_iter(state->buffer, &to);
            take_out(imhtml, state, &from, &to);
            fill_newest(imhtml, state, conv);
            p_gtk_text_buffer_get_end_iter(state->buffer, &to);
            GtkTextMark *end = p_gtk_text_buffer_create_mark(state->buffer, NULL, &to, FALSE);
            p_gtk_text_view_scroll_to_mark((GtkTextView *)imhtml, end, 0, TRUE, 0, 1.0);
            p_gtk_text_buffer_delete_mark(state->buffer, end);
        } else {
            write_later(imhtml, state, conv, G_MAXUINT, FALSE);
        }
    }
    return TRUE;
}

// Caught up, the lines read back go as messages come, beyond the window
static void history_shown(PurpleConversation *conv) {
    GtkIMHtml *imhtml;
    history_state *state = history_of(conv, &imhtml);
    if (state != NULL && !state->stops_short) {
        trim_start(imhtml, state, trim_window(conv), TRUE);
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
    g_free(state->live.path);
    g_free(state->end.path);
    g_free(state->after_cut.path);
    g_free(state);
}

// The newest lines of the logs written at the end, what comes shown after them
static void fill_newest(GtkIMHtml *imhtml, history_state *state, PurpleConversation *conv) {
    // filled anew (see history_hides): a cut and a place to read on from were of the lines gone
    state->cut = FALSE;
    state->reread = FALSE;
    log_place after = {NULL, 0};
    GPtrArray *paths = list_logs(conv);
    if (paths->len > 0) {
        set_place(&after, g_ptr_array_index(paths, paths->len - 1), G_MAXINT);
    }
    g_ptr_array_free(paths, TRUE);
    GPtrArray *lines = take_older(conv, &after, HISTORY_LINES);
    // what comes from now on: after the newest line read, as the log it is in may grow
    if (lines->len > 0) {
        const taken_line *newest = g_ptr_array_index(lines, 0);
        set_place(&state->live, newest->place.path, newest->place.line + 1);
    } else {
        set_place(&state->live, after.path, after.line);
    }
    g_free(after.path);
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

// Whether the logs end with the marked notice of a chat cleared, after which they are taken
// while Pidgin writes into a conversation of ours: what it takes off the top then is its scrollback trimmed
static gboolean pidgin_writes = FALSE;

// Pidgin about to write into a conversation, none having stopped it (connected to be the last asked)
static gboolean pidgin_writing(PurpleAccount *account, const char *who, char **message, PurpleConversation *conv, PurpleMessageFlags flags) {
    pidgin_writes = is_ours(conv);
    return FALSE;
}

// Pidgin done writing (connected to be the first told, before the marks are set)
static void pidgin_wrote(PurpleAccount *account, const char *who, char *message, PurpleConversation *conv, PurpleMessageFlags flags) {
    pidgin_writes = FALSE;
}

/*
 * Pidgin trimming its scrollback as it writes, by lines of the buffer, from the top: whether it
 * ends inside a line read back (no line's mark where it ends), the rest of which is then shown at
 * the top (see take_out_cut). The data is the conversation's GtkIMHtml.
 */
static void trimming(GtkTextBuffer *buffer, GtkTextIter *start, GtkTextIter *end, gpointer data) {
    history_state *state = g_object_get_data(G_OBJECT(data), HISTORY_KEY);
    if (state == NULL || !pidgin_writes || p_gtk_text_iter_get_offset(start) != 0) {
        return;
    }
    gboolean at_line = FALSE;
    GSList *marks = p_gtk_text_iter_get_marks(end);
    for (GSList *m = marks; m != NULL; m = m->next) {
        at_line |= line_mark_of(m->data) != NULL || m->data == state->live_mark;
    }
    g_slist_free(marks);
    state->cut = !at_line;
}

#define TRIMS_KEY "gowhatsapp-trims"

// Pidgin's trims of the conversation watched, once: no more once the GtkIMHtml is gone
static void watch_trims(GtkIMHtml *imhtml) {
    if (g_object_get_data(G_OBJECT(imhtml), TRIMS_KEY) == NULL) {
        g_signal_connect_object(imhtml->text_buffer, "delete-range", G_CALLBACK(trimming), imhtml, 0);
        g_object_set_data(G_OBJECT(imhtml), TRIMS_KEY, GINT_TO_POINTER(TRUE));
    }
}

static gboolean cleared_logged(PurpleConversation *conv) {
    if (!purple_conversation_is_logging(conv) || !purple_strequal(purple_prefs_get_string("/purple/logging/format"), "html")) {
        return FALSE;
    }
    log_place after = {NULL, 0};
    GPtrArray *paths = list_logs(conv);
    if (paths->len > 0) {
        set_place(&after, g_ptr_array_index(paths, paths->len - 1), G_MAXINT);
    }
    g_ptr_array_free(paths, TRUE);
    GPtrArray *lines = take_older(conv, &after, 1);
    gboolean logged = lines->len > 0 && strstr(((const taken_line *)g_ptr_array_index(lines, 0))->html, GOWHATSAPP_CLEARED_MARKER) != NULL;
    g_ptr_array_free(lines, TRUE);
    g_free(after.path);
    return logged;
}

/*
 * The conversation emptied, as a chat cleared on another device: filled anew from the logs, which
 * by now end with the notice of it, marked, and so give that only; left empty where they do not
 * (not logged as HTML, or the log failed), as they would give all before it.
 */
void gowhatsapp_pidgin_history_cleared(PurpleConversation *conv) {
    GtkIMHtml *imhtml = get_imhtml(conv);
    if (imhtml == NULL) {
        return;
    }
    // the earlier state's marks of lines taken out of the buffer first, as the state they point to goes
    history_state *old = g_object_get_data(G_OBJECT(imhtml), HISTORY_KEY);
    while (old != NULL && old->lines->len > 0) {
        delete_line_mark(old, g_ptr_array_index(old->lines, old->lines->len - 1));
    }
    if (old != NULL && old->live_mark != NULL) {
        p_gtk_text_buffer_delete_mark(old->buffer, old->live_mark);
        old->live_mark = NULL;
    }
    p_gtk_imhtml_delete(imhtml, NULL, NULL);
    history_state *state = g_new0(history_state, 1);
    state->buffer = imhtml->text_buffer;
    state->lines = g_ptr_array_new_with_free_func(line_mark_free);
    if (cleared_logged(conv)) {
        fill_newest(imhtml, state, conv);
    }
    // the earlier state goes with it
    g_object_set_data_full(G_OBJECT(imhtml), HISTORY_KEY, state, history_state_free);
    watch_trims(imhtml);
}

static void fill_history(PurpleConversation *conv) {
    GtkIMHtml *imhtml = get_imhtml(conv);
    if (imhtml == NULL) {
        return;
    }
    history_state *state = g_new0(history_state, 1);
    state->buffer = imhtml->text_buffer;
    state->lines = g_ptr_array_new_with_free_func(line_mark_free);
    fill_newest(imhtml, state, conv);
    g_object_set_data_full(G_OBJECT(imhtml), HISTORY_KEY, state, history_state_free);
    watch_trims(imhtml);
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
    purple_signal_connect(purple_conversations_get_handle(), "writing-im-msg", plugin, PURPLE_CALLBACK(writing_message), NULL);
    purple_signal_connect(purple_conversations_get_handle(), "writing-chat-msg", plugin, PURPLE_CALLBACK(writing_message), NULL);
    purple_signal_connect(handle, "displaying-im-msg", plugin, PURPLE_CALLBACK(displaying_message), NULL);
    purple_signal_connect(handle, "displaying-chat-msg", plugin, PURPLE_CALLBACK(displaying_message), NULL);
    purple_signal_connect(handle, "displayed-im-msg", plugin, PURPLE_CALLBACK(displayed_message), NULL);
    purple_signal_connect(handle, "displayed-chat-msg", plugin, PURPLE_CALLBACK(displayed_message), NULL);
    purple_signal_connect(purple_conversations_get_handle(), "conversation-created", plugin, PURPLE_CALLBACK(conversation_created), NULL);
    // around Pidgin's writing, its trims within (see trimming)
    purple_signal_connect_priority(handle, "displaying-im-msg", plugin, PURPLE_CALLBACK(pidgin_writing), NULL, PURPLE_SIGNAL_PRIORITY_HIGHEST);
    purple_signal_connect_priority(handle, "displaying-chat-msg", plugin, PURPLE_CALLBACK(pidgin_writing), NULL, PURPLE_SIGNAL_PRIORITY_HIGHEST);
    purple_signal_connect_priority(handle, "displayed-im-msg", plugin, PURPLE_CALLBACK(pidgin_wrote), NULL, PURPLE_SIGNAL_PRIORITY_LOWEST);
    purple_signal_connect_priority(handle, "displayed-chat-msg", plugin, PURPLE_CALLBACK(pidgin_wrote), NULL, PURPLE_SIGNAL_PRIORITY_LOWEST);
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

#else
// built without Pidgin's headers

void gowhatsapp_pidgin_edit_init(PurplePlugin *plugin) {
}
void gowhatsapp_pidgin_history_logged(gowhatsapp_message_t *gwamsg) {
}
void gowhatsapp_pidgin_history_forget(PurpleAccount *account) {
}
gboolean gowhatsapp_pidgin_history_available(void) {
    return FALSE;
}
void gowhatsapp_pidgin_history_cleared(PurpleConversation *conv) {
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

#endif
