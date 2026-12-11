#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Writes the scenes of the T114 pages (tests/scenes/qa-t114-*.scene, qa-small-t114-*.scene, qa-narrow-t114-*.scene): one per screen or state of
the design canvas "Deck Atlas P2 'T114 waypoints'" (docs/decisions.md, "T114 waypoints, P2"), at the QA sizes (640x480 800x480 480x480 720x720 480x640
480x800), at 480x320 with ppmm 630 and at 320x480 with ppmm 630. Everything is synthetic: the places are made up round the demonstration GPS's point
(DECKATLAS_PLACES, src/core/places_demo.cpp) and the T114 is the scripted one of the harness (DECKATLAS_T114, src/ui/atlas_t114_demo.hpp: compiled only
into the harness build, never into the device build).
    python3 -I tests/tools/gen_t114_scenes.py        (run from the app folder; the scene files are committed)
"""
import os

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "scenes")
GROUPS = [("qa", "640x480 800x480 480x480 720x720 480x640 480x800", None),
          ("qa-small", "480x320", 630),
          ("qa-narrow", "320x480", 630)]
PREFIXES = ("qa-t114-", "qa-small-t114-", "qa-narrow-t114-")


def W(*texts):
    return ['expect whole "%s"' % t for t in texts]


def T(*texts):
    return ['expect text "%s"' % t for t in texts]


def WIF(*texts):
    return ['expect wholeif %s' % " ".join('"%s"' % t for t in texts)]


def TP(text):
    return ['expect textpart "%s"' % text]


def NT(*texts):
    return ['expect notext "%s"' % t for t in texts]


SCENES = []


def scene(name, title, steps, t114="ok", places="", gps=False, feed="fix3d", extra=None, device=True, gps_source="usb", view=16, lifecycle=False):
    env = {}
    if device:
        env["DECKATLAS_BLE_DEVICE"] = device if isinstance(device, str) else "T114-GPS"
    if t114:
        env["DECKATLAS_T114"] = t114
    if places:
        env["DECKATLAS_PLACES"] = places
    env.update(extra or {})
    SCENES.append(dict(name=name, title=title, env=env, steps=steps, gps=gps, feed=feed, gps_source=gps_source, view=view, lifecycle=lifecycle))


DOWN = "key down"
UP = "key up"
FIX = "wait 2800"      # the GPS has a fix, the places are read
LINK = "wait 2600"     # the T114 page: the link is up and HELLO answered (the scenes' T114 answers at once)
CARD_ROWS = WIF("Send places to BLE GPS", "Receive from BLE GPS", "Back up the BLE GPS to a file", "Send places", "Receive", "Back up to a file", "Back up")   # the full words, or the shorter ones where they do not fit (t114_label)
BOX_ON = "☑ "
BOX_OFF = "☐ "


ALL_SIZES = ["640x480", "800x480", "720x720", "480x640", "480x800", "480x480", "480x320", "320x480"]


def row_tap(full, short=None, times=1, short_sizes=("480x480",)):
    """A tap on a list row by its words; where the row would be cut with dots (the sizes in short_sizes) it uses its shorter words (core: t114_label).
    The first tap on a row that is not highlighted selects it, the second acts."""
    out = []
    others = ",".join(z for z in ALL_SIZES if z not in short_sizes)
    for i in range(times):
        if i:
            out.append("wait 400")   # the first tap scrolls the row into place: the second must find it there
        if short and short != full:
            out.append('@%s tap "%s"' % (others, full))
            out.append('@%s tap "%s"' % (",".join(short_sizes), short))
        else:
            out.append('tap "%s"' % full)
    return out


NOT_SQ = ",".join(z for z in ALL_SIZES if z != "480x480")
def nsq(lines):
    """The lines at every size but the square one: a list scrolled by keys shows a part of a row at one edge, which the harness's size check counts under ROW (480x480 has a list of about one row)."""
    return ["@%s %s" % (NOT_SQ, l) for l in lines]


# where t114_label takes the shorter words (the "BLE GPS" words of 0.6.0 are longer than the "T114" ones): seen in the page-ok renders
SEND_SHORT = ("480x480", "480x640", "480x800", "640x480", "320x480")
RECV_SHORT = ("480x480", "320x480")
BACKUP_SHORT = ("480x480", "480x640", "480x800", "640x480", "720x720", "320x480")
SEND_ROW = lambda short=SEND_SHORT: row_tap("Send places to BLE GPS", "Send places", 1, short)          # the first row is highlighted already: one tap acts
# the Send row's value (a count, or none on a dimmed row) takes room too, so the words differ by state: not connected (no value) keeps the full words at
# 640x480 and 480x800; with the 15 places of the "t114" scenario they stay full at 480x800
SEND_SHORT_OFF = ("480x480", "480x640", "320x480")
SEND_SHORT_15 = ("480x480", "480x640", "640x480", "320x480")
RECV_ROW = lambda: row_tap("Receive from BLE GPS", "Receive", 2, RECV_SHORT)
BACKUP_ROW = lambda: row_tap("Back up the BLE GPS to a file", "Back up to a file", 2, BACKUP_SHORT)


