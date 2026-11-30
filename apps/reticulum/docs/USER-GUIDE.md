# Reticulum: user guide

Back to the [app page](../README.md).

## Install

Settings > Apps once it is published (the package is a draft). By hand: `sudo dpkg -i reticulum_0.3.6_arm64.deb` (or
`_amd64.deb`; the package has one tree of Python for both, and a binary per architecture). The package does not start or
enable the service: the app starts it, and **Keep running** enables it.

## What it does and how to use it

Opening the app starts the service (`systemctl --user start reticulum`) and waits for it with a progress line; if it cannot
start, the page says why and offers **Try again**. Leaving the app stops the service again unless **Keep running** is on. **Messages
are received only while the app is open, unless Keep running is on** (the Messages page says so while it is off).

| Page | What it holds |
|---|---|
| **Home** | the service line (running OK / starting / stopped); **Messages** (*2 new*), **Contacts** (how many), **Connections** (*all off*, *listen only*, *sending* or how many are on), **Status** (*heard 4 this hour*, *none this hour*), **Settings** (*keeps running* / *stops on exit*) |
| **Messages** | one row per conversation, two lines: the name and the time, then the last text (*You: ...* for one you sent; a failed one says so in red) with a count of new ones in an amber pill; **New message** asks who to write to |
| **A conversation** | the messages as bubbles (yours on the right), under each of yours where it stands: *Sending...*, *Delivered 12:34*, *Sent, not confirmed by contact*, or *Failed, contact may be offline* with a **Retry** button (nothing is sent again by itself); the compose row at the bottom with the characters left in it and **Send**; **More** in the header opens the conversation's options |
| **More** | **Contact** (or **Add to contacts** for someone who is not one yet), **Send the failed messages again** (only when there are some), **Delete conversation** (asks first; only on this deck, nothing is sent to the other side) |
| **Contacts** | your contacts (name, *2 new* / *heard 5 min ago* / *not heard yet*), **Add a contact**, **Heard recently**, **My address** |
| **A contact** | when it was heard and on which connection; **Send a message**, **Rename**, **Remove contact** (asks first: only on this deck, and its messages go with it) |
| **Add a contact** | a name (optional) and an address (32 letters and digits, spaces are fine; **Paste address** takes it from the launcher's clipboard; Ctrl+V in the field does the same); **Save contact** is available once the address is complete |
| **Heard recently** | the people your connections heard, newest first, with how long ago; a white dot adds that person with one tap (the heard name, or *Anonymous* with the short address); **Announce myself** |
| **My address** | your name, your address in groups of four (two even lines of four groups where one line does not fit; the page scrolls to the rows under it), **Copy address**, **Announce myself** |
| **Announce myself** | asks first, naming your name and the connections that may send; when no connection may send it shows *No connection is allowed to send* with a row that opens Connections, and sends nothing |
| **Connections** | one row per connection with its state in plain words (*off*, *on, listen only*, *on, sending*, *on, not connected*, *problem*); **Add a connection** |
| **A connection** | **Switch on** (for **Wi-Fi / LAN** it asks first: it makes this deck known to others on the network and may send; Enter alone says no); **Allow sending** (*no* = listen only; turning it on asks first and explains; on a radio it says the rules are yours; **Wi-Fi / LAN has no such row**; an Internet connection that listens only still says hello to its server when it connects, and the page says so); **Problem / details** when something is wrong; the options of its kind (a list the service gives, so the same page serves every kind; radio settings start **not set** in amber, and the app has no presets and no example values: you choose them, and the rules for sending are yours to check); **Remove connection** (asks first). A refusal comes back in plain words (the port is used by another program, a value is out of range, something still has to be set) |
| **Add a connection** | the kind: **Wi-Fi / LAN**, **Internet**, **LoRa radio**, **More...** (the other kinds the service lists); then a short form (name and the kind's fields); **Save connection** creates it **switched off and listen only**. A serial port is chosen from `/dev/serial/by-id` and the `ttyACM` / `ttyUSB` devices, or typed |
| **Status** | this deck (service, address in short form), the connections with their state (a radio also shows the channel busy and noise values when the service reports them), who was heard recently (*Nobody yet* when none) |
| **Settings** | **Keep running** (enables or disables the user service; off by default); **New message alerts** (a message on the screen and a beep for each new message, only while the service runs, so while Keep running is on or the app is open; off by default; the text of the message is never in the alert); **Name** (the name others will see; saving it sends nothing); **My address** (the page above); **Stop the service** (asks first); the on-screen keyboard rule and the version. The list is longer than the screen: it scrolls, and **Stop the service** is below the fold on small screens |

### The length of a message

The compose row counts the **bytes** of what you typed (an accented letter is two, a euro sign three, an emoji four) against what
fits one packet (287; the service says the number, the app asks it once). It reads *287 left*, turns white in bold at 30 or fewer, and
past the limit reads *23 over* in amber with the line *Long messages are slow over radio*: **Send stays enabled**, a long message
is still sent (slowly over a radio link). The service refuses a text over 8192 bytes; the field stops there. Where the keyboard
leaves no room for the warning line (480x320) the amber counter says it and the line is there when the keyboard closes.

### Multitasking

`X-Background=freeze`: while the app is hidden it is stopped and does nothing. The service itself keeps running (it is
its own process), so receiving does not depend on the app being in front. The app polls the service every 3 seconds only
while it is shown.

## Requirements

- Raspberry Pi OS (Debian 13) with a systemd user session: the service is a **user unit** and needs `XDG_RUNTIME_DIR`
  (a normal desktop or console login; a bare `ssh` login without a user manager does not have one, and the app says so).
- `python3` (3.10 or later), `python3-cryptography`, `python3-serial` (installed with the package); `python3-bleak` is
  recommended (Bluetooth radios, not used by this version's pages).
- A USB radio or modem needs the `dialout` group: `sudo usermod -aG dialout $USER`, then log out and in.
- Any screen: no minimum size (the lists scroll); portrait from 480x640 (`X-Portrait=480x640`). Memory: the app is a
  native app (about 13-15 MB); the service is a Python process of about 40 MB with every connection off (PC measurement,
  not a Zero 2 W figure). **Not yet measured on a board.**

## Files the app keeps

The app writes **no file of its own**. What exists is the service's: the Reticulum configuration (`~/.reticulum/config`,
changed only by the connection pages, with a `config.bak` of the last change), the deck's identity and name
(`~/.local/share/reticulum/`), and the socket and state in `$XDG_RUNTIME_DIR/reticulum/`. **Keep running** is the enabled
state of `~/.config/systemd/user/default.target.wants/reticulum.service`. To reset: remove a connection on its page,
or `rm -r ~/.reticulum ~/.local/share/reticulum` with the service stopped (this also deletes the deck's identity).
Package files: [section 9 of the bridge document](../../../docs/dev/reticulum-bridge.md#9-package-p1a-part-2).

## Known limits

- Draft: not published. Earlier draft builds had board QA (see [the changes](CHANGELOG.md)); the current 0.3.6 build at
  the pin `a19b03ee` is not board tested (protocol: [`tests/BOARD-TESTS.md`](../tests/BOARD-TESTS.md)).
- On a 480 px wide screen a long value (a state word such as *on, listen only*) shortens the label to its first letters;
  the value is never cut.
- The kind list shows only what the service can set up; a hand-written connection of another kind is listed and can be
  switched on and off and removed, not edited.
- A name for a connection cannot contain a slash (the service's rule), so the first one is called *Wi-Fi LAN*.
- One instance: if another program already runs the Reticulum shared instance, the service joins it as a client and
  does not hold the serial ports.
- Direct messages only: no groups, no relay servers, no read receipts (*Delivered* means the contact's deck got it, not that it was read), no per-message delete (delete the conversation), no pictures or files.
- **Copy address** and **Paste address** use the launcher's clipboard (`launcher.sock`, verb `clipboard`, launcher contract section 14), only when you press them, and the app never logs the text. On a launcher from before the clipboard (or one that does not answer) the two rows are hidden as soon as that is known, and a press that gets no answer does nothing and says nothing; the address is still shown in groups of four on **My address**, to read out and type. The text fields (name, address, the message) are the shared ones: select with Shift and the arrows, Ctrl+A / C / X / V, double tap for a word, and the small Copy / Cut / Paste bubble that appears only after a finger selection; nothing is drawn or moved when nothing is selected. Reticulum has no terminal-style field, so no field opts out.
- The *Delivered* time is when the confirmation arrived (0.3.4), also after a Retry; messages delivered by an older version show their send time. The bubbles stay in the order they were written.
- A conversation shows its last 60 messages; there is no *earlier messages* button yet. The service keeps up to 2000 per conversation.
- The Add a contact keyboard is the ordinary one (the canvas drew a hexadecimal one with a *Paste* key): the field counts the digits instead.
- Home's Settings row says *keeps running* / *stops on exit*, not the board's *keep running: off*, and its Status row *heard 4 this hour*, not *heard 4 in the last hour*: the longer words cut the row's label to a few letters on a 480 px screen. The Connections row says *listen only* or *sending* without the connection's name (it is on the Connections page).
- The grey dot of an *info* row on the design boards is not drawn: the toolkit's information rows carry no marker (a plain value is grey).
- With the on-screen keyboard up at 480x320 there is room for the compose row and the latest message only; while a message is over the limit the warning about a long message takes that line and the history is hidden until the keyboard closes (0.3.3; it was a cut sliver). The warning wins the room over the history: where the keyboard leaves no room for the latest message under it, that line is dropped (it was a cut sliver).
- On a screen as short as 480x320 Home's hint is one line (*A connection may send. Only what you send goes out.*, *Connections only listen. Nothing is sent.*) so that the five rows stay whole; taller screens keep the two-line hint. A hint on any page now has a full gap of black above its first line.
- **Header titles at 480x320.** The title room (left of the Esc pill) is about 190 px, and the shared header drops the leading crumbs until the rest fits, then cuts the last one with dots. So the contact's page reads the contact's name (a long name ends in dots), Rename reads *<Name> > Rename* when that fits and *Rename* when it does not (the field shows the old name), and Announce myself reads *Announce* (the whole word) where *Announce myself* does not fit. Where a title fits, the crumbs show as before; the name still appears only once.
- **The Esc pill** is the shared header's (`cp0::ui::Page`, the same in every app and in the launcher): 9 mm wide (`cp0_ui_toolbar_key_px`) and as high as the bar's margins allow, which is 30 px of the 40 px bar at 480x320 (about 4.6 mm on the 3.5 in Orange Pi panel). Reticulum does not change it; the More pill copies its height.
- The propagation nodes and the map of the network are later phases.
