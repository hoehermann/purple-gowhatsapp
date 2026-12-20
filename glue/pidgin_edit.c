#include "pidgin_edit.h"
#include "gowhatsapp.h"
#include "libwhatsmeow.h"

#ifdef GOWHATSAPP_PIDGIN_UI
#include <gmodule.h>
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
static void (*p_gtk_widget_set_sensitive)(GtkWidget *widget, gboolean sensitive);
static gint (*p_gtk_text_buffer_get_char_count)(GtkTextBuffer *buffer);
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
#define MARK_BODY "gowhatsapp-body-"
#define MARK_END "gowhatsapp-end-"
// put before a message's text as it is written, to find where it starts; gone once found, a word joiner, which shows as nothing, should it stay
#define BODY_MARKER "\xe2\x81\xa0"
// with each edited message's buffer: its latest text, as HTML, against which the next edit is compared
#define EDITED_KEY "gowhatsapp-edited-"
// with the input field, while a message is edited in it
#define ENTRY_EDIT_KEY "gowhatsapp-entry-edit"
#define ENTRY_EXPIRATION_KEY "gowhatsapp-entry-expiration"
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
static gboolean displaying_message(PurpleAccount *account, const char *who, char **message, PurpleConversation *conv, PurpleMessageFlags flags) {
    if (!is_ours(conv)) {
        return FALSE;
    }
    if (writing_log_only) {
        // in the log by now
        return TRUE;
    }
    GtkIMHtml *imhtml = writing_id != NULL ? get_imhtml(conv) : NULL;
    if (imhtml != NULL) {
        GtkTextIter end;
        p_gtk_text_buffer_get_end_iter(imhtml->text_buffer, &end);
        set_mark(imhtml->text_buffer, MARK_START, writing_id, &end);
        char *marked = g_strconcat(BODY_MARKER, *message, NULL);
        g_free(*message);
        *message = marked;
    }
    return FALSE;
}

// Emitted by Pidgin once it has written into a conversation
static void displayed_message(PurpleAccount *account, const char *who, char *message, PurpleConversation *conv, PurpleMessageFlags flags) {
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
            if (name != NULL && g_str_has_prefix(name, MARK_START)) {
                const char *id = name + strlen(MARK_START);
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
 * A message sent to disappear: how long it is to stay, in seconds, is kept on the input field
 * while Pidgin sends what the field holds, as its own "Send" does, and taken by the sending.
 */
static void send_expiring(GtkWidget *item, gpointer data) {
    PurpleConversation *conv = data;
    if (g_list_find(purple_get_conversations(), conv) == NULL || get_imhtml(conv) == NULL) {
        return;
    }
    GtkWidget *entry = PIDGIN_CONVERSATION(conv)->entry;
    guint seconds = GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(item), ENTRY_EXPIRATION_KEY));
    g_object_set_data(G_OBJECT(entry), ENTRY_EXPIRATION_KEY, GUINT_TO_POINTER(seconds));
    g_signal_emit_by_name(entry, "message_send");
    // left by a field with nothing to send
    g_object_set_data(G_OBJECT(entry), ENTRY_EXPIRATION_KEY, NULL);
}

guint gowhatsapp_pidgin_take_expiration(PurpleConversation *conv) {
    if (!ui_available || conv == NULL || get_imhtml(conv) == NULL) {
        return 0;
    }
    GtkWidget *entry = PIDGIN_CONVERSATION(conv)->entry;
    guint seconds = GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(entry), ENTRY_EXPIRATION_KEY));
    g_object_set_data(G_OBJECT(entry), ENTRY_EXPIRATION_KEY, NULL);
    return seconds;
}

/*
 * The input field's menu gets "Send to Disappear", with the durations WhatsApp offers for its
 * disappearing messages. Not while a message is edited there: an edit keeps the message's own.
 */
