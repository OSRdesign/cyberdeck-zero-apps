# Mesh Hop: changes and status history

Back to the [app page](../README.md).

## Test status by version

**Status: early release.** 0.2.2 and 0.3.0 were tested on the deck by the owner with real boards (Seeed XIAO nRF52840 and a
spare XIAO S3 WIO, MeshCore firmware v1.15.0, a board swap included). 0.4.0 is the responsive, touch-complete version; its board
tests are in [`tests/BOARD-TESTS.md`](../tests/BOARD-TESTS.md). The GPS switch of the Position box is not tested on a real board yet.
0.5.0 adds Bluetooth LE and Wi-Fi (TCP) nodes: tested with a simulated BlueZ, a simulated board and the simulator over TCP, **not
yet on a real board** (section N of the board tests). 0.6.0 adds the **CLI** page (the upstream meshcore-cli inside Mesh Hop):
tested with the simulator only, **not yet on a real node** (section 10 of the board tests). 0.7.0 regroups Home (a **Tools** page)
and adds the **Repeater page** (log in to your repeaters and rooms from Contacts): tested with the simulator and the bundled
meshcore-cli only, **not yet on a real node** (section 11 of the board tests). 0.8.1 adds the page's **read-only view** (Status,
Neighbours, Owner, each on a screen of its own): tested with the simulator; its first layout (0.8.0, one list, never published) was
tried by the owner on the deck (section 12 of the board tests). Several MeshCore
features are not there yet (see [Known limits](USER-GUIDE.md#known-limits)).

## What changed in 0.8.3

* **Never the wrong serial port.** Opening a serial port raises DTR (an ESP32-style board resets) and Mesh Hop then writes to it, so
  it must not open a port that is not your MeshCore node. The app never connected by itself from the start page; what changed is the
  automatic choice inside the USB transport (used when no port is named) and the page itself:
  * a port is chosen without asking only when that is **unambiguous**: exactly one serial port, or the port you named
    (`MESHHOP_PORT`, the `port` file), or the board used last time is exactly one of the ports plugged (its USB id and serial number
    are remembered; the "last used" file of 0.8.2 and before holds only `vid:pid`, which still counts when it matches one port);
  * with **several** ports and no such match nothing is opened and nothing is guessed (0.8.2 and before took a board with a
    well-known USB id, then the lowest name). The start page lists them all and says **Several serial devices found: choose your
    MeshCore node.** Two boards with the same USB id and no serial number are asked about too;
  * a port **another program holds open** (a Reticulum daemon, `cat`, a GPS tool) is never opened: its row is dimmed with
    **in use by rnsd** (the program's name) and choosing it says **This port is used by rnsd. Close that program first.** Mesh Hop's
    own handle does not count; processes of other users cannot be seen and count as not busy.
* BLE and IP nodes, the baud rate and the DTR handling are unchanged.

## What changed in 0.8.2

* Rebuilt for the new launcher strip (SSH indicator slot). No other change.

## What changed in 0.8.1

* **Repeater page: Status, Neighbours and Owner** (report 036, second part), as a **hub and three screens**. The page itself is
  the hub: its bar is **Log in** / **Log out** and **More**; under ACCESS (as before) a section **READ** has three rows with a
  chevron, each with a one-line summary at the right: **Status** ("4.12 V · up 3 d 4 h"), **Neighbours** ("12 heard · newest 12 s
  ago"), **Owner** ("Alex · fw 1.12.0"), or "not read yet", "needs login", "no answer", "firmware too old", "waiting… up to 12 s".
  A row (a tap on it selected, or Enter) opens that section's **screen**: the header "Hilltop repeater > Status", the line under it
  "read 14:02 · tap Refresh to read again" (or "waiting… up to 12 s", or what went wrong), **one button, Refresh** (**Cancel** while
  a read runs; `R` or Ctrl+R), and the section's rows:
  * **Status** (guest or admin): battery, uptime, noise floor, last RSSI / SNR, packets received / sent, flood / direct received
    and sent, airtime TX / RX, duplicates, RX errors (newer repeaters), TX queue; a room: its posts stored / pushed.
  * **Neighbours** (guest or admin): the repeaters it hears at zero hop, newest first, by their name in your Contacts (else `<` and
    their key prefix; "(ambiguous 2)" when two contacts start the same), with SNR and when; **More neighbours** reads the next
    page while some remain ("14 of 22 shown").
  * **Owner**: logged in, the owner's name, the repeater's **firmware version** and its owner info; not logged in, **Read owner
    (direct route)** asks without a login, only when the route is direct (the repeater answers that 4 times in 3 minutes, for
    everyone together); on a flood route "Log in to read".
* **What is read when**: the **status once by itself** right after a successful login (guest or admin); a screen never read is
  read **by itself once** when you open it (logged in); after that, **Refresh** on its screen. The hub's **More > Refresh all** (or
  `R` on the hub) reads Status, then Neighbours, then Owner, one after the other (their summaries show it; a section without an
  answer is marked and the next one still goes; a lost login, a lost link or the CLI stop the chain; "Stop reading" there, or
  leaving the page, cancels). No automatic retry, no confirmation box. Esc on a screen goes back to the hub; what was read stays
  while the page is open; leaving it, Log out and a new login clear it.
* `R` on the Repeater page was Reset path in 0.7.2: Reset path stays in **More**, and Ctrl+R in the login box. More's order:
  Details, Open in CLI, Reset path, **Refresh all**, Forget password (last).
* When the node learns a new route to a contact (a login or a request that went by flood brought one back), Mesh Hop reads that
  contact again: the route line and Read owner (direct route) follow at once.
* A login to a repeater or room older than v1.9.0 now shows **Admin** for an admin (0.7 showed Guest); when an old node's answer
  carries no role at all the page says "Logged in" instead of guessing.
* 0.8.0 was never published: it had the three sections in the page's one list, with a Refresh on the bar that read the section of
  the selected row; after his test on the deck the owner chose the hub and a screen per section.

## What changed in 0.7.2

* **Repeater page**: the login box now shows the **route** under its title ("Route: direct, 2 hops", or "Route: flood: the login
  goes to the whole mesh"), since the box covers the page's own line. **Reset path** forgets the node's stored route to that
  repeater (MeshCore's reset path: the next message goes by flood): a button at the right of "Remember on this deck" in the login
  box when a route is known (Ctrl+R), and in the page's More (or `R`, until 0.8.1), before or after logging in. No confirmation box; the box or the status line
  says "Path reset: the next message goes by flood" and the route lines change to flood.
* **More** of the Repeater page, new order: Details, Open in CLI, Reset path, Forget password (only when one is saved) last.
* **CLI**: the **To…** button, its picker and Ctrl+T are gone: pick a repeater in Contacts (a tap on it, More > **Open in CLI**), or
  type `to <name>`; the entry line has the room. Opened from Tools, the status line says so until you send a line. The automatic
  `to <its key>` of Open in CLI shows as "to Hilltop repeater <909192" instead of the 64 hex digits (it still sends the full key).
* (0.7.1's fixes are below: no deck reset when a USB node is chosen, no stale USB node name.)

## What changed in 0.7.1

* On the Pi Zero 2 W the whole deck reset when a USB node was chosen with 0.6.0 and 0.7.0 (0.5.3 connected fine). The only new
  work at that moment was the CLI's background warm-up (`meshcore-cli -v`, Python compiling its files for 10-20 s), started as
  soon as a node connected. It now runs only when the CLI page is opened, at the lowest CPU and disk priority, and the first
  session waits for it. `MESHHOP_NO_WARMUP=1` skips it. (Why the deck reset under that load is not known yet.)
* **Choose a node**: a USB row no longer shows the name of the board that was on that port before. The name learned on a port is
  kept with the USB identity of the device that answered (USB id and serial number) and shown only while that device is plugged
  there; another board shows its USB name until it has answered once.

## What changed in 0.7.0

* **Home**: Chats, Contacts, **Tools**, Settings, Node. **Tools** holds Nearby, the Packet log, Statistics and the CLI: the CLI row
  of Home and the Statistics and Packet log rows of Settings moved there (the pages themselves did not change). Tab / Shift+Tab go
  Chats, Contacts, Tools, Settings in a loop.
* **Contacts**: the bar is **Search**, Filter, Sort, More. Search (or `/`) finds a part of the name in any case, or `<` and the start
  of the key (`<9a3f`), as the official app does. A tap on the selected row now opens it **by its type**: a repeater or a room its
  **Repeater page**, a chat contact its conversation, a sensor its details. A 3 s hold on a row (or `I`) opens its **Options**:
  Manage, Message, Details, Groups, Delete. More keeps Nearby (and `N`).
* **Repeater page** (report 036, first part): log in to a repeater or room with its password (masked; **Remember on this deck**
  keeps it in the CLI's own password file, so the CLI's `login` asks nothing either) or as a **guest** (a blank password); the page
  shows the role since when, the repeater's clock against the deck's, **Log out**, and **More**: **Open in CLI** (meshcore-cli
  already on that repeater, admin commands work with no `login` typed), Forget password, Details. Status, neighbours and owner come
  in the next version.
* **CLI** (removed in 0.7.2): **To…** (beside Help, or Ctrl+T) picks a repeater or room from the contacts with the same Search and types `to <its full
  key>`: two contacts of the same name, a name with spaces or one that looks like a key can no longer pick the wrong node. Its Esc
  goes back to Tools (or to the Repeater page it was opened from).
* **Settings**: a first section **MY CONTACT**: the node's name (a link to RADIO > Node name) and its public key (Enter shows the
  whole 64 hex digits).

## What changed in 0.6.0

* **CLI** (Home > CLI): the upstream **meshcore-cli 1.6.6** runs inside Mesh Hop on the node in use, for example to log in to
  your repeaters and administer them; Chats keep their messages meanwhile. A Help page lists the common commands and the
  dangerous ones. See [CLI](USER-GUIDE.md#cli).
* The package bundles meshcore-cli and its Python libraries in `/opt/mesh-hop/cli` and now depends on `python3 (>= 3.10)`,
  `python3-requests` and `python3-serial`.

## What changed in 0.5.3

* Rebuilt against launcher v0.8.5 (`d0cb456`): battery in the header, Wi-Fi interface lookup (not only `wlan0`), the
  launcher's status feed. No other change.

## What changed in 0.5.2

* Rebuilt on launcher v0.8.1 (`2b1a070`), no behaviour change intended. The toolkit changed under it: upstream
  decoupling, time zone and Settings work, the x86 port; nothing the app uses was removed.

## What changed in 0.5.1

* **Multitasking** (`X-Background=run`; APP-CONTRACT section 13 of the launcher; [guidelines](../../../docs/APP-GUIDELINES.md#multitasking-hidden-and-shown-again-x-background)): under a launcher with multitasking on, Super, Alt+Tab or three
  fingers held leave Mesh Hop open in the background **still receiving**: the link (USB, Bluetooth or Wi-Fi) and the
  history go on, nothing is drawn and no page is rebuilt, and a message that arrives counts as unread even in the
  conversation left open; its card in the switcher brings it back with the new messages and counts. An older
  launcher, or multitasking off: as before.

## What changed in 0.5.0

* **Choose a node**: the app opens on one list of every way to reach a node: the **USB** boards plugged in, the **Bluetooth LE**
  nodes a short scan hears (with their signal as bars), and the nodes **added by IP address** (MeshCore's Wi-Fi interface, TCP
  port 5000). **Nothing connects by itself**: the node chosen last is highlighted, a tap on it (or Enter) connects, then Home.
  Home has a fourth row, **Node** (the node in use and how it is reached), that opens the page again.
* **Bluetooth LE**: pairing with the node's PIN (a box asks it when the node asks), the deck's Bluetooth keyboard keeps working
  (Mesh Hop never takes the launcher's pairing role), the link comes back by itself when the node does. The first scan asks
  first (Bluetooth shares the radio with the keyboard and Wi-Fi); scans run only while the page is open.
* **Wi-Fi (TCP)**: add a node by its IP address (and port when not 5000); never a hang: a node that does not answer is reported
  after 5 s.
* The package recommends `bluez` (without it, USB and IP work and the page says Bluetooth is not available).

## What changed in 0.4.1

* Built on the launcher's newer `cp0_lvgl` (commit `f35c2d6`): its buttons use the shared 7 mm minimum tap target, as Mesh
  Hop's own controls already did. The header Esc keeps its 9 mm size (it is not on the 7 mm target).
* **Pointer navigation**: with Settings > System > Pointer navigation on (off by default), a trackpoint, trackball or mouse moves
  through Mesh Hop like the arrow keys, a click is Enter and a held click is Ctrl+O (a chat's options).

## What changed in 0.4.0

* **Any screen from 640x480 up** (tested in the simulator at 640x480, 800x480, 720x720, 1024x600 and 1280x720): every page is laid
  out from the launcher's layout tokens; 0.3.0 was a fixed 640x480 picture.
* **Home list** (Chats, Contacts, Settings) instead of the tab row, and the launcher's **page header** with its **Esc** button on
  every page; the Esc of Home asks *Quit Mesh Hop?*, so a touch-only board can leave the app.
* **On-screen keyboard** when no keyboard is connected (the launcher's shared rule). 0.3.0 typed with a physical keyboard only.
* **Chats**: one pane at 640x480 (the list, then the conversation as its own page), two panes where both fit; a *Search* / *Add
  channel* bar; **hold a chat** (or Ctrl+O) for its options; a compose view while the on-screen keyboard is up.
* **Contacts**: a list with a **Filter / Sort / More** bar instead of the table and its filter chips; *More* holds *Send advert*
  (flood or zero-hop), *Nearby* and *Manage contacts*.
* The launcher's dialogs for every box, menu, question and editor; rows show what can be tapped (chevron, grey information,
  action dot).
* Built on the shared app platform (`apps/_common`) and the launcher's `cp0_lvgl`, with the shared headless harness and scenes.
