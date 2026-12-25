# Testing in the GUI

What Pidgin's conversation window does with a message cannot be seen from the code alone:
whether a picture is written over its stand-in, a click on it is taken, a link opens its file, or
the log keeps the right picture. This list is what a person checks in a real Pidgin, against a
real account, after changing the parts each test names.

Each test says what to do, what should be seen, and where the debug log can confirm it. The
"Since" line names the change the test was written for: a test is added whenever a failure is
found that only the GUI showed.

## Setting up

* Pidgin with the plugin installed, started with its debug output kept, in a file only you can
  read, in a directory only you can write to, such as your home:
  `cd; rm -f pidgin.log; (umask 077; pidgin -d > pidgin.log 2>&1)`, the file removed first, as
  one already there keeps its permissions. The log holds messages, names and phone numbers: take
  out what is private before showing any of it to others.
* A group of your own to test in, with no other members or only ones who know it is for testing.
  Do not test in others' groups.
* WhatsApp on the phone, on the same account: media sent from it to the test group reach Pidgin
  as received ones. Pidgin does not get back what it sends itself, so the media to test with are
  sent, or forwarded, from the phone.

## Driving Pidgin with synthetic input

The tests can be done by a script or an agent, with input made up by a tool, on the tester's
own display. Such input is not a hand on the mouse, and whatever tool is used, look out for:

* A click that lets the button go at once, before the menu it opens is up. GTK's menu then
  still takes the right button for the one that picks, from the menu and its submenus, and a
  left click in a submenu closes it with nothing picked: pick with the right button too.
* A screenshot that grabs the pointer or the display, which closes any open menu.
* Input going to whatever is under the pointer and has the focus: the tester should not be
  using the display meanwhile.
* A window found by its title may not be the one meant: check its title again before sending it
  a key or a click, and capture single windows, never the whole screen, which shows whatever
  else is open.

With X11's `xdotool`, for example, `click 3` is such a click; `xwd -id <window>` captures one
window without a grab, where ImageMagick's `import` grabs; and `xdotool search --onlyvisible --pid`
finds a menu, as one of Pidgin's windows.


## Messages from a second account

Some tests need messages from another member of the test group, sent and edited at will: a second
WhatsApp account, in a libpurple client of its own (on another machine, or as another user), with
this plug-in, in the test group. `?edit` and `?react` typed there do what the tests ask of the
other member, and a tool such as `purplepost`, handing messages to that client's running instance
over D-Bus, can send them from a script. A second client signed in to the same account at once
disconnects the first: hand messages to the running one.

## Edits

### E1. An edit received

From the phone or the second account, send the test group a message of a few words, then edit
it: change a word, and add one (`?edit <a word of it> <the new text>` from the second account).

* The message's text is written anew where it stands, its header (time, sender) kept: the words
  added on a green background, those taken out put back on a red one, and "(edited)" after it.
* A line follows at the end of the conversation: "<sender> edited the message from <time>", the
  time the message was sent, not that of the edit. It is not logged.
* The log has the message as it was, and after it "<sender> edited the message from <time>:
  <the new text>".
* Edited again, the next change is marked against the text as last edited.

Since: an edit was shown as a message of its own, "[EDIT] <the new text>"; and the line said the
time of the edit, as the second call of `localtime()` overwrote the first one's result.

### E2. A caption edited

From the phone, send the test group a photo with a caption, then edit the caption.

* The caption is replaced, marked as in E1; the photo stays.

### E3. Editing a message of ours

Send the test group a message from Pidgin; right-click its text.

* The menu has "Edit Message", after Pidgin's own items. One of someone else's, or of ours sent
  more than 20 minutes ago, has none.

Pick it, change the text in the input field, and send it.

* While editing, the input field is tinted, holding the message's text, and a grey line at the
  end of the conversation says how to send the edit or leave it.
* Sent, the message is written anew where it stands, as in E1, with nothing sent as a new
  message; the phone and the second account show the edit.

### E4. Giving up an edit

Type a message without sending it; start editing one of ours from its menu, and press Escape. Do
it again, and send the edit this time.

* Escape leaves the message as it was; either way, the text typed before comes back into the
  input field, and the grey line goes.

### E5. Edits elsewhere

In Finch, or another front-end without Pidgin's window, edit a message of ours with
`?edit <a word of it> <the new text>`, and have the second account edit one of its own.

* Each edit is a line with the new text, "<sender> edited the message from <time>: ...", shown
  and logged; the phone shows ours edited.

## Reactions