def to_t114_key():
    return ["keyboards 1", "key t", LINK]


MENU_TO_T114 = 4   # Places, Tracks, Record track, Routes (0.7.0), BLE GPS waypoints: below the sheet's edge on some screens, so the keys bring it up


def to_t114_touch():
    # a highlighted row acts on the first tap
    return ['tap "Menu"', "wait 500"] + [DOWN] * MENU_TO_T114 + ["wait 400", 'tap "BLE GPS waypoints"', LINK]


# ---------------------------------------------------------------------------------------------------- entry points
scene("menu", "Map menu with the BLE GPS waypoints row (keyboard: key T), then the page", ["wait 1800", "keyboards 1", "key ctrl+o", "wait 600", "shot 01-menu"] +
      T("Places (47)", "Esc closes") + WIF("BLE GPS waypoints", "Add here", "Follow me") + [DOWN] * MENU_TO_T114 + ["wait 400", "shot 01b-row"] + T("BLE GPS waypoints") +
      ["key esc", "wait 400", "key t", LINK, "shot 02-page"] + T("Connected") + CARD_ROWS,
      places="n47", gps=True)
scene("menu-touch", "Map menu opened by the Menu button (no key letters), the row opens the page", ['wait 1800', 'tap "Menu"', "wait 600", "shot 01-menu"] +
      T("Places (47)") + WIF("BLE GPS waypoints") + [DOWN] * MENU_TO_T114 + ["wait 400", 'tap "BLE GPS waypoints"', LINK, "shot 02-page"] + T("Connected") + CARD_ROWS +
      ["key esc", "wait 600", "shot 03-back-on-map", "expect noquit"], places="n47", gps=True)
OPEN_CAFE = ["key p", "wait 700", 'tap "Cafe"', "wait 400", 'tap "Cafe"', "wait 600"]   # the Sort row is highlighted first: the first tap selects, the second opens
scene("place-row", "Place page: the Send to BLE GPS row after Edit position; Enter opens the T114 page, which goes on to the preview of this place", ["wait 1500"] + OPEN_CAFE +
      [DOWN, DOWN, DOWN, "wait 400", "shot 01-place"] + WIF("Show on map", "Rename", "Edit position", "Send to BLE GPS", "Delete") + ["key enter", "wait 800", "shot 02-connecting"] +
      ["wait 2800", "shot 03-preview"] + T("Cancel", "Send 1") + TP("of 1 place") + ["key esc", "wait 800", "shot 04-back-on-the-place"] + WIF("Send to BLE GPS"),
      places="sample", t114="empty")
scene("place-key", "Place page: Ctrl+S sends this place (the T114 page, then the preview)", ["wait 1500"] + OPEN_CAFE + ["keyboards 1", "key ctrl+s", "wait 3600", "shot 01-preview"] +
      T("Send 1", "Cancel") + TP("of 1 place") + ["key esc", "wait 800", "shot 02-back"] + WIF("Send to BLE GPS"), places="sample", t114="empty")
scene("list-sheet", "Places list: the row options hold Send to BLE GPS (Ctrl+S); the key sends that place; the sheet scrolls by a row or two on the small screens", ["wait 1500", "keyboards 1", "key p", "wait 700", DOWN, DOWN, "key ctrl+o", "wait 600",
      "shot 01-sheet"] + T("Car park", "Show on map", "Esc closes") + ["key esc", "wait 400", "key ctrl+s", "wait 3600", "shot 02-preview"] +
      T("Send 1") + TP("of 1 place") + ["key esc", "wait 800", "shot 03-back-in-the-list"] + TP("9 of 2000 places"), places="sample")
scene("list-sheet-touch", "Places list without a keyboard: the hold's sheet has Send to BLE GPS, no key hint", ["wait 1500", "key p", "wait 700", 'hold "Cafe" 3400', "wait 600", "shot 01-sheet"] +
      T("Cafe", "Show on map") + NT("Ctrl+S") + ['dragon "Export this place" -0.2', "wait 400", "shot 01b-scrolled", 'tap "Send to BLE GPS"', "wait 400", 'tap "Send to BLE GPS"', "wait 3600", "shot 02-preview"] + T("Send 1"), places="sample", t114="empty")

# ---------------------------------------------------------------------------------------------------- the T114 page and its states
scene("page-ok", "T114 page, connected: the card (firmware, waypoints, free space; no battery line), three rows", ["wait 900"] + to_t114_key() + ["shot 01-page"] +
      T("T114-GPS", "Connected", "Firmware", "0.11.0", "Waypoints", "8 of 128", "Free space", "159.0 KB") + NT("Battery") + CARD_ROWS +
      TP("47") + ["key esc", "wait 600", "shot 02-back"], places="n47")
