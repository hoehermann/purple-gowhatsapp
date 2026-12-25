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
