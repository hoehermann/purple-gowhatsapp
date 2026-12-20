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


## Files and pictures

### F1. Pasting

Copy a picture in an image viewer, and a few files in a file manager, other than JPEG or PNG
pictures, MP4 videos (which go as photos and videos, placeholders `[Image#N]` and `[Video#N]`);
paste each into a message, with some text before the first placeholder and after each one, and
send.

* Each goes into the input field at the cursor as a thumbnail five lines of its font tall, its
  placeholder (`[Image#1]` for the picture, `[name#2]` for a file) and path in its tooltip: the
  picture itself, the thumbnail the file manager keeps, or one the thumbnailer for its type makes
  (`Making a thumbnail of <path>` in the log), which takes the place of the placeholder's text once
  made. A file with none stays its placeholder's text. The log says `Pasted <path> as <placeholder>`.
* Backspace after a thumbnail takes it out, leaving no "[Image#1]" text behind. (Paste the
  picture again before sending.)
* The message arrives on the phone in parts: the text before the first placeholder as a message of
  its own, the picture as a photo, the files as files, each with the text after it as its caption.
* Pidgin shows each part sent: the file's name in italics, with its caption.

### F2. Dropping

Drop a file from a file manager onto the input field.

* It gets its placeholder at the cursor, and arrives when the message is sent.

### F3. As a file, under another name

Paste a picture, and note its number in the thumbnail's tooltip (`[Image#1]`). Take the thumbnail
out with Backspace, type `[shot.png#1]` in its place, with that number, and send.

* It arrives as a file named `shot.png`, not as a photo.
* A placeholder of a number never pasted stays text.
* A file other than a picture or video whose name has `#`, `[` or `]` gets them as `_` in its
  placeholder, and goes under its own name. (A JPEG or PNG picture, `a#b.jpg` say, gets `[Image#N]`
  and goes as a photo; an MP4 video gets `[Video#N]` and goes as a video. Other pictures, a GIF
  say, are files like any other.)

### F4. Pasting without Pidgin's window

In Finch, with files copied in a file manager, send `?paste`.

* A line says the placeholders, to be written into the message; the files go with it as in F1.
* Without `xclip` in `PATH`, the line says it is needed.
