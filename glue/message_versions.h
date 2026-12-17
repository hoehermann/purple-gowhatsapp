#ifndef GOWHATSAPP_MESSAGE_VERSIONS_H
#define GOWHATSAPP_MESSAGE_VERSIONS_H

/*
 * The versions of an edited message, as the log keeps them. Of nothing but the log's lines and
 * what the plug-in says of them: which lines are of the message, and where in them its text is.
 * Named and shaped as tdlib-purple has them (message-versions.h), for a library of both.
 */

#include <glib.h>
#include <time.h>

// A line of a log, as read
typedef struct {
    time_t when;
    char *html;
    GArray *imageIds; // of int: pictures of the image store it shows, to unreference once shown
} LoggedLine;

// A version of a message, as logged
typedef struct {
    time_t when;
    char *html;
    GArray *imageIds; // of int: pictures of the image store it shows, to unreference once shown
    gboolean edit; // rather than the message as it was sent
} MessageVersion;

// What a logged line is of the message, and where in it that is
typedef enum {
    VERSION_PART_NONE,         // nothing
    VERSION_PART_MESSAGE,      // the message itself, logged as sent, or again after an edit's notice
    VERSION_PART_EDIT,         // an edit's notice, giving the new version
    VERSION_PART_EDIT_FOLLOWS, // an edit's notice, the message following it, logged again as edited
    VERSION_PART_CAPTION_EDIT, // an edit's notice, giving a picture's new caption (empty: taken out)
} VersionPartKind;

typedef struct {
    VersionPartKind kind;
    gsize start;
    gsize end; // G_MAXSIZE: to the line's end
} VersionPart;

typedef VersionPart (*VersionFinder)(const LoggedLine *line, gpointer data);

// A line, its pictures not unreferenced (pickMessageVersions has done so, or taken them)
void logged_line_free(LoggedLine *line);

// A version, its pictures unreferenced: once shown
void message_version_free(MessageVersion *version);

/*
 * The versions, oldest first, of the lines (of LoggedLine, oldest first), as a GPtrArray freeing
 * them; the pictures of other lines unreferenced. The parts of the message as sent, logged one
 * after another (a picture, its link, its caption), are one version. One that repeats the version
 * before it is left out. A new caption goes under the pictures of the version before it, as the
 * log has the caption only.
 */
GPtrArray *pickMessageVersions(GPtrArray *lines, VersionFinder find, gpointer data);

/*
 * The versions as one page: each under its time, its changes from the one before marked, as an
 * edit shown in place marks them; and, where the first one logged is an edit, that those before
 * it are not known
 */
char *formatMessageVersions(GPtrArray *versions, const char *removedColor, const char *addedColor);

#endif