scene("page-battery", "T114 page with the Bluetooth GPS on for the same T114: the battery line is shown", ["wait 3500"] + to_t114_key() + ["shot 01-page"] +
      T("T114-GPS", "Connected", "Battery", "95 %") + CARD_ROWS, places="sample", gps=True, gps_source="ble", extra={"DECKATLAS_BLE": "fix"})
scene("page-battery-usb", "T114 page while the GPS is a USB receiver (no Bluetooth GPS session): no battery line", ["wait 3500"] + to_t114_key() + ["shot 01-page"] + T("T114-GPS", "Connected") + NT("Battery") + CARD_ROWS,
      places="sample", gps=True, gps_source="usb", extra={"DECKATLAS_BLE": "fix"})
scene("page-old", "T114 page on firmware 0.10.0", ["wait 900"] + to_t114_key() + ["shot 01-page"] + T("Connected", "0.10.0") + CARD_ROWS, t114="old", places="n47")
scene("page-connecting", "T114 page while the link comes up: Connecting, the rows dimmed; a press says why", ["wait 900"] + to_t114_key() + ["shot 01-page"] +
      T("Connecting...", "Trying the remembered BLE GPS. A few seconds.") + CARD_ROWS + ["key enter", "wait 500", "shot 02-notice"] + TP("Trying the remembered BLE GPS"), t114="connecting", places="n47")
scene("page-off", "T114 page, the T114 does not answer: Not connected (amber), the rows dimmed, a press shows the help as a notice", ["wait 900"] + to_t114_key() + ["shot 01-page"] +
      T("Not connected") + TP("Switch the BLE GPS on and keep it close.") + CARD_ROWS + ["key enter", "wait 500", "shot 02-notice"] + TP("Atlas tries again every few seconds."), t114="off", places="n47")
scene("page-inuse", "T114 page, another device holds the T114: In use by another device; a press asks in a dialog", ["wait 900"] + to_t114_key() + ["shot 01-page"] +
      T("In use by another device") + TP("The BLE GPS talks to one device at a time.") + ["key enter", "wait 600", "shot 02-dialog"] + T("BLE GPS in use", "OK", "Try again") +
      TP("Another device is connected to the BLE GPS.") + ["key esc", "wait 500", "shot 03-closed"] + NT("BLE GPS in use"), t114="inuse", places="n47")
scene("page-btoff", "T114 page, Bluetooth off: red state, a press asks in a dialog", ["wait 900"] + to_t114_key() + ["shot 01-page"] + T("Bluetooth is off") + TP("Switch it on in Settings > Bluetooth.") +
      ["key enter", "wait 600", "shot 02-dialog"] + T("Bluetooth is off", "OK") + TP("Atlas does not switch it on."), t114="btoff", places="n47")
scene("page-none", "T114 page, no T114 chosen: the card says where to choose it; a press asks in a dialog", ["wait 900"] + to_t114_key() + ["shot 01-page"] +
      T("No device", "No BLE GPS chosen") + TP("Pair the BLE GPS in Settings > Bluetooth, then choose it in Settings > GPS receiver > Device.") + ["key enter", "wait 600", "shot 02-dialog"] +
      T("No BLE GPS chosen", "OK") + TP("Pair the BLE GPS in Settings > Bluetooth. Then choose it"), t114="ok", places="n47", device=False)
scene("page-unpaired", "T114 page, the T114 is not paired in the launcher", ["wait 900"] + to_t114_key() + ["shot 01-page"] + T("Not paired") + TP("Pair the BLE GPS in Settings > Bluetooth, then open this page again."),
      t114="unpaired", places="n47")
scene("page-fwold", "T114 page, firmware older than 0.10.0: Firmware too old; a press says which firmware", ["wait 900"] + to_t114_key() + ["shot 01-page"] + T("Firmware too old") +
      ["key enter", "wait 600", "shot 02-dialog"] + T("Firmware too old", "OK") + TP("This T114 has firmware 0.9.2. Atlas needs 0.10.0 or newer to send places."), t114="fwold", places="n47")
scene("page-touch", "T114 page by touch: a tap on a dimmed row (not connected) shows the help", ["wait 900"] + to_t114_touch() + ["shot 01-page"] + T("Not connected") +
      SEND_ROW(SEND_SHORT_OFF) + ["wait 500", "shot 02-notice"] + TP("Switch the BLE GPS on and keep it close"), t114="off", places="n47")

