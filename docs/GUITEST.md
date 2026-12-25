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
