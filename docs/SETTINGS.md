* `qrcode-size` int  
  The size of the QR code shown for login purposes, in pixels (default: 256). 
  When set to zero, the QR code will be delivered as a text message.
  
* `fetch-contacts-after-linking` bool  
  If set to true (default), buddy list will be populated with the contacts fetched from the main device once right after linking. Does not include groups.
  
* `request-contacts-after-login` bool  
  If set to true (default), buddy list will be populated with the updated contacts and group chats after connecting. 
  
* `update-buddy-on-message` bool  
  If set to true (default), buddy list will be populated with contacts and group chats when receiving a message. 

* `fake-online` bool  
  If set to true (default), contacts currently not online will be regarded as "away" (so they still appear in the buddy list).
  If set to false, offline contacts will be regarded as "offline" (no messages can be sent).

* `send-receipt` string choice  
  Selects when to send receipts "double blue tick" notifications:
  
    * `immediately`: immediately upon message receival
    * `on-interact`: as the user interacts with the conversation window (only usable with Pidgin)
    * `on-answer`: as soon as the user sends an answer (default)
    * `never`: never
  
* `message-cache-size` int  
  Stores a number (default: 0) of messages in local volatile memory. Cached messages are used to provide context when displaying reactions, deleted messages, quoting the message while replying to a specific message and voting in polls. See the [notes](./NOTES.md) for details on how to use the reply feature.  
  Note: Cached messages are persisted to the purple home directory as `username.json`.

* `media-cache-days` int  
  How many days (default: 29) a file in the plug-in's own folder of downloads, `whatsapp-media` in the purple directory, is kept unopened, by its access time, before it is taken off; 0 keeps them for ever. The folder is shared by all accounts: the most days any account says count, and 0 from any keeps them. It is pruned at the first login and daily after. Its path is shown with the setting, and the account's menu has "Open the Folder of Downloads"; files may be taken off there by hand at any time, to be downloaded again when wanted. Files that `attachment-path-template` puts elsewhere are never taken off.

* `discard-old-messages` bool  
  If set to true (default: false), messages older than the connection will be discarded.  
  Note: This is implemented without time-zone information. This might not work as expected when chatting with someone in a different time-zone.

* `handle-images` string choice  
  What to do with images:
  
    * `inline`: embed in the conversation window
    * `xfer`: treat as file download
    * `both`: do both (default)

  Note: Attachment download behaviour is influenced by the `attachment-path-template` setting.

  In Pidgin, media are shown as described under `download-media-automatically`, where `inline` and `both` both mean that photos and stickers are shown, and `xfer` that they are linked to, as any other file is. With `inline`, photos and stickers are kept in the folder of downloads, as described under `media-cache-days`, and not linked to; so they are with other front-ends too.

* `download-media-automatically` bool\
  Pidgin only. If set to true (default), photos and stickers are downloaded as their messages come. Each contact or group chat can override this from its menu in the buddy list (also found in the conversation window): "Download media automatically" or "Stop downloading media automatically".

  In Pidgin, a message with a photo, a sticker or a video is shown at once, its picture as a stand-in: the low-quality thumbnail the message carries, else a grey box. The picture itself takes the stand-in's place when it has been downloaded, at once if media are downloaded automatically, else when the stand-in is clicked. A downloaded picture opens in the desktop's viewer when clicked. Its menu (the right button) has, after Pidgin's own items, "Open File", "Save File..." and "Copy File", and it can be dragged out: each gives the file as sent, downloading it first if need be, where Pidgin's own "Save Image..." saves the picture as shown. A picture already downloaded, as from an earlier message, is shown at once, without a stand-in. A picture is decoded only as the type its sender says it is, by gdk-pixbuf's loader of that type alone: a file of another type is not shown, its stand-in stays, and clicking it opens the file. An animation (GIF, WebP) is shown as one only from a file of no more than 1 MB, with no more than 1009 frames. A video's cover, or a document's preview, is shown as the message carries it, and opens the file when clicked; where media are downloaded automatically, a bigger cover, if the sender uploaded one, takes its place.

  No picture is shown taller than 23 lines of the conversation's text, nor wider than the conversation (or, while the conversation's width is not known yet, three times that height): a bigger one is shrunk as it is decoded. A picture more than 17 times as tall as 23 lines, or as wide as 69 lines are tall (three times as much), is not decoded at all, however big the window, and stays a stand-in: clicking it opens the file. The files, and their links, are as sent.

  Every medium gets links, one for each form it can be had in, saying only what its messages say of it: MIME type, size, length, file size, a document's name. A photo or video sent in HD comes in standard quality and in HD, and WhatsApp may have encoded a video in other forms too. Clicking a link (or a video's cover) downloads the file, unless it is here already, and opens it with the desktop's program for it.

  Each file downloaded is marked as come from elsewhere, as browsers mark theirs: with the "Mark of the Web" on Windows and the quarantine on macOS, of which the system warns when the file is opened, and elsewhere with freedesktop.org's extended attributes `user.xdg.origin.url` (its sender, as `https://wa.me/<number>`, where the sender is known by a phone number) and `user.xdg.publisher`, where the file system keeps them. Each file downloaded is looked at, by GIO's `g_content_type_guess()` and shared-mime-info's database (on Windows, GIO tells only text from anything else; programs and scripts are still told by their first bytes, there and wherever GIO cannot tell, and Windows' own warnings and virus checkers are relied on for the rest), as soon as its first megabyte is here, the rest still coming; what is found is said next to its link: "image/png, but seems like image/webp", say. A file just downloaded with something found against it is not opened; clicking its link once more opens it anyway. A program or a script whose sender says it is one, or says nothing, is linked with a warning not to open programs from strangers; one said to be something else is not linked at all: its path is given instead, to be copied by whoever wants to. A document whose name does not fit the type its sender says ("said to be application/pdf, but named .exe") says so next to its link from the start. Nothing asks where to save it: files go where `attachment-path-template` says, else to `$purple/whatsapp-media/$title/$filename$extension`. A file downloaded once is found again by its hash, listed in `whatsmeow-media.index` in the purple directory, and not downloaded twice.

  The links (`whatsmeow://...`) are handled by the plug-in, and end with the name the file is saved under. They also work in the conversation log, after Pidgin restarts, for files downloaded before. The media of a message are remembered while Pidgin runs, for the most recent messages; older ones can no longer be downloaded.

  Other front-ends get media as described under `attachment-path-template`.

