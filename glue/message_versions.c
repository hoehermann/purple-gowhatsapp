#include "message_versions.h"
#include "gowhatsapp.h"
#include "pidgin_edit.h"
#include <stdlib.h>
#include <string.h>

static void unreference_images(GArray *imageIds) {
    for (guint i = 0; imageIds != NULL && i < imageIds->len; i++) {
        purple_imgstore_unref_by_id(g_array_index(imageIds, int, i));
    }
}

void logged_line_free(LoggedLine *line) {
    if (line == NULL) {
        return;
    }
    g_free(line->html);
    if (line->imageIds != NULL) {
        g_array_free(line->imageIds, TRUE);
    }
    g_free(line);
}

void message_version_free(MessageVersion *version) {
    if (version == NULL) {
        return;
    }
    unreference_images(version->imageIds);
    if (version->imageIds != NULL) {
        g_array_free(version->imageIds, TRUE);
    }
    g_free(version->html);
    g_free(version);
}

// The pictures of a version's HTML, as the image store has them ("<img id=...>"), each referenced again for another
static char *pictures_of(const MessageVersion *version, GArray *imageIds) {
    GString *pictures = g_string_new(NULL);
    for (const char *img = strstr(version->html, "<img id=\""); img != NULL; img = strstr(img + 1, "<img id=\"")) {
        const char *end = strchr(img, '>');
        if (end == NULL) {
            break;
        }
        int id = atoi(img + strlen("<img id=\""));
        if (id > 0) {
            purple_imgstore_ref_by_id(id);
            g_array_append_val(imageIds, id);
        }
        g_string_append_len(pictures, img, end + 1 - img);
    }
    return g_string_free(pictures, FALSE);
}

GPtrArray *pickMessageVersions(GPtrArray *lines, VersionFinder find, gpointer data) {
    GPtrArray *versions = g_ptr_array_new_with_free_func((GDestroyNotify)message_version_free);
    gboolean editFollows = FALSE;
    gboolean sending = FALSE; // the last version is the message as sent, which may be logged in parts
    for (guint i = 0; i < lines->len; i++) {
        LoggedLine *line = g_ptr_array_index(lines, i);
        VersionPart part = find(line, data);
        gsize length = strlen(line->html);
        if (part.kind == VERSION_PART_EDIT_FOLLOWS) {
            editFollows = TRUE;
            unreference_images(line->imageIds);
            continue;
        }
        if (part.kind == VERSION_PART_NONE || part.start > length) {
            unreference_images(line->imageIds);
            continue;
        }
        gsize end = part.end > length ? length : part.end;
        MessageVersion *last = versions->len > 0 ? g_ptr_array_index(versions, versions->len - 1) : NULL;
        if (part.kind == VERSION_PART_MESSAGE && sending && last != NULL && !editFollows) {
            // the next part of the message as sent (a picture, its link and its caption are logged apart): one version
            char *part_html = g_strndup(line->html + part.start, end > part.start ? end - part.start : 0);
            char *joined = g_strdup_printf("%s<br>%s", last->html, part_html);
            g_free(part_html);
            g_free(last->html);
            last->html = joined;
            if (line->imageIds != NULL) {
                g_array_append_vals(last->imageIds, line->imageIds->data, line->imageIds->len);
            }
            continue;
        }
        sending = part.kind == VERSION_PART_MESSAGE && last == NULL;
        MessageVersion *version = g_new0(MessageVersion, 1);
        version->when = line->when;
        version->html = g_strndup(line->html + part.start, end > part.start ? end - part.start : 0);
        // as a picture may go on a line of its own after the sender's name, which the window has not
        gsize breaks = 0;
        for (;;) {
            if (version->html[breaks] == '\n') {
                breaks++;
            } else if (g_ascii_strncasecmp(version->html + breaks, "<br>", 4) == 0) {
                breaks += 4;
            } else if (g_ascii_strncasecmp(version->html + breaks, "<br/>", 5) == 0) {
                breaks += 5;
            } else {
                break;
            }
        }
        memmove(version->html, version->html + breaks, strlen(version->html + breaks) + 1);
        version->imageIds = line->imageIds;
        line->imageIds = NULL;
        version->edit = part.kind == VERSION_PART_EDIT || part.kind == VERSION_PART_CAPTION_EDIT || editFollows || versions->len > 0;
        editFollows = FALSE;
        if (part.kind == VERSION_PART_CAPTION_EDIT && last != NULL) {
            // the pictures as before, the new caption (if any) under them
            char *pictures = pictures_of(last, version->imageIds);
            char *captioned = g_strdup_printf("%s%s%s", pictures, pictures[0] != '\0' && version->html[0] != '\0' ? "<br>" : "", version->html);
            g_free(version->html);
            version->html = captioned;
            g_free(pictures);
        }
        // as a message logged again with only its reactions changed
        if (last != NULL && purple_strequal(last->html, version->html)) {
            message_version_free(version);
            continue;
        }
        g_ptr_array_add(versions, version);
    }
    return versions;
}

char *formatMessageVersions(GPtrArray *versions, const char *removedColor, const char *addedColor) {
    GString *html = g_string_new(NULL);
    MessageVersion *first = versions->len > 0 ? g_ptr_array_index(versions, 0) : NULL;
    if (first == NULL || first->edit) {
        g_string_append(html, "<i>Earlier versions are not in the log.</i><br><br>");
    }
    for (guint i = 0; i < versions->len; i++) {
        MessageVersion *version = g_ptr_array_index(versions, i);
        // copied, as localtime_r is not to be had everywhere (MinGW declares it only on demand)
        struct tm when = *localtime(&version->when);
        g_string_append_printf(html, "<font size=\"2\">(%s)</font> <b>%s</b><br>", purple_date_format_long(&when), version->edit ? "Edited" : "Sent");
        if (i == 0) {
            g_string_append(html, version->html);
        } else {
            MessageVersion *previous = g_ptr_array_index(versions, i - 1);
            char *marked = gowhatsapp_mark_changes(previous->html, version->html, removedColor, addedColor);
            g_string_append(html, marked);
            g_free(marked);
        }
        g_string_append(html, "<br><br>");
    }
    return g_string_free(html, FALSE);
}