# ---------------------------------------------------------------------------------------------------- send: choose, pick
scene("send-choose", "Send, step 1: which places (All, the map view, pick); the line at the bottom", ["wait 2800"] + to_t114_key() + ["key enter", "wait 700", "shot 01-choose"] +
      T("WHICH PLACES?", "All places", "47") + WIF("Places on the map view", "Pick places") + TP("You see what will be sent before anything is written.") + WIF("T114-GPS: connected, 8 of 128", "connected, 8 of 128", "8 of 128") + TP("8 of 128") + TP("Ctrl+S send"),
      places="n47", gps=True)
scene("send-choose-touch", "Send, step 1 by touch: no key hint at the bottom", ["wait 2800"] + to_t114_touch() + SEND_ROW() + ["wait 700", "shot 01-choose"] +
      T("WHICH PLACES?", "All places") + WIF("T114-GPS: connected, 8 of 128", "connected, 8 of 128", "8 of 128") + TP("8 of 128") + NT("Ctrl+S send"), places="n47", gps=True)
scene("send-pick-keys", "Send, step 1: pick places by keys (Space toggles, Ctrl+A all or none, Tab to the buttons, Enter on Next)", ["wait 2800"] + to_t114_key() +
      ["key enter", "wait 600", DOWN, DOWN, "key enter", "wait 700", "shot 01-pick"] + TP("0 picked of 47") + TP("Space picks") + T("Cancel", "All", "Next, 0") +
      ["key space", DOWN, DOWN, "key space", "wait 400", "shot 02-two-picked"] + TP("2 picked of 47") + T("Next, 2") + ["key ctrl+a", "wait 400", "shot 03-all", "expect text \"None\""] + TP("47 picked of 47") +
      ["key ctrl+a", "wait 400", "shot 04-none", "expect text \"All\""] + TP("0 picked of 47") + ["key enter", "wait 300", "shot 05-enter-with-none"] + T("Next, 0") + TP("0 picked of 47") +
      ["key space", "key tab", "key tab", "key tab", "wait 300", "shot 06-ring-on-next"] + T("Next, 1") + ["key enter", "wait 3000", "shot 07-preview"] + T("Send 1", "Cancel") + TP("of 1 place") +
      ["key esc", "wait 700", "shot 08-back-on-pick"] + TP("1 picked of 47"), places="n47", gps=True)
scene("send-pick-touch", "Send, step 1: pick places by touch (a tap toggles a box at once), the buttons", ["wait 2800"] + to_t114_touch() + SEND_ROW() + ["wait 600"] +
      row_tap("Pick places", None, 2) + ["wait 700", "shot 01-pick"] + TP("0 picked of 47") + NT("Space picks") + T("Cancel", "All", "Next, 0") +
      ['tap "%sCafe"' % BOX_OFF, "wait 300", 'tap "%sCar park"' % BOX_OFF, "wait 300", "shot 02-two-picked"] + TP("2 picked of 47") + T("%sCafe" % BOX_ON, "Next, 2") +
      ['tap "%sCafe"' % BOX_ON, "wait 300", "shot 03-one-unpicked"] + TP("1 picked of 47") + ['tap "All"', "wait 400", "shot 04-all"] + TP("47 picked of 47") + T("None") +
      ['tap "None"', "wait 400"] + TP("0 picked of 47") + ['tap "%sCar park"' % BOX_OFF, "wait 300", 'tap "Next, 1"', "wait 3200", "shot 05-preview"] + T("Send 1", "Cancel") + ['tap "Cancel"', "wait 700", "shot 06-back"] + TP("1 picked of 47"),
      places="n47", gps=True)

# ---------------------------------------------------------------------------------------------------- send: the preview
PREVIEW_BASE = ["wait 2800"] + to_t114_key() + ["key enter", "wait 600", "key enter", "wait 3600"]   # All places


def preview_checks():
    return (T("12 to send", "New", "Name cut to 24 bytes", "Already there", "Skipped", "Cancel", "Send 12") + TP("of 15 places") +
            nsq(['expect text "No room (128 limit)"']))   # the square screen's compact card leaves out the zero counts


scene("send-preview", "Send, step 2: the preview (mandatory): the counts, the groups, the cut names; the focus is on Send", PREVIEW_BASE + ["shot 01-preview"] + preview_checks() +
      WIF("Bench by the river", "Bakery", "was 63 bytes") + nsq(["key down", "key down", "key down", "wait 400", "shot 02-scrolled"]) + ["key tab", "wait 300", "shot 03-ring-on-cancel"] +
      ["key right", "wait 300", "shot 04-ring-on-send", "key left", "key esc", "wait 700", "shot 05-back-on-choose"] + T("WHICH PLACES?", "All places"), places="t114", gps=True)
scene("send-preview-touch", "Send, step 2 by touch: the Cancel and Send buttons", ["wait 2800"] + to_t114_touch() + SEND_ROW(SEND_SHORT_15) + ["wait 600", 'tap "All places"', "wait 3600",
      "shot 01-preview"] + preview_checks() + ['tap "Cancel"', "wait 700", "shot 02-back-on-choose"] + T("WHICH PLACES?", "All places"), places="t114", gps=True)
