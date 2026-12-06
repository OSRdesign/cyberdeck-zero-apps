#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Writes the scenes of the Bluetooth GPS (tests/scenes/qa-ble-*.scene, qa-small-ble-*.scene, qa-narrow-ble-*.scene): one per
state of the design canvas (docs/decisions.md), at the QA sizes (640x480 800x480 480x480 720x720 480x640 480x800), at 480x320
with ppmm 630 and at 320x480 with ppmm 630. Everything is synthetic: src/core/ble_demo.cpp plays the GPS (DECKATLAS_BLE names
its scenario), the position is an invented point, the device is "T114-GPS" (the name the real one advertises) or a CJK name.
    python3 -I tests/tools/gen_ble_scenes.py        (run from the app folder; the scene files are committed)
"""
import os

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "scenes")
GROUPS = [("qa", "640x480 800x480 480x480 720x720 480x640 480x800", None),
          ("qa-small", "480x320", 630),
          ("qa-narrow", "320x480", 630)]
MAP = "48.889643,2.269995,16"

# name, title, env scenario, source, device, extra env, wait (ms), status headline, detail/expect extras, notice text at the first shot
STATES = [
    ("fix", "3D fix from a Bluetooth GPS", "fix", "ble", "T114-GPS", {}, 2800, "3D fix", ["Connected", "95 %", "Bluetooth GPS"],
     "Bluetooth GPS connected: T114-GPS"),
    ("weak", "2D fix", "weak", "ble", "T114-GPS", {}, 2800, "2D fix", ["Connected"], None),
    ("search", "connected, the GPS has no fix yet", "search", "ble", "T114-GPS", {}, 2800, "Searching for satellites", ["Receiver connected, no fix yet"], None),
    ("lastknown", "the GPS sends its last known position (not drawn)", "lastknown", "ble", "T114-GPS", {}, 2800, "Searching for satellites", [], None),
    ("connecting", "connecting to the chosen device", "connecting", "ble", "T114-GPS", {}, 1500, "Connecting to T114-GPS", ["This takes a few seconds."], None),
    ("noanswer", "no answer after the wait", "connecting", "ble", "T114-GPS", {}, 8500, "T114-GPS does not answer", ["Is it switched on and close? A Bluetooth GPS talks to one device at a time: disconnect it from your phone."], "T114-GPS does not answer."),
    ("lost", "link lost after a fix: the last values stay", "lost", "ble", "T114-GPS", {}, 6000, "3D fix", ["~signal lost", "Reconnecting"], None),
    ("unpaired", "the pairing is gone", "unpaired", "ble", "T114-GPS", {}, 2600, "T114-GPS is not paired any more", ["Pair it again in the launcher: Settings > Bluetooth. Remove the old entry there first."], "T114-GPS is not paired any more."),
    ("btoff", "Bluetooth is off", "btoff", "ble", "T114-GPS", {}, 2200, "Bluetooth is off", ["Switch it on in the launcher: Settings > Bluetooth."], "Bluetooth is off."),
    ("nobt", "no Bluetooth on this board", "nobt", "ble", "T114-GPS", {}, 2200, "No Bluetooth on this board", ["Use a USB GPS receiver instead."], None),
    ("none", "no Bluetooth GPS chosen", "two", "ble", None, {}, 1500, "No Bluetooth GPS chosen", ["Choose one in Settings > GPS receiver > Device. Pair it first in the launcher: Settings > Bluetooth."], None),
    ("lowbat", "battery low", "lowbat", "ble", "T114-GPS", {}, 2800, "3D fix", ["18 % (low)"], "T114-GPS battery low: 18 %."),
    ("nobat", "a GPS with no battery", "nobat", "ble", "T114-GPS", {}, 2800, "3D fix", ["Connected"], None),
    ("held", "a link the launcher already holds", "held", "ble", "T114-GPS", {}, 2400, "3D fix", ["Connected"], None),
    ("cjk", "a CJK device name", "cjk", "ble", "卫星定位器", {}, 2800, "3D fix", ["Connected"], None),
    ("both", "USB and Bluetooth both present: Auto uses the USB GPS", "fix", "auto", "T114-GPS", {"DECKATLAS_GPS_FEED": "fix3d"}, 6500, "3D fix", ["USB GPS (Auto)"], "Using USB GPS."),
    ("usbalone", "USB only (0.2.x look, no Bluetooth sign)", "empty", "auto", None, {"DECKATLAS_GPS_FEED": "fix3d"}, 2800, "3D fix", ["RECEIVER"], None),
]


def scene(group, sizes, ppmm, name, title, scen, source, device, extra, wait, head, expects, notice):
    L = []
    L.append("# Deck Atlas, Bluetooth GPS (P1): %s. Synthetic only: src/core/ble_demo.cpp plays the GPS (an invented point)." % title)
    L.append("# Written by tests/tools/gen_ble_scenes.py. Shots: 01 the map (chip, notice), 02 the status page, 03 its second screen, 04 Settings > GPS receiver.")
    L.append("title Bluetooth GPS: %s" % title)
    L.append("sizes %s" % sizes)
    if ppmm:
        L.append("ppmm %d" % ppmm)
    L.append("env DECKATLAS_DEMO 1")
    L.append("env DECKATLAS_GPS auto")
    L.append("env DECKATLAS_GPS_SOURCE %s" % source)
    L.append("env DECKATLAS_BLE %s" % scen)
    if device:
        L.append("env DECKATLAS_BLE_DEVICE %s" % device)
    L.append("env DECKATLAS_BLE_HINT 1")
    L.append("env DECKATLAS_VIEW %s" % MAP)
    for k, v in extra.items():
        L.append("env %s %s" % (k, v))
    L.append("")
    if notice:
        # the notice comes with the event: look for it a little after it appeared
        first = {"fix": 1500, "lowbat": 5500, "both": 3500}.get(name)
        if first:
            L.append("wait %d" % first)
            L.append("shot 00-notice")
            L.append('expect whole "%s"' % notice.replace('"', ""))
            L.append("wait %d" % max(wait - first, 100))
        else:
            L.append("wait %d" % wait)
            L.append("shot 00-notice")
            L.append('expect whole "%s"' % notice.replace('"', ""))
    else:
        L.append("wait %d" % wait)
    L.append("shot 01-map")
    L.append('expect text "Map"')
    L.append("expect esc")
    L.append("key s")
    L.append("wait 500")
    L.append("shot 02-status")
    L.append('expect whole "%s"' % head)
    for e in expects:
        if e.startswith("~"):   # a text with a changing number in it: a part
            L.append('expect textpart "%s"' % e[1:])
        else:
            L.append('expect whole "%s"' % e)
    L.append("key down")
    L.append("key down")
    L.append("key down")
    L.append("wait 300")
    L.append("shot 03-status-scrolled")
    L.append("key esc")
    L.append("wait 300")
    L.append("key tab")
    L.append("key tab")
    L.append("wait 600")
    for _ in range(7):
        L.append("key down")
    L.append("wait 300")
    L.append("shot 04-settings")
    L.append('expect textpart "GPS RECEIVER"')
    return "\n".join(L) + "\n"


def pages(group, sizes, ppmm, kind):
    L = []
    cfg = {
        "settings": ("two", "ble", "T114-GPS", "Settings > GPS receiver: the new rows, the Position source page, the Bluetooth GPS page"),
        "settings-usb": ("two", "usb", "T114-GPS", "Settings > GPS receiver with Position source USB GPS (no Bluetooth row)"),
        "settings-auto": ("two", "auto", None, "Settings > GPS receiver with Position source Auto, none chosen"),
        "choose-empty": ("empty", "ble", None, "Bluetooth GPS page: nothing paired that sends a position"),
        "choose-unpaired": ("unpaired", "ble", "T114-GPS", "Bluetooth GPS page: the chosen device is not paired any more"),
        "choose-btoff": ("btoff", "ble", "T114-GPS", "Bluetooth GPS page: Bluetooth is off"),
        "choose-nobt": ("nobt", "ble", "T114-GPS", "Bluetooth GPS page: no Bluetooth on this board"),
        "choose-cjk": ("cjk", "ble", "卫星定位器", "Bluetooth GPS page with CJK device names"),
        "hint": ("two", "ble", "T114-GPS", "the one-time hint when the Bluetooth GPS page opens for the first time"),
    }[kind]
    scen, source, device, title = cfg
    L.append("# Deck Atlas, Bluetooth GPS (P1): %s. Synthetic only." % title)
    L.append("# Written by tests/tools/gen_ble_scenes.py.")
    L.append("title Bluetooth GPS: %s" % title)
    L.append("sizes %s" % sizes)
    if ppmm:
        L.append("ppmm %d" % ppmm)
    L.append("env DECKATLAS_DEMO 1")
    L.append("env DECKATLAS_GPS auto")
    L.append("env DECKATLAS_GPS_SOURCE %s" % source)
    L.append("env DECKATLAS_BLE %s" % scen)
    if device:
        L.append("env DECKATLAS_BLE_DEVICE %s" % device)
    if kind != "hint":
        L.append("env DECKATLAS_BLE_HINT 1")
    L.append("env DECKATLAS_VIEW %s" % MAP)
    L.append("")
    L.append("wait 5800")   # the notices of the connection are gone: they would cover the bottom rows
    L.append("key tab")
    L.append("key tab")
    L.append("wait 600")
    rows_down = 7 if kind != "settings-usb" else 7
    for _ in range(rows_down):
        L.append("key down")
    L.append("wait 300")
    L.append("shot 01-settings")
    L.append('expect textpart "GPS RECEIVER"')
    if kind != "settings-usb":
        L.append('expect whole "Source"')
    if kind == "settings":
        L.append('expect whole "Device"')
        L.append("key enter")
        L.append("wait 400")
        L.append("shot 02-position-source")
        L.append('expect whole "Uses only the Bluetooth GPS you chose in Device. No serial port is opened."')   # Bluetooth is highlighted (it is the one in use)
        L.append('expect notext "Uses a USB GPS when one is plugged in, otherwise the Bluetooth GPS you chose."')
        L.append('expect whole "USB"')
        L.append('expect whole "Bluetooth"')
        L.append('expect whole "Auto"')
        L.append("key up")                         # the highlight moves to USB: the line follows it (keys)
        L.append("wait 300")
        L.append("shot 03-source-usb-highlight")
        L.append('expect whole "Uses only a USB GPS. Bluetooth is never touched."')
        L.append('expect notext "Uses only the Bluetooth GPS you chose in Device. No serial port is opened."')
        L.append("key up")                         # and to Auto
        L.append("wait 300")
        L.append("shot 03b-source-auto-highlight")
        L.append('expect whole "Uses a USB GPS when one is plugged in, otherwise the Bluetooth GPS you chose."')
        L.append('expect notext "Uses only a USB GPS. Bluetooth is never touched."')
        L.append("key down")
        L.append("key enter")                      # USB chosen
        L.append("wait 400")
        L.append("shot 04-source-usb")
        L.append('expect whole "Uses only a USB GPS. Bluetooth is never touched."')
        L.append("tap \"Auto\"")                    # a touch moves the highlight (and a second tap would choose it)
        L.append("wait 300")
        L.append("shot 05-source-tap-auto")
        L.append('expect whole "Uses a USB GPS when one is plugged in, otherwise the Bluetooth GPS you chose."')
        L.append("key down")
        L.append("key down")
        L.append("wait 300")
        L.append('expect whole "Uses only the Bluetooth GPS you chose in Device. No serial port is opened."')
        L.append("key enter")                      # Bluetooth chosen again
        L.append("wait 300")
        L.append("key esc")
        L.append("wait 400")
        L.append("key down")
        L.append("key enter")
        L.append("wait 400")
    elif kind == "settings-usb":
        L.append('expect whole "Source"')
        L.append('expect notext "Device"')
        L.append('expect whole "Port"')
    elif kind == "settings-auto":
        L.append('expect textpart "None"')
    if kind.startswith("choose") or kind == "hint" or kind == "settings":
        if kind != "settings":
            L.append("key down")
            L.append("key enter")
            L.append("wait 1200")
        if kind == "hint":
            L.append("shot 02-hint")
            L.append('expect textpart "Atlas uses a GPS that is already paired in the launcher"')
            L.append('expect whole "OK"')
            L.append("key enter")
            L.append("wait 400")
            L.append("shot 03-choose")
            L.append('expect whole "PAIRED DEVICES"')
        else:
            L.append("shot 05-choose" if kind == "settings" else "shot 02-choose")
            L.append('expect whole "PAIRED DEVICES"')
        if kind == "settings":
            L.append('expect whole "T114-GPS"')
            L.append('expect whole "To pair a new device, use Settings > Bluetooth in the launcher."')
            L.append('expect whole "None"')
            L.append("key up")
            L.append("key enter")
            L.append("wait 600")
            L.append("shot 06-chosen-other")
            L.append("key down")
            L.append("key down")
            L.append("key enter")
            L.append("wait 600")
            L.append("shot 07-chosen-none")
        if kind == "choose-empty":
            L.append('expect whole "No Bluetooth GPS found"')
            L.append('expect whole "Pair it first in the launcher: Settings > Bluetooth. Switch the GPS on and keep it close while you pair. Then come back here."')
            L.append('expect notext "None"')
        if kind == "choose-unpaired":
            L.append('expect whole "T114-GPS is not paired any more"')
            L.append('expect whole "Not paired"')
            L.append('expect whole "None"')
        if kind == "choose-btoff":
            L.append('expect whole "Bluetooth is off"')
            L.append('expect whole "Switch it on in the launcher: Settings > Bluetooth. Atlas never switches Bluetooth on by itself."')
            L.append('expect whole "None"')
        if kind == "choose-nobt":
            L.append('expect whole "No Bluetooth on this board"')
            L.append('expect whole "Use a USB GPS receiver instead. Set Source to Auto or USB."')
            L.append('expect whole "None"')
        L.append("key esc")
        L.append("wait 400")
        L.append('expect textpart "GPS RECEIVER"')
        L.append("expect noquit")
    return "\n".join(L) + "\n"


CHIPS = [   # name, DECKATLAS_BLE, source, device, extra env, wait ms
    ("fix", "fix", "ble", "T114-GPS", {}, 3000),
    ("search", "search", "ble", "T114-GPS", {}, 3000),
    ("connecting", "connecting", "ble", "T114-GPS", {}, 2000),
    ("lost", "lost", "ble", "T114-GPS", {}, 6000),
    ("btoff", "btoff", "ble", "T114-GPS", {}, 2500),
    ("usb", "empty", "auto", None, {"DECKATLAS_GPS_FEED": "fix3d"}, 3000),
]
CHIP_GROUPS = [("seven", "800x480", 520, "1.5x"),     # the 7 inch 800x480 panel (154 x 86 mm), the engine's display scale 1.5x
               ("small", "480x320 320x480", 630, None),
               ("deck", "640x480", None, None)]


def chip_scene(group, sizes, ppmm, scale, name, scen, source, device, extra, wait):
    L = ["# Deck Atlas 0.3.1, the GPS chip at the density of a real panel (%s). Synthetic only (src/core/ble_demo.cpp)." % group,
         "# Written by tests/tools/gen_ble_scenes.py. The log line 'chip: dish N, bars WxH, rune WxH' gives the measures drawn; tests/test_chip_geom.cpp pins them.",
         "title GPS chip: %s, %s" % (name, group), "sizes %s" % sizes]
    if ppmm:
        L.append("ppmm %d" % ppmm)
    L += ["env DECKATLAS_DEMO 1", "env DECKATLAS_GPS auto", "env DECKATLAS_GPS_SOURCE %s" % source, "env DECKATLAS_BLE %s" % scen]
    if device:
        L.append("env DECKATLAS_BLE_DEVICE %s" % device)
    L += ["env DECKATLAS_BLE_HINT 1", "env DECKATLAS_VIEW %s" % MAP]
    if scale:
        L.append("env DECKATLAS_SCALE %s" % scale)
    for k, v in extra.items():
        L.append("env %s %s" % (k, v))
    L += ["", "wait %d" % wait, "shot 01-map", 'expect text "Map"', "expect esc", "key s", "wait 500", "shot 02-status"]
    return "\n".join(L) + "\n"


def main():
    n = 0
    for group, sizes, ppmm in GROUPS:
        for st in STATES:
            name = st[0]
            fn = os.path.join(OUT, "%s-ble-%s.scene" % (group, name))
            with open(fn, "w", encoding="utf-8", newline="\n") as f:
                f.write(scene(group, sizes, ppmm, *st))
            n += 1
        for kind in ("settings", "settings-usb", "settings-auto", "choose-empty", "choose-unpaired", "choose-btoff", "choose-nobt", "choose-cjk", "hint"):
            fn = os.path.join(OUT, "%s-ble-%s.scene" % (group, kind))
            with open(fn, "w", encoding="utf-8", newline="\n") as f:
                f.write(pages(group, sizes, ppmm, kind))
            n += 1
    for gname, gsizes, gppmm, gscale in CHIP_GROUPS:
        for st in CHIPS:
            fn = os.path.join(OUT, "qa-chip-%s-%s.scene" % (st[0], gname))
            with open(fn, "w", encoding="utf-8", newline="\n") as f:
                f.write(chip_scene(gname, gsizes, gppmm, gscale, *st))
            n += 1
    print(n, "scenes")


main()
