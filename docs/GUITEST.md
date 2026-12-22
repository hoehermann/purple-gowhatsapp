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
The variants are `o`, the file as sent (in standard quality, if one in HD follows), `h`, the one
sent in HD, `c`, a cover bigger than the thumbnail, and `v0`, `v1`... a video's other encodings.

Downloaded files go where the account's file-naming template says, or, without one, into
`~/.purple/whatsapp-media/<chat>/`, the plug-in's cache; pictures only shown go into the cache
whatever the template says. Each is listed, by its SHA-256, in `~/.purple/whatsmeow-media.index`,
and not downloaded again while it is there.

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

## Media

### P1. A photo as it comes

With "Download media automatically" ticked for the account, send the test group a photo with a
caption, from the phone.

* The message shows at once: a blurred stand-in, of the size the photo is shown in (no taller than
  23 lines of the conversation's text, nor wider than it), then the
  caption. Nothing waits for the download.
* The photo takes the stand-in's place when it is here; what is below it does not move. Below
  it, a link gives the photo as sent, saying only what the message says of it: "image/jpeg,
  2048×1536, 256 kB".
* Log: `Fetching medium o`, then `recieved media` with the file's path: named after the
  caption's first words and the date, in the template's directory or the default one.
* Pointing at the photo says "Click to open the picture"; a click opens it in the desktop's
  viewer: `Fetching medium o ..., as asked`, answered at once from the index, not downloaded
  again, then `gtknotify: Executing xdg-open`. Its menu (right button) has Pidgin's own items, then
  "Open File", "Save File..." and "Copy File" (see P14).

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
  its size, length and file size ("video/mp4, 768×576, 36 s, 6.3 MB"), and, where WhatsApp made other
  encodings, one for each, with its bit rate too. A forwarded video often has the first only. One
  sent in HD has two: see P10.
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

* Each is a link: the recording's type, length and size ("audio/ogg, 12 s, 30 kB"), the PDF's
  name, type and size.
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

* The message shows at once, the picture in standard quality, as without HD, with its link.
  Nothing is said of an HD version to come, even if the message says one will.
* A moment later, as the HD one's own message comes (`recieved media_variant`), a link to it is
  added under the picture: "image/jpeg, 4032×3024, 3.1 MB", its type and its size, not what its
  message calls it. Nothing is downloaded for it. A second such message (as `ORIGINAL_IMAGE_...`
  or `HEVC_VIDEO_...` in the log) adds its link after the first.
* The log has the message, and then the added link on a line of its own, "For an earlier
  message".
* Clicking the link downloads the HD one, next to the other, its size added to its name
  ("IMG-... (4032x3024).jpg"), and opens it.
* Where media are downloaded automatically and the HD picture's message comes before the photo
  in standard quality is downloaded (a slow connection shows it), the HD picture is downloaded
  too, and whichever is here first, and not too big to decode, takes the stand-in's place.
* A message of another form whose earlier message is not known here, as an album's photos are,
  is shown as a message of its own (`... is shown on its own` in the log), not dropped.

Since: the HD one's message was dropped, and the HD version could not be had at all.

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

### P12. Files not what they are said to be

Send the group, as documents, from the phone: a PNG picture renamed `photo.jpg`, a shell script
renamed `notes.txt`, a program for Windows (any `.exe`), and a PDF renamed `report.exe`.

* The PDF's link says, from the start, "named .exe, as programs are".
* Clicking the PNG's link downloads it, says "seems to be image/png; not opened:
  click again to open it anyway" next to the link, and opens nothing; a second click opens it.
* Clicking the script's link downloads it, and its link becomes the plain path of the file, with
  "really a program (application/x-shellscript)" next to it. Nothing
  is opened, then or later; the log has the path on a line of its own.
* The program's link, clicked, gets "a program (application/x-msdownload): do not open programs from strangers";
  a second click opens it, as the desktop opens such files.
* After a restart, the script's link, followed in the log, opens nothing: a notice gives its path.

Since: files were opened, and pictures decoded, whatever their contents were.

### P13. Pictures written into the message

Send the group a photo; once it is shown, forward the same photo to the group again. Send an
animated sticker.

* The photo, once downloaded, takes its stand-in's place as the message is written again: the
  header (time, sender) stays, and nothing else in the conversation moves or changes.
* The forwarded photo, downloaded already, shows at once, with no stand-in first.
* The animated sticker moves; resized narrower than it, the window shows it still and shrunk.
* A note added later ("seems to be ...") and a link to an HD form come later are in
  the message, after its links, and stay there when the message is written again.

Since: links, notes and pictures were inserted into the message where they went, each its own way.

### P14. A picture's file, from its menu or dragged

Send the group a photo, with "Download media automatically" off for the group, and another one
with it on. Have a file manager and an image editor (GIMP, say) open.

* The right button on either picture shows Pidgin's menu ("Save Image...", which saves the picture
  as shown) with, after a separator, "Open File", "Save File..." and "Copy File".