scene("send-preview-noroom", "Send preview with the T114 nearly full (126 of 128): the first two are sent, the rest is No room, the note says so", PREVIEW_BASE + ["shot 01-preview"] +
      T("2 to send", "Send 2", "No room (128 limit)") + TP("of 15 places") + TP("Room for 2 only. The first 2 are sent, in list order.") + nsq(["key down", "key down", "key down", "key down", "wait 400", "shot 02-scrolled"]),
      t114="full", places="t114", gps=True)
scene("send-preview-old", "Send preview on firmware 0.10.0: the amber note, the same counts", PREVIEW_BASE + ["shot 01-preview"] + T("12 to send", "Send 12") +
      TP("T114 firmware 0.10.0 keeps no time. Places are sent without it. Update to 0.11 to keep it."), t114="old", places="t114", gps=True)
scene("send-preview-none", "Send preview with nothing to send (everything is there): Send 0 is dimmed, Cancel has the focus", ["wait 2800"] + to_t114_key() +
      ["key enter", "wait 600", DOWN, DOWN, "key enter", "wait 700", "key space", DOWN, DOWN, DOWN, DOWN, "key space", "wait 300", "shot 01-picked", "expect text \"Next, 2\""] +
      ["key tab", "key tab", "key tab", "key enter", "wait 3600", "shot 02-preview"] + T("Nothing to send", "Send 0", "Cancel") + TP("of 2 places") + ["key enter", "wait 700", "shot 03-cancel-went-back"] + TP("2 picked of 9"),
      places="sample", gps=True)
scene("send-preview-nofull", "Send preview with a full T114 (128 of 128): nothing to send, the note says what to do", PREVIEW_BASE + ["shot 01-preview"] + T("Nothing to send", "Send 0") +
      TP("No room on the BLE GPS. Delete waypoints on the BLE GPS to make room."), t114="fullstore", places="t114", gps=True)

# ---------------------------------------------------------------------------------------------------- send: progress and results
SEND = ["wait 2800"] + to_t114_key() + ["key enter", "wait 600", "key enter", "wait 3600"]
scene("send-done", "Send: progress, then the result dialog (zero counts left out), then the T114 page with the new count", SEND + ["shot 01-preview", "key enter", "wait 900", "shot 02-progress"] +
      T("Sending to the BLE GPS", "Cancel", "Now") + TP(" of 12") + TP("Esc cancels") + ["wait 6500", "shot 03-result"] + T("Sent", "OK") + TP("12 sent, 2 already there, 1 skipped.") +
      ["key enter", "wait 2200", "shot 04-page"] + T("Connected") + TP("20 of 128") + CARD_ROWS, t114="ok+slow", places="t114", gps=True)
scene("send-done-touch", "Send by touch: Send 12, the progress, the result", ["wait 2800"] + to_t114_touch() + SEND_ROW(SEND_SHORT_15) + ["wait 600", 'tap "All places"', "wait 3600",
      'tap "Send 12"', "wait 900", "shot 01-progress"] + T("Sending to the BLE GPS", "Cancel") + ["wait 6500", "shot 02-result"] + T("Sent", "OK") + ['tap "OK"', "wait 2200", "shot 03-page"] + TP("20 of 128"),
      t114="ok+slow", places="t114", gps=True)
scene("send-cancel", "Send: Esc cancels between two places; Stopping..., then the result says what was sent", SEND + ["key enter", "wait 1500", "key esc", "wait 400", "shot 01-stopping"] + T("Stopping...") +
      TP("after this place") + ["wait 1800", "shot 02-cancelled"] + T("Cancelled", "OK") + TP("The rest was not sent. Sending again is safe.") + ["key enter", "wait 2200", "shot 03-page"] + T("Connected"),
      t114="ok+slow", places="t114", gps=True)
scene("send-lost", "Send: the link goes down half-way: Link lost, the count that is stored, Send again goes to a new preview", SEND + ["key enter", "wait 4500", "shot 01-lost"] + T("Link lost", "Close", "Send again") +
      TP("of 12 sent; the rest was not sent. Sending again is safe.") + ["key esc", "wait 800", "shot 02-closed", "wait 3000", "shot 03-page"] + CARD_ROWS +
      ["key enter", "wait 3000", "shot 04-after-try"], t114="lost", places="t114", gps=True)
scene("send-lost-again", "Send: Send again after the link was lost goes back to the preview, which counts what arrived as Already there", SEND + ["key enter", "wait 4500", "shot 01-lost"] + T("Link lost", "Send again") +
      ["key enter", "wait 7500", "shot 02-preview-again"] + T("Cancel") + TP("of 15 places"), t114="lost", places="t114", gps=True)
