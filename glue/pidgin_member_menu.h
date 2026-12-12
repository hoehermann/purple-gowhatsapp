#pragma once

#include <purple.h>

/*
 * The menu of a group's member, in Pidgin's list of the group's members, gets "Mute", a submenu
 * of four switches (as member_mute.h says): the member muted, or the member's mentions, everywhere
 * (for a buddy only) or in this group. Looked up at run time, as pidgin_edit.h says; without
 * Pidgin, nothing is done.
 */
void gowhatsapp_pidgin_member_menu_init(PurplePlugin *plugin);
void gowhatsapp_pidgin_member_menu_uninit(void);
