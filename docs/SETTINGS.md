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

* `discard-old-messages` bool  
  If set to true (default: false), messages older than the connection will be discarded.  
  Note: This is implemented without time-zone information. This might not work as expected when chatting with someone in a different time-zone.

* `handle-images` string choice  
  What to do with images:
  
    * `inline`: embed in the conversation window
    * `xfer`: treat as file download
    * `both`: do both (default)

* `group-is-file-origin` bool  
  It set to true (default), when a file is posted into a group chat, that chat will be the origin of the file. If set to false, the file will originate from the group chat *participant*. At time of writing, Bitlbee wants this to be false.  
  Note: File transfers for group chats are supported since libpurple 2.14.0.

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