scene("send-full", "Send: the T114 answers FULL after the first place: No room on the BLE GPS, what was sent is said", SEND + ["key enter", "wait 4500", "shot 01-full"] + T("No room on the BLE GPS", "OK") +
      TP("sent. It holds 128 waypoints and all are used.") + ["key enter", "wait 2200", "shot 02-page"], t114="ok+fullreply", places="t114", gps=True)
scene("send-readlost", "Send: the link goes down while the T114 is read: Link lost, nothing was changed", SEND[:-1] + ["wait 2500", "shot 01-lost"] + T("Link lost", "OK") + TP("The link went down while reading. Nothing was changed.") +
      ["key enter", "wait 1500", "shot 02-page"] + CARD_ROWS, t114="readlost", places="t114", gps=True)
scene("send-reading", "Send: reading the T114 (Cancel goes back to the T114 page)", ["wait 2800"] + to_t114_key() + ["key enter", "wait 600", "key enter", "wait 300", "shot 01-reading"] + T("Reading the BLE GPS", "Cancel") +
      TP("Esc cancels") + ["key esc", "wait 1500", "shot 02-cancelled"] + CARD_ROWS, t114="ok+slow", places="t114", gps=True)

# ---------------------------------------------------------------------------------------------------- receive
RECV = ["wait 900"] + to_t114_key() + [DOWN, "key enter", "wait 700"]
RECV_CARD = T("5 to add", "New", "Marks made on the BLE GPS", "Already here", "No position", "Cancel", "None", "Add 5 to Places") + TP("of 8 on the BLE GPS")
scene("recv-reading", "Receive: reading the T114, page by page", ["wait 900"] + to_t114_key() + [DOWN, "key enter", "wait 300", "shot 01-reading"] + T("Reading the BLE GPS", "Cancel") + TP(" of 8") + ["wait 6000", "shot 02-preview"] + T("5 to add"),
      t114="ok+slow", places="sample")
scene("recv-preview", "Receive: the preview and pick: New and marks ticked, already here and no position greyed", RECV + ["shot 01-preview"] + RECV_CARD + WIF("Lookout post", "Water point", "Mark 3", "2026-12-05 14:20", "already here", "no position") +
      ["key down", "key space", "wait 300", "shot 02-unticked"] + T("4 to add", "Add 4 to Places", "All") + ["key ctrl+a", "wait 300", "shot 03-all"] + T("5 to add", "None", "Add 5 to Places") +
      ["key ctrl+a", "wait 300", "shot 04-none"] + T("0 to add", "All", "Add 0 to Places") + ["key ctrl+a", "wait 300", "shot 05-all-again"] + T("5 to add", "None"),
      places="sample")
scene("recv-keys", "Receive by keys: Tab to the buttons, Left and Right between them, Up back to the list, Enter on Add", RECV + ["key tab", "wait 300", "shot 01-ring-on-cancel"] + ["key right", "key right", "wait 300", "shot 02-ring-on-add"] +
      ["key up", "wait 300", "key space", "wait 300", "shot 03-list-unticked-first"] + T("4 to add") + ["key enter", "wait 900", "shot 04-added"] + T("Added", "OK") + TP("4 added to Places. 2 already here, 1 without position.") +
      ["key enter", "wait 1500", "shot 05-page"] + CARD_ROWS + ["key esc", "wait 700", "key p", "wait 800", "shot 06-places"] + TP("13 of 2000 places"), places="sample")
scene("recv-touch", "Receive by touch: a tap toggles a box, the None button, Add", ["wait 900"] + to_t114_touch() + RECV_ROW() + ["wait 700", "shot 01-preview"] + RECV_CARD +
      ['tap "%sWater point"' % BOX_ON, "wait 300", "shot 02-one-unticked"] + T("4 to add", "All") + ['tap "All"', "wait 300"] + T("5 to add", "None") + ['tap "None"', "wait 300", "shot 03-none"] + T("0 to add", "All") + ['tap "%sWater point"' % BOX_OFF, "wait 300"] + T("1 to add") +
      ['tap "Add 1 to Places"', "wait 900", "shot 04-added"] + T("Added") + TP("1 added to Places.") + ['tap "OK"', "wait 1500", "shot 05-page"], places="sample")
scene("recv-old", "Receive from a T114 on firmware 0.10.0: the marks have no date and the amber note says so", RECV + ["shot 01-preview"] + T("5 to add", "Add 5 to Places") + TP("T114 firmware 0.10.0 keeps no time, so marks have no date.") + WIF("no date"),
      t114="old", places="sample")
scene("recv-empty", "Receive from a T114 with no waypoints", RECV + ["shot 01-empty"] + T("Nothing to receive", "Close") + TP("The BLE GPS has no waypoints.") + ["key enter", "wait 1200", "shot 02-page"] + CARD_ROWS, t114="empty", places="sample")
scene("recv-full", "Receive when Places is full (2000): the button has nothing to add and the amber note says so", RECV + ["shot 01-preview"] + T("0 to add", "Add 0 to Places") + TP("Places are full. 2000 is the limit. Delete some places, then receive again.") +
      ["key enter", "wait 500", "shot 02-enter-does-nothing"] + T("Cancel"), t114="ok", places="full")