* `group-is-file-origin` bool  
  It set to true (default), when a file is posted into a group chat, that chat will be the origin of the file. If set to false, the file will originate from the group chat *participant*. At time of writing, Bitlbee wants this to be false.  
  Note: File transfers for group chats are supported since libpurple 2.14.0.

* `attachment-path-template` string  
  This is a template for specifying a path to a local file-name. In Pidgin, it only sets where media are stored; `download-media-automatically` decides when they are downloaded. In other front-ends, setting this to a non-empty value will enable the automated downloader which stores attachments immediately, completely bypassing libpurple's file transfer mechanism. This can be useful for message bridges with limited resources. Also it can help with maintaining the order of messages. Sub-directories will be created as needed. Profile pictures will be stored in the contact's directory.

  Default value is the empty string.

  The template is passed through `strftime` and accepts time and date format parameters such as `%Y-%m-%d_%H:%M:%S`. The result may not be longer than 128 bytes! Then the replacements are done:

	* `$home`: User directory (same as `~`).
	* `$purple`: Purple configuration directory (usually `~/.purple`).
	* `$direction`: Whether this attachment was "received" (sent by a contact) or "sent" (other device on the own account).
	* `$remote`: The ID of the contact or group chat this attachment has been posted to.
	* `$sender`: The ID of the contact who posted this attachment to the group chat. Empty if not posted in a group chat.
	* `$name`: The human readable name of the contact who sent the attachment. Local alias supplied by the buddy list takes precedence over the name supplied by the server.
	* `$title`: The human readable title of the group chat what was posted to. Local alias supplied by the buddy list takes precedence over the title supplied by the server.
	* `$messageid`: The ID of the message.
	* `$hash`: The file's SHA256 (useful for avoiding clashes and for de-duplication, not set for profile pictures).
	* `$filename`: The sender-supplied file-name of a document. A photo, video, sticker or recording has none: it is named after the first words of its caption and the date, else as the phone names it, such as `IMG-20261130-3A8ED0B85CB1A30224BF`. Does not contain the extension.
	* `$extension`: A file-name extension fitting the mime-type. Includes the dot.

  Example: `/var/run/purple/$remote/$filename$hash$extension`

  There is no shell expansion (`~` will not become the home directory). Relative paths are resolved to the application's working directory. Using an absolute path is recommended.

* `attachment-symlink` bool   
  Linux only: Uses the template to derive the attachment's local file path again, but with `$remote` and `$sender` being replaced by the respective human readable aliases (as stored in the purple buddy list). Symbolic links pointing to the numeric directories are created. Enabled by default.  
  This feature is not available on Windows since there is no straight-forward C API to create a directory junction.

* `attachment-url-template` string  
  This is a template for an URL to write to the conversation after a file has been stored directly. For the supported place-holders, see `attachment-path-template`.

  Default value is the empty string. A local `file://` URL will be generated on a best-effort basis.

