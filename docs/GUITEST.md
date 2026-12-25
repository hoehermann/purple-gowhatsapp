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

Then pick "Other Emoji…" under "React": type or paste an emoji none of the six is, such as 🎉,
or a flag, or one with a skin tone; then, from it again, a word.

* The emoji is given as ours, as the six are, on the phone too; "React" now lists it after the
  six, ticked, and "Other Emoji…" offers it to change.
* The word is not sent: a grey line says a reaction is an emoji. Cancelling sends nothing.
* Log: `Reaction <emoji> to message <id> typed`.

Since: only the six could be picked, where the phone app takes any emoji.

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

## History

### H1. A conversation opened

Close the test group's conversation, or restart Pidgin, and have a message come to it (or open it
from the buddy list).

* The conversation opens with its latest 50 lines from its logs, as logged, pictures and all, and
  then the message that came; the debug log says `Filled the conversation with <chat> with <n>
  lines of its log`. Nothing is logged twice: the log has the new message only.
* A message from those lines that the plug-in wrote, with its ID in the log (a comment the
  conversation does not show), has its menu: it can be reacted to, and, if ours and recent, edited
  and deleted, as one shown since.
* With Pidgin's own History plugin loaded, its lines come too: leave it off.

### H2. Going back

Scroll the test group's conversation, filled as in H1, to its top; then turn the mouse wheel up
there.

* The next 50 older lines of its logs come above, the line read before staying where it was in
  the window; the debug log says `Filled the conversation with <chat> with <n> earlier lines of its
  log`. Again, at the top, until the logs have no more.
* Lines from more than one log, across days and restarts, come in their order, each picture with
  its own log's.

### H3. Kept to a window

With Pidgin's scrollback (`/pidgin/conversations/scrollback_lines` in `prefs.xml`) set low for the
test, say 120 lines, so that the window is 100, go back as in H2 past 100 lines.

* The newest lines go off the end, whole messages, as earlier ones come above (debug log: `Taking
  the lines from <n> of <m> off the conversation's end`); a message coming meanwhile is logged, not
  shown.
* Scrolled to the end, the next 50 lines come from the logs, the earliest going off the top, until
  the newest, the message that came among them (`... later lines of its log, up to the newest`);
  what comes after that is shown at once again.
* Sending a message while it stops short takes the conversation to the newest, the message sent
  last, once.
* A message read back is reacted to, edited and deleted from its menu as any other.

Put the scrollback back afterwards.

## Blocking

### B1. Blocking a contact

In the buddy list, right-click the second account's buddy (add it first, if need be), and pick
"Block"; then "Unblock".

* WhatsApp has them blocked: the phone lists them under blocked contacts, and messages from them
  stop coming; unblocked, they come again.
* Only they are blocked: everyone blocked before stays blocked (compare the phone's list before
  and after). The account's privacy setting is "Block only the users below" from the first
  connection on.
* A failure is in the debug log, and Pidgin's list of those blocked goes back to WhatsApp's once
  the list is fetched; if it cannot be, the debug log says so, and it is tried again each minute.

Since: with the account's privacy setting at libpurple's default, "Allow all users", libpurple's
"Block" emptied the list first, and every contact blocked before was unblocked on WhatsApp.

### B2. Blocking elsewhere

Block a contact from the phone, then unblock them.

* Pidgin's list of those blocked (Tools > Privacy) follows each, without a restart.
* After a restart, the list is WhatsApp's as it is then.

### B3. Blocking a message's sender

Right-click a message of the second account's in the test group; pick "Block <its name>". Right-click
it again, and pick "Unblock <its name>".

* No dialog asks first. WhatsApp has them blocked: the phone lists them under blocked contacts,
  and Pidgin's list of those blocked (Tools > Privacy) has them; one request goes out (debug log:
  `Blocking <jid> from a message's menu`), and no one blocked before is unblocked. Unblocked, they
  are taken off both lists.
* Blocked, a message they send to this account directly does not come; unblocked, it does.
  WhatsApp does not hold back what they write in a group shared with them: their messages in the
  test group keep coming either way.
* A message of ours has neither item.
