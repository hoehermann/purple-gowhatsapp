#pragma once

#include <purple.h>

/*
 * Links to a message, as a received reply's quote has: gowhatsapp-message://ACCOUNT/CHAT/ID,
 * each part URI-escaped. A click scrolls the conversation's tab to the message, where shown.
 * Only in Pidgin, whose functions are looked up at run time; elsewhere quotes go without links.
 */

#define GOWHATSAPP_JUMP_LINK_SCHEME "gowhatsapp-message://"

void gowhatsapp_pidgin_jump_init(void);
void gowhatsapp_pidgin_jump_uninit(void);

// Whether links to messages work here
int gowhatsapp_pidgin_jump_links(void);
