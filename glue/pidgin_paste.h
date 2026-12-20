#pragma once

#include <purple.h>

/*
 * Files and pictures pasted or dropped into a conversation's input field in Pidgin go there as
 * placeholders, [Image#1] or [report.pdf#2], which send them with the message (attachments.go).
 * Pidgin's and GTK's functions are looked up at run time, not linked against; without Pidgin,
 * ?paste does the same from the clipboard.
 */
void gowhatsapp_pidgin_paste_init(PurplePlugin *plugin);
void gowhatsapp_pidgin_paste_uninit(void);