### R1. A reaction received

Have the second account react to a message in the test group (`?react <a word of it> 👍`), then
another member, or the phone, give the same reaction.

* A line under the message lists the reaction, with its count once more than one gave it; the
  line is not in the log. The notice "reacted with 👍 to message ..." is shown and logged, as
  before.
* Taken back (`?react <a word of it>`), the reaction goes from the line, or the line with it.

### R2. Reacting from a message's menu

Right-click a message, and pick a reaction from "React". Pick another one; then "Take Back
Reaction".

* The reaction is under the message, in bold as ours, in Pidgin and on the phone; the second
  replaces the first, as WhatsApp has one reaction per member; taking it back removes it.
* "React" marks ours with a tick; "Take Back Reaction" is there only while we gave one.
* Log: `Reaction <emoji> to message <id> picked`.

Then pick "Other Emoji…" under "React". With CLDR's annotations installed (textproc/CLDR), or
else Unicode's emoji-test.txt (misc/unicode-emoji), a window lists the emoji by name, in the
desktop's language and English.

* Each row is an emoji and its name (in the desktop's language where CLDR has it), no keywords.
  Typing a word ("серце", "heart", "чудово") narrows the list to the emoji whose name or keywords
  have it, best first (a word of the name being it, then starting with it, then names having it,
  then keywords likewise: "heart" lists the hearts before 😉, whose keyword is "heartbreaker"),
  the first of them picked: Enter reacts with it; the row of what was typed stays in sight above. Up and Down in the field move in the
  list; a double-click reacts too.
* Pointed at, a row's tooltip shows its emoji big (72 points), with its name.
* The window can be made narrower than its longest name: names and the question above wrap to
  it (a horizontal scroll bar may show for a moment as it is being sized), and widened again,
  they unwrap.
* The first row says «what was typed», as typed: picked (Up to it, or with no emoji found), or with
  "As Typed" (or Ctrl+Enter in the field) whatever is picked, the text itself is the reaction, as WhatsApp takes any: 🎉 pasted, a flag, one with a skin tone, a
  letter, a word, words with spaces. Too long (over 64 bytes), a grey line says so.
* The reaction is given as ours, as the six are, on the phone too; "React" now lists it after the
  six, ticked, and "Other Emoji…" opens with it in the field, selected, to change. Cancelling sends
  nothing.
* Without either file, or Pidgin's window, a field asks for it, as before, taking any text too.
* Each source alone: start Pidgin with `XDG_DATA_DIRS` naming a copy of the data directory (say
  `/usr/local/share`) made of symbolic links to all but its `unicode`, in which only `cldr`, or
  only `emoji`, or nothing is linked. With CLDR alone, the names are in the desktop's language,
  in CLDR's order (skin tones first); with emoji-test.txt alone, in English, in Unicode's groups;
  with neither, the field. With both, every emoji has its CLDR name, none listed twice (CLDR
  names "❣" what emoji-test.txt has as "❣️"), in Unicode's groups.
* Typing keeps up: the list, at most 600 rows (a last one says how many more there are), is
  filled anew at each change.
* `?react <a word of the message> <any text>` reacts with the rest of the line, spaces and all.
* Log: `Reaction <emoji> to message <id> typed`.

Since: only the six could be picked, where the phone app takes any emoji; then any emoji typed, but no letters, which WhatsApp takes too.

### R3. Clicking a reaction

Click a reaction someone else gave, on the line under a message; then click it again.

* The first click gives it as ours too, in bold, its count one more; the second takes it back.
* Log: `Reaction <emoji> to message <id> clicked: giving it`, then `taking it back`.

### R4. Who reacted

Point at a reaction under a group's message.

* The tooltip lists who gave it: their names, and "you" for ours.

### R5. Reactions and edits

React to a message, then have it edited (as in E1).

* The edit is written over the text; the line of reactions stays under it.

### R6. Reactions across a restart

React to a message (as in R2), have the other account react to it too, and restart Pidgin.

* The reactions, all those ever heard, are kept in the plug-in's database (`whatsmeow.db` in
  purple's directory, or the PostgreSQL one `database-address` names), table
  `gowhatsapp_reactions`, each as it comes: `sqlite3 ~/.purple/whatsmeow.db "SELECT * FROM
  gowhatsapp_reactions"` shows it at once. Read back as the account comes on: log `Loaded the
  reactions to <n> messages.` Killed with `kill -9` right after a reaction, Pidgin still has it.
* A file `<account>-reactions.json` an earlier version wrote is read in once, then renamed
  `.imported`: log `Read the reactions to <n> messages from ...`.
* A reaction coming after the restart joins those before: the line shows them all, counts
  included, and ours stays bold, not taken for a new one.
* (With the branch "history", which fills a conversation from its logs, its H1: the message
  written from them has its line of reactions under it as it opens. Not on this branch alone.)

Since: reactions were kept only while connected; after a restart a message's line had only those
come since.

## Deletions

### D1. A message deleted for everyone

Have the second account send the test group a message, and delete it for everyone (from the phone
of that account, or `?delete <a word of it>` from its client).

* The message is struck out where it stands; the notice "deleted message ..." follows, as before.
* With "Keep messages deleted for everyone, struck out" unticked in the account's settings, it is
  taken out of the conversation instead, with the line of its reactions, if any.
* The log has the message as it was, and the notice.

### D2. Deleting a message of ours

Send the test group a message from Pidgin, right-click it, and pick "Delete Message...".

* A dialog asks first; "Cancel" leaves it as it was.
* "Delete" takes it off every member's device; in Pidgin it is struck out (or taken out), and a
  notice says we deleted it. Log: `Deleting message <id>`.
* A message of someone else's has no "Delete Message..." in its menu.

### D3. Deleted messages as chosen for a chat

Right-click the test group in the buddy list (or its conversation's tab, or Conversation > More).

* With the account keeping deleted messages, the menu offers "Take Out Messages Deleted for
  Everyone"; picked, a message then deleted for everyone in that group (as in D2) is taken out,
  while another chat's are still struck out. The menu now offers "Strike Out Messages Deleted
  for Everyone" and "Messages Deleted for Everyone as for the Account".
* "Messages Deleted for Everyone as for the Account" brings the account's setting back, and the
  item goes from the menu.
* With the message store, a conversation filled again from the logs (closed and opened) shows its
  deleted messages as the chat has it.

Since: the choice for a chat.

## History

Before these: the conversations logged, as HTML (Preferences, Logging: "HTML", conversations
logged), as only those logs are read back; the account's "Number of messages to cache" above zero
(say 100), so that a message shown can be reacted to, edited and deleted; and the test group with
well over 100 lines logged (send or receive them, or keep its logs from earlier tests), so that H2
and H3 reach past one page and past the window: in two logs at least (a restart of Pidgin begins
another), each with a picture in it. The menus of messages need them in the cache, which a restart
empties: send one or two after the last restart, and try the menus on those.

### H1. A conversation opened

Close the test group's conversation, or restart Pidgin, and have a message come to it (or open it
from the buddy list).

* The conversation opens with its latest 50 lines from its logs, as logged, pictures and all, and
  then the message that came; the debug log says `Filled the conversation with <chat> with <n>
  lines of its log`. Nothing is logged twice: the log has the new message only.
* It opens at its end, the newest line at the bottom, not at the top of the lines written.
* A message from those lines that the plug-in wrote, with its ID in the log (a comment the
  conversation does not show), has its menu: it can be reacted to, and, if ours and recent, edited
  and deleted, as one shown since.
* A message from those lines with reactions kept by the plug-in (R6) has its line of reactions
  under it, as one shown since; going back (H2) writes those of earlier messages too.
* With Pidgin's own History plugin loaded, its lines come too: leave it off.

### H2. Going back

Scroll the test group's conversation, filled as in H1, to its top; then turn the mouse wheel up
there, until both logs' pictures have been seen.

* The next 50 older lines of its logs come above, the line read before staying where it was in
  the window; the debug log says `Filled the conversation with <chat> with <n> earlier lines of its
  log`. Again, at the top, until the logs have no more.
* Lines from more than one log, across days and restarts, come in their order, each picture with
  its own log's.

### H3. Kept to a window

With Pidgin's scrollback (`/pidgin/conversations/scrollback_lines` in `prefs.xml`) set low for the
test, say 120 lines, so that the window is 100, go back as in H2 past 100 lines. Pidgin reads that
file as it starts only, and writes it as it goes: quit Pidgin, note the value and change it, then
start Pidgin again; the same to put it back.

* The newest lines go off the end, whole messages, as earlier ones come above (debug log: `Taking
  the lines from <n> of <m> off the conversation's end`); a message coming meanwhile is logged, not
  shown.
* Scrolled to the end, the next 50 lines come from the logs, the earliest going off the top, until
  the newest, the message that came among them (`... later lines of its log, up to the newest`);
  what comes after that is shown at once again.
* Sending a message while it stops short takes the conversation to the newest, the message sent
  last, once.
* A message coming meanwhile, with another tab or window in front, marks the tab as having unseen
  messages, as one shown does; looking at the tab clears that.
* With logging turned off for the conversation (its menu Options), a message received, and logging
  turned on again, going back and sending take nothing off: that message, in no log, stays.
* A message read back is reacted to, edited and deleted from its menu as any other.

Put the scrollback back afterwards, with Pidgin not running.

## Forwarding

### F1. Forwarding within WhatsApp

Right-click a message of the test group, one with text, then a photo; pick "Forward...". In the
dialog, type part of the test group's name, and check the full label of what is left: another
chat may have the same name. Tick it; type part of the name of the buddy that is the second
account, in this WhatsApp account's buddy list (not a buddy of another account in Pidgin), tick
that too, and press OK.

* Typing narrows the list to the labels with what is typed; the one ticked first stays ticked
  while the list shows only the second. With none ticked, Enter forwards to the one picked.

Forward one more, typing a few letters that leave several in the list, then pressing Down and Up
in the field, past both ends too.

* The one picked moves down and up the list, scrolled to; the text typed and the cursor stay in
  the field, and at either end the pick stays put. Enter forwards to the one picked.

* Each arrives at both, marked "Forwarded" on the phone and in the second account; the photo as a
  photo, with its caption.
* The test group shows ours once sent, "Forwarded" over it, with any echo setting but "never":
  "internal" too, as nothing typed is echoed by libpurple.
* A message of ours forwards as well; one cached no more has no "Forward..." item.
* A message edited just now has the item too, clicked on its changed words or the others. After a
  restart, so has its line, with the edit made in it if the build keeps the messages in the
  database, else as first sent; the notice of the edit has none.
* With a community joined, look for it in the list: its own group, which takes no messages, is
  not there; its announcements group is, "— announcements" after the community's name. Chats of
  one name, as two groups called alike, are each labelled with their JIDs, not only the later.
* Under each group of this account, in grey, are its members by name, as on the phone: five at
  most, "and N more" after them, "You" last. Typing a member's name finds the groups with them.
* Each entry has its protocol's icon before it, as in the buddy list; other accounts' buddies
  and chats have the protocol and the account after their names, "(Telegram: +1...)".

Since: a community and its announcements group were both listed by the community's name, one of
them with its JID and the other without; groups called alike could be told apart only by JID.

### F2. Forwarding to another account

Forward a message with text, then a photo, to a buddy of another account (an XMPP or Telegram
one, say), and to a chat of another account that is open.

* The buddy gets "Forwarded from <sender>:" and the text, in bold over it; the photo follows as a
  file sent, where the protocol takes files from a buddy, under its own name.
* To a chat whose protocol takes files there (a Telegram group, say), the text goes, then the
  photo as a file sent to the chat (tdlib-purple sends it as a document, a link without a
  preview, unless its account option "Send a file as a picture, video or voice message when it
  is one" is on). To one of a protocol that does not, the conversation the
  message is in says the file was not forwarded there: files cannot be sent there.
* A chat of another account in the buddy list, but closed (a Telegram group, say), is offered
  too: forwarded to, it opens, and the text is sent there once it is entered. Log: `Entering
  <chat> of <account>, to forward message <id> there`, then `Forwarding message <id> to ...`.
  One that cannot be entered within a minute is told as such in the conversation the message is
  in. Another chat of that account joined by hand meanwhile gets nothing: the forward waits for
  its own chat, by name. Two forwards to one closed chat both arrive. A closed chat of IRC or
  XMPP, or one left with its window still open, says under it "Not joined: forwarding joins the
  room"; forwarded to, the room is joined, and stays so. A closed group of Telegram, WhatsApp or
  Google Chat says nothing so: entering it only opens its window.
* A location or a contact goes as the text it is shown with, a location's position under it as a
  `geo:<latitude>,<longitude>` URI.
* The file is downloaded into `whatsapp-forwarded/<its SHA-256>/` in purple's directory, or, built
  with the media of PR #318, into its cache (`whatsapp-media/<its SHA-256>/`), and stays there:
  forwarded again, to any destination, it is not downloaded again (no download in the debug
  log); built with the media of PR #318, nor is one downloaded already for its message (shown,
  or clicked), which without them is downloaded once more, for forwarding. Only the cache is
  pruned (see P15 there). A transfer cancelled, or failed, is told in the conversation the
  message is in.