static void add_expiring_send(PurpleConversation *conv, GtkWidget *entry, GtkWidget *menu) {
    static const struct {
        const char *label;
        guint seconds;
    } durations[] = {
        {"In _24 Hours", 24 * 60 * 60},
        {"In _7 Days", 7 * 24 * 60 * 60},
        {"In _90 Days", 90 * 24 * 60 * 60},
    };
    if (g_object_get_data(G_OBJECT(entry), ENTRY_EDIT_KEY) != NULL) {
        return;
    }
    GtkWidget *submenu = p_gtk_menu_new();
    for (size_t i = 0; i < G_N_ELEMENTS(durations); i++) {
        GtkWidget *item = p_gtk_menu_item_new_with_mnemonic(durations[i].label);
        g_object_set_data(G_OBJECT(item), ENTRY_EXPIRATION_KEY, GUINT_TO_POINTER(durations[i].seconds));
        g_signal_connect(item, "activate", G_CALLBACK(send_expiring), conv);
        p_gtk_menu_shell_append((GtkMenuShell *)(submenu), item);
    }
    GtkWidget *item = p_gtk_menu_item_new_with_mnemonic("Send to _Disappear");
    p_gtk_menu_item_set_submenu((GtkMenuItem *)(item), submenu);
    p_gtk_widget_set_sensitive(item, p_gtk_text_buffer_get_char_count(PIDGIN_CONVERSATION(conv)->entry_buffer) > 0);
    p_gtk_menu_shell_append((GtkMenuShell *)(menu), p_gtk_separator_menu_item_new());
    p_gtk_menu_shell_append((GtkMenuShell *)(menu), item);
    p_gtk_widget_show_all(menu);
}

/*
 * The menu of a conversation's text, as Pidgin opens it with the right button, gets "Edit
 * Message" on a message of ours that can still be edited; that of its input field gets "Send to
 * Disappear".
 */
static gboolean populating_popup(GSignalInvocationHint *hint, guint count, const GValue *params, gpointer data) {
    GtkWidget *view = count > 1 ? g_value_get_object(&params[0]) : NULL;
    GtkWidget *menu = view != NULL ? g_value_get_object(&params[1]) : NULL;
    PurpleConversation *conv = NULL;
    gboolean in_entry = FALSE;
    for (GList *c = purple_get_conversations(); view != NULL && c != NULL && conv == NULL; c = c->next) {
        GtkIMHtml *imhtml = get_imhtml(c->data);
        if (imhtml != NULL && (GtkWidget *)(imhtml) == view) {
            conv = c->data;
        } else if (imhtml != NULL && PIDGIN_CONVERSATION((PurpleConversation *)(c->data))->entry == view) {
            conv = c->data;
            in_entry = TRUE;
        }
    }
    if (conv == NULL || menu == NULL || chat_of(conv) == NULL) {
        return TRUE;
    }
    if (in_entry) {
        add_expiring_send(conv, view, menu);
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

// Pidgin registers its conversation window's signals after protocol plug-ins are loaded
static gboolean connect_signals(gpointer plugin) {
    connect_source = 0;
    void *handle = p_pidgin_conversations_get_handle();
    purple_signal_connect(handle, "displaying-im-msg", plugin, PURPLE_CALLBACK(displaying_message), NULL);
    purple_signal_connect(handle, "displaying-chat-msg", plugin, PURPLE_CALLBACK(displaying_message), NULL);
    purple_signal_connect(handle, "displayed-im-msg", plugin, PURPLE_CALLBACK(displayed_message), NULL);
    purple_signal_connect(handle, "displayed-chat-msg", plugin, PURPLE_CALLBACK(displayed_message), NULL);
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
        LOOK_UP(self, gtk_menu_new) &&
        LOOK_UP(self, gtk_menu_item_set_submenu) &&
        LOOK_UP(self, gtk_widget_set_sensitive) &&
        LOOK_UP(self, gtk_text_buffer_get_char_count) &&
        LOOK_UP(self, gtk_imhtml_delete) &&
        LOOK_UP(self, gtk_imhtml_insert_html_at_iter) &&
        LOOK_UP(self, gtk_imhtml_append_text_with_images) &&
        LOOK_UP(self, gtk_imhtml_get_markup);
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

guint gowhatsapp_pidgin_take_expiration(PurpleConversation *conv) {
    return 0;
}

#endif
