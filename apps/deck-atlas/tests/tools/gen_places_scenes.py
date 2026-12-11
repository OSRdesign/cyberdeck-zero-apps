#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Writes the scenes of the Places pages (tests/scenes/qa-places-*.scene, qa-small-places-*.scene, qa-narrow-places-*.scene): one per
screen or state of the design canvas (docs/decisions.md, "Places, P3"), at the QA sizes (640x480 800x480 480x480 720x720 480x640
480x800), at 480x320 with ppmm 630 and at 320x480 with ppmm 630. Everything is synthetic: DECKATLAS_PLACES names a scenario of
src/core/places_demo.cpp (places placed round the demonstration GPS's invented point, never a real place), DECKATLAS_VIEW_FIXTURE puts
the view on the fixture map at that zoom (no coordinate in a scene file), the GPS is a feed of invented sentences.
    python3 -I tests/tools/gen_places_scenes.py        (run from the app folder; the scene files are committed)

What the checks mean here: `expect whole` is used for the fixed words of a page (a word must never be cut or covered); the words of a dialog or of a
sheet are checked with `expect text`, because the harness's `whole` also fails on the page's own text that lies under a dialog.
"""
import os

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "scenes")
GROUPS = [("qa", "640x480 800x480 480x480 720x720 480x640 480x800", None),
          ("qa-small", "480x320", 630),
          ("qa-narrow", "320x480", 630)]


def W(*texts):
    return ['expect whole "%s"' % t for t in texts]


def T(*texts):
    return ['expect text "%s"' % t for t in texts]


def WIF(*texts):
    return ['expect wholeif %s' % " ".join('"%s"' % t for t in texts)]


def NT(*texts):
    return ['expect notext "%s"' % t for t in texts]


def TP(text):
    return ['expect textpart "%s"' % text]


SCENES = []


def scene(name, title, env, steps, gps=False, feed="fix3d", view=16):
    SCENES.append(dict(name=name, title=title, env=env, steps=steps, gps=gps, feed=feed, view=view))


FIRST = ["wait 2800"]   # the GPS has a fix, the places are read
DOWN = "key down"
# The Map menu without a keyboard: Add here is the fifth row (0.6.0) and starts below the sheet's edge on the short screens. The arrow keys move the
# highlight (a key press is not a physical keyboard: the on-screen one still shows) and the list scrolls the highlighted row into view, so it can be
# tapped at every size: a highlighted row acts on the first tap. (A drag does not do: how far it throws differs by size, and where the sheet cannot
# scroll a drag that starts on a row ends as a tap on that row.)
MENU_TO_ADD_HERE = 5   # Places, Tracks, Record track, Routes (0.7.0), BLE GPS waypoints, Add here

# ---------------------------------------------------------------------------------------------------- the map
scene("map", "map with place markers, one selected (bubble with distance)", {"DECKATLAS_PLACES": "sample", "DECKATLAS_PLACE_SELECT": "Cafe"},
      FIRST + ["shot 01-map", "expect esc", 'expect text "Map"'] + ["type -"] * 3 + ["wait 1200", "shot 02-dots-below-zoom-14"] + ["type +"] * 3 +
      ["wait 1200", "shot 03-names-again"], gps=True)
scene("map-nogps", "map with place markers, the GPS off: the bubble has the name only", {"DECKATLAS_PLACES": "sample", "DECKATLAS_PLACE_SELECT": "Cafe"},
      ["wait 1800", "shot 01-map-no-position", "expect esc"])
scene("map-many", "map with 60 places in view: the names are dropped, the markers stay", {"DECKATLAS_PLACES": "many"},
      FIRST + ["shot 01-map-many", "expect esc"], gps=True)
scene("map-cjk", "map with CJK names, the bubble of a CJK name", {"DECKATLAS_PLACES": "cjk", "DECKATLAS_PLACE_SELECT": "#1"},
      FIRST + ["shot 01-map-cjk", "expect esc"], gps=True)
scene("map-keys", "selecting by key: ] and [ select the next and previous place, Enter opens it, Esc deselects",
      {"DECKATLAS_PLACES": "sample"},
      FIRST + ["keyboards 1", "key ]", "wait 800", "shot 01-first-selected", "key ]", "wait 800", "shot 02-next", "key [", "wait 500", "key enter", "wait 600",
               "shot 03-opened"] + WIF("Latitude") + ["key esc", "wait 2000", "key esc", "wait 2000", "shot 04-back-on-map", "expect noquit", "key esc", "expect quit"], gps=True)

# ---------------------------------------------------------------------------------------------------- the menu
# the Map menu (0.7.0): Places, Tracks, Record track, Routes, BLE GPS waypoints, Add here, Add at map centre, Import GPX, Export places, GPS status,
# Follow me; BLE GPS waypoints and the rows under it may be scrolled out of the sheet on the short screens
MENU_ROWS = T("Places (47)", "Routes (0)", "Esc closes") + WIF("BLE GPS waypoints", "Add here", "Add at map centre", "Import GPX", "Export places", "GPS status", "Follow me")
scene("menu", "Map menu opened by the Menu button (touch: no key letters)", {"DECKATLAS_PLACES": "n47"},
      FIRST + ["tap \"Menu\"", "wait 600", "shot 01-menu"] + MENU_ROWS + ["key esc", "wait 400", "shot 02-closed", "expect notext \"Esc closes\""], gps=True)
scene("menu-kb", "Map menu opened by Ctrl+O (keyboard: the keys are shown), and the 3 s hold sheet", {"DECKATLAS_PLACES": "n47"},
      FIRST + ["keyboards 1", "key ctrl+o", "wait 600", "shot 01-menu-keys"] + MENU_ROWS + ["key esc", "wait 300", "key ctrl+alt+h", "wait 600", "shot 02-hold-sheet"] +
      T("Add place here", "Add at my position", "Esc closes") + WIF("Places (47)") + TP("This point:"), gps=True)
scene("menu-nogps", "Map menu with the GPS off: no GPS status, no Follow me", {"DECKATLAS_PLACES": "sample"},
      ["wait 1500", "keyboards 1", "key ctrl+o", "wait 600", "shot 01-menu-no-gps"] + T("Places (9)", "Routes (0)") + WIF("BLE GPS waypoints", "Add here", "Add at map centre", "Import GPX", "Export places") +
      ["expect notext \"GPS status\"", "expect notext \"Follow me\""])

# ---------------------------------------------------------------------------------------------------- the list
LIST_HEAD = W("Add", "Sort")
scene("list-kb", "Places list with a keyboard: search, sort, count, options", {"DECKATLAS_PLACES": "n47"},
      FIRST + ["keyboards 1", "key p", "wait 800", "shot 01-list"] + LIST_HEAD + TP("47 of 2000 places") + TP("Ctrl+O: options") +
      ["key enter", "wait 500", "shot 02-sort-name", "expect text \"Name\"", "type ca", "wait 600", "shot 03-search"] + TP("3 of 47 match") +
      ["key esc", "wait 500", "shot 04-search-cleared"] + TP("47 of 2000 places") +
      ["type zzz", "wait 500", "shot 05-no-match", "expect text \"No place matches.\"", "key esc", "wait 300", "key enter", "wait 300", DOWN, "key ctrl+o", "wait 600",
       "shot 06-options"] + T("Show on map", "Esc closes"), gps=True)
scene("list-keys-search", "typing in the Places list with a keyboard: the letters of the deck's navigation aliases (c = Right) are text, the Sort row stays as it was",
      {"DECKATLAS_PLACES": "n47"},
      FIRST + ["keyboards 1", "key p", "wait 800", "expect text \"Nearest\"", "key c", "key a", "wait 700", "shot 01-typed-ca"] + TP("3 of 47 match") + ["expect text \"Nearest\"",
       "key esc", "wait 500", "shot 02-cleared", "expect text \"Nearest\""] + TP("47 of 2000 places") + ["key f", "key x", "key z", "wait 500", "shot 03-aliases-typed", "expect text \"Nearest\""] +
      TP("0 of 47 match"), gps=True)
scene("list-touch", "Places list without a keyboard: no search field, Hold 3 s for the options", {"DECKATLAS_PLACES": "n47"},
      FIRST + ["key p", "wait 800", "shot 01-list"] + LIST_HEAD + TP("47 of 2000 places") + TP("Hold 3 s: options") +
      ["hold \"Cafe\" 3400", "wait 600", "shot 02-options-by-hold"] + T("Show on map", "Esc closes") +
      ["key esc", "wait 400", "tap \"Sort\"", "tap \"Sort\"", "wait 400", "shot 03-sort-name", "expect text \"Name\""], gps=True)
scene("list-nopos", "Places list with no position: distances hidden, sorted by newest, said in amber", {"DECKATLAS_PLACES": "sample"},
      ["wait 1500", "key p", "wait 800", "shot 01-list-no-position"] + LIST_HEAD + TP("9 of 2000 places") + TP("No position, so no distances."))
scene("list-cjk", "Places list with CJK names and a 63 character name", {"DECKATLAS_PLACES": "cjk"},
      FIRST + ["key p", "wait 800", "shot 01-list-cjk"] + LIST_HEAD + TP("7 of 2000 places"), gps=True)
scene("list-empty", "Places list, first use: no places yet", {},
      ["wait 1200", "key p", "wait 800", "shot 01-list-empty"] + W("Add", "No places yet") + TP("0 of 2000 places") + TP("Add one from the map menu"))
scene("list-full", "Places list at the limit: 2000 of 2000, Add disabled", {"DECKATLAS_PLACES": "full"},
      FIRST + ["key p", "wait 1200", "shot 01-list-full"] + W("Add", "Sort") + TP("2000 of 2000 places") +
      ["tap \"Add\"", "wait 400", "shot 02-add-does-nothing", "expect notext \"Add place\""], gps=True)
scene("list-loading", "Places list while the file is read (a slow card), then loaded", {"DECKATLAS_PLACES": "sample", "DECKATLAS_PLACES_DELAY_MS": "4000"},
      ["wait 300", "key p", "wait 800", "shot 01-loading"] + W("Add") + TP("Reading places...") + ["wait 4500", "shot 02-loaded"] + TP("9 of 2000 places"))
scene("list-damaged", "Places file damaged: kept as .damaged, the list starts empty and says so", {"DECKATLAS_PLACES": "damaged"},
      ["wait 1500", "key p", "wait 800", "shot 01-damaged"] + TP("places.gpx was damaged"))

# ---------------------------------------------------------------------------------------------------- the place page
PLACE_ROWS = WIF("Latitude", "Longitude", "Elevation", "Created", "Show on map", "Rename", "Edit position", "Send to BLE GPS", "Delete")
OPEN_CAFE = ["key p", "wait 700", "tap \"Cafe\"", "tap \"Cafe\"", "wait 600"]   # the Sort row is highlighted first: the first tap selects, the second opens
scene("place", "Place page: head, information rows, actions; Delete asks first (Enter alone cancels)", {"DECKATLAS_PLACES": "sample"},
      FIRST + OPEN_CAFE + ["shot 01-place"] + PLACE_ROWS + TP("Meet here at six.") +
      [DOWN] * 5 + ["wait 400", "shot 02-actions"] +   # the actions: Show on map, Rename, Edit position, Send to BLE GPS (0.5.0), Delete
      ["key enter", "wait 500", "shot 03-delete-asks"] + T("Delete Cafe?", "Cancel", "Delete") + TP("It is removed from Atlas.") + TP("This cannot be undone.") +
      ["key enter", "wait 400", "shot 04-cancelled", "expect notext \"This cannot be undone.\"", "key enter", "wait 500", "key right", "key left", "key tab", "wait 300", "shot 04b-delete-focused", "key tab", "key down", "key up", "key tab", "key enter", "wait 800",
       "shot 05-deleted"] + TP("Cafe deleted") + TP("8 of 2000 places"), gps=True)
scene("delete-touch", "the delete dialog by touch: tap Cancel keeps the place, tap Delete removes it", {"DECKATLAS_PLACES": "sample"},
      FIRST + OPEN_CAFE + [DOWN, DOWN, DOWN, DOWN, "key enter", "wait 500", "shot 01-asks"] + T("Delete Cafe?", "Cancel", "Delete") +
      ["tap \"Cancel\"", "wait 500", "shot 02-cancelled", "expect notext \"This cannot be undone.\""] + WIF("Delete") + [DOWN, "key enter", "wait 500", "tap \"Delete \"", "wait 800",
       "shot 03-deleted"] + TP("Cafe deleted") + TP("8 of 2000 places"), gps=True)
scene("edit-position-keys", "Edit position by keys only: Up reaches Use my position and Use map centre, Left and Right move between them, Enter fills, Down reaches Cancel and Save",
      {"DECKATLAS_PLACES": "sample"},
      ["wait 1500", "keyboards 1"] + OPEN_CAFE + [DOWN, DOWN, "key enter", "wait 900", "shot 01-position"] + W("Latitude, longitude") +
      ["key up", "wait 300", "shot 02-ring-mine", "key left", "wait 300", "shot 03-ring-centre", "key right", "wait 300", "key enter", "wait 700", "shot 04-filled-mine",
       "key up", "key up", "wait 300", "shot 05-ring-centre-again", "key enter", "wait 700", "shot 06-filled-centre",
       "key down", "wait 300", "shot 07-ring-cancel", "key right", "wait 300", "shot 08-ring-save", "key left", "wait 300", "key enter", "wait 800", "shot 09-back-on-the-place"] +
      WIF("Show on map", "Rename", "Edit position") + ["expect notext \"Latitude, longitude\""], gps=True, feed="follow")
scene("edit-position-keys-osk", "Edit position by keys with the on-screen keyboard up: the fills are reached and used by keys, Cancel and Save are away",
      {"DECKATLAS_PLACES": "sample"},
      ["wait 1500"] + OPEN_CAFE + [DOWN, DOWN, "key enter", "wait 1200", "shot 01-osk", "expect osk on", "key up", "wait 400", "shot 02-ring-mine", "key enter", "wait 800", "shot 03-filled-mine",
       "expect osk on", "key up", "key up", "wait 400", "key enter", "wait 800", "shot 04-filled-centre", "expect osk on"] + ["expect notext \"Cancel\""], gps=True, feed="follow")
scene("place-long", "Place page with a 63 character name (two lines), the T114 note", {"DECKATLAS_PLACES": "long"},
      FIRST + ["key p", "wait 700", DOWN, DOWN, "key enter", "wait 600", "shot 01-place-long"] + TP("The BLE GPS keeps 24 bytes. It shows:") + PLACE_ROWS, gps=True)
scene("place-cjk", "Place page with a CJK name and a CJK note", {"DECKATLAS_PLACES": "cjk"},
      FIRST + ["key p", "wait 700", "tap \"カフェ 東口\"", "tap \"カフェ 東口\"", "wait 600", "shot 01-place-cjk"] + PLACE_ROWS, gps=True)
scene("place-nopos", "Place page with no position: no distance line", {"DECKATLAS_PLACES": "sample"},
      ["wait 1500"] + OPEN_CAFE + ["shot 01-place-no-position"] + PLACE_ROWS)

# ---------------------------------------------------------------------------------------------------- rename, add, position
RENAME_FLOW = OPEN_CAFE + [DOWN, "key enter", "wait 700"]   # the highlight starts on Show on map: one down is Rename, two Edit position
scene("rename", "Rename with a keyboard: one field, Enter saves, Esc cancels, the T114 note while typing", {"DECKATLAS_PLACES": "sample"},
      FIRST + ["keyboards 1"] + RENAME_FLOW + ["shot 01-rename"] + T("Rename", "Cancel", "Save") + TP("Up to 100 characters.") +
      ["type \"Cafe by the old railway station\"", "wait 400", "shot 02-rename-t114"] + TP("The BLE GPS keeps 24 bytes.") +
      ["key enter", "wait 700", "shot 03-renamed"] + TP("Renamed") + ["key esc", "wait 500"], gps=True)
scene("rename-select", "Rename selects the old name, like Add place: typing replaces it", {"DECKATLAS_PLACES": "sample"},
      FIRST + ["keyboards 1"] + RENAME_FLOW + ["shot 01-old-name-selected"] + T("Rename", "Cafe") + ["type \"Bakery\"", "wait 400", "shot 02-typed-replaces"] +
      T("Bakery") + ["key enter", "wait 700", "shot 03-renamed"] + TP("Renamed") + T("Bakery") + ["expect notext \"Cafe\"", "key esc", "wait 500"], gps=True)
scene("rename-select-keys", "Rename with the old name selected: Left deselects and moves the cursor, Backspace clears, Esc cancels", {"DECKATLAS_PLACES": "sample"},
      FIRST + ["keyboards 1"] + RENAME_FLOW + ["key left", "type \"X\"", "wait 300", "shot 01-left-deselects"] + T("XCafe") +
      ["key ctrl+a", "key backspace", "wait 300", "shot 02-cleared", "expect notext \"XCafe\"", "key esc", "wait 600", "shot 03-cancelled"] + WIF("Rename", "Edit position"), gps=True)
OPEN_LONG = ["key p", "wait 700", DOWN, DOWN, "key enter", "wait 600", DOWN, "key enter", "wait 700"]   # the 63 character name, then Rename
scene("rename-select-long", "Rename selects a 63 character name that overflows the field: typing replaces all of it, Enter saves", {"DECKATLAS_PLACES": "long"},
      FIRST + ["keyboards 1"] + OPEN_LONG + ["shot 01-long-selected"] + T("Rename") + TP("Car park behind") + ["type \"Short bakery\"", "wait 400", "shot 02-typed-replaces"] +
      T("Short bakery") + ["expect notext \"Car park behind\"", "key enter", "wait 700", "shot 03-renamed"] + TP("Renamed") + T("Short bakery") + ["expect notext \"Car park behind\"", "key esc", "wait 500"], gps=True)
scene("rename-select-cjk", "Rename selects a long CJK name that overflows the field: typing replaces all of it, Enter saves", {"DECKATLAS_PLACES": "cjk"},
      FIRST + ["keyboards 1", "key p", "wait 700"] + [DOWN] * 6 + ["key enter", "wait 600", DOWN, "key enter", "wait 700", "shot 01-cjk-selected"] + T("Rename") +
      ["type \"パン屋 東口\"", "wait 400", "shot 02-typed-replaces"] + T("パン屋 東口") +
      ["key enter", "wait 700", "shot 03-renamed"] + TP("Renamed") + T("パン屋 東口") + ["key esc", "wait 500"], gps=True)
scene("rename-select-tap", "Rename with the old name selected: a tap on the field (what the selection does), then typing", {"DECKATLAS_PLACES": "sample"},
      FIRST + ["keyboards 1"] + RENAME_FLOW + ["shot 01-old-name-selected", 'tap "Cafe"', "wait 400", "shot 02-after-tap", 'type "X"', "wait 300", "shot 03-typed-after-tap", "key esc", "wait 500"], gps=True)
scene("rename-touch", "Rename without a keyboard: the on-screen keyboard shows by itself", {"DECKATLAS_PLACES": "sample"},
      FIRST + RENAME_FLOW + ["shot 01-rename-osk", "expect osk on"] + T("Rename") + ["keyboards 1", "wait 1600", "shot 02-keyboard-gone", "expect osk off"], gps=True)
scene("rename-empty", "Rename with an empty name: Save does nothing, the hint says why", {"DECKATLAS_PLACES": "sample"},
      FIRST + ["keyboards 1"] + RENAME_FLOW + ["key ctrl+a", "key backspace", "key enter", "wait 500", "shot 01-name-needed"] + TP("A name is needed."), gps=True)
scene("add-here", "Add here: the default name, the live position, the elevation", {"DECKATLAS_PLACES": "sample"},
      FIRST + ["keyboards 1", "key n", "wait 700", "shot 01-add-here"] + T("Add place", "Cancel", "Add") + TP("Your position:") + TP("Elevation 4") +
      ["type Spring", "key enter", "wait 800", "shot 02-added"] + TP("Spring added") + ["key p", "wait 800", "shot 03-list-with-new"] + TP("10 of 2000 places"), gps=True)
scene("add-here-touch", "Add here without a keyboard: the on-screen keyboard, the dialog moves up", {"DECKATLAS_PLACES": "sample"},
      FIRST + ["tap \"Menu\"", "wait 500"] + [DOWN] * MENU_TO_ADD_HERE + ["wait 400", "tap \"Add here\"", "wait 800", "wait 700", "shot 01-add-osk", "expect osk on"] + T("Add place", "Enter saves") + ["expect notext \"Cancel\"", "expect notext \"Your position:\""], gps=True)
scene("add-centre", "Add at map centre: a crosshair marks the centre, no elevation", {"DECKATLAS_PLACES": "sample"},
      ["wait 1500", "keyboards 1", "key shift+n", "wait 700", "shot 01-add-centre"] + T("Add place", "Cancel", "Add") + TP("Map centre:") + TP("No elevation.") +
      ["key enter", "wait 700", "shot 02-added"] + TP("added"))
scene("add-nofix-off", "Add here with the GPS off: it says why and offers Add at centre", {"DECKATLAS_PLACES": "sample"},
      ["wait 1500", "keyboards 1", "key n", "wait 600", "shot 01-gps-off"] + T("GPS is off", "Add at centre", "OK") + TP("The GPS is off. Turn it on in Settings") +
      ["tap \"Add at centre\"", "wait 700", "shot 02-add-at-centre"] + T("Add place"))
scene("add-nofix-wait", "Add here while waiting for a fix", {"DECKATLAS_PLACES": "sample"},
      ["wait 1500", "keyboards 1", "key n", "wait 600", "shot 01-waiting"] + T("No position yet", "Add at centre", "OK") + TP("Waiting for a fix."), gps=True, feed="searching")
scene("add-nofix-old", "Add here with a fix older than 10 s", {"DECKATLAS_PLACES": "sample"},
      ["wait 7000", "keyboards 1", "key n", "wait 600", "shot 01-old-fix"] + T("Add at centre", "OK") + TP("The last fix is more than 10 s old."), gps=True, feed="stale")
scene("add-full", "Add with 2000 places stored: the list is full", {"DECKATLAS_PLACES": "full"},
      FIRST + ["keyboards 1", "key n", "wait 600", "shot 01-full"] + T("Places are full", "OK") + TP("2000 places is the limit."), gps=True)
scene("edit-position", "Edit position: one field, two ways to fill it, an error that explains", {"DECKATLAS_PLACES": "sample"},
      FIRST + ["keyboards 1"] + OPEN_CAFE + [DOWN, DOWN, "key enter", "wait 700", "shot 01-position"] +
      W("Latitude, longitude") + WIF("Use map centre", "Use my position", "Cancel", "Save") + TP("Two numbers, latitude then longitude.") +
      ["key ctrl+a", "type \"12.3, abc\"", "key enter", "wait 400", "shot 02-position-error"] + TP("Not a position. Use two numbers: 12.3456, 65.4321.") +
      ["key ctrl+a", "type \"95, 10\"", "key enter", "wait 400", "shot 03-latitude"] + TP("Latitude must be from -90 to 90.") +
      ["key ctrl+a", "type \"10, 190\"", "key enter", "wait 400", "shot 04-longitude"] + TP("Longitude must be from -180 to 180.") +
      ["tap \"Use map centre\"", "wait 400", "shot 05-map-centre", "key enter", "wait 700", "shot 06-saved"] + TP("Position changed") +
      ["key up", "key up", "wait 300", "shot 07-elevation-cleared"] + TP("unknown"), gps=True)
scene("edit-position-touch", "Edit position without a keyboard: the fills with the keyboard up (a drag first at 640x480)", {"DECKATLAS_PLACES": "sample"},
      ["wait 1500"] + OPEN_CAFE + [DOWN, DOWN, "key enter", "wait 1200", "shot 01-position-osk", "expect osk on"] + W("Enter saves") +
      ["@800x480,720x720,480x640,480x800,480x480,480x320,320x480 expect whole \"Use map centre\"", "@800x480,720x720,480x640,480x800,480x480,480x320,320x480 expect whole \"Use my position\"",
       "@640x480 expect notext \"Use map centre\"",   # the deck's size: the fills lie above the field, only a drag reaches them (owner waiver)
       "@640x480 drag 0.5 0.20 0.5 0.46", "@640x480 wait 400", "@640x480 shot 01b-after-drag", "@640x480 expect whole \"Use map centre\"", "@640x480 expect whole \"Use my position\"",
       "tap \"Use map centre\"", "wait 600", "shot 02-fill-with-keyboard-up", "expect osk on", "tap \"Use my position\"", "wait 600", "shot 03-fill-mine", "expect osk on"] +
      ["expect notext \"Cancel\"", "expect notext \"Save\""], gps=True, feed="follow")

# ---------------------------------------------------------------------------------------------------- import
# Menu rows without a GPS and without places: Places (0), Tracks, Record track (0.6.0), Routes (0.7.0), BLE GPS waypoints (0.5.0), Add here,
# Add at map centre, Import GPX: seven down, Enter (Import GPX and Export places have no key letter; the rows above them are always there)
MENU_TO_IMPORT = 7
MENU_TO_EXPORT = 8     # Export places comes right after Import GPX when there are places
PICKER = ["keyboards 1", "key ctrl+o", "wait 500"] + [DOWN] * MENU_TO_IMPORT + ["key enter", "wait 800"]
# sample.gpx (tests/fixtures/places) holds one track besides its places: since 0.6.0 Import reads tracks too, so its preview is the one of places and
# tracks ("10 places, 1 track", Import 10 + 1; the PLACES and TRACKS groups below the Import row may be scrolled out)
scene("import", "Import GPX: the file browser, the preview of places and tracks (sample.gpx has one track), the result", {},
      ["wait 1500"] + PICKER + ["shot 01-picker"] + W("WHERE IS YOUR GPX FILE?") + WIF("Sample places") +
      ["key enter", "wait 900", "shot 02-files"] + WIF("sample.gpx", "broken.gpx", "golden-write.gpx", "tracks-only.gpx", "Up one level", "Only .gpx files are shown.") +
      ["tap \"sample.gpx\"", "tap \"sample.gpx\"", "wait 1200", "shot 03-preview"] + W("10 places, 1 track", "4 skipped", "Import 10 + 1", "Cancel") + WIF("New", "Already here", "No position") + TP("Tracks keep their points") +
      ["key enter", "wait 900", "shot 04-imported"] + TP("10 places and 1 track added, 4 skipped") + ["keyboards 1", "key ctrl+o", "wait 400", "shot 05-menu-after"] + T("Places (10)"))
scene("import-errors", "Import GPX: a damaged file, and a file with tracks only (read as tracks since 0.6.0: its preview; Esc goes back)", {},
      ["wait 1500"] + PICKER + ["key enter", "wait 900", "key enter", "wait 1000", "shot 01-damaged-file"] +
      T("Cannot read this file", "OK") + TP("It is not a valid GPX file, or it is damaged.") +
      ["key enter", "wait 700", DOWN, DOWN, DOWN, "key enter", "wait 1000", "shot 02-tracks-only"] + W("1 track", "Import 1", "Cancel") +
      TP("Tracks keep their points") + ["key esc", "wait 600", "shot 03-back-in-browser"] + WIF("sample.gpx", "tracks-only.gpx") + NT("Import 1"))
scene("import-twice", "Import GPX twice: the second time everything is already here", {},
      ["wait 1500"] + PICKER + ["key enter", "wait 900", "tap \"sample.gpx\"", "tap \"sample.gpx\"", "wait 1000", "key enter", "wait 1200"] +
      ["key ctrl+o", "wait 500"] + [DOWN] * MENU_TO_IMPORT + ["key enter", "wait 800", "key enter", "wait 900", "tap \"sample.gpx\"", "tap \"sample.gpx\"", "wait 1000",
       "shot 01-preview-nothing-new"] + W("0 places, 0 tracks", "15 skipped", "Import", "Cancel") + ["key esc", "wait 600", "shot 02-back-in-browser"])
scene("import-full", "Import GPX into a full list: no place can be added (Over the limit), the file's track still can; Esc adds nothing", {"DECKATLAS_PLACES": "full"},
      ["wait 2000"] + PICKER + ["key enter", "wait 900", "tap \"sample.gpx\"", "tap \"sample.gpx\"", "wait 1200", "shot 01-preview-full"] + W("0 places, 1 track", "14 skipped", "Import 0 + 1", "Cancel") +
      WIF("Over the limit") + ["key esc", "wait 600", "shot 02-back-in-browser"] + WIF("sample.gpx") + NT("Import 0 + 1"))

# ---------------------------------------------------------------------------------------------------- export
EXPORT_ROWS = W("What", "Where", "File", "Save file")
# the menu with 9 places and no GPS: Places (9), Tracks, Record track, Routes, BLE GPS waypoints, Add here, Add at map centre, Import GPX, Export places: eight down
OPEN_EXPORT = ["wait 1500", "keyboards 1", "key ctrl+o", "wait 500"] + [DOWN] * MENU_TO_EXPORT + ["key enter", "wait 800"]
scene("export-home", "Export all places to the home folder (no stick)", {"DECKATLAS_PLACES": "sample"},
      OPEN_EXPORT + ["shot 01-export"] + EXPORT_ROWS + TP("A GPX 1.1 file with name, position") + TP("All places (9)") +
      ["tap \"Save file\"", "wait 800", "shot 02-saved"] + T("Saved", "OK") + TP("9 places in the Home folder as places-2026-12-05.gpx."))
scene("export-stick", "Export all places to the first USB stick", {"DECKATLAS_PLACES": "sample", "DECKATLAS_EXPORT": "stick"},
      OPEN_EXPORT + ["shot 01-export-stick"] + EXPORT_ROWS + TP("USB stick") +
      ["tap \"Save file\"", "wait 800", "shot 02-saved-stick"] + T("Saved", "OK") + TP("9 places on the USB stick as places-2026-12-05.gpx."))
scene("export-one", "Export one place (from the row options)", {"DECKATLAS_PLACES": "sample"},
      ["wait 1500", "keyboards 1", "key p", "wait 700", DOWN, "key ctrl+o", "wait 600", DOWN, DOWN, DOWN, "key enter", "wait 800",
       "shot 01-export-one"] + EXPORT_ROWS + TP("cafe.gpx") + ["tap \"Save file\"", "wait 800", "shot 02-saved-one"] + TP("1 place in the Home folder as cafe.gpx."))
scene("export-where", "Export: the Where row opens the folder browser", {"DECKATLAS_PLACES": "sample", "DECKATLAS_EXPORT": "stick"},
      OPEN_EXPORT + ["tap \"Where\"", "tap \"Where\"", "wait 900", "shot 01-folder-browser"] + WIF("Where") + ["key enter", "wait 900", "shot 02-folders"] + WIF("Use this folder") +
      ["key enter", "wait 600", "shot 03-back-in-export"] + EXPORT_ROWS)
scene("export-nostick", "Export on a board where /mnt/cyberdeck is an empty folder and no stick is mounted: Where is the Home folder", {"DECKATLAS_PLACES": "sample", "DECKATLAS_EXPORT": "nostick"},
      OPEN_EXPORT + ["shot 01-export-nostick"] + EXPORT_ROWS + TP("Home folder") + ["expect notext \"USB stick\"", "tap \"Save file\"", "wait 800", "shot 02-saved"] + T("Saved", "OK") + TP("9 places in the Home folder as places-2026-12-05.gpx."))
scene("export-gone", "Export to a stick that was pulled (nothing mounted there): No USB stick found", {"DECKATLAS_PLACES": "sample", "DECKATLAS_EXPORT": "gone"},
      OPEN_EXPORT + ["tap \"Save file\"", "wait 800", "shot 01-no-stick"] + T("Cannot save the file", "OK") + TP("No USB stick found. Choose another place."))
scene("export-fail", "Export to a stick that cannot be written: nothing is written, the words say so", {"DECKATLAS_PLACES": "sample", "DECKATLAS_EXPORT": "fail"},
      OPEN_EXPORT + ["tap \"Save file\"", "wait 800", "shot 01-cannot-save"] + T("Cannot save the file", "OK") + TP("The stick is full or read-only. Nothing was written."))

# ---------------------------------------------------------------------------------------------------- keyboard rule
scene("rename-osk-caption", "Rename with the on-screen keyboard: the caption says Enter saves", {"DECKATLAS_PLACES": "sample"},
      FIRST + RENAME_FLOW + ["wait 700", "shot 01-rename-osk-caption", "expect osk on"] + T("Rename", "Enter saves") + ["expect notext \"Cancel\""], gps=True)
scene("keyboard", "a text field of Places: no physical keyboard shows the on-screen one, a keyboard hides it", {"DECKATLAS_PLACES": "sample"},
      FIRST + ["keyboards 0", "key shift+n", "wait 800", "shot 01-no-keyboard", "expect osk on", "keyboards 1", "wait 1600", "shot 02-keyboard", "expect osk off"], gps=True)


def render(group, sizes, ppmm, sc):
    L = []
    L.append("# Deck Atlas, Places (0.4.0): %s. Synthetic only: places made up round the demonstration GPS's point by src/core/places_demo.cpp." % sc["title"])
    L.append("# Written by tests/tools/gen_places_scenes.py.")
    L.append("title Places: %s" % sc["title"])
    L.append("sizes %s" % sizes)
    if ppmm:
        L.append("ppmm %d" % ppmm)
    L.append("env DECKATLAS_DEMO 1")
    L.append("env DECKATLAS_VIEW_FIXTURE %d" % sc["view"])
    L.append("env DECKATLAS_PLACES_AT fix")
    if sc["gps"]:
        L.append("env DECKATLAS_GPS auto")
        L.append("env DECKATLAS_GPS_FEED %s" % sc["feed"])
        L.append("env DECKATLAS_GPS_SOURCE usb")
    for k, v in sc["env"].items():
        L.append("env %s %s" % (k, v))
    L.append("")
    L += sc["steps"]
    return "\n".join(L) + "\n"


def main():
    n = 0
    for name in os.listdir(OUT):
        if name.endswith(".scene") and name.startswith(("qa-places-", "qa-small-places-", "qa-narrow-places-")):
            os.remove(os.path.join(OUT, name))
    for group, sizes, ppmm in GROUPS:
        for sc in SCENES:
            path = os.path.join(OUT, "%s-places-%s.scene" % (group, sc["name"]))
            with open(path, "w", encoding="utf-8", newline="\n") as f:
                f.write(render(group, sizes, ppmm, sc))
            n += 1
    print("wrote %d scenes (%d scenes x %d groups)" % (n, len(SCENES), len(GROUPS)))


if __name__ == "__main__":
    main()