# ---------------------------------------------------------------------------------------------------- back up
BACKUP = ["wait 900"] + to_t114_key() + [DOWN, DOWN, "key enter", "wait 800"]
BK_ROWS = WIF("What", "Where", "File", "Save file")
scene("backup-page", "Back up the BLE GPS to a file: what, where (the Export choice), the file name, Save file", BACKUP + ["shot 01-page"] + BK_ROWS + WIF("What", "Where", "File") + TP("Home folder") + TP(".gpx") + ["@%s expect textpart \"(8)\"" % NOT_SQ, "expect wholeif \"All on the BLE GPS (8)\" \"All (8)\"", "@%s expect textpart \"gps-2026-12-05.gpx\"" % NOT_SQ] +
      TP("Reads the 8 waypoints and saves them as a GPX file. Places in Atlas are not changed.") + ["key esc", "wait 700", "shot 02-back"] + CARD_ROWS, places="sample")
scene("backup-save", "Back up: Save file reads the T114 and writes the GPX to the home folder; the result, then the T114 page", BACKUP + ["key enter", "wait 1500", "shot 01-saved"] + T("Saved", "OK") +
      TP("7 waypoints in the Home folder as gps-2026-12-05.gpx.") + ["key enter", "wait 1500", "shot 02-page"] + CARD_ROWS, places="sample")
scene("backup-stick", "Back up to the first USB stick", BACKUP + ["shot 01-page"] + TP("USB stick") + ['tap "Save file"', "wait 1500", "shot 02-saved"] + T("Saved", "OK") + TP("7 waypoints on the USB stick as gps-2026-12-05.gpx."),
      places="sample", extra={"DECKATLAS_EXPORT": "stick"})
scene("backup-fail", "Back up to a stick that cannot be written: nothing is written, the words say so", BACKUP + ['tap "Save file"', "wait 1500", "shot 01-cannot-save"] + T("Cannot save the file", "OK") +
      TP("The stick is full or read-only. Nothing was written."), places="sample", extra={"DECKATLAS_EXPORT": "fail"})
scene("backup-nostick", "Back up on a board where /mnt/cyberdeck is an empty folder and no stick is mounted: Where is the Home folder, and Save works", BACKUP + ["shot 01-page"] + TP("Home folder") + NT("USB stick") + ['tap "Save file"', "wait 1500", "shot 02-saved"] +
      T("Saved", "OK") + TP("7 waypoints in the Home folder as gps-2026-12-05.gpx."), places="sample", extra={"DECKATLAS_EXPORT": "nostick"})
scene("backup-gone", "Back up to a stick that was pulled (nothing is mounted there any more): the message says so", BACKUP + ["shot 01-page"] + TP("USB stick") + ['tap "Save file"', "wait 1500", "shot 02-no-stick"] +
      T("Cannot save the file", "OK") + TP("No USB stick found. Choose another place."), places="sample", extra={"DECKATLAS_EXPORT": "gone"})
scene("backup-where", "Back up: the Where row opens the folder chooser (the Export one), and comes back to Back up", BACKUP + ['tap "Where"', "wait 400", 'tap "Where"', "wait 900", "shot 01-where"] + WIF("Where") +
      ["key enter", "wait 900", "shot 02-folders"] + WIF("Use this folder") + ["key enter", "wait 700", "shot 03-back-in-backup"] + BK_ROWS, places="sample", extra={"DECKATLAS_EXPORT": "stick"})
scene("backup-empty", "Back up a T114 with no waypoints: nothing to save", BACKUP + ["key enter", "wait 1500", "shot 01-nothing"] + T("Nothing to receive", "Close") + TP("The BLE GPS has no waypoints."), t114="empty", places="sample")
scene("backup-touch", "Back up by touch", ["wait 900"] + to_t114_touch() + BACKUP_ROW() + ["wait 800", "shot 01-page"] + BK_ROWS +
      ['tap "Save file"', "wait 1500", "shot 02-saved"] + T("Saved") + ['tap "OK"', "wait 1500", "shot 03-page"] + CARD_ROWS, places="sample")

# ---------------------------------------------------------------------------------------------------- keys
scene("keys-page", "T114 page by keys: Ctrl+S, Ctrl+R and Ctrl+B open the three actions, Esc goes back each time", ["wait 900"] + to_t114_key() + ["key ctrl+s", "wait 800", "shot 01-ctrl-s"] + T("WHICH PLACES?") + ["key esc", "wait 600"] + CARD_ROWS +
      ["key ctrl+r", "wait 2000", "shot 02-ctrl-r"] + T("Add 5 to Places") + ["key esc", "wait 700"] + CARD_ROWS + ["key ctrl+b", "wait 800", "shot 03-ctrl-b"] + BK_ROWS + ["key esc", "wait 700"] + CARD_ROWS +
      ["key esc", "wait 700", "shot 04-map", "expect noquit"], places="sample")
