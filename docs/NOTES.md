#### Conditions for Sending Media Messages

WhatsApp is very picky about media messages. This is actually a good thing for ensuring compatibility on all devices and clients (Android, iOS, all browsers for WhatsApp Web…).

Whenever a given file does not fulfill any of the following criteria, it is sent as a document message.

##### Image Message

An image may be sent as an image message (JPEG, `image/jpeg`). This is relatively straight-forward.

##### Sticker Message

A WebP image (`image/webp`) is sent as a sticker. Its size and whether it is animated are read from the file. The plug-in does not check whether the image meets WhatsApp's requirements for stickers.

##### Voice Message

This feature is only available if the plug-in has been built with liboggfile.

A voice message must meet these criteria:

* Mime-Type: `application/ogg`, `audio/ogg`, sent as `audio/ogg; codecs=opus`
* Container: `ogg`
* Codec: `opus`

Additional recommendations:

* Channels: 1 (mono)

This kind of message is also known as "push to talk" (PTT). While it is possible to send other audio formats as non-voice audio messages, this plug-in only considers audio data for voice messages.

##### Video Message

A video message must meet these criteria:

* Mime-Type: `video/mp4`
* Container Major Brand: `mp42` (observed), `isom` (also accepted)
* Moov Atom Location: Beginning (recommended)
* Video Track:
    * Codec: `h264`
    * Pixel Format: `yuv420p` (assumed, not checked)
* Audio Track (optional):
    * Codec: `aac` (not checked)

Not all of these values are checked by the plug-in. Some of these criteria are guessed and may not actually be WhatsApp restrictions.

##### Document Message

A file is sent as-is.

#### Proxy Support

[whatsmeow](https://github.com/tulir/whatsmeow/blob/9f73bc00d158688a14d0147a93b6b25373facbb8/client.go#L206) offers support for SOCKS5 proxies only. Even if no proxy settings are set in purple, the underlying Go runtime might pick up the `https_proxy` environment variable anyway. 

#### Slash Commands

This plug-in supports a couple of "IRC-style" commands. The user can write them in any chat. 

* `?reply ID text` and `?reply needle text`  
  The text is sent as a reply. The message to be quoted must have been previously received and cached. In case the ID lookup fails, the most recent message containing the needle is searched. Command argument separation happens on space, so the needle can only be a single word. If there are no matches, an error is shown.

* `?vote ID [OPTION…]` and `?vote needle [OPTION…]`  
  Votes in a poll. The options are given by the numbers shown with the poll, separated by space or comma. Without any option, an earlier vote is removed. The poll must have been previously received and cached. In case the ID lookup fails, the most recent poll in the chat whose question contains the needle is used. The needle can only be a single word.

* `?edit ID text` and `?edit needle text`  
  Edits a message of ours, sent from any device, giving it the new text, or a picture's, video's or document's new caption. The message must have been previously cached, and sent no more than 20 minutes ago, as WhatsApp allows. In case the ID lookup fails, the most recent message of ours containing the needle is edited. In Pidgin, right-clicking a message of ours offers "Edit Message", which puts its text into the input field: what is sent from there replaces it, and Esc leaves it as it was.

* `?react ID emoji` and `?react needle emoji`  
  Gives the emoji as our reaction to a message, replacing an earlier one of ours; without the emoji, our reaction is taken back. The message must have been previously cached. In case the ID lookup fails, the most recent message containing the needle is used. In Pidgin, each message's reactions are listed in a line under it, each with its count, ours in bold, who gave it in its tooltip; clicking one gives it as ours too, or takes ours back, and right-clicking a message offers "React" and "Take Back Reaction". The line is not logged.

* `?delete ID` and `?delete needle`  
  Deletes a message of ours for everyone. The message must have been previously cached. In case the ID lookup fails, the most recent message of ours containing the needle is deleted. In Pidgin, right-clicking a message of ours offers "Delete Message...", which asks first. A message deleted for everyone, by anyone, is struck out where it stands, or taken out, as the account's "Keep messages deleted for everyone, struck out" setting says.

* `?logout`  
  Performs a log-out. The QR-code will be requested upon connecting again.

* `?versions`  
  Show version information.
  
* `?contacts`  
  Request re-download of all contacts. Only affects the buddy list if `fetch-contacts` is set to true.

* `?participants` alias `?members`  
  Request the current list of participants. Can only be used in group chat conversations.

These features are experimental hacks. They have been included due to user requests. Use them with care.

* `?presenceavailable`, `?presenceunavailable`, `?presence`  
  Overrides the presence which is being sent to WhatsApp servers. The displayed connection state may no longer match the advertised connection state. This can be used to appear unavailable while still being able to receive messages for logging or notification purposes. Using this command may result in unexpected behaviour. Use `?presence` (without a suffix) to give back control to the plug-in's internals.

