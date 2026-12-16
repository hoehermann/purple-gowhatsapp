#include "message_versions.h"
#include "gowhatsapp.h"
#include "pidgin_edit.h"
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

GPtrArray *pickMessageVersions(GPtrArray *lines, VersionFinder find, gpointer data) {
    GPtrArray *versions = g_ptr_array_new_with_free_func((GDestroyNotify)message_version_free);
    gboolean editFollows = FALSE;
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
        MessageVersion *version = g_new0(MessageVersion, 1);
        version->when = line->when;
        version->html = g_strndup(line->html + part.start, end > part.start ? end - part.start : 0);
        version->imageIds = line->imageIds;
        line->imageIds = NULL;
        version->edit = part.kind == VERSION_PART_EDIT || editFollows || versions->len > 0;
        editFollows = FALSE;
        // as a message logged again with only its reactions changed
        MessageVersion *last = versions->len > 0 ? g_ptr_array_index(versions, versions->len - 1) : NULL;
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
        struct tm when;
        localtime_r(&version->when, &when);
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