scene("keys-choose", "Send, step 1: Ctrl+S opens the preview of all places", ["wait 2800"] + to_t114_key() + ["key enter", "wait 600", "key ctrl+s", "wait 3600", "shot 01-preview"] + T("12 to send", "Send 12"), places="t114", gps=True)


# ---------------------------------------------------------------------------------------------------- CJK text, leaving the app
CJK_DEV = "T114-衛星"
CJK_TWO = "咖啡馆北门"      # the second place: the name the progress shows when the second answer is in
CJK_ONE = "カフェ 東口"      # the first place of the "cjk" places
scene("cjk", "CJK text: a CJK device name on the card, CJK place names in the pick list, the preview, the progress, the result and the Receive list", ["wait 900"] + to_t114_key() + ["shot 01-page"] + T("Connected") + TP("T114-衛星") + CARD_ROWS +
      ["key enter", "wait 600", "shot 02-choose"] + WIF("T114-衛星: connected, 8 of 128", "connected, 8 of 128", "8 of 128") + TP("8 of 128") + [DOWN, DOWN, "key enter", "wait 700", "shot 03-pick"] + TP(CJK_ONE) +
      ["key space", DOWN, "key space", DOWN, "key space", "wait 300", "shot 04-picked", "key tab", "key tab", "key tab", "key enter", "wait 3800", "shot 05-preview"] + T("Send 3") +
      ["key enter", "wait 700", "shot 06-progress"] + T("Sending to the BLE GPS", "Now") + TP(CJK_TWO) + ["wait 3500", "shot 07-result"] + T("Sent", "OK") + TP("3 sent.") +
      ["key enter", "wait 2500", "key ctrl+r", "wait 3500", "shot 08-receive", DOWN, "wait 400", "shot 09-receive-second"] + TP("水飲み場") + [DOWN, "wait 400", "shot 10-receive-third"] + TP("展望台"),
      t114="ok+slow+cjk", places="cjk", device=CJK_DEV)
scene("lifecycle-cancel", "Leaving Atlas (the launcher hides it) while a send is going: the send is cancelled cleanly and the result says Cancelled when the app is shown again", SEND + ["key enter", "wait 1800", "shot 01-sending", "hide", "expect hidden", "wait 1500", "show", "expect visible", "wait 1000", "shot 02-after-show"] +
      T("Cancelled", "OK") + TP("The rest was not sent. Sending again is safe.") + ["key enter", "wait 2200", "shot 03-page"] + CARD_ROWS, t114="ok+slow", places="t114", gps=True, lifecycle=True)


def render(group, sizes, ppmm, sc):
    L = []
    L.append("# Deck Atlas, BLE GPS waypoints (0.5.0): %s. Synthetic only: places made up round the demonstration GPS's point (src/core/places_demo.cpp) and the scripted T114 of the harness (src/ui/atlas_t114_demo.hpp)." % sc["title"])
    L.append("# Written by tests/tools/gen_t114_scenes.py.")
    L.append("title T114: %s" % sc["title"])
    L.append("sizes %s" % sizes)
    if ppmm:
        L.append("ppmm %d" % ppmm)
    if sc["lifecycle"]:
        L.append("lifecycle")   # the harness plays a launcher with a control socket: hide, show
    L.append("env DECKATLAS_DEMO 1")
    L.append("env DECKATLAS_VIEW_FIXTURE %d" % sc["view"])
    L.append("env DECKATLAS_PLACES_AT fix")
    if sc["gps"]:
        L.append("env DECKATLAS_GPS auto")
        L.append("env DECKATLAS_GPS_FEED %s" % sc["feed"])
        L.append("env DECKATLAS_GPS_SOURCE %s" % sc["gps_source"])
    for k, v in sc["env"].items():
        L.append("env %s %s" % (k, v))
    L.append("")
    L += sc["steps"]
    return "\n".join(L) + "\n"


def main():
    n = 0
    for name in os.listdir(OUT):
        if name.endswith(".scene") and name.startswith(PREFIXES):
            os.remove(os.path.join(OUT, name))
    for group, sizes, ppmm in GROUPS:
        for sc in SCENES:
            path = os.path.join(OUT, "%s-t114-%s.scene" % (group, sc["name"]))
            with open(path, "w", encoding="utf-8", newline="\n") as f:
                f.write(render(group, sizes, ppmm, sc))
            n += 1
    print("wrote %d scenes (%d scenes x %d groups)" % (n, len(SCENES), len(GROUPS)))


if __name__ == "__main__":
    main()
