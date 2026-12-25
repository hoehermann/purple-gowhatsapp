#include "pidgin_edit.h"
#include "log_time.h"
#include "message_versions.h"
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
#include <glib/gstdio.h>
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
static GList *(*p_gtk_window_list_toplevels)(void);
static const gchar *(*p_gtk_window_get_role)(GtkWindow *window);
static GtkWidget *(*p_gtk_dialog_get_action_area)(GtkDialog *dialog);
static GList *(*p_gtk_container_get_children)(GtkContainer *container);
static void (*p_gtk_widget_grab_default)(GtkWidget *widget);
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
static gboolean cancel_by_default = FALSE; // a dialog of fields can be given Cancel as its default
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
    // a deleted account's conversations stay open, with no account
    PurpleAccount *account = conv != NULL ? purple_conversation_get_account(conv) : NULL;
    return account != NULL && purple_strequal(purple_account_get_protocol_id(account), GOWHATSAPP_PRPL_ID);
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

// The markers of an edit's new text, which are for the log only (see gowhatsapp_show_edit), taken out
static void strip_edit_markers(char *html) {
    char *marker;
    while ((marker = strstr(html, GOWHATSAPP_TEXT_MARKER)) != NULL) {
        memmove(marker, marker + strlen(GOWHATSAPP_TEXT_MARKER), strlen(marker + strlen(GOWHATSAPP_TEXT_MARKER)) + 1);
    }
    while ((marker = strstr(html, GOWHATSAPP_EDIT_MARKER_START)) != NULL) {
        char *end = strstr(marker + strlen(GOWHATSAPP_EDIT_MARKER_START), GOWHATSAPP_LOG_MARKER_END);
        if (end == NULL) {
            break;
        }
        end += strlen(GOWHATSAPP_LOG_MARKER_END);
        memmove(marker, end, strlen(end) + 1);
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

static gboolean displaying_message(PurpleAccount *account, const char *who, char **message, PurpleConversation *conv, PurpleMessageFlags flags) {
    if (!is_ours(conv)) {
        return FALSE;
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
    strip_edit_markers(*message);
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
        } else if (new_count == 0 && removed[0]->len > 0) {
            // no words left, as of a caption removed: they go after what is, its pictures, as it did
            char *escaped = g_markup_escape_text(removed[0]->str, -1);
            g_string_append_printf(out, "%s<font back=\"%s\">%s</font>", out->len == 0 || is_space(out->str[out->len - 1]) ? "" : " ", removed_color, escaped);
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

char *gowhatsapp_mark_changes(const char *previous_html, const char *html, const char *removed_color, const char *added_color) {
    char *previous = plain_text(previous_html);
    char *marked = mark_changes(previous, html, removed_color, added_color);
    g_free(previous);
    return marked;
}

#define VERSIONS_LINK_SCHEME "gowhatsapp-versions://"

// whether Pidgin opens links to versions: set once the plug-in is loaded
static gboolean versions_links = FALSE;

// gowhatsapp-versions://account/chat/id, each part escaped
static char *versions_link(PurpleAccount *account, const char *chat, const char *id) {
    char *username = g_uri_escape_string(purple_account_get_username(account), NULL, FALSE);
    char *name = g_uri_escape_string(chat, NULL, FALSE);
    char *message = g_uri_escape_string(id, NULL, FALSE);
    char *link = g_strdup_printf(VERSIONS_LINK_SCHEME "%s/%s/%s", username, name, message);
    g_free(message);
    g_free(name);
    g_free(username);
    return link;
}

// " (edited)", opening the message's versions, as the log has them
static char *edit_note(PurpleAccount *account, const char *chat, const char *id) {
    char *link = versions_link(account, chat, id);
    char *note = g_strdup_printf(" <font size=\"2\"><i><a href=\"%s\">(edited)</a></i></font>", link);
    g_free(link);
    return note;
}

/*
 * The note an edited message's deletion notice ends with, as the message did, so that its versions
 * can still be opened, from the notice and from the log later; NULL where Pidgin cannot open them
 */
char *gowhatsapp_versions_note(PurpleAccount *account, const char *chat, const char *id) {
    return versions_links ? edit_note(account, chat, id) : NULL;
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
    char *note = edit_note(purple_conversation_get_account(conv), purple_conversation_get_name(conv), id);
    char *written = g_strconcat(marked, note, NULL);
    g_free(note);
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

// in place of a message wiped from the logs
#define WIPED_HTML "<font size=\"2\"><i>(deleted)</i></font>"

// Whether another message starts between the two places
static gboolean other_message_between(GtkTextBuffer *buffer, const GtkTextIter *from, const GtkTextIter *to, const char *id) {
    char *own_start = g_strconcat(MARK_START, id, NULL);
    char *own_first = g_strconcat(MARK_FIRST, id, NULL);
    gboolean found = FALSE;
    for (GtkTextIter iter = *from; !found && p_gtk_text_iter_compare(&iter, to) < 0; p_gtk_text_iter_forward_char(&iter)) {
        GSList *marks = p_gtk_text_iter_get_marks(&iter);
        for (GSList *m = marks; m != NULL && !found; m = m->next) {
            const char *name = p_gtk_text_mark_get_name(m->data);
            found = name != NULL && (g_str_has_prefix(name, MARK_START) || g_str_has_prefix(name, MARK_FIRST)) &&
                !purple_strequal(name, own_start) && !purple_strequal(name, own_first);
        }
        g_slist_free(marks);
    }
    g_free(own_first);
    g_free(own_start);
    return found;
}

void gowhatsapp_pidgin_blank_message(PurpleConversation *conv, const char *id) {
    GtkIMHtml *imhtml = get_imhtml(conv);
    GtkTextBuffer *buffer = imhtml != NULL ? imhtml->text_buffer : NULL;
    GtkTextMark *body_mark = buffer != NULL ? get_mark(buffer, MARK_BODY, id) : NULL;
    GtkTextMark *end_mark = buffer != NULL ? get_mark(buffer, MARK_END, id) : NULL;
    if (body_mark == NULL || end_mark == NULL) {
        return;
    }
    // nor compared with, if edited
    char *key = g_strconcat(EDITED_KEY, id, NULL);
    g_object_set_data(G_OBJECT(buffer), key, NULL);
    g_free(key);
    GtkTextIter body, end;
    p_gtk_text_buffer_get_iter_at_mark(buffer, &body, body_mark);
    p_gtk_text_buffer_get_iter_at_mark(buffer, &end, end_mark);
    if (p_gtk_text_iter_compare(&body, &end) >= 0) {
        // trimmed away: nothing shown to blank
        return;
    }
    // its parts before the last (a picture before its caption), each on lines of its own, taken out
    // with them, if nothing else came between: the last part's sender and time stand for them all
    GtkTextMark *first_mark = get_mark(buffer, MARK_FIRST, id);
    GtkTextMark *start_mark = get_mark(buffer, MARK_START, id);
    if (first_mark != NULL && start_mark != NULL) {
        GtkTextIter first, start;
        p_gtk_text_buffer_get_iter_at_mark(buffer, &first, first_mark);
        p_gtk_text_buffer_get_iter_at_mark(buffer, &start, start_mark);
        if (p_gtk_text_iter_compare(&first, &start) < 0 && !other_message_between(buffer, &first, &start, id)) {
            p_gtk_imhtml_delete(imhtml, &first, &start);
            p_gtk_text_buffer_get_iter_at_mark(buffer, &start, start_mark);
            p_gtk_text_buffer_move_mark(buffer, first_mark, &start);
        }
    }
    p_gtk_text_buffer_get_iter_at_mark(buffer, &body, body_mark);
    p_gtk_text_buffer_get_iter_at_mark(buffer, &end, end_mark);
    // right gravity: after what is written
    GtkTextMark *after = p_gtk_text_buffer_create_mark(buffer, NULL, &end, FALSE);
    p_gtk_imhtml_delete(imhtml, &body, &end);
    p_gtk_text_buffer_get_iter_at_mark(buffer, &body, body_mark);
    p_gtk_imhtml_insert_html_at_iter(imhtml, WIPED_HTML, GTK_IMHTML_NO_SCROLL, &body);
    p_gtk_text_buffer_get_iter_at_mark(buffer, &end, after);
    p_gtk_text_buffer_move_mark(buffer, end_mark, &end);
    p_gtk_text_buffer_delete_mark(buffer, after);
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
 * Asked first, as it cannot be undone, and whether it is wiped from the logs too. The request is
 * freed by whichever button is picked; a dialog closed by its window, which calls neither, keeps
 * its few bytes.
 */
#define DELETE_TITLE "Delete Message"
#define WIPE_FIELD "wipe"

static void deletion_confirmed(gpointer data, PurpleRequestFields *fields) {
    edit_request *request = data;
    if (g_list_find(purple_get_conversations(), request->conv) != NULL) {
        char *command = g_strdup_printf("?delete %s %s", request->id, purple_request_fields_get_bool(fields, WIPE_FIELD) ? "wipe" : "keep");
        purple_debug_info(GOWHATSAPP_NAME, "Deleting message %s.\n", request->id);
        gowhatsapp_go_send_message(purple_conversation_get_account(request->conv), (char *)chat_of(request->conv), command, purple_conversation_get_type(request->conv) == PURPLE_CONV_TYPE_CHAT);
        g_free(command);
    }
    edit_request_free_later(request);
}

static void deletion_cancelled(gpointer data, PurpleRequestFields *fields) {
    edit_request_free_later(data);
}

/*
 * Cancel the default of the dialog of fields just opened, the newest, as of Pidgin's question asked
 * with buttons: in a dialog of fields, OK is. Pidgin puts Cancel before OK. Not by its title,
 * which on Windows is Pidgin's own.
 */
static void default_to_cancel(void) {
    if (!cancel_by_default) {
        return;
    }
    GList *windows = p_gtk_window_list_toplevels();
    GtkWindow *dialog = NULL;
    for (GList *w = windows; w != NULL; w = w->next) {
        if (purple_strequal(p_gtk_window_get_role(w->data), "multifield")) {
            // the newest, listed last
            dialog = w->data;
        }
    }
    g_list_free(windows);
    GtkWidget *actions = dialog != NULL ? p_gtk_dialog_get_action_area((GtkDialog *)(dialog)) : NULL;
    GList *buttons = actions != NULL ? p_gtk_container_get_children((GtkContainer *)(actions)) : NULL;
    if (buttons != NULL) {
        p_gtk_widget_grab_default(buttons->data);
        p_gtk_widget_grab_focus(buttons->data);
    }
    g_list_free(buttons);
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
    PurpleAccount *account = purple_conversation_get_account(chosen->conv);
    PurpleRequestFields *fields = purple_request_fields_new();
    PurpleRequestFieldGroup *group = purple_request_field_group_new(NULL);
    purple_request_fields_add_group(fields, group);
    // as set for the chat, the message being ours
    gboolean wipe = gowhatsapp_wipes_deleted(account, chat_of(chosen->conv), purple_conversation_get_type(chosen->conv) == PURPLE_CONV_TYPE_CHAT, TRUE);
    purple_request_field_group_add_field(group, purple_request_field_bool_new(WIPE_FIELD, "Wipe it from the log too", wipe));
    void *handle = purple_request_fields(chosen->conv, DELETE_TITLE, "Delete the message for everyone?",
        "It is taken out of the chat on every member's device.", fields,
        "_Delete", G_CALLBACK(deletion_confirmed), "_Cancel", G_CALLBACK(deletion_cancelled),
        account, NULL, chosen->conv, request);
    if (handle == NULL) {
        edit_request_free_later(request);
        return;
    }
    default_to_cancel();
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

// Whether a logged message's text is all blanks, as wiped, but for line breaks
static gboolean is_wiped(const char *text) {
    for (const char *at = text; *at != '\0';) {
        if (g_ascii_strncasecmp(at, "<br>", 4) == 0) {
            at += 4;
        } else if (g_ascii_strncasecmp(at, "<br/>", 5) == 0) {
            at += 5;
        } else if (is_space(*at)) {
            at++;
        } else {
            return FALSE;
        }
    }
    return TRUE;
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
// Returns the ID of the message written, if it got its marks here, for its reactions; the caller frees it
static char *write_logged_line(GtkIMHtml *imhtml, history_state *state, const taken_line *line, GtkTextMark *at, const char *before, const char *after, GArray *image_ids) {
    GtkTextBuffer *buffer = imhtml->text_buffer;
    char *html = load_logged_images(line->html, line->directory, image_ids);
    char *id = NULL;
    char *marker = strstr(html, GOWHATSAPP_LOG_MARKER_START);
    char *marker_end = marker != NULL ? strstr(marker, GOWHATSAPP_LOG_MARKER_END) : NULL;
    if (marker_end != NULL) {
        id = g_strndup(marker + strlen(GOWHATSAPP_LOG_MARKER_START), marker_end - marker - strlen(GOWHATSAPP_LOG_MARKER_START));
        memmove(marker, marker_end + strlen(GOWHATSAPP_LOG_MARKER_END), strlen(marker_end + strlen(GOWHATSAPP_LOG_MARKER_END)) + 1);
    }
    strip_edit_markers(html);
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
        const char *text = marker != NULL ? marker + strlen(BODY_MARKER) : body;
        // wiped, but for its marks: shown as it was when wiped
        insert_at(imhtml, at, is_wiped(text) ? WIPED_HTML : text);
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
    for (guint n = 0; n < lines->len; n++) {
        guint i = newest_first_order ? lines->len - 1 - n : n;
        gboolean first = n == 0;
        gboolean last = n == lines->len - 1;
        char *id = write_logged_line(imhtml, state, g_ptr_array_index(lines, i), at, !first || break_before_first ? "<br>" : NULL, last && break_after_last ? "<br>" : NULL, image_ids);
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
        trim_end(imhtml, state, trim_window(conv));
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
    if (state->stops_short) {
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
    g_free(state);
}

// The newest lines of the logs written at the end, what comes shown after them
static void fill_newest(GtkIMHtml *imhtml, history_state *state, PurpleConversation *conv) {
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

// whether the string is in the list, ended by NULL: g_strv_contains is GLib 2.44's
static gboolean listed(const char *const *list, const char *string) {
    for (; *list != NULL; list++) {
        if (purple_strequal(*list, string)) {
            return TRUE;
        }
    }
    return FALSE;
}

// Pidgin registers its conversation window's signals after protocol plug-ins are loaded
/*
 * A window of information about a person or group, as tdlib-purple has one, which Get Info opens:
 * what WhatsApp tells of them first (info.go), then their media, files and links, what this device
 * has seen of them, from Pidgin's logs of the conversation (WhatsApp keeps no messages to be
 * searched), newest first, a tab for each kind; each tab filled when first chosen. Its icon is
 * their picture, as the buddy list has it. One per conversation: opened again, it is brought up.
 */
static GtkWidget *(*p_gtk_window_new)(GtkWindowType type);
static GtkWidget *(*p_gtk_notebook_new)(void);
static gint (*p_gtk_notebook_append_page)(GtkNotebook *notebook, GtkWidget *child, GtkWidget *tab_label);
static GtkWidget *(*p_gtk_label_new)(const gchar *str);
static void (*p_gtk_container_add)(GtkContainer *container, GtkWidget *widget);
static void (*p_gtk_window_present)(GtkWindow *window);
static void (*p_gtk_window_set_title)(GtkWindow *window, const gchar *title);
static void (*p_gtk_window_set_default_size)(GtkWindow *window, gint width, gint height);
static GtkWidget *(*p_pidgin_create_imhtml)(gboolean editable, GtkWidget **imhtml_ret, GtkWidget **toolbar_ret, GtkWidget **sw_ret);
static void (*p_gtk_imhtml_set_format_functions)(GtkIMHtml *imhtml, GtkIMHtmlButtons buttons);
static void (*p_gtk_widget_destroy)(GtkWidget *widget);
static void (*p_gtk_notebook_set_current_page)(GtkNotebook *notebook, gint page_num);
static void (*p_gtk_window_set_icon)(GtkWindow *window, GdkPixbuf *icon);
static GdkPixbuf *(*p_gdk_pixbuf_new_from_file)(const char *filename, GError **error);
static GdkPixbufFormat *(*p_gdk_pixbuf_get_file_info)(const gchar *filename, gint *width, gint *height);
static gchar **(*p_gdk_pixbuf_format_get_mime_types)(GdkPixbufFormat *format);
static gboolean info_windows_available = FALSE;

enum { INFO_ABOUT, INFO_MEDIA, INFO_FILES, INFO_AUDIO, INFO_LINKS, INFO_TABS };
static const char *const info_tab_titles[INFO_TABS] = {"Information", "Photos and Videos", "Files", "Voice and Music", "Links"};
#define INFO_LINES_MAX 200 // the newest so many of a kind
#define INFO_MEDIA_LINK "href=\"whatsmeow://"

typedef struct {
    char *key;
    PurpleAccount *account;
    char *name;
    PurpleLogType type;
    GtkWidget *window;
    GtkWidget *notebook;
    GtkWidget *texts[INFO_TABS];
    gboolean filled[INFO_TABS];
    struct info_reading *reading[INFO_TABS]; // the logs being read for a tab, if they are
} info_window;

static GHashTable *info_windows = NULL; // of info_window, by account and conversation

// the kinds a logged line is of, a bit for each: its media link's type, written first in the
// link's text ("image/jpeg, ..."), or after a document's name ("6D.pdf, application/pdf, ...")
static int line_kinds(const char *html) {
    int kinds = 0;
    for (const char *link = strstr(html, INFO_MEDIA_LINK); link != NULL; link = strstr(link + 1, INFO_MEDIA_LINK)) {
        const char *text = strchr(link, '>');
        if (text == NULL) {
            break;
        }
        text++;
        if (g_str_has_prefix(text, "image/") || g_str_has_prefix(text, "video/")) {
            kinds |= 1 << INFO_MEDIA;
        } else if (g_str_has_prefix(text, "audio/")) {
            kinds |= 1 << INFO_AUDIO;
        } else {
            kinds |= 1 << INFO_FILES;
        }
    }
    // as upstream logs them, without the media links: a picture shown inline, a file's link
    if (strstr(html, "<img ") != NULL || strstr(html, "<IMG ") != NULL) {
        kinds |= 1 << INFO_MEDIA;
    }
    for (const char *link = strstr(html, "href=\"file:"); link != NULL; link = strstr(link + 1, "href=\"file:")) {
        const char *end = strchr(link + 6, '"');
        const char *dot = NULL;
        for (const char *c = link + 6; end != NULL && c < end; c++) {
            if (*c == '.') {
                dot = c + 1;
            }
        }
        char *extension = dot != NULL ? g_ascii_strdown(dot, end - dot) : g_strdup("");
        static const char *const pictured[] = {"jpg", "jpeg", "png", "gif", "webp", "heic", "mp4", "webm", "mov", "3gp", "mkv", NULL};
        static const char *const heard[] = {"ogg", "oga", "opus", "m4a", "mp3", "aac", "wav", "flac", NULL};
        if (listed(pictured, extension)) {
            kinds |= 1 << INFO_MEDIA;
        } else if (listed(heard, extension)) {
            kinds |= 1 << INFO_AUDIO;
        } else {
            kinds |= 1 << INFO_FILES;
        }
        g_free(extension);
    }
    if (strstr(html, "href=\"http://") != NULL || strstr(html, "href=\"https://") != NULL) {
        kinds |= 1 << INFO_LINKS;
    }
    return kinds;
}

/*
 * A tab's logs are read a few at a time, from the main loop, between which the window is drawn: so
 * many take a while. Meanwhile the tab says how far the reading is.
 */
struct info_reading {
    info_window *window;
    int tab;
    GPtrArray *paths; // the conversation's logs, oldest first
    guint next; // the logs not read yet are those before it
    GString *html;
    GArray *image_ids;
    guint found;
    gboolean more; // one more than shown found: the logs have more
    guint source;
};

#define INFO_READING_SLICE_US 50000 // so long at a time, for the window to keep answering

static void free_reading(struct info_reading *reading) {
    if (reading->source != 0) {
        g_source_remove(reading->source);
    }
    // the images loaded so far are not shown: given back
    for (guint i = 0; i < reading->image_ids->len; i++) {
        purple_imgstore_unref_by_id(g_array_index(reading->image_ids, int, i));
    }
    g_array_free(reading->image_ids, TRUE);
    if (reading->html != NULL) {
        g_string_free(reading->html, TRUE);
    }
    g_ptr_array_free(reading->paths, TRUE);
    reading->window->reading[reading->tab] = NULL;
    g_free(reading);
}

static void show_reading(struct info_reading *reading) {
    guint total = reading->paths->len;
    guint read = total - reading->next;
    char *text = g_strdup_printf("<i>Reading the logs\xe2\x80\xa6 %u of %u (%u%%)</i>", read, total, total > 0 ? read * 100 / total : 100);
    GtkIMHtml *imhtml = (GtkIMHtml *)reading->window->texts[reading->tab];
    p_gtk_imhtml_delete(imhtml, NULL, NULL);
    p_gtk_imhtml_append_text_with_images(imhtml, text, GTK_IMHTML_NO_SCROLL, NULL);
    g_free(text);
}

// a file's size, as the media links say it (format_size in media.go)
static char *format_file_size(goffset length) {
    if (length >= 1000 * 1000 * 1000) {
        return g_strdup_printf("%.1f GB", length / 1e9);
    } else if (length >= 1000 * 1000) {
        return g_strdup_printf("%.1f MB", length / 1e6);
    } else if (length >= 1000) {
        return g_strdup_printf("%.0f kB", length / 1e3);
    }
    return g_strdup_printf("%d bytes", (int)length);
}

/*
 * A picture logged as upstream logs them, before media had links, is a bare "<img>": given a link
 * to its file after it, saying what it is, as the links logged since do (its type, size and the
 * file's), found of the file itself.
 */
static char *describe_bare_pictures(const char *html, const char *directory) {
    if (strstr(html, INFO_MEDIA_LINK) != NULL) {
        return g_strdup(html);
    }
    GString *out = g_string_new(NULL);
    const char *p = html;
    const char *img;
    while ((img = strstr(p, "<img src=")) != NULL) {
        const char *name_start = img + strlen("<img src=");
        char quote = *name_start;
        const char *name_end = (quote == '\'' || quote == '"') ? strchr(name_start + 1, quote) : NULL;
        const char *tag_end = name_end != NULL ? strchr(name_end, '>') : NULL;
        if (tag_end == NULL) {
            break;
        }
        g_string_append_len(out, p, tag_end + 1 - p);
        p = tag_end + 1;
        char *name = g_strndup(name_start + 1, name_end - name_start - 1);
        char *base = g_path_get_basename(name);
        char *path = g_build_filename(directory, base, NULL);
        GStatBuf info;
        char *uri = purple_strequal(base, name) && g_stat(path, &info) == 0 ? g_filename_to_uri(path, NULL, NULL) : NULL;
        if (uri != NULL) {
            gint width = 0, height = 0;
            GdkPixbufFormat *format = p_gdk_pixbuf_get_file_info(path, &width, &height);
            char **types = format != NULL ? p_gdk_pixbuf_format_get_mime_types(format) : NULL;
            GString *what = g_string_new(types != NULL && types[0] != NULL ? types[0] : "");
            if (width > 0 && height > 0) {
                g_string_append_printf(what, "%s%d\xc3\x97%d", what->len > 0 ? ", " : "", width, height);
            }
            char *size = format_file_size(info.st_size);
            g_string_append_printf(what, "%s%s", what->len > 0 ? ", " : "", size);
            g_free(size);
            char *escaped = g_markup_escape_text(uri, -1);
            // on a line of its own, as the links are, the caption after it on its own too
            g_string_append_printf(out, "<br><a href=\"%s\">%s</a>%s", escaped, what->str, *p != '\0' ? "<br>" : "");
            g_free(escaped);
            g_string_free(what, TRUE);
            g_strfreev(types);
            g_free(uri);
        }
        g_free(path);
        g_free(base);
        g_free(name);
    }
    g_string_append(out, p);
    return g_string_free(out, FALSE);
}

// one log, its newest line first; one line more than shown looked for, to tell whether there are more
static void read_info_log(struct info_reading *reading, const char *path) {
    GPtrArray *lines = read_log(path);
    if (lines == NULL) {
        return;
    }
    char *directory = g_path_get_dirname(path);
    char *base = g_path_get_basename(path);
    if (strlen(base) > 10) {
        base[10] = '\0'; // the date the log's name starts with
    }
    for (guint i = lines->len; i > 0 && !reading->more; i--) {
        const char *line = g_ptr_array_index(lines, i - 1);
        if (!(line_kinds(line) & (1 << reading->tab))) {
            continue;
        }
        if (reading->found == INFO_LINES_MAX) {
            reading->more = TRUE;
        } else {
            char *described = describe_bare_pictures(line, directory);
            char *shown = load_logged_images(described, directory, reading->image_ids);
            g_free(described);
            g_string_append_printf(reading->html, "%s<font size=\"2\">%s</font> %s", reading->found > 0 ? "<br>" : "", base, shown);
            g_free(shown);
            reading->found++;
        }
    }
    g_free(base);
    g_free(directory);
    g_ptr_array_free(lines, TRUE);
}

static gboolean read_info_logs(gpointer data) {
    struct info_reading *reading = data;
    gint64 until = g_get_monotonic_time() + INFO_READING_SLICE_US;
    while (reading->next > 0 && !reading->more && g_get_monotonic_time() < until) {
        reading->next--;
        read_info_log(reading, g_ptr_array_index(reading->paths, reading->next));
    }
    if (reading->next > 0 && !reading->more) {
        show_reading(reading);
        return G_SOURCE_CONTINUE;
    }
    reading->source = 0;
    GString *html = reading->html;
    if (reading->found == 0) {
        g_string_append(html, "<i>Nothing of this kind in the logs of this conversation.</i>");
    } else if (reading->more) {
        g_string_append_printf(html, "<br><i>The newest %d only; the logs have more.</i>", INFO_LINES_MAX);
    }
    GtkIMHtml *imhtml = (GtkIMHtml *)reading->window->texts[reading->tab];
    p_gtk_imhtml_delete(imhtml, NULL, NULL);
    // at its top, the newest: not scrolled to the end, as GtkIMHtml does an empty one written to
    p_gtk_imhtml_append_text_with_images(imhtml, html->str, GTK_IMHTML_NO_SCROLL, NULL);
    // GtkIMHtml holds its own references by now
    for (guint i = 0; i < reading->image_ids->len; i++) {
        purple_imgstore_unref_by_id(g_array_index(reading->image_ids, int, i));
    }
    g_array_set_size(reading->image_ids, 0);
    free_reading(reading);
    return G_SOURCE_REMOVE;
}

static void fill_info_tab(info_window *window, int tab) {
    if (tab < 0 || tab >= INFO_TABS || window->filled[tab]) {
        return;
    }
    window->filled[tab] = TRUE;
    GtkIMHtml *imhtml = (GtkIMHtml *)window->texts[tab];
    if (tab == INFO_ABOUT && !purple_account_is_connected(window->account)) {
        // no answer would come: said here, and asked again when chosen once connected
        window->filled[tab] = FALSE;
        p_gtk_imhtml_delete(imhtml, NULL, NULL);
        p_gtk_imhtml_append_text_with_images(imhtml, "<i>The account is not connected: chosen again once it is, this asks WhatsApp.</i>", GTK_IMHTML_NO_SCROLL, NULL);
        return;
    }
    if (tab == INFO_ABOUT) {
        // the answer comes later, see gowhatsapp_pidgin_info_answer
        p_gtk_imhtml_delete(imhtml, NULL, NULL);
        p_gtk_imhtml_append_text_with_images(imhtml, "<i>Asking WhatsApp\xe2\x80\xa6</i>", GTK_IMHTML_NO_SCROLL, NULL);
        gowhatsapp_go_get_info(window->account, window->name);
        return;
    }
    GList *logs = purple_log_get_logs(window->type, window->name, window->account);
    struct info_reading *reading = g_new0(struct info_reading, 1);
    reading->window = window;
    reading->tab = tab;
    reading->paths = g_ptr_array_new_with_free_func(g_free);
    for (GList *l = logs; l != NULL; l = l->next) {
        PurpleLogCommonLoggerData *data = ((PurpleLog *)l->data)->logger_data;
        if (data != NULL && data->path != NULL && g_str_has_suffix(data->path, ".html")) {
            g_ptr_array_add(reading->paths, g_strdup(data->path));
        }
    }
    g_list_foreach(logs, (GFunc)purple_log_free, NULL);
    g_list_free(logs);
    g_ptr_array_sort(reading->paths, by_path);
    // the newest log first
    reading->next = reading->paths->len;
    reading->html = g_string_new(NULL);
    reading->image_ids = g_array_new(FALSE, FALSE, sizeof(int));
    window->reading[tab] = reading;
    show_reading(reading);
    // after the tab is drawn, which is done before idle callbacks of this priority
    reading->source = g_idle_add(read_info_logs, reading);
}

static void info_tab_switched(GtkNotebook *notebook, gpointer page, guint page_num, gpointer data) {
    fill_info_tab(data, (int)page_num);
}

static void info_window_destroyed(GtkWidget *widget, gpointer data) {
    info_window *window = data;
    if (info_windows != NULL) {
        g_hash_table_remove(info_windows, window->key);
    }
    for (int tab = 0; tab < INFO_TABS; tab++) {
        if (window->reading[tab] != NULL) {
            free_reading(window->reading[tab]);
        }
    }
    g_free(window->key);
    g_free(window->name);
    g_free(window);
}

// the picture of a person or group, as the buddy list has it, or NULL
static GdkPixbuf *info_icon(PurpleAccount *account, const char *name, gboolean is_chat) {
    char *path = NULL;
    if (is_chat) {
        PurpleChat *chat = purple_blist_find_chat(account, name);
        PurpleStoredImage *image = chat != NULL ? purple_buddy_icons_node_find_custom_icon((PurpleBlistNode *)chat) : NULL;
        if (image != NULL) {
            if (purple_imgstore_get_filename(image) != NULL) {
                path = g_build_filename(purple_buddy_icons_get_cache_dir(), purple_imgstore_get_filename(image), NULL);
            }
            purple_imgstore_unref(image);
        }
    } else {
        PurpleBuddyIcon *icon = purple_buddy_icons_find(account, name);
        if (icon != NULL) {
            path = purple_buddy_icon_get_full_path(icon);
            purple_buddy_icon_unref(icon);
        }
    }
    GdkPixbuf *pixbuf = path != NULL ? p_gdk_pixbuf_new_from_file(path, NULL) : NULL;
    g_free(path);
    return pixbuf;
}

// opened, or brought up, at the tab given
static gboolean open_info_window(PurpleAccount *account, const char *name, gboolean is_chat, const char *title, int tab) {
    if (!info_windows_available || account == NULL || name == NULL) {
        return FALSE;
    }
    if (info_windows == NULL) {
        info_windows = g_hash_table_new(g_str_hash, g_str_equal);
    }
    char *key = g_strdup_printf("%s\t%s", purple_account_get_username(account), name);
    info_window *open = g_hash_table_lookup(info_windows, key);
    if (open != NULL) {
        p_gtk_notebook_set_current_page((GtkNotebook *)open->notebook, tab);
        p_gtk_window_present((GtkWindow *)open->window);
        g_free(key);
        return TRUE;
    }
    info_window *window = g_new0(info_window, 1);
    window->key = key;
    window->account = account;
    window->name = g_strdup(name);
    window->type = is_chat ? PURPLE_LOG_CHAT : PURPLE_LOG_IM;
    window->window = p_gtk_window_new(GTK_WINDOW_TOPLEVEL);
    p_gtk_window_set_title((GtkWindow *)window->window, title != NULL ? title : name);
    p_gtk_window_set_default_size((GtkWindow *)window->window, 600, 600);
    GdkPixbuf *icon = info_icon(account, name, is_chat);
    if (icon != NULL) {
        p_gtk_window_set_icon((GtkWindow *)window->window, icon);
        g_object_unref(icon);
    }
    GtkWidget *notebook = p_gtk_notebook_new();
    window->notebook = notebook;
    for (int tab = 0; tab < INFO_TABS; tab++) {
        GtkWidget *text = NULL, *toolbar = NULL, *scrolled = NULL;
        GtkWidget *page = p_pidgin_create_imhtml(FALSE, &text, &toolbar, &scrolled);
        // Pidgin's helper leaves pictures out, which the tabs have
        p_gtk_imhtml_set_format_functions((GtkIMHtml *)text, GTK_IMHTML_ALL);
        p_gtk_notebook_append_page((GtkNotebook *)notebook, page, p_gtk_label_new(info_tab_titles[tab]));
        window->texts[tab] = text;
    }
    p_gtk_container_add((GtkContainer *)window->window, notebook);
    g_hash_table_insert(info_windows, window->key, window);
    g_signal_connect(window->window, "destroy", G_CALLBACK(info_window_destroyed), window);
    p_gtk_widget_show_all(window->window);
    g_signal_connect(notebook, "switch-page", G_CALLBACK(info_tab_switched), window);
    if (tab == 0) {
        fill_info_tab(window, 0);
    } else {
        // filled as it is switched to
        p_gtk_notebook_set_current_page((GtkNotebook *)notebook, tab);
    }
    return TRUE;
}

// a name as the buddy list has it
static char *info_title(PurpleAccount *account, const char *name, gboolean is_chat) {
    if (is_chat) {
        PurpleChat *chat = purple_blist_find_chat(account, name);
        return g_strdup(chat != NULL ? purple_chat_get_name(chat) : name);
    }
    PurpleBuddy *buddy = purple_find_buddy(account, name);
    return g_strdup(buddy != NULL ? purple_buddy_get_contact_alias(buddy) : name);
}

gboolean gowhatsapp_pidgin_open_info(PurpleAccount *account, const char *name) {
    gboolean is_chat = g_str_has_suffix(name, "@g.us");
    char *title = info_title(account, name, is_chat);
    gboolean opened = open_info_window(account, name, is_chat, title, INFO_ABOUT);
    g_free(title);
    return opened;
}

gboolean gowhatsapp_pidgin_info_answer(PurpleAccount *account, const char *name, const char *html) {
    char *key = g_strdup_printf("%s\t%s", purple_account_get_username(account), name);
    info_window *window = info_windows != NULL ? g_hash_table_lookup(info_windows, key) : NULL;
    g_free(key);
    if (window == NULL || !window->filled[INFO_ABOUT]) {
        // asked for by a window closed since: not shown in another
        return info_windows_available;
    }
    GtkIMHtml *imhtml = (GtkIMHtml *)window->texts[INFO_ABOUT];
    p_gtk_imhtml_delete(imhtml, NULL, NULL);
    p_gtk_imhtml_append_text_with_images(imhtml, html, GTK_IMHTML_NO_SCROLL, NULL);
    return TRUE;
}

static void blist_media_chosen(PurpleBlistNode *node, gpointer data) {
    if (PURPLE_BLIST_NODE_IS_BUDDY(node)) {
        PurpleBuddy *buddy = PURPLE_BUDDY(node);
        open_info_window(purple_buddy_get_account(buddy), purple_buddy_get_name(buddy), FALSE, purple_buddy_get_contact_alias(buddy), INFO_MEDIA);
    } else if (PURPLE_BLIST_NODE_IS_CHAT(node)) {
        PurpleChat *chat = PURPLE_CHAT(node);
        open_info_window(purple_chat_get_account(chat), g_hash_table_lookup(purple_chat_get_components(chat), "name"), TRUE, purple_chat_get_name(chat), INFO_MEDIA);
    }
}

static void blist_media_menu(PurpleBlistNode *node, GList **menu, gpointer data) {
    PurpleAccount *account = NULL;
    if (PURPLE_BLIST_NODE_IS_BUDDY(node)) {
        account = purple_buddy_get_account(PURPLE_BUDDY(node));
    } else if (PURPLE_BLIST_NODE_IS_CHAT(node)) {
        account = purple_chat_get_account(PURPLE_CHAT(node));
    }
    if (account != NULL && purple_strequal(purple_account_get_protocol_id(account), GOWHATSAPP_PRPL_ID)) {
        *menu = g_list_append(*menu, purple_menu_action_new("Media, Files and Links...", PURPLE_CALLBACK(blist_media_chosen), NULL, NULL));
    }
}

static void conversation_media_chosen(PurpleConversation *conv, gpointer data) {
    open_info_window(purple_conversation_get_account(conv), purple_conversation_get_name(conv), purple_conversation_get_type(conv) == PURPLE_CONV_TYPE_CHAT, purple_conversation_get_title(conv), INFO_MEDIA);
}

static void conversation_media_menu(PurpleConversation *conv, GList **menu, gpointer data) {
    if (is_ours(conv)) {
        *menu = g_list_append(*menu, purple_menu_action_new("Media, Files and Links...", PURPLE_CALLBACK(conversation_media_chosen), NULL, NULL));
    }
}

// an account's windows closed as it is deleted, as they keep it
static void account_destroying(PurpleAccount *account, gpointer data) {
    if (info_windows == NULL) {
        return;
    }
    GList *windows = g_hash_table_get_values(info_windows);
    for (GList *w = windows; w != NULL; w = w->next) {
        info_window *window = w->data;
        if (window->account == account) {
            // its handler takes it out of the table and frees it
            p_gtk_widget_destroy(window->window);
        }
    }
    g_list_free(windows);
}

static void close_info_windows(void) {
    if (info_windows == NULL) {
        return;
    }
    GList *windows = g_hash_table_get_values(info_windows);
    for (GList *w = windows; w != NULL; w = w->next) {
        // its handler takes it out of the table and frees it
        p_gtk_widget_destroy(((info_window *)w->data)->window);
    }
    g_list_free(windows);
    g_hash_table_destroy(info_windows);
    info_windows = NULL;
}

/*
 * Pidgin quitting: the windows of information are closed while libpurple still has the pictures
 * they show, which it gives up (purple_imgstore_uninit) before it unloads plug-ins; closed only
 * then, each picture's release crashed Pidgin.
 */
/*
 * The versions of an edited message, from the log: opened by its "(edited)", in a window of their
 * own. The plug-in says which lines are of the message (find_version); message_versions.c the rest.
 */
static gboolean (*p_gtk_imhtml_class_register_protocol)(const char *name, gboolean (*activate)(GtkIMHtml *imhtml, GtkIMHtmlLink *link), gboolean (*context_menu)(GtkIMHtml *imhtml, GtkIMHtmlLink *link, GtkWidget *menu));
static const char *(*p_gtk_imhtml_link_get_url)(GtkIMHtmlLink *link);
static GHashTable *versions_windows = NULL; // of versions_window, by account, chat and message

typedef struct {
    char *key;
    GtkWidget *window;
    GtkWidget *text;
} versions_window;

typedef struct {
    char *message_marker; // <!--gowhatsapp-message ID-->
    char *edit_marker;    // <!--gowhatsapp-edit ID-->
    gboolean pictured;    // the message, as sent, shows pictures: its edits are of their caption
} versions_of;

static VersionPart find_version(const LoggedLine *line, gpointer data) {
    versions_of *of = data;
    VersionPart part = {VERSION_PART_NONE, 0, G_MAXSIZE};
    const char *edit = strstr(line->html, of->edit_marker);
    if (edit != NULL) {
        // "<!--gowhatsapp-text-->new text<!--gowhatsapp-edit ID-->"
        const char *text = NULL;
        for (const char *t = strstr(line->html, GOWHATSAPP_TEXT_MARKER); t != NULL && t < edit; t = strstr(t + 1, GOWHATSAPP_TEXT_MARKER)) {
            text = t;
        }
        if (text != NULL) {
            // the message is never logged again after the notice: an empty text is a caption taken out
            const char *start = text + strlen(GOWHATSAPP_TEXT_MARKER);
            part.kind = of->pictured ? VERSION_PART_CAPTION_EDIT : VERSION_PART_EDIT;
            part.start = start - line->html;
            part.end = edit - line->html;
        }
        return part;
    }
    const char *message = strstr(line->html, of->message_marker);
    if (message != NULL) {
        // the message's own text: after its header, as logged
        const char *body = strstr(line->html, LOG_HEADER_END);
        body = body != NULL && body < message ? body + strlen(LOG_HEADER_END) : line->html;
        // a reply's own text, after the quote (which links to the message quoted), from the word
        // joiner that starts it, as edits have it; not a joiner in a message's own text
        const char *joiner = strstr(body, "\xe2\x81\xa0");
        const char *quote = strstr(body, "href=\"gowhatsapp-message://");
        if (joiner != NULL && joiner < message && quote != NULL && quote < joiner) {
            body = joiner + strlen("\xe2\x81\xa0");
        }
        part.kind = VERSION_PART_MESSAGE;
        part.start = body - line->html;
        part.end = message - line->html;
        // any part of it: a picture's caption is logged apart from the picture
        const char *picture = strstr(body, "<img ");
        of->pictured = of->pictured || (picture != NULL && picture < message);
    }
    return part;
}

// The lines of the conversation's logs naming the message, oldest first, with their times and pictures
static GPtrArray *lines_of_message(PurpleAccount *account, const char *name, gboolean is_chat, const char *id) {
    GPtrArray *lines = g_ptr_array_new_with_free_func((GDestroyNotify)logged_line_free);
    GList *logs = purple_log_get_logs(is_chat ? PURPLE_LOG_CHAT : PURPLE_LOG_IM, name, account);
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
    for (guint p = 0; p < paths->len; p++) {
        const char *path = g_ptr_array_index(paths, p);
        GPtrArray *logged = read_log(path);
        char *directory = g_path_get_dirname(path);
        for (guint i = 0; logged != NULL && i < logged->len; i++) {
            const char *html = g_ptr_array_index(logged, i);
            if (strstr(html, id) == NULL) {
                continue;
            }
            LoggedLine *line = g_new0(LoggedLine, 1);
            line->when = gowhatsapp_logged_time(path, html);
            line->imageIds = g_array_new(FALSE, FALSE, sizeof(int));
            line->html = load_logged_images(html, directory, line->imageIds);
            g_ptr_array_add(lines, line);
        }
        g_free(directory);
        if (logged != NULL) {
            g_ptr_array_free(logged, TRUE);
        }
    }
    g_ptr_array_free(paths, TRUE);
    return lines;
}

static void versions_window_destroyed(GtkWidget *widget, gpointer data) {
    versions_window *window = data;
    if (versions_windows != NULL) {
        g_hash_table_remove(versions_windows, window->key);
    }
    g_free(window->key);
    g_free(window);
}

// By time, those of a time in the order logged (g_ptr_array_sort is stable)
static gint by_time(gconstpointer a, gconstpointer b) {
    time_t first = (*(LoggedLine *const *)a)->when, second = (*(LoggedLine *const *)b)->when;
    return first < second ? -1 : first > second;
}

static void open_versions_window(PurpleAccount *account, const char *name, const char *id) {
    gboolean is_chat = g_str_has_suffix(name, "@g.us");
    versions_of of = {
        g_strconcat(GOWHATSAPP_LOG_MARKER_START, id, GOWHATSAPP_LOG_MARKER_END, NULL),
        g_strconcat(GOWHATSAPP_EDIT_MARKER_START, id, GOWHATSAPP_LOG_MARKER_END, NULL),
    };
    GPtrArray *lines = lines_of_message(account, name, is_chat, id);
    // a picture accepted late is logged after its caption's edits, with the time it was sent
    g_ptr_array_sort(lines, by_time);
    GPtrArray *versions = pickMessageVersions(lines, find_version, &of);
    g_ptr_array_free(lines, TRUE);
    g_free(of.message_marker);
    g_free(of.edit_marker);
    // opened again: written anew, as the log has it now, and brought up
    if (versions_windows == NULL) {
        versions_windows = g_hash_table_new(g_str_hash, g_str_equal);
    }
    char *key = g_strdup_printf("%s\t%s\t%s", purple_account_get_username(account), name, id);
    versions_window *open = g_hash_table_lookup(versions_windows, key);
    if (open == NULL) {
        open = g_new0(versions_window, 1);
        open->key = key;
        open->window = p_gtk_window_new(GTK_WINDOW_TOPLEVEL);
        char *chat_title = info_title(account, name, is_chat);
        char *title = g_strdup_printf("Versions of a message in %s", chat_title);
        p_gtk_window_set_title((GtkWindow *)open->window, title);
        g_free(title);
        g_free(chat_title);
        p_gtk_window_set_default_size((GtkWindow *)open->window, 500, 400);
        GdkPixbuf *icon = info_icon(account, name, is_chat);
        if (icon != NULL) {
            p_gtk_window_set_icon((GtkWindow *)open->window, icon);
            g_object_unref(icon);
        }
        GtkWidget *toolbar = NULL, *scrolled = NULL;
        GtkWidget *page = p_pidgin_create_imhtml(FALSE, &open->text, &toolbar, &scrolled);
        p_gtk_imhtml_set_format_functions((GtkIMHtml *)open->text, GTK_IMHTML_ALL);
        p_gtk_container_add((GtkContainer *)open->window, page);
        g_hash_table_insert(versions_windows, open->key, open);
        g_signal_connect(open->window, "destroy", G_CALLBACK(versions_window_destroyed), open);
        p_gtk_widget_show_all(open->window);
    } else {
        g_free(key);
        p_gtk_imhtml_delete((GtkIMHtml *)open->text, NULL, NULL);
        p_gtk_window_present((GtkWindow *)open->window);
    }
    GtkWidget *text = open->text;
    // the changes marked as an edit in the conversation marks them
    char *removed_color = tint_background(text, 0xFFFF, 0, 0);
    char *added_color = tint_background(text, 0, 0xC0C0, 0);
    char *html = formatMessageVersions(versions, removed_color, added_color);
    p_gtk_imhtml_append_text_with_images((GtkIMHtml *)text, html, GTK_IMHTML_NO_SCROLL, NULL);
    // the pictures are the window's by now
    g_ptr_array_free(versions, TRUE);
    g_free(html);
    g_free(added_color);
    g_free(removed_color);
}

static gboolean versions_link_clicked(GtkIMHtml *imhtml, GtkIMHtmlLink *link) {
    const char *url = p_gtk_imhtml_link_get_url(link);
    if (url == NULL || !g_str_has_prefix(url, VERSIONS_LINK_SCHEME)) {
        return FALSE;
    }
    gchar **parts = g_strsplit(url + strlen(VERSIONS_LINK_SCHEME), "/", 3);
    if (g_strv_length(parts) == 3) {
        char *username = g_uri_unescape_string(parts[0], NULL);
        char *name = g_uri_unescape_string(parts[1], NULL);
        char *id = g_uri_unescape_string(parts[2], NULL);
        PurpleAccount *account = username != NULL ? purple_accounts_find(username, GOWHATSAPP_PRPL_ID) : NULL;
        if (account != NULL && name != NULL && id != NULL) {
            open_versions_window(account, name, id);
        }
        g_free(id);
        g_free(name);
        g_free(username);
    }
    g_strfreev(parts);
    return TRUE;
}

static void close_versions_windows(void) {
    if (versions_windows == NULL) {
        return;
    }
    GList *windows = g_hash_table_get_values(versions_windows);
    for (GList *w = windows; w != NULL; w = w->next) {
        // its handler takes it out of the table and frees it
        p_gtk_widget_destroy(((versions_window *)w->data)->window);
    }
    g_list_free(windows);
    g_hash_table_destroy(versions_windows);
    versions_windows = NULL;
}

static void core_quitting(gpointer data) {
    close_info_windows();
    close_versions_windows();
}

static gboolean connect_signals(gpointer plugin) {
    connect_source = 0;
    if (info_windows_available) {
        purple_signal_connect(purple_get_core(), "quitting", plugin, PURPLE_CALLBACK(core_quitting), NULL);
    }
    void *handle = p_pidgin_conversations_get_handle();
    purple_signal_connect(handle, "displaying-im-msg", plugin, PURPLE_CALLBACK(displaying_message), NULL);
    purple_signal_connect(handle, "displaying-chat-msg", plugin, PURPLE_CALLBACK(displaying_message), NULL);
    purple_signal_connect(handle, "displayed-im-msg", plugin, PURPLE_CALLBACK(displayed_message), NULL);
    purple_signal_connect(handle, "displayed-chat-msg", plugin, PURPLE_CALLBACK(displayed_message), NULL);
    purple_signal_connect(purple_conversations_get_handle(), "conversation-created", plugin, PURPLE_CALLBACK(conversation_created), NULL);
    if (info_windows_available) {
        purple_signal_connect(purple_blist_get_handle(), "blist-node-extended-menu", plugin, PURPLE_CALLBACK(blist_media_menu), NULL);
        // libpurple's, as it emits it (purple_conversation_get_extended_menu), not Pidgin's
        purple_signal_connect(purple_conversations_get_handle(), "conversation-extended-menu", plugin, PURPLE_CALLBACK(conversation_media_menu), NULL);
        purple_signal_connect(purple_accounts_get_handle(), "account-destroying", plugin, PURPLE_CALLBACK(account_destroying), NULL);
    }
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
    cancel_by_default = ui_available &&
        LOOK_UP(self, gtk_window_list_toplevels) &&
        LOOK_UP(self, gtk_window_get_role) &&
        LOOK_UP(self, gtk_dialog_get_action_area) &&
        LOOK_UP(self, gtk_container_get_children) &&
        LOOK_UP(self, gtk_widget_grab_default);
    info_windows_available = ui_available &&
        LOOK_UP(self, gtk_window_new) &&
        LOOK_UP(self, gtk_notebook_new) &&
        LOOK_UP(self, gtk_notebook_append_page) &&
        LOOK_UP(self, gtk_label_new) &&
        LOOK_UP(self, gtk_container_add) &&
        LOOK_UP(self, gtk_window_present) &&
        LOOK_UP(self, gtk_window_set_title) &&
        LOOK_UP(self, gtk_window_set_default_size) &&
        LOOK_UP(self, pidgin_create_imhtml) &&
        LOOK_UP(self, gtk_imhtml_set_format_functions) &&
        LOOK_UP(self, gtk_widget_destroy) &&
        LOOK_UP(self, gtk_notebook_set_current_page) &&
        LOOK_UP(self, gtk_window_set_icon) &&
        LOOK_UP(self, gdk_pixbuf_new_from_file) &&
        LOOK_UP(self, gdk_pixbuf_get_file_info) &&
        LOOK_UP(self, gdk_pixbuf_format_get_mime_types);
    versions_links = info_windows_available &&
        LOOK_UP(self, gtk_imhtml_class_register_protocol) &&
        LOOK_UP(self, gtk_imhtml_link_get_url) &&
        p_gtk_imhtml_class_register_protocol(VERSIONS_LINK_SCHEME, versions_link_clicked, NULL);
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
    if (info_windows_available) {
        close_info_windows();
        close_versions_windows();
    }
    if (versions_links) {
        p_gtk_imhtml_class_register_protocol(VERSIONS_LINK_SCHEME, NULL, NULL);
        versions_links = FALSE;
    }
    info_windows_available = FALSE;
    ui_available = FALSE;
    cancel_by_default = FALSE;
}

#else
// built without Pidgin's headers

char *gowhatsapp_mark_changes(const char *previous_html, const char *html, const char *removed_color, const char *added_color) {
    return g_strdup(html);
}

char *gowhatsapp_versions_note(PurpleAccount *account, const char *chat, const char *id) {
    return NULL;
}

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

void gowhatsapp_pidgin_blank_message(PurpleConversation *conv, const char *id) {
}

gboolean gowhatsapp_pidgin_open_info(PurpleAccount *account, const char *name) {
    return FALSE;
}

gboolean gowhatsapp_pidgin_info_answer(PurpleAccount *account, const char *name, const char *html) {
    return FALSE;
}

#endif