* "Save File..." on the photo not downloaded downloads it (`Fetching medium o ..., as asked`), then
  asks where to save it, suggesting its name; the file saved is the one sent, byte for byte
  (`cmp` with the one in the media directory).
* "Copy File", then Paste in the file manager, copies the file there; pasted into the image editor,
  it is the picture in its own size.
* Dragging the picture to the file manager drops the file; to the image editor, the picture. The
  one not downloaded is downloaded as the drag begins, and dropped when it is here.
* A double click opens the picture once, not twice.
* A file found not to be what its sender says (see P12), asked for from the menu, is not given at
  first: the note next to its link says "not given: ask again to have it anyway".

Since: saving, copying and dragging a picture gave the picture shown, not the file sent.

### P15. The cache

With no file-naming template, receive a photo and a document, click both; then, with `touch -a -t
<date 40 days ago>` (`touch -a -d '40 days ago'` with GNU's), age the access time of the
document's file in `~/.purple/whatsapp-media/<chat>/`, and of a file the template put elsewhere
(from an account that has one), and restart Pidgin.

* The account's settings show "Keep files in <purple>/whatsapp-media unopened for (days, 0: for
  ever)", 29 by default; its menu has "Open the Folder of Downloads", which opens that folder in
  the desktop's file manager.
* The photo's file shows today's access time after each showing or click: wanted, it is marked so.
* After the restart (the first login prunes; then once a day) the aged document is gone from the
  cache, with its directory if that is left empty, and its line from the index; the photo stays.
  The aged file outside the cache stays: the template's files are the user's.
* A file only written long ago (`touch -m`), but opened since, stays: it goes by access time.
* With the setting at 0, or at 50, nothing is taken off.
* A file taken off by hand from the folder is downloaded again when clicked; its line leaves the
  index at the next pruning.
* Its link, clicked, downloads it again into the cache.
* With "How to handle images" set to "download to the folder of downloads and show only", a photo
  goes into the cache too; after a restart it is shown at once, not downloaded again.

Since: pictures only shown went into a temporary directory, taken off when Pidgin quit, and were
downloaded again after each restart; nothing in the cache was ever taken off.

### P16. The cache with other front-ends

With a front-end other than Pidgin (Spectrum, Bitlbee, or Pidgin with its UI symbols hidden), and
a file-naming template set, have the same photo sent twice, to two chats.

* The first is downloaded to where the template says, and indexed; the second is linked there
  (the same inode, `ls -i`), or copied across file systems, not downloaded again: the debug log
  has one download.
* With "download to the folder of downloads and show only", a photo goes into
  `~/.purple/whatsapp-media/<chat>/`, is shown, and stays there, to be pruned as in P15.

Since: other front-ends downloaded every file anew, and pictures only shown went to a temporary
file, removed at once.
