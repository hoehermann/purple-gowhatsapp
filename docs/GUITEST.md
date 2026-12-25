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


## Groups

### G1. Members coming and going

With the test group's conversation open, add a member from the phone (the second account, say),
remove them, and add them again; have them leave by themselves.

* Each is told in a line of the conversation, and logged: "You added X.", "You removed X.", "X
  left.", in the names the buddy list has for them.
* The list of members follows each change, without the conversation being closed and opened
  again.

Since: a group's members were known only as they were when its conversation was opened.

### G2. Name and description

Rename the test group from the phone, and change its description; then remove the description.

* Each is told in a line: "You renamed the group to „...“.", "You changed the group's
  description to: ...", "You removed the group's description."
* The group's entry in the buddy list takes the new name.

### G3. A group's change with its conversation closed

Close the test group's conversation, and add or remove a member from the phone.

* No conversation opens; opened later, the group's list of members is the one it has now.

### G4. Being added to a group

Have the second account create a group with this account in it, or add this account to one.

* The group is in the buddy list at once, as the groups this account was in already are; its
  conversation, if it is open by then (as with "Automatically join all chats"), says who added us.
  That is told once: a conversation opened later does not say it.
