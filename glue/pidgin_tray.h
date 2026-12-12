#pragma once

#include <purple.h>

/*
 * A group's new messages alert Pidgin's tray icon, as a buddy's do, and a click on the icon opens
 * the group's tab: Pidgin itself counts a chat's messages there only when they name the user.
 * Muted on the phone too, as Pidgin beeps for it anyway. Looked up at run time, as pidgin_edit.h
 * says; without Pidgin, nothing is done.
 */
void gowhatsapp_pidgin_tray_init(PurplePlugin *plugin);
void gowhatsapp_pidgin_tray_uninit(void);