* `get-icons` string choice  
  Every time the plug-in connects, profile pictures are updated:
  
    * `no`: They are not (default).
    * `preview`: The small thumbnail is downloaded from the WhatsApp servers.
    * `original`: The original picture is downloaded from the WhatsApp servers.
    
  Also updates the profile picture when the contact changes it. May incur serious hiccups.

* `ignore-status-broadcast` bool  
  If set to true (default: false), your contact's status broadcasts are ignored.

* `bridge-compatibility` bool  
  Special compatibility setting for protocol bridges like Spectrum or bitlbee. Setting this to true (default: false) will treat system messages just like normal messages, allowing them to be logged and forwarded. This only affects soft errors regarding a specific conversation, e.g. "message could not be sent".
    
* `echo-sent-messages` string choice  
  Selects when to put an outgoing message into the local conversation window:
  
    * `internal`: After the WhatsApp server has received the message, and lock-up the UI until it does (default).
    * `on-success`: After the WhatsApp server has received the message, but do not lock-up the UI **(use this for speed)**.
    * `immediately`: Immediately after hitting send (message may not actually have been sent).
    * `never`: Never (some protocol bridges want this).
    
  Note: Neither of these indicate whether the message has been received by the *contact*.

* `display-message-id` bool  
  If set to true, the ID of a text message will be appended to the displayed text. For outgoing messages, this only has effect if `echo-sent-messages` is set to `on-success`.

* `autojoin-chats` bool  
  Automatically join all chats representing the WhatsApp groups after connecting and every time group information is provided. This is useful for protocol bridges.
  
* `database-address` string  
  whatsmeow stores all session information in a SQL database.
  
  This setting can have place-holders:
  
  * `$purple_user_dir`: Will be replaced by the user directory, e.g. `~/.purple`.
  * `$username`: Will be replaced by the username as entered in the account details.
  
  Default: `file:$purple_user_dir/whatsmeow.db?_pragma=foreign_keys(1)`  
  Folder must exist, `whatsmeow.db` is created automatically.
  
  By default, the driver will be `sqlite` for a file-backed SQLite database. This is not recommended for multi-account-applications (e.g. spectrum or bitlbee). The file-system (see addess option) must support locking and be responsive. Network shares (especially SMB) **do not work**.
  
  If the setting starts with `postgres:`, the suffix will be passed to [database/sql.Open](https://pkg.go.dev/database/sql#Open) as `dataSourceName` for the [pq](https://github.com/lib/pq) PostgreSQL driver. At time of writing, there are no further drivers [supported by whatsmeow](https://github.com/tulir/whatsmeow/blob/4313827/store/sqlstore/container.go#L38). Support for MySQL/MariaDB has been [requested](https://github.com/tulir/whatsmeow/pull/48). 

* `embed-max-file-size` int  
  When set to a value greater than 0 (default, in megabytes), the plug-in tries to detect link-only messages such as `https://example.com/voicemessage.oga` for forwarding.
  
  If enabled, this plug-in tries to download and forward the linked file, choosing the appropriate media type automatically. This way, your contacts do not see a link to an image, video or a voice message, but instead can play the content directly in their app. The message must consist of one URL exactly, including whitespace. For this reason, this mode is incompatible with Pidgin's OTR plug-in, see [this bug report](https://developer.pidgin.im/ticket/10280). 
  
  At time of writing, the maximum file-size supported by WhatsApp is 2 GB according to [wabetainfo](https://wabetainfo.com/whatsapp-is-testing-sharing-media-files-up-to-2gb-in-size/) and confirmed by iOS users in Germany.
  
* `trusted-url-regex` string  
  In case a link-only message does not point to an image, video or audio file, the file may be sent as a document message. For reasons of safety, this will only happen for files from trusted sources. An URL must match this [regular expression](https://golangbyexample.com/golang-regex-match-full-string/) to be considered trustworthy. Matching is case-sensitive. The match spans the entire verbatim URL, so query and fragment need to be considered. Do not forget the caret and/or dollar sign. Some examples:
  
  * `^https://www\.example\.com` trust files from `www.example.com` via HTTPS.
  * `^https://[^/]*example\.com` trust files from `example.com` and subdomains, authentication data via HTTPS.
  * `^[^?#]+\.pdf$` trust all PDFs.
  * `^[^?#]+\.(pdf|png)$` trust all PDFs and PNGs.
  * `^https://www\.example\.com[^?#]+\.(pdf|png)$` trust all PDFs and PNGs from `https://www.example.com`.
  * `.*` trust anything.
  * `^$` trust nothing (default).
  
  In case of image, video or audio files, further conditions need to be met, see [NOTES.md](./NOTES.md). 
