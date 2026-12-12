#pragma once

#include <purple.h>

/*
 * The menu of a conversation's tab, in Pidgin's conversation window, gets every item of the
 * conversation's own menu: the one the protocol gives its buddy or chat (blist_node_menu), and the
 * items plug-ins add to it (blist-node-extended-menu), as the buddy list and Conversation > More
 * show it. Looked up at run time, as pidgin_edit.h says; without
 * Pidgin, nothing is done.
 */
void gowhatsapp_pidgin_tab_menu_init(PurplePlugin *plugin);
void gowhatsapp_pidgin_tab_menu_uninit(void);
