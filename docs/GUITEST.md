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

In the log, the plugin's own lines start with `whatsmeow:`. A medium being fetched is
`Fetching medium <variant> of message <id>`, with `, as asked` when a click asked for it; its
outcome is a `recieved media` line, with the file's path, or `Medium ... not fetched` and why.
The variants are `o`, the file as sent (in standard quality, if an original follows), `h`, the
original sent in HD, and `v0`, `v1`... a video's other encodings.

Downloaded files go where the account's file-naming template says, or, without one, into
`~/.purple/whatsapp-media/<chat>/`. Each is listed, by its SHA-256, in
`~/.purple/whatsmeow-media.index`.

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

With X11's `xdotool`, for example, `click 3` is such a click; `xwd -root` takes screenshots
without a grab, where ImageMagick's `import` grabs; and `xdotool search --onlyvisible --pid`
finds a menu, as one of Pidgin's windows.

## Media

### P1. A photo as it comes

With "Download media automatically" ticked for the account, send the test group a photo with a
caption, from the phone.

* The message shows at once: a blurred stand-in, of the size the photo is shown in (no taller than
  23 lines of the conversation's text, nor wider than it), then the
  caption. Nothing waits for the download.
* The photo takes the stand-in's place when it is here; what is below it does not move.
* Log: `Fetching medium o`, then `recieved media` with the file's path: named after the
  caption's first words and the date, in the template's directory or the default one.
* Pointing at the photo says "Click to open the picture"; a click opens it in the desktop's
  viewer: `Fetching medium o ..., as asked`, answered at once from the index, not downloaded
  again, then `gtknotify: Executing xdg-open`. Its menu's "Save Image..." suggests the file's
  name.

Since: a photo was shown only once downloaded, on the main loop, which stopped Pidgin meanwhile.

### P2. Not downloaded

Pick "Stop downloading media automatically" from the test group's menu (in the buddy list, or
Conversation > More), and send the group another photo.

* It stays a blurred stand-in, with a link below it giving its size; the log has no `Fetching`
  for it.
* Pointing at it says "Click to download the picture"; a click fetches it (`, as asked`) and
  writes it over the stand-in, without opening it. A second click opens it.
* The link, clicked instead, fetches the photo, writes it over the stand-in and opens it.
* "Download media automatically" picked again from the menu fetches the stand-ins still left in
  the conversation, without a click.
* With the account's "Download media automatically" unticked, a contact's photos stay stand-ins
  too, until the contact's menu turns it on.

### P3. The log

Open the test group's log (Conversation > View Log) after P1 and P2.

* Each message is there once, with its links as they ended up. Pidgin's log viewer shows no
  pictures; the log's directory has them, as files the log's HTML names: one whose photo was
  downloaded as it came has the photo itself, not the blurred stand-in, one not downloaded the
  stand-in.
* A message whose photo did not come before the tab was closed, or Pidgin quit, is logged with
  its stand-in.

Since: the log kept the stand-in of a photo downloaded a moment later.

### P4. Videos

Send the group a video recorded on the phone, in HD if the phone offers it, and forward it an
older video.

* Each shows at once with its cover as a stand-in, and a link for each form it can be had in:
  "Video", with its size, length and file size, and, where WhatsApp made other encodings, one for
  each, with its quality, size and bit rate. A forwarded video often has the first only. One sent
  in HD has two: see P10.
* Clicking a link, or the cover, downloads that form, with no dialog asking where, and opens it in
  the desktop's player. Clicking again opens the same file, without downloading it again.
* Its file is named after the caption, or `VID-<date>-<message id>.mp4`; another encoding gets
  its quality and height added to the name.

Since: each video asked where to save it, by a file-transfer dialog, before it could be watched.

### P5. Stickers

Send the group a still sticker and an animated one, the same animated one twice.

* Each shows at once as a clear stand-in of its size, then the sticker; an animated one moves,
  where the gdk-pixbuf loader for WebP is installed, and keeps moving after the window is
  resized.
* The second of the same sticker is not downloaded again (the index has it).

### P6. Recordings and documents

Send the group a voice message and a PDF.

* Each is a link: "Voice message" with its length and size, the PDF by its own name and size.
* Clicking one downloads it and opens it in the desktop's program for it.

### P7. Media from before a restart

After P1 to P6, quit Pidgin and start it again; open the group's log and click a video's link,
and a link to a file never downloaded.

* The video downloaded before opens at once: the link names its file by its hash, which the
  index has.
* The other says the message's media are no longer known.

### P8. Pictures not shown

Set the account's "How to handle images" to "download to user-defined location only", and send
a photo.

* It is a link, as a document's is, with no stand-in; a click downloads and opens it.

### P9. Other front-ends

Run the same account in Finch, or another front-end without Pidgin's window.

* The log has no `Media are shown at once in Pidgin`; media are handled as before this change:
  downloaded to the template's directory, or offered by file transfer, and linked.

### P10. Sent in HD

Send the group a photo, and a video, with "HD quality" picked in the phone's editor (its "HD"
button, shown for pictures bigger than standard quality).

* The message shows at once, the picture in standard quality, as without HD, with a link to the
  original right under it: "Original", at first without its size. The log has `Medium of message
  ... is paired: SD_IMAGE_PARENT` (or `SD_VIDEO_PARENT`).
* A moment later, as the original's own message comes (`recieved media_variant`), the link says
  its size too: "Original: 4032×3024, 3.1 MB". The one in standard quality is "Standard
  quality: ...". Nothing is downloaded for it.
* The log viewer has the message once, with the link as it ended up.
* Clicking "Original" downloads it, next to the other, " (HD)" added to its name, and opens it;
  clicked before its message came, it waits for it.

Since: the original's message was dropped, and the HD version could not be had at all.

### P11. Big pictures and previews

Send the group a tall photo (a screenshot of a long page will do), a PDF whose message shows a
preview of its first page, and a video. Make the conversation's font bigger (Pidgin's
preferences), and send another photo.

* No picture is taller than 23 lines of the conversation's text, or wider than it: a bigger one
  is shrunk, keeping its shape, a smaller one shown as it is. The second photo is taller, with the
  bigger font.
* The PDF's preview and the video's cover are shown in their own size, or shrunk to the same
  limit, never enlarged; clicking one opens the file.
* Each file opened from its link is as sent, in full.
* A video or document whose message has a bigger cover (`Medium of message ... has a cover to
  download` in the log) shows it in place of its thumbnail, shrunk to the same limits, once
  `Fetching medium c` is answered. If the cover cannot be decrypted (`Medium c of message ... not
  fetched`), the thumbnail stays.

Since: pictures were shown as big as the window, and decoded in full however big they were.
