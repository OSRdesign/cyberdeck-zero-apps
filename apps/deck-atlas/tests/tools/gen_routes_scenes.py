#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Writes the scenes of the Routes pages (tests/scenes/qa-routes-*.scene, qa-small-routes-*.scene, qa-narrow-routes-*.scene): one per screen or state of the design
canvas "Deck Atlas P5a 'Routes'" (docs/decisions.md, "Routes, P5a, phase B"), at the QA sizes (640x480 800x480 480x480 720x720 480x640 480x800), at 480x320 with ppmm
630 and at 320x480 with ppmm 630. Everything is synthetic: DECKATLAS_ROUTES names a scenario of src/ui/atlas_routes_demo.hpp (routes made up round the demonstration
GPS's invented point, never a real place; HARNESS ONLY), DECKATLAS_PLACES the made-up places, DECKATLAS_T114 the scripted BLE GPS of the harness
(src/ui/atlas_t114_demo.hpp: compiled only into the harness build), DECKATLAS_VIEW_FIXTURE puts the view on the fixture map at that zoom.
    python3 -I tests/tools/gen_routes_scenes.py        (run from the app folder; the scene files are committed)

`expect whole` is used for the fixed words of a page (a word must never be cut or covered); the words of a dialog or of a sheet are checked with `expect text`, because the
harness's `whole` also fails on the page's own text that lies under a dialog.
"""
import os

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "scenes")
GROUPS = [("qa", "640x480 800x480 480x480 720x720 480x640 480x800", None),
          ("qa-small", "480x320", 630),
          ("qa-narrow", "320x480", 630)]
PREFIXES = ("qa-routes-", "qa-small-routes-", "qa-narrow-routes-")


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


def AT(sizes, lines):
    """Lines run only at these sizes (a comma list)."""
    return ["@%s %s" % (sizes, l) for l in lines]


SCENES = []


def scene(name, title, steps, routes="sample", places="sample", t114="", device=True, view=14, gps=True, lifecycle=False, env=None):
    e = {}
    if routes:
        e["DECKATLAS_ROUTES"] = routes
    if places:
        e["DECKATLAS_PLACES"] = places
    if t114:
        e["DECKATLAS_T114"] = t114
        if device:
            e["DECKATLAS_BLE_DEVICE"] = device if isinstance(device, str) else "T114-GPS"
    e.update(env or {})
    SCENES.append(dict(name=name, title=title, env=e, steps=steps, gps=gps, view=view, lifecycle=lifecycle))


DOWN = "key down"
UP = "key up"
FIX = "wait 2400"      # the GPS has a fix, the places and the routes are read
LINK = "wait 2600"     # the BLE GPS page: the link is up and HELLO answered, the device's routes are listed (the scenes' BLE GPS answers at once)
MK_ON = "● "           # a route shown on the map
MK_OFF = "○ "          # hidden
KB = ["keyboards 1"]
LIST_KB = [FIX, "keyboards 1", "key u", "wait 800"]                  # the Routes list by its key (U on the map)
PAGE_KB = LIST_KB + [DOWN, "key enter", "wait 800"]                  # the page of Harbour loop (the list is by name: Dune walk, Harbour loop, Old town)
MENU_TOUCH = ['tap "Menu"', "wait 600"]
SEND_KB = PAGE_KB + ["key ctrl+s", LINK, "wait 1200"]               # Send to BLE GPS by its key: the link, the listing, the preview
REVEAL = ['dragon "' + MK_ON + 'Harbour loop" -0.3', "wait 700"]   # big type (480x480): the list's hint line leaves room for two rows; a drag brings Old town up
SEND_TOUCH = [FIX] + MENU_TOUCH + ['tap "Routes (3)"', "wait 400", 'tap "Routes (3)"', "wait 800"] + REVEAL + ['tap "' + MK_ON + 'Old town"', "wait 400",
                                   'tap "' + MK_ON + 'Old town"', "wait 800", 'dragon "Zoom to route" -0.3', "wait 500",   # the fourth row is below the edge on big type
                                   'tap "Send to BLE GPS"', "wait 400", 'tap "Send to BLE GPS"', LINK, "wait 1200"]
NOTE_NEW = "Nothing on the device is changed or removed. Its waypoints stay: the route holds its own points."
SHOW_ROW = TP("n map")   # the page's first row: "Show on map", or "On map" where the long words and Shown / Hidden do not fit (big type)
HINT = ": options"    # the list's line of hints (the Tracks list's words): "Ctrl+O: options" or "Hold 3 s: options" in every form


def open_list_touch(n=3):
    """Menu button, then the Routes row (the first tap highlights it, the second opens)."""
    return MENU_TOUCH + ['tap "Routes (%d)"' % n, "wait 400", 'tap "Routes (%d)"' % n, "wait 800"]


# ---------------------------------------------------------------------------------------------------- the map menu and the list
scene("menu", "Map menu: Routes (3) under Record track, key U; the row opens the Routes list", [FIX] + MENU_TOUCH + ["shot 01-menu"] + T("Routes (3)") +
      ['tap "Routes (3)"', "wait 400", 'tap "Routes (3)"', "wait 800", "shot 02-list"] + W("Import GPX", "New route", "3 of 100 routes"))
scene("menu-kb", "Map menu with a keyboard: the row says its key U; U on the map opens the list, Esc goes back to the map", [FIX] + KB + MENU_TOUCH + ["shot 01-menu"] + T("Routes (3)", "U") +
      ["key esc", "wait 500", "key u", "wait 800", "shot 02-list"] + TP(MK_ON + "Harbour") + ["key esc", "wait 700", "shot 03-map", "expect noquit"])
scene("list-kb", "Routes list: one-line rows (mark, name, length, chevron), the highlighted row's details under the list, the count and Import GPX, New route",
      LIST_KB + ["shot 01-list"] + TP(HINT) + TP(MK_OFF + "Dune") + TP(MK_ON + "Harbour") + W("3 of 100 routes", "Import GPX", "New route") +
      [DOWN, "wait 300", "shot 02-second"] + WIF("12 points · 4.2 km · made 2026-12-04 · on the BLE GPS: not sent", "12 points · 4.2 km · not sent") +
      ["key space", "wait 500", "shot 03-hidden"] + TP(MK_OFF + "Harbour") + ["key space", "wait 500"] + TP(MK_ON + "Harbour") + [DOWN, "wait 400"] + T(MK_ON + "Old town") +
      ["key tab", "wait 300", "shot 04-buttons"] + ["key esc", "wait 700", "shot 05-map", "expect noquit"])
scene("list-touch", "Routes list by touch: a tap on a row's mark shows or hides the route, a tap on the highlighted row opens its page", [FIX] + open_list_touch() + ["shot 01-list"] + TP("Hold 3 s" + HINT) + NT("Ctrl+O: options") + REVEAL +
      ['tap "' + MK_ON + 'Old town"', "wait 400", "shot 02-highlighted"] + TP("6 points") + ['tap "' + MK_ON + 'Old town"', "wait 800", "shot 03-page"] + T("Zoom to route", "Edit points") + SHOW_ROW + WIF("Send to BLE GPS"))
scene("list-sent", "Routes list: the details say a route is on the BLE GPS (a send recorded on this deck)", LIST_KB + [DOWN, "wait 300", "shot 01-sent"] + TP("sent 2026-12-05") + WIF("12 points · 4.2 km · made 2026-12-04 · on the BLE GPS: sent 2026-12-05", "12 points · 4.2 km · sent 2026-12-05"),
      routes="sample+sent")
scene("empty", "Routes list, empty: No routes yet, what a route is, 0 of 100 routes; New route has the focus", LIST_KB + ["shot 01-empty"] + W("No routes yet", "0 of 100 routes", "Import GPX", "New route") +
      TP("A route is an ordered list of points") + TP("spots you pick on the map") + ["key enter", "wait 900", "shot 02-editor"] + T("Add here", "Add place", "Points", "Undo", "Done"), routes="none")
scene("full", "Routes list with 100 routes: the count in amber, New route dimmed; Ctrl+N says why", LIST_KB + ["shot 01-full"] + W("100 of 100 routes") + ["key ctrl+n", "wait 600", "shot 02-why"] + T("Routes are full", "OK") + ["key enter", "wait 400"],
      routes="sample+full")
scene("cjk", "Routes list and page with a Japanese name: no missing glyph; the row is cut with an ellipsis where it does not fit", LIST_KB + [DOWN, DOWN, DOWN, "wait 400", "shot 01-list"] + TP("海辺の") + ["key enter", "wait 800", "shot 02-page"] + TP("海辺の") + T("Zoom to route"), routes="cjk")
# ---------------------------------------------------------------------------------------------------- a Japanese name on every page (the app's fonts: no missing glyph)
CJK_LIST = LIST_KB + [DOWN, DOWN, DOWN, "wait 400"]                     # the list is by name: the Japanese name is the fourth row
CJK_PAGE = CJK_LIST + ["key enter", "wait 800"]
scene("cjk-sheet", "A row's options for a Japanese name: the sheet's title is the name", CJK_LIST + ["key ctrl+o", "wait 600", "shot 01-sheet"] + TP("海辺の") +
      T("Hide from map", "Rename") + ["key esc", "wait 400"], routes="cjk")
scene("cjk-delete", "Delete a route with a Japanese name: the question names it, Cancel has the focus", CJK_PAGE + ["key ctrl+o", "wait 500", DOWN, DOWN, DOWN, "key enter", "wait 700", "shot 01-delete"] +
      TP("海辺の散歩道") + T("Cancel") + TP("last-deleted.gpx.bak") + ["key esc", "wait 500"], routes="cjk")
scene("cjk-editor", "The editor and the points of a route with a Japanese name: the plate, the named points", CJK_PAGE + [DOWN, DOWN, "key enter", "wait 1000", "shot 01-editor"] + TP("3 points") +
      ["key l", "wait 800", "shot 02-points"] + T("1  灯台", "2  展望台"), routes="cjk")
scene("cjk-send", "Send a route with a Japanese name: the preview (the name, what the BLE GPS keeps of it), the progress, the result", CJK_PAGE + ["key ctrl+s", LINK, "wait 1200", "shot 01-preview"] +
      TP("海辺の") + T("Send 1 route") + ["key right", "wait 300", "key enter", "wait 600", "shot 02-progress"] + T("Sending to the BLE GPS") + ["wait 3500", "shot 03-result"] + T("Sent") + TP("海辺の"),
      routes="cjk", t114="ok+slow")

scene("sheet-kb", "A row's options with a keyboard (Ctrl+O): the keys are shown; Hide all routes hides every route", LIST_KB + [DOWN, "key ctrl+o", "wait 600", "shot 01-sheet"] +
      T("Harbour loop", "Hide from map", "Rename", "Export this route", "Hide all routes") + [DOWN] * 6 + ["wait 500", "shot 02-sheet-end"] + T("Import GPX", "Export all routes", "Delete") +
      ["key esc", "wait 400", "key h", "wait 600", "shot 03-all-hidden"] +
      TP(MK_OFF + "Harbour") + T(MK_OFF + "Old town"))
scene("sheet-touch", "A row's options by a hold of 3 s: no key hints", [FIX] + open_list_touch() + REVEAL + ['hold "' + MK_ON + 'Old town" 3400', "wait 600", "shot 01-sheet"] +
      T("Hide from map", "Rename", "Export this route") + NT("Ctrl+R") + ['tap "Hide from map"', "wait 700", "shot 02-hidden"] + T(MK_OFF + "Old town"))

# ---------------------------------------------------------------------------------------------------- the route page
scene("page-kb", "Route page: the title Route, the name at the top of the card; Length, Points, Legs, On BLE GPS; Show on map, Zoom to route, Edit points, Send to BLE GPS; the hidden actions' line",
      PAGE_KB + ["shot 01-page"] + T("Harbour loop", "Shown", "Length", "4.2 km", "Points", "Legs", "11", "On BLE GPS", "not sent", "Zoom to route", "Edit points") + SHOW_ROW + WIF("Shown", "Show on map", "On map", "Send to BLE GPS") +
      [DOWN, DOWN, DOWN, "wait 400", "shot 01b-send-row"] + T("Send to BLE GPS") + ["key up", "key up", "key up", "wait 300"] +
      ["key space", "wait 600", "shot 02-hidden"] + T("Hidden") + SHOW_ROW + WIF("Hidden", "Show on map", "On map") + ["key space", "wait 600", "key g", "wait 900", "shot 03-zoomed", "expect noquit"])
scene("page-sheet", "Route page: Ctrl+O, the options Navigation controls (0.8.0), Rename, Export GPX, Delete; Delete asks (Cancel has the focus, one backup)", PAGE_KB + ["key ctrl+o", "wait 600", "shot 01-sheet"] +
      T("Navigation controls", "Rename", "Export GPX", "Delete") + ["key esc", "wait 400", "key ctrl+o", "wait 500", DOWN, DOWN, DOWN, "key enter", "wait 700", "shot 02-delete"] + TP("Delete Harbour") + T("Cancel") +
      TP("last-deleted.gpx.bak") + ["key tab", "key enter", "wait 900", "shot 03-deleted"] + T("2 of 100 routes") + NT(MK_ON + "Harbour loop"))
scene("page-rename", "Route page: Rename (Ctrl+R); a name over 24 bytes says what the BLE GPS keeps (amber, wrapped: read whole); the new name is at the top of the card", PAGE_KB + ["key ctrl+r", "wait 700", "shot 01-rename"] + T("Rename route", "Up to 100 characters.") +
      ['type "Harbour evening loop by the pier"', "wait 500", "shot 02-long"] + TP("The BLE GPS keeps 24 bytes.") + TP("Atlas keeps the full name.") + ["key enter", "wait 900", "shot 03-renamed"] + T("Zoom to route") + TP("Harbour evening loop"))
scene("page-rename-osk", "Rename without a keyboard: the on-screen keyboard shows by itself, the line under the field says Enter saves; the typed name is saved",
      [FIX] + open_list_touch() + ['tap "' + MK_ON + 'Harbour loop"', "wait 400", 'tap "' + MK_ON + 'Harbour loop"', "wait 800", 'hold "Zoom to route" 3400', "wait 600", 'tap "Rename"', "wait 400", 'tap "Rename"', "wait 900",   # Rename is the second row (0.8.0): a tap highlights, a second opens
                                   "shot 01-rename-osk", "expect osk on"] + T("Enter saves") + ['type "Pier walk"', "wait 400", "shot 02-typed", "key enter", "wait 900", "shot 03-renamed"] + TP("Pier walk"))
scene("page-touch", "Route page by touch: a 3 s hold opens its options", [FIX] + open_list_touch() + REVEAL + ['tap "' + MK_ON + 'Old town"', "wait 400", 'tap "' + MK_ON + 'Old town"', "wait 800", "shot 01-page"] +
      ['hold "Zoom to route" 3400', "wait 600", "shot 02-sheet"] + T("Rename", "Export GPX", "Delete"))

# ---------------------------------------------------------------------------------------------------- the editor
EDIT_KB = PAGE_KB + [DOWN, DOWN, "key enter", "wait 1000"]          # Edit points: the editor on the map, the whole route in view
scene("editor-kb", "Route editor on the map: crosshair, numbered pins, the plate (name, points, length), Add here, Add place, Points, Undo, Done; Enter adds, Backspace undoes",
      EDIT_KB + ["shot 01-editor"] + W("Add here", "Add place", "Points", "Undo", "Done") + TP("Harbour loop") + ["key enter", "wait 600", "shot 02-added"] + TP("13 points") +
      ["key backspace", "wait 600", "shot 03-undone"] + TP("12 points") + ["key esc", "wait 900", "shot 04-page"] + T("Zoom to route"))
scene("editor-new", "New route (Ctrl+N): Add here twice with the map moved between; Done saves it with an automatic name and opens its page",
      LIST_KB + ["key ctrl+n", "wait 900", "shot 01-new"] + TP("New route") + ["key enter", "wait 500", "key left", "key left", "key left", "key up", "key up", "wait 600", "key enter", "wait 600", "shot 02-two"] +
      TP("2 points") + ["key esc", "wait 1000", "shot 03-saved"] + T("Zoom to route") + TP("Route saved"))
scene("editor-need-two", "Done with fewer than two points: A route needs two points, Keep editing (focus) or Discard", LIST_KB + ["key ctrl+n", "wait 900", "key enter", "wait 500", "key esc", "wait 700", "shot 01-dialog"] +
      T("A route needs two points", "Keep editing", "Discard") + ["key enter", "wait 500", "shot 02-editing"] + T("Add here") + ["key esc", "wait 600", "key tab", "key enter", "wait 800", "shot 03-discarded"] + T("3 of 100 routes"))
scene("editor-touch", "Route editor by touch: Add here, Undo, Points, Done", [FIX] + open_list_touch() + REVEAL + ['tap "' + MK_ON + 'Old town"', "wait 400", 'tap "' + MK_ON + 'Old town"', "wait 800",
      'tap "Edit points"', "wait 400", 'tap "Edit points"', "wait 1000", "shot 01-editor", 'tap "Add here"', "wait 600", "shot 02-added"] + TP("7 points") +
      ['tap "Undo"', "wait 600"] + TP("6 points") + ['tap "Points"', "wait 800", "shot 03-points"] + TP("1  Market") + ['tap "Done"', "wait 800", 'tap "Done"', "wait 1000", "shot 04-page"] + T("Zoom to route"))
TWO_POINTS = ["key ctrl+n", "wait 900", "key enter", "wait 500", "key left", "key left", "key left", "key up", "key up", "wait 600", "key enter", "wait 600"]   # a new route of two points
WIDE = "640x480,800x480,720x720"   # the plate has room for the name
scene("editor-save-fail", "Done when the card cannot be written: Cannot save the route; OK goes back to the editor with the points", LIST_KB + TWO_POINTS + ["key esc", "wait 900", "shot 01-cannot-save"] +
      T("Cannot save the route") + TP("try Done again") + ["key enter", "wait 600", "shot 02-editor"] + T("Add here") + TP("2 points"), routes="sample+rofail")
scene("editor-away", "The launcher hides Atlas while a new route is edited: the route is written then (back in front, the plate has its automatic name); Done adds no second copy",
      LIST_KB + TWO_POINTS + ["shot 01-two", "hide", "expect hidden", "wait 800", "show", "expect visible", "wait 800", "shot 02-after-show"] + AT(WIDE, TP("Route 2026-12-0")) + T("Add here") +
      ["key esc", "wait 1000", "shot 03-page", "key esc", "wait 900", "shot 04-list"] + T("4 of 100 routes"), lifecycle=True)
scene("editor-close", "The launcher closes Atlas while a new route is edited: Atlas quits at once and writes the route as it ends (its log line: the route in the editor saved, closed)",
      LIST_KB + TWO_POINTS + ["shot 01-two", "close", "expect quit"], lifecycle=True)
scene("unreadable", "A listed route whose file cannot be read any more: its page opens from what the list read; Edit points says Cannot read this route",
      LIST_KB + [DOWN, DOWN, "key enter", "wait 800", "shot 01-page"] + TP("Old town") + T("Zoom to route") + [DOWN, DOWN, "key enter", "wait 600", "shot 02-cannot-read"] + TP("Cannot read this route") +
      T("Zoom to route"), routes="sample+unreadable")
scene("add-place", "Add place: the saved places, nearest to the crosshair first; Enter adds the place as a named point", EDIT_KB + ["key p", "wait 800", "shot 01-places"] + T("Cafe") +
      ["key enter", "wait 900", "shot 02-added"] + TP("13 points") + ["key l", "wait 800", "key end", "wait 400", "shot 03-points"])
scene("points", "Points: numbered, the distance so far; Ctrl+O on a point: Move up, Move down, Remove point; Done goes back to the map", EDIT_KB + ["key l", "wait 800", "shot 01-points"] +
      T("1  Start pier", "0.0 km", "Done") + [DOWN, DOWN, "key ctrl+o", "wait 600", "shot 02-options"] + T("Move up", "Move down", "Remove point") + [DOWN, "key enter", "wait 700", "shot 03-moved"] +
      ["key ctrl+o", "wait 500", DOWN, DOWN, "key enter", "wait 700", "shot 04-removed"] + TP("11 points") + ["key tab", "key enter", "wait 900", "shot 05-editor"] + T("Add here"))
scene("points-touch", "Points by touch: a 3 s hold on a point opens its options; the first point has no Move up", EDIT_KB + ['tap "Points"', "wait 900", "shot 01-points"] +
      ['hold "1  Start pier" 3400', "wait 600", "shot 02-options"] + T("Move down", "Remove point") + NT("Move up"))

# ---------------------------------------------------------------------------------------------------- import and export
scene("import", "Import GPX from the Routes list: the routes of the file, New and the list; Import adds them (hidden on the map)", LIST_KB + ["key tab", "key enter", "wait 1200", "shot 01-browser"] +
      ["key enter", "wait 1200", "shot 02-folder", "key enter", "wait 1600", "shot 03-preview"] + T("Cancel") + ["key enter", "wait 1500", "shot 04-imported"] + TP("of 100 routes"))
scene("export", "Export GPX on the route page (Ctrl+E): What, Where, File; Save file writes the GPX", PAGE_KB + ["key ctrl+e", "wait 900", "shot 01-export"] + T("Save file") + TP("Harbour loop") +
      ["key enter", "wait 1500", "shot 02-saved"] + T("Saved", "OK") + ["key enter", "wait 700", "shot 03-page"] + T("Zoom to route"))

# ---------------------------------------------------------------------------------------------------- Send to BLE GPS
scene("send-preview", "Send route preview: the route, the points sent, the device's free routes, Added as; nothing on the device changes; Cancel has the focus",
      SEND_KB + ["shot 01-preview"] + T("Send 1 route to the BLE GPS", "Route", "Points sent", "12 of 12", "Free routes on the device", "15 of 16", "Added as", "a new route", NOTE_NEW, "Cancel", "Send 1 route") +
      WIF("Nothing is written before Send") + ["key enter", "wait 900", "shot 02-cancelled"] + T("Zoom to route") + NT("Send 1 route"), t114="ok")
scene("send-same", "Send route preview: the BLE GPS lists a route of the same name: the amber notice, Added as a second copy", SEND_KB + ["shot 01-same"] + T("a second copy") +
      TP("The BLE GPS has a route called Harbour loop already: a second copy") + T("Send 1 route"), t114="ok+rtsame")
scene("send-sent", "Send route: Send 1 route, the progress, Sent; the route page says it is on the BLE GPS", SEND_KB + ["key right", "wait 300", "shot 01-on-send", "key enter", "wait 600", "shot 02-progress"] +
      T("Sending to the BLE GPS") + ["wait 3500", "shot 03-sent"] + T("Sent", "OK") + TP("is on the BLE GPS: 12 points") + ["key enter", "wait 900", "shot 04-page"] + T("sent 2026-12-05"), t114="ok+slow")
scene("send-touch", "Send route by touch: Send to BLE GPS, the preview, Send 1 route, Sent", SEND_TOUCH + ["shot 01-preview", 'tap "Send 1 route"', "wait 4000", "shot 02-sent"] + T("Sent", "OK"), t114="ok")
SEND_LONG = LIST_KB + ["key enter", "wait 800", "key ctrl+s", LINK, "wait 1500"]   # the route of 1,500 points (132 sent): a send long enough to cancel
scene("send-cancel", "Send route: Cancel (Esc) while it sends: the client stops its own upload; Cancelled, nothing else on the device changed",
      SEND_LONG + ["key right", "key enter", "wait 900", "shot 01-sending", "key esc", "wait 300", "shot 02-stopping", "wait 3000", "shot 03-cancelled"] + T("Cancelled") + ["key enter", "wait 900"],
      routes="long", t114="ok+slow")
scene("send-lost", "Send route: the link goes during the send: Link lost, Close or Send again", SEND_KB + ["key right", "key enter", "wait 3000", "shot 01-lost"] + T("Link lost") +
      ["key enter", "wait 900", "shot 02-after"], t114="ok+rtlost")
scene("send-full", "Send route preview: every route slot of the BLE GPS is taken: the reason, Send 1 route dimmed", SEND_KB + ["shot 01-full"] + T("No free route on the BLE GPS") + TP("16 routes"), t114="ok+rtfull")
scene("send-old", "Send route preview: the firmware keeps no routes: the reason with its version, Send 1 route dimmed", SEND_KB + ["shot 01-old"] + T("Firmware too old for routes") + TP("0.10.0"), t114="ok+rtnone")
scene("send-space", "Send route preview: not enough space on the BLE GPS: the reason with the bytes", SEND_KB + ["shot 01-space"] + T("Not enough space on the BLE GPS") + TP("100 B free"), t114="ok+rtspace")
scene("send-farleg", "Send route preview: a leg is longer than 200 km: the reason, the leg", LIST_KB + [DOWN, "key enter", "wait 800", "key ctrl+s", LINK, "wait 1200", "shot 01-farleg"] +
      T("A leg is longer than 200 km"), routes="farleg", t114="ok")
scene("send-fit", "Send route preview of a route of 1,500 points: the BLE GPS keeps 1,000: the amber notice of the fit", LIST_KB + ["key enter", "wait 800", "key ctrl+s", LINK, "wait 1500", "shot 01-fit"] +
      T("Send 1 route") + [DOWN] * 4 + ["wait 400", "shot 02-notes"] + TP("of 1500 points are sent"), routes="long", t114="ok")
scene("send-lifecycle", "Leaving Atlas (the launcher hides it) while a route is sent: the send is cancelled cleanly, the result says Cancelled when the app is shown again",
      SEND_LONG + ["key right", "key enter", "wait 900", "shot 01-sending", "hide", "expect hidden", "wait 1500", "show", "expect visible", "wait 1000", "shot 02-after-show"] + T("Cancelled"),
      routes="long", t114="ok+slow", lifecycle=True)


def render(group, sizes, ppmm, sc):
    L = []
    L.append("# Deck Atlas, Routes (0.7.0): %s. Synthetic only: routes and places made up round the demonstration GPS's point (src/ui/atlas_routes_demo.cpp, src/core/places_demo.cpp) and the scripted BLE GPS of the harness (src/ui/atlas_t114_demo.hpp)." % sc["title"])
    L.append("# Written by tests/tools/gen_routes_scenes.py.")
    L.append("title Routes: %s" % sc["title"])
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
        L.append("env DECKATLAS_GPS_FEED fix3d")
        L.append("env DECKATLAS_GPS_SOURCE usb")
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
            path = os.path.join(OUT, "%s-routes-%s.scene" % (group, sc["name"]))
            with open(path, "w", encoding="utf-8", newline="\n") as f:
                f.write(render(group, sizes, ppmm, sc))
            n += 1
    print("wrote %d scenes (%d scenes x %d groups)" % (n, len(SCENES), len(GROUPS)))


if __name__ == "__main__":
    main()
