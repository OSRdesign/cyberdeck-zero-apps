#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Writes the scenes of the Tracks pages (tests/scenes/qa-tracks-*.scene, qa-small-tracks-*.scene, qa-narrow-tracks-*.scene): one per screen or state of the design
canvas "Deck Atlas P4 'GPX tracks'" (docs/decisions.md, "GPX tracks, P4, phase B"), at the QA sizes (640x480 800x480 480x480 720x720 480x640 480x800), at 480x320 with
ppmm 630 and at 320x480 with ppmm 630. Everything is synthetic: DECKATLAS_TRACKS names a scenario of src/ui/atlas_tracks_demo.hpp (tracks and a walk made up round the
demonstration GPS's invented point, never a real place; HARNESS ONLY), DECKATLAS_VIEW_FIXTURE puts the view on the fixture map at that zoom, the GPS is a feed of invented
sentences. The recording of the scenes runs on a clock of its own that is ahead of the real one (41:07 at the start), so no scene waits for a walk.
    python3 -I tests/tools/gen_tracks_scenes.py        (run from the app folder; the scene files are committed)

`expect whole` is used for the fixed words of a page (a word must never be cut or covered); the words of a dialog or of a sheet are checked with `expect text`, because the
harness's `whole` also fails on the page's own text that lies under a dialog.
"""
import os

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "scenes")
GROUPS = [("qa", "640x480 800x480 480x480 720x720 480x640 480x800", None),
          ("qa-small", "480x320", 630),
          ("qa-narrow", "320x480", 630)]
PREFIXES = ("qa-tracks-", "qa-small-tracks-", "qa-narrow-tracks-")


def W(*texts):
    return ['expect whole "%s"' % t for t in texts]


def T(*texts):
    return ['expect text "%s"' % t for t in texts]


def WIF(*texts):
    return ['expect wholeif %s' % " ".join('"%s"' % t for t in texts)]


def TP(text):
    return ['expect textpart "%s"' % text]


def FULL(lines):
    """Lines run at the sizes whose screens are tall enough for the long words of a dialog (the 480x320 screen has the short ones)."""
    return ["@640x480,800x480,480x480,720x720,480x640,480x800 " + l for l in lines]


def NT(*texts):
    return ['expect notext "%s"' % t for t in texts]


def AT(sizes, lines):
    """Lines run only at these sizes (a comma list)."""
    return ["@%s %s" % (sizes, l) for l in lines]


NOT_SQ = "640x480,800x480,720x720,480x640,480x800,480x320,320x480"   # all but 480x480: its big type shortens long values (fit_value: dots in the middle) or drops them
SQ = "480x480"
LONG_AWAY = "640x480,800x480,480x480,720x720,480x640,480x800,320x480"  # the screens 400 px tall or more: the long words of the away dialog (480x320 has the compact ones)
FILES_SCROLL = "640x480,800x480,480x480,480x320"   # the screens where the import folder's rows do not all fit: the list is dragged before a file is tapped


SCENES = []


def scene(name, title, steps, tracks="", gps=False, feed="fix3d", view=14, env=None, lifecycle=False, places="", gps_source="usb", fail="", export="", keyboards=True):
    e = {}
    if tracks:
        e["DECKATLAS_TRACKS"] = tracks
    if fail:
        e["DECKATLAS_TRACKS_FAIL"] = fail
    if export:
        e["DECKATLAS_EXPORT"] = export
    if places:
        e["DECKATLAS_PLACES"] = places
    e.update(env or {})
    SCENES.append(dict(name=name, title=title, env=e, steps=steps, gps=gps, feed=feed, gps_source=gps_source, view=view, lifecycle=lifecycle))


DOWN = "key down"
UP = "key up"
FIX = "wait 2400"      # the GPS has a fix, the tracks are read



MK_ON = "● "      # a track shown on the map
MK_OFF = "○ "     # hidden
KB = ["keyboards 1"]
LIST_KB = [FIX, "keyboards 1", "key k", "wait 800"]
MENU_TOUCH = ['tap "Menu"', "wait 600"]


def open_list_touch(n):
    """Menu button, then the Tracks row (the first tap highlights it, the second opens)."""
    return MENU_TOUCH + ['tap "Tracks (%d)"' % n, "wait 400", 'tap "Tracks (%d)"' % n, "wait 800"]


# ---------------------------------------------------------------------------------------------------- the map
scene("map-rec", "Map while recording: the REC chip and the red line, the saved track in blue", [FIX, "wait 1200", "shot 01-map-recording", "expect esc", "expect noquit"], tracks="near+rec", gps=True)
scene("map-gap", "Map with a fix gap in the recording: the red line is open there, never a straight line across", [FIX, "wait 1200", "shot 01-map-gap"], tracks="near+rec-gap", gps=True)
scene("map-paused", "Map while the recording is paused: amber chip with two bars", [FIX, "wait 1200", "shot 01-map-paused"], tracks="near+rec-paused", gps=True)
scene("map-nofix", "Map while the fix is lost: amber NO FIX chip, the line stops at the last point", [FIX, "wait 1200", "shot 01-map-nofix"], tracks="near+rec-nofix", gps=True)
scene("map-saved", "Map with saved tracks: only the newest is shown (blue, 3 px with a white edge), no REC chip", [FIX, "wait 800", "shot 01-map-saved", "expect esc"], tracks="near", gps=True)
scene("map-saved-two", "Show a second track from the list (Space): both are blue, the hidden one is not drawn", LIST_KB + [DOWN, "key space", "wait 800", "shot 01-second-marked"] + T(MK_ON + "Harbour loop") +
      ["key esc", "wait 1500", "shot 02-map-two"], tracks="near", gps=True)
scene("map-hide-all", "Hide all tracks (H): nothing is drawn, the marks are open circles, a notice says so", LIST_KB + ["key h", "wait 700", "shot 01-hidden"] + T(MK_OFF + "Morning walk") + TP("All tracks hidden") +
      ["key esc", "wait 1500", "shot 02-map-none"], tracks="near", gps=True)

# ---------------------------------------------------------------------------------------------------- the Map menu
scene("menu-kb", "Map menu opened by Ctrl+O: Tracks (6) K and Record track R after Places; Esc, then K opens the list", [FIX, "keyboards 1", "key ctrl+o", "wait 600", "shot 01-menu"] +
      T("Tracks (6)", "Record track", "Esc closes") + WIF("BLE GPS waypoints", "Add here", "Import GPX", "Export places") + ["key esc", "wait 400", "key k", "wait 800", "shot 02-list"] + W("Record") +
      ["key esc", "wait 800", "shot 03-map", "expect noquit"], tracks="sample", gps=True)
scene("menu-touch", "Map menu by the Menu button (no key letters): the Tracks row opens the list", [FIX] + open_list_touch(6) + ["shot 01-list"] + W("Record") + NT("Esc closes"), tracks="sample", gps=True)
scene("menu-rec", "Map menu while recording: the second row is Recording with the elapsed time, a chevron; it opens the Recording page", [FIX, "keyboards 1", "key ctrl+o", "wait 600", "shot 01-menu"] +
      TP("Recording  4") + T("Tracks (3)") + ["key down", "key down", "key enter", "wait 700", "shot 02-recording-page"] + TP("Recording") + ["key esc", "wait 700"], tracks="near+rec", gps=True)

# ---------------------------------------------------------------------------------------------------- the list
scene("list-kb", "Tracks list with a keyboard: the marks, counts, the detail line; Space shows or hides, H hides all", LIST_KB + ["shot 01-list"] + W("Record") + TP("tracks") + TP("Space: show or hide") +
      T(MK_ON + "Morning walk", MK_OFF + "Harbour loop") + [DOWN, "wait 300", "shot 02-second-row", "key space", "wait 500", "shot 03-shown"] + T(MK_ON + "Harbour loop") + ["key space", "wait 400"] + T(MK_OFF + "Harbour loop") +
      ["key h", "wait 500", "shot 04-all-hidden"] + T(MK_OFF + "Morning walk") + TP("0 on the map"), tracks="sample", gps=True)
scene("list-touch", "Tracks list without a keyboard: the hint says how to reach the options (hold 3 s)", [FIX] + open_list_touch(6) + ["shot 01-list"] + W("Record") + TP("Hold 3 s: options"), tracks="sample", gps=True)
scene("list-many", "Tracks list with 60 tracks: the count says 60 of 200", LIST_KB + ["shot 01-list"] + TP("60 of 200 tracks") + [DOWN] * 5 + ["wait 300", "shot 02-scrolled"], tracks="many", gps=True)
scene("list-cjk", "Tracks list with CJK names and a 90 character name: cut with dots, never a missing-glyph box", LIST_KB + ["shot 01-list"] + TP("4 of 200 tracks") + [DOWN] * 3 + ["wait 300", "shot 02-long"], tracks="cjk", gps=True)
scene("list-long", "Tracks list with a 90 character name on the first row", LIST_KB + ["shot 01-list"] + TP("2 of 200 tracks"), tracks="long", gps=True)
scene("list-empty", "Tracks list, first use: one plain text, the Record button", LIST_KB + ["shot 01-empty"] + T("No tracks yet") + W("Record") + TP("0 of 200 tracks") + ["key esc", "wait 600", "expect noquit"], tracks="none", gps=True)
scene("list-full", "Tracks list at the limit: 200 of 200, an amber note, Record dimmed", LIST_KB + ["shot 01-full"] + TP("200 of 200 tracks") + TP("Tracks are full") + W("Record"), tracks="full", gps=True)
scene("list-loading", "Tracks list while the folder is read (a slow card), then loaded", [FIX, "keyboards 1", "key k", "wait 400", "shot 01-reading"] + TP("Reading tracks") + ["wait 3500", "shot 02-loaded"] + TP("6 of 200 tracks"),
      tracks="sample", gps=True, env={"DECKATLAS_TRACKS_DELAY_MS": "3500"})
scene("list-damaged", "A track file that was damaged: kept as .damaged, a notice names it, the list goes on", [FIX, "shot 01-notice"] + TP("walk-old.gpx was damaged") + LIST_KB + ["shot 02-list"] + TP("6 of 200 tracks"), tracks="sample+damaged", gps=True)
scene("list-rec", "Tracks list while recording: the recording is the first row (red mark), Record is dimmed, Open recording opens the page", LIST_KB + ["shot 01-list"] + W("Record", "Open recording") + TP("Recording") +
      ["key enter", "wait 700", "shot 02-recording-page", "key esc", "wait 700", "shot 03-back"] + TP("Recording goes on"), tracks="near+rec", gps=True)
scene("list-sheet-kb", "A row's options with a keyboard (Ctrl+O): the keys are shown; Esc closes", LIST_KB + [DOWN, "key ctrl+o", "wait 600", "shot 01-sheet"] + T("Harbour loop", "Show on map", "Rename", "Export this track", "Esc closes") +
      ["key esc", "wait 400", "shot 02-closed"] + NT("Esc closes"), tracks="sample", gps=True)
scene("list-sheet-touch", "A row's options by a hold of 3 s: no key hints; Show on map shows the track", [FIX] + open_list_touch(6) + ['hold "' + MK_OFF + 'Harbour loop" 3400', "wait 600", "shot 01-sheet"] + T("Harbour loop", "Show on map") +
      NT("Ctrl+R") + ['tap "Show on map"', "wait 700", "shot 02-shown"] + T(MK_ON + "Harbour loop"), tracks="sample", gps=True)

# ---------------------------------------------------------------------------------------------------- starting
START_WAIT = ["key r", "wait 700"]
scene("start-wait", "Record with no fix yet: Cannot start yet, OK only, nothing starts", [FIX, "keyboards 1"] + START_WAIT + ["shot 01-dialog"] + T("Cannot start yet", "OK") + TP("Recording needs a GPS fix") +
      ["key enter", "wait 500", "shot 02-closed", "expect notext \"Cannot start yet\""], tracks="sample", gps=True, feed="searching")
scene("start-off", "Record with the GPS off: GPS is off, where to turn it on", ["wait 1800", "keyboards 1"] + START_WAIT + ["shot 01-dialog"] + T("GPS is off", "OK") + TP("Settings > GPS receiver") + ["key enter", "wait 400"], tracks="sample")
scene("start-old", "Record with an old fix (15 s old, a scripted fix): Position is old", [FIX, "keyboards 1"] + START_WAIT + ["shot 01-dialog"] + T("Position is old", "OK") + TP("more than 10 s old") +
      ["key enter", "wait 400"], tracks="sample+old-fix", gps=True)
scene("start-full", "Record with 200 tracks: Tracks are full, nothing starts", [FIX, "keyboards 1"] + START_WAIT + ["shot 01-dialog"] + T("Tracks are full", "OK") + TP("200 tracks is the limit") + ["key enter", "wait 400"], tracks="full", gps=True)
scene("start-ask", "The start question: name, source, fix quality, the rule; Start has the focus, Esc cancels", [FIX, "keyboards 1"] + START_WAIT + ["shot 01-question"] + T("Record a track?", "Cancel", "Start") + FULL(TP("Name: Track 20")) + TP("GPS: USB receiver") +
      TP("Fix: 3D") + ["key esc", "wait 500", "shot 02-cancelled", "expect notext \"Record a track?\""], tracks="sample", gps=True)
scene("start-ask-ble", "The start question with a Bluetooth GPS: the source says Bluetooth GPS and the name", [FIX, "keyboards 1"] + START_WAIT + ["shot 01-question"] + T("Record a track?") + TP("GPS: Bluetooth GPS (T114-GPS)") + ["key esc", "wait 400"],
      tracks="sample", gps=True, gps_source="ble", env={"DECKATLAS_BLE": "fix", "DECKATLAS_BLE_DEVICE": "T114-GPS", "DECKATLAS_BLE_HINT": "1"})
scene("start-go", "Record from the map with the keyboard: R, Enter on Start; the recording is live (the REC chip, the Recording page, the list's first row); Stop saves", [FIX, "keyboards 1"] + START_WAIT +
      ["key enter", "wait 1500", "shot 01-recording"] + ["key r", "wait 800", "shot 02-page"] + TP("Recording") + W("Pause", "Stop", "Map") + ["key esc", "wait 700", "shot 03-list"] + W("Open recording") +
      ["key enter", "wait 600", "key s", "wait 600", "shot 04-stop"] + T("Stop recording?", "Save", "Discard") + TP("Keep") + ["key enter", "wait 1200", "shot 05-saved"] + TP("Track saved") + TP("7 of 200 tracks") + ["key esc", "wait 600"],
      tracks="sample", gps=True)
scene("start-touch", "Record by touch: the Menu button, Record track; the question; Start; the list's Record button is dimmed", [FIX] + MENU_TOUCH + ['tap "Record track"', "wait 400", 'tap "Record track"', "wait 700", "shot 01-question"] + T("Record a track?") +
      ['tap "Start"', "wait 1500", "shot 02-recording"] + MENU_TOUCH + ["shot 03-menu"] + TP("Recording  ") + ["key esc", "wait 400"], tracks="sample", gps=True)

# ---------------------------------------------------------------------------------------------------- the Recording page
REC_PAGE = ["keyboards 1", "key r", "wait 800"]
scene("rec-page", "Recording page: the state, six tiles, the note, Pause, Stop, Map", [FIX] + REC_PAGE + ["shot 01-page"] + TP("Recording") + W("Pause", "Stop", "Map") + TP("Atlas records only while it is open and in front"),
      tracks="near+rec", gps=True)
scene("rec-page-paused", "Recording page paused: Pause becomes Resume, the time stops, the amber note", [FIX] + REC_PAGE + ["key space", "wait 900", "shot 01-paused"] + TP("Paused") + W("Resume", "Stop") + ["key space", "wait 900", "shot 02-resumed"] + W("Pause") +
      ["key esc", "wait 500"], tracks="near+rec", gps=True)
scene("rec-page-nofix", "Recording page while the fix is lost: amber, the age of the fix, no speed, the note about the gap", [FIX] + REC_PAGE + ["shot 01-nofix"] + TP("Waiting for fix") + TP("no fix for") + TP("No fix: no points are saved"), tracks="near+rec-nofix", gps=True)
scene("rec-page-touch", "Recording page by touch: Open recording from the list, Pause, Resume, Map", [FIX] + open_list_touch(3) + ['tap "Open recording"', "wait 700", "shot 01-page", 'tap "Pause"', "wait 900", "shot 02-paused"] + W("Resume") +
      ['tap "Resume"', "wait 800", 'tap "Map"', "wait 900", "shot 03-map"], tracks="near+rec", gps=True)
scene("rec-keys", "Recording page keys: Space pauses and resumes, M goes to the map, Esc goes back to the list (the recording goes on and a notice says so)", [FIX] + REC_PAGE + ["key m", "wait 900", "shot 01-map", "key r", "wait 600", "key esc", "wait 700", "shot 02-list"] +
      TP("Recording goes on") + W("Open recording") + ["key esc", "wait 600"], tracks="near+rec", gps=True)

# ---------------------------------------------------------------------------------------------------- stop, leave, return
scene("stop-kb", "Stop: what will be saved, then Keep recording, Save (focus), Discard; Esc keeps recording", [FIX] + REC_PAGE + ["key s", "wait 600", "shot 01-stop"] + T("Stop recording?", "Save", "Discard") + TP("Keep") + TP("Track 2026-12-08 14:32") +
      FULL(TP("It is saved as a GPX file")) + ["key esc", "wait 500", "shot 02-kept"] + NT("Stop recording?") + W("Pause"), tracks="near+rec", gps=True)
scene("stop-short", "Stop of a very short track (3 points, 12 m): the text says it is probably not a walk", [FIX] + REC_PAGE + ["key s", "wait 600", "shot 01-stop-short"] + T("Stop recording?") + TP("Only 3 points") + TP("not a walk") + ["key esc", "wait 400"],
      tracks="near+rec-short", gps=True)
scene("stop-save", "Stop, Save: the track is a file, the list shows it first (shown on the map), a notice says it is saved", [FIX] + REC_PAGE + ["key s", "wait 600", "key enter", "wait 1200", "shot 01-saved"] + TP("Track saved") + TP(MK_ON + "Track 2026-12-0") +   # the name is cut with dots at 480x480 and 320x480
      TP("4 of 200 tracks") + W("Record") + ["key esc", "wait 1200", "shot 02-map"], tracks="near+rec", gps=True)
scene("stop-discard", "Stop, Discard: asks once more with the focus on Cancel (Enter cancels), then removes and keeps one backup", [FIX] + REC_PAGE + ["key s", "wait 600", "key tab", "key tab", "wait 300", "shot 01-ring-on-discard", "key enter", "wait 700", "shot 02-confirm"] +
      T("Discard this track?", "Cancel", "Discard") + TP("last-deleted.gpx.bak") + ["key enter", "wait 600", "shot 03-cancelled", "expect notext \"Discard this track?\""] + W("Pause") +
      ["key s", "wait 500", "key tab", "key tab", "key enter", "wait 500", "key right", "key enter", "wait 1000", "shot 04-discarded"] + TP("Track discarded") + TP("3 of 200 tracks"), tracks="near+rec", gps=True)
scene("stop-touch", "Stop by touch: Stop, then Save", [FIX] + open_list_touch(3) + ['tap "Open recording"', "wait 700", 'tap "Stop"', "wait 600", "shot 01-stop"] + T("Stop recording?") + ['tap "Save"', "wait 1200", "shot 02-saved"] + TP("Track saved"),
      tracks="near+rec", gps=True)
scene("leave", "Esc on the map while recording asks first: Stay (focus) or Save and leave; Stay keeps recording, Save and leave ends the app", [FIX, "keyboards 1", "key esc", "wait 700", "shot 01-leave"] + T("Leave Atlas?", "Stay", "Save and leave") +
      TP("no background mode") + ["key enter", "wait 600", "shot 02-stayed", "expect noquit", "key esc", "wait 600", "key tab", "key enter", "wait 1500", "expect quit"], tracks="near+rec", gps=True)
scene("away", "Atlas was in the back and comes back: Recording was paused (a gap); Resume goes on", [FIX, "keyboards 1", "hide", "expect hidden", "wait 1200", "show", "expect visible", "wait 900", "shot 01-away"] + T("Recording was paused", "Stop and save", "Resume") +
      AT(LONG_AWAY, TP("Atlas was not in front from")) + AT("480x320", TP("Atlas was away from")) + ["key enter", "wait 700", "shot 02-resumed", "expect notext \"Recording was paused\""], tracks="near+rec", gps=True, lifecycle=True)
scene("away-stop", "Back from the back: Stop and save (reached by Left, then Enter) ends the recording and saves the track", [FIX, "keyboards 1", "hide", "wait 1200", "show", "wait 900", "key left", "wait 300", "shot 01-ring-left", "key enter", "wait 1200", "shot 02-saved"] +
      TP("Track saved") + ["expect notext \"Recording was paused\""], tracks="near+rec", gps=True, lifecycle=True)
scene("lifecycle-close", "The launcher closes Atlas while it records: the track is saved up to now and the app ends at once", [FIX, "close", "expect quit"], tracks="near+rec", gps=True, lifecycle=True)

scene("leave-touch", "Leave Atlas? by touch: the header's Esc asks, Stay keeps recording", [FIX, 'tap "Esc"', "wait 700", "shot 01-leave"] + T("Leave Atlas?", "Stay") + ['tap "Stay"', "wait 600", "shot 02-stayed", "expect noquit"], tracks="near+rec", gps=True)
scene("away-touch", "Back from the back by touch: Resume goes on recording", [FIX, "hide", "wait 1200", "show", "wait 900", "shot 01-away"] + T("Recording was paused", "Resume") + ['tap "Resume"', "wait 700", "shot 02-resumed", "expect notext \"Recording was paused\""],
      tracks="near+rec", gps=True, lifecycle=True)
scene("recover-touch", "Recovered track by touch: Keep", [FIX, "wait 600", "shot 01-recovered"] + T("Recovered a track", "Keep") + ['tap "Keep"', "wait 900", "shot 02-kept"] + TP("Track saved"), tracks="near+recover", gps=True)
scene("list-hide-all-touch", "Hide all tracks by touch: the row's options (hold), the row Hide all tracks", [FIX] + open_list_touch(6) + ['hold "' + MK_OFF + 'Harbour loop" 3400', "wait 600", 'dragon "Rename" -0.3', "wait 400", 'tap "Hide all tracks"', "wait 400", 'tap "Hide all tracks"', "wait 700", "shot 01-hidden"] +
      T(MK_OFF + "Morning walk") + TP("0 on the map"), tracks="sample", gps=True)

# ---------------------------------------------------------------------------------------------------- the track page
TRACK_PAGE = ["key enter", "wait 700"]
ROWS8 = WIF("Show on map", "Zoom to track", "Rename", "Export", "Delete")
scene("track-page", "Track page: the name, the date, the numbers in grey, then Show on map, Zoom to track, Rename, Export, Delete", LIST_KB + TRACK_PAGE + ["shot 01-top"] + TP("2026-12-08, started 08:14") + ROWS8 +
      [UP, UP, "wait 300", "shot 02-numbers"] + WIF("Distance", "Average speed", "Points") + ["key esc", "wait 600", "shot 03-back"] + TP("6 of 200 tracks"), tracks="sample", gps=True)
scene("track-page-noele", "Track page of a track without elevation: dashes and one amber line", LIST_KB + TRACK_PAGE + ["shot 01-top"] + T("No elevation in this track.") + ROWS8, tracks="noele", gps=True)
scene("track-page-long", "Track page with a 90 character name: two lines, then dots", LIST_KB + TRACK_PAGE + ["shot 01-top"] + ROWS8, tracks="long", gps=True)
scene("track-page-cjk", "Track page with a CJK name", LIST_KB + TRACK_PAGE + ["shot 01-top"] + ROWS8, tracks="cjk", gps=True)
scene("track-page-notime", "Track page of an imported track that has no time: dashes for the time and the speed", LIST_KB + TRACK_PAGE + ["shot 01-top"] + ROWS8, tracks="notime", gps=True)
scene("track-rename", "Rename: the old name is selected (typing replaces it), Enter saves, the page and the list show the new name", LIST_KB + TRACK_PAGE + ["key ctrl+r", "wait 700", "shot 01-old-name-selected"] + T("Rename track", "Cancel", "Save", "Morning walk") + TP("Up to 100 characters.") +
      NT("The BLE GPS keeps") + ["type \"Evening stroll by the river with a very long name of more than twenty four bytes\"", "wait 300", "shot 02-typed"] + NT("The BLE GPS keeps") + ["key enter", "wait 700", "shot 03-renamed"] + TP("Renamed") +
      TP("Evening stroll by the river") + ["key esc", "wait 600", "shot 04-list"] + TP("Evening stroll"), tracks="sample", gps=True)
scene("track-rename-touch", "Rename without a keyboard: the on-screen keyboard shows by itself", [FIX] + open_list_touch(6) + ['tap "' + MK_ON + 'Morning walk"', "wait 400", 'tap "' + MK_ON + 'Morning walk"', "wait 700", 'dragon "Zoom to track" -0.3', "wait 400", 'tap "Rename"', "wait 400", 'tap "Rename"', "wait 900",
      "shot 01-rename-osk", "expect osk on"], tracks="sample", gps=True)
scene("track-delete", "Delete: what goes (distance, time, points) and the one backup; the focus is on Cancel (Enter cancels); Tab, then Enter deletes", LIST_KB + TRACK_PAGE + ["key end", "wait 300", "shot 01-delete-row"] + WIF("Delete") + ["key enter", "wait 700", "shot 02-dialog"] +
      TP("Delete Morning walk?") + T("Cancel") + TP("last-deleted.gpx.bak") + ["key enter", "wait 600", "shot 03-cancelled", "expect notext \"Cancel\""] + ["key enter", "wait 600", "key tab", "wait 300", "shot 04-ring-on-delete", "key enter", "wait 1000", "shot 05-deleted"] +
      TP("deleted") + TP("5 of 200 tracks") + NT(MK_ON + "Morning walk"), tracks="sample", gps=True)
scene("track-delete-touch", "Delete by touch: Delete asks, Cancel keeps, Delete removes", [FIX] + open_list_touch(6) + ['tap "' + MK_ON + 'Morning walk"', "wait 400", 'tap "' + MK_ON + 'Morning walk"', "wait 700", 'dragon "Zoom to track" -0.3', "wait 400", 'tap "Delete"', "wait 400", 'tap "Delete"', "wait 700", "shot 01-dialog"] +
      TP("Delete Morning walk?") + ['tap "Cancel"', "wait 600", "shot 02-kept"] + ROWS8 + ['dragon "Zoom to track" -0.3', "wait 400", 'tap "Delete"', "wait 400", 'tap "Delete"', "wait 700", 'tap "Delete "', "wait 1000", "shot 03-deleted"] + TP("5 of 200 tracks"), tracks="sample", gps=True)
scene("track-show-zoom", "Track page: Show on map toggles (Hidden to Shown), G zooms to the track on the map", LIST_KB + [DOWN, "key enter", "wait 700", "shot 01-hidden"] + T(MK_OFF + "Harbour loop", "Show on map") + AT(NOT_SQ, T("Hidden")) +
      ["key space", "wait 700", "shot 02-shown"] + T(MK_ON + "Harbour loop", "Hide from map") + AT(NOT_SQ, T("Shown")) +
      ["key g", "wait 1500", "shot 03-zoomed"] + ["expect esc", "expect noquit"], tracks="near", gps=True)
scene("track-zoom-touch", "Track page by touch: Zoom to track", [FIX] + open_list_touch(3) + ['tap "' + MK_ON + 'Morning walk"', "wait 400", 'tap "' + MK_ON + 'Morning walk"', "wait 700", 'tap "Zoom to track"', "wait 400", 'tap "Zoom to track"', "wait 1500", "shot 01-zoomed"], tracks="near", gps=True)

scene("track-delete-long", "Delete a track with a 90 character name: the title says Delete this track?, the name is in the text", LIST_KB + TRACK_PAGE + ["key end", "wait 300", "key enter", "wait 700", "shot 01-dialog"] + T("Delete this track?", "Cancel") + TP("Evening loop around the old harbour") +
      ["key esc", "wait 500"], tracks="long", gps=True)
scene("list-sheet-cjk", "A row's options for a CJK name: the sheet's title is the name, cut with dots", LIST_KB + [DOWN, "key ctrl+o", "wait 600", "shot 01-sheet"] + T("Show on map", "Rename") + ["key esc", "wait 400"], tracks="cjk", gps=True)
scene("track-rename-cjk", "Rename to a CJK name: typed on the keyboard, shown on the page and in the list", LIST_KB + TRACK_PAGE + ["key ctrl+r", "wait 700", "shot 01-old-name-selected", "type \"朝の散歩 公園 咖啡馆\"", "wait 300", "shot 02-typed", "key enter", "wait 700", "shot 03-renamed"] + TP("Renamed") + TP("朝の散歩 公園 咖啡馆") +
      ["key esc", "wait 600"] + TP("朝の散歩"), tracks="sample", gps=True)

# ---------------------------------------------------------------------------------------------------- import
# The browser lists the demo folder's files in name order: damaged.gpx, places-2026-11.gpx, routes-only.gpx, tracks-only.gpx, walks-2026-11.gpx (after "Up one level" and the folder's path).
def to_files():
    return LIST_KB + ["key ctrl+o", "wait 500"] + [DOWN] * 4 + ["key enter", "wait 900", "key enter", "wait 1200"]


FILE_ROW = {"damaged.gpx": 0, "places-2026-11.gpx": 1, "routes-only.gpx": 2, "tracks-only.gpx": 3, "walks-2026-11.gpx": 4}   # the folder's files in name order; the highlight starts on the first


def tap_file(name):
    """The file by keys (the highlight starts on the first file): Down to its row, Enter."""
    return [DOWN] * FILE_ROW[name] + ["key enter", "wait 1800"]


def touch_file(name):
    """The file by touch: on the screens where the folder's rows do not all fit, the list is dragged up first so that every file row is in reach (only
    there: where the list cannot scroll, a drag that starts on a row ends as a tap on it, which would open damaged.gpx); then two taps (the first
    highlights, the second opens)."""
    return AT(FILES_SCROLL, ['dragon "damaged.gpx" -0.5', "wait 400"]) + ['tap "%s"' % name, "wait 400", 'tap "%s"' % name, "wait 1800"]


scene("import-pick", "Import from the Tracks list: the file browser lists the .gpx files with their sizes", LIST_KB + ["key ctrl+o", "wait 500"] + [DOWN] * 4 + ["key enter", "wait 900", "shot 01-where"] + TP("WHERE IS YOUR GPX FILE?") +
      ["key enter", "wait 1200", "shot 02-files"] + WIF("walks-2026-11.gpx", "Only .gpx files are shown."), tracks="sample+import", gps=True)
scene("import-both", "Import preview of a file with places and tracks: both counts, the tracks of the file with their state, the Import row; nothing is written before the first row", to_files() + tap_file("walks-2026-11.gpx") +
      ["shot 01-preview"] + TP("6 places, 3 tracks") + T("Import 6 + 3", "Cancel") + TP("Tracks keep their points") + ["key down", "key down", "wait 300", "shot 02-import-row"] + AT(NOT_SQ, T("Places and tracks")) + AT(SQ, T("Place...tracks")) +
      ["key esc", "wait 900", "shot 03-back-in-the-folder"] + WIF("walks-2026-11.gpx"), tracks="sample+import", gps=True)
scene("import-choice", "The Import row opens a choice: Places and tracks, Places only, Tracks only; Tracks only drops the places part", to_files() + tap_file("walks-2026-11.gpx") + ["key down", "key down", "key enter", "wait 600", "shot 01-choice"] +
      T("Import what?", "Places and tracks", "Places only", "Tracks only") + [DOWN, DOWN, "key enter", "wait 800", "shot 02-tracks-only"] + TP("3 tracks") + T("Import 3", "Tracks only") + NT("PLACES"), tracks="sample+import", gps=True)
scene("import-do", "Import both: the places and the tracks are added in one go, a notice counts them, the list shows the new tracks", to_files() + tap_file("walks-2026-11.gpx") + ["key enter", "wait 2500", "shot 01-done"] +
      TP("6 places and 3 tracks added, 2 skipped") + TP("9 of 200 tracks"), tracks="sample+import", gps=True)
scene("import-tracks-only", "A file with tracks only: no Import row, the tracks' counts", to_files() + tap_file("tracks-only.gpx") + ["shot 01-preview"] + TP("3 tracks") + T("Import 3", "Cancel"), tracks="sample+import", gps=True)
scene("import-places-only", "A file with places only is the Places import as in 0.5.0: no tracks in the preview", to_files() + tap_file("places-2026-11.gpx") + ["shot 01-preview"] + TP("6 places") + T("Import 6", "Cancel") + TP("Only places are read."), tracks="sample+import", gps=True)
scene("import-routes", "A file with routes only: Nothing to import, the words say what Atlas reads", to_files() + tap_file("routes-only.gpx") + ["shot 01-dialog"] + T("Nothing to import", "OK") + TP("It has routes only. Atlas reads places and tracks.") + ["key enter", "wait 600"],
      tracks="sample+import", gps=True)
scene("import-damaged", "A damaged file: Cannot read this file, nothing changed", to_files() + tap_file("damaged.gpx") + ["shot 01-dialog"] + T("Cannot read this file", "OK") + TP("Nothing was changed.") + ["key enter", "wait 600"], tracks="sample+import", gps=True)
scene("import-touch", "Import by touch: the row options by a hold, Import GPX, the folder, the file, the Import row's choice, then the button", [FIX] + open_list_touch(6) + ['hold "' + MK_ON + 'Morning walk" 3400', "wait 600", 'dragon "Rename" -0.3', "wait 400", 'tap "Import GPX"', "wait 400", 'tap "Import GPX"', "wait 900"] +
      ['tap "Sample places"', "wait 1200"] + touch_file("walks-2026-11.gpx") + ["shot 01-preview"] + T("Import 6 + 3") + AT(NOT_SQ, ['tap "Places and tracks"', "wait 500", 'tap "Places and tracks"']) + AT(SQ, ['tap "Place...tracks"', "wait 500", 'tap "Place...tracks"']) +
      ["wait 600", "shot 02-choice"] +
      T("Import what?") + ['tap "Tracks only"', "wait 400", 'tap "Tracks only"', "wait 800", "shot 03-tracks-only"] + T("Import 3") + ['tap "Import 3"', "wait 2500", "shot 04-done"] + TP("3 tracks added"),
      tracks="sample+import", gps=True)
scene("import-menu", "The Map menu's Import GPX reads tracks too (the title says Places there, as before)", [FIX, "keyboards 1", "key ctrl+o", "wait 500", DOWN, DOWN, DOWN, DOWN, DOWN, DOWN, "key enter", "wait 900"] + TP("WHERE IS YOUR GPX FILE?") +
      ["key enter", "wait 1200"] + tap_file("walks-2026-11.gpx") + ["shot 01-preview"] + T("Import 6 + 3") + ["key esc", "wait 800", "key esc", "wait 800", "key esc", "wait 800", "shot 02-map"], tracks="sample+import", gps=True)

# ---------------------------------------------------------------------------------------------------- export
OPT_EXPORT_ONE = [DOWN, DOWN]            # in the options of a row: Show, Rename, Export this track
scene("export-one", "Export one track from its page: What, Where (the USB stick), File, Save file; Saved says where", LIST_KB + TRACK_PAGE + [DOWN] * 3 + ["wait 300", "shot 00-page"] + WIF("Export") + ["key enter", "wait 800", "shot 01-export"] + T("What", "Where", "File", "Save file") +
      TP("Morning walk") + T("USB stick") + AT(NOT_SQ, T("morning-walk.gpx")) + ["key enter", "wait 1200", "shot 02-saved"] + T("Saved", "OK") + TP("1 track on the USB stick as morning-walk.gpx.") + ["key enter", "wait 800", "shot 03-back"] + ROWS8,
      tracks="sample", gps=True, export="stick")
scene("export-all", "Export all tracks from the list's options: one file with a trk for each", LIST_KB + ["key ctrl+o", "wait 500"] + [DOWN] * 5 + ["key enter", "wait 800", "shot 01-export"] + TP("All tracks (6)") + T("tracks-2026-12-05.gpx".replace("12-05", "12-05")[:0] + "USB stick") +
      ["key enter", "wait 1200", "shot 02-saved"] + T("Saved") + TP("6 tracks on the USB stick as tracks-") + ["key enter", "wait 800", "shot 03-back"] + TP("6 of 200 tracks"), tracks="sample", gps=True, export="stick")
scene("export-nostick", "Export with no stick mounted (an empty mount folder is not a stick): Where is the Home folder, the file is saved there", LIST_KB + TRACK_PAGE + [DOWN] * 3 + ["key enter", "wait 800", "shot 01-export"] + T("Home folder") +
      ["key enter", "wait 1200", "shot 02-saved"] + TP("in the Home folder as morning-walk.gpx"), tracks="sample", gps=True, export="nostick")
scene("export-gone", "Export to a stick that was pulled out since: No USB stick found, nothing was written", LIST_KB + TRACK_PAGE + [DOWN] * 3 + ["key enter", "wait 800", "shot 01-export"] + T("USB stick") + ["key enter", "wait 1200", "shot 02-gone"] +
      T("No USB stick found", "OK") + TP("Plug in the stick, or choose Where > Home folder."), tracks="sample", gps=True, export="gone")
scene("export-nospace", "Export to a stick with too little room: Not enough space, with the sizes, nothing was written", LIST_KB + TRACK_PAGE + [DOWN] * 3 + ["key enter", "wait 800", "key enter", "wait 1200", "shot 01-nospace"] + T("Not enough space", "OK") +
      TP("The stick has 2 KB free; this file needs") + ["key enter", "wait 600"], tracks="sample", gps=True, export="stick", fail="nospace")
scene("export-touch", "Export by touch: the row options, Export this track, Save file, OK", [FIX] + open_list_touch(6) + ['hold "' + MK_OFF + 'Harbour loop" 3400', "wait 600", 'tap "Export this track"', "wait 400", 'tap "Export this track"', "wait 900", "shot 01-export"] +
      T("Save file") + ['tap "Save file"', "wait 1200", "shot 02-saved"] + T("Saved") + ['tap "OK"', "wait 800", "shot 03-back"], tracks="sample", gps=True, export="stick")

# ---------------------------------------------------------------------------------------------------- trouble
scene("edge-write", "The disk refuses a save while recording: Cannot save the track, Stop recording or Keep trying; the page says Cannot save", [FIX, "wait 600", "shot 01-dialog"] + T("Cannot save the track", "Stop recording", "Keep trying") + TP("every 30 s") +
      ["key enter", "wait 700", "shot 02-kept", "key r", "wait 700", "shot 03-page"] + T("Cannot save"), tracks="near+rec+late-fail", gps=True)
scene("edge-gps-lost", "The USB receiver is unplugged while recording: GPS receiver lost, the recording is paused (a gap)", [FIX, "wait 700", "shot 01-dialog"] + T("GPS receiver lost", "Stop and save", "Wait") + TP("was unplugged") +
      ["key enter", "wait 600", "shot 02-wait"], tracks="near+rec+rec-nofix+lost", gps=True)
scene("edge-points-full", "A track reaches 100,000 points: it is saved and the recording ends, Track is full", [FIX, "wait 9000", "shot 01-dialog"] + T("Track is full", "OK") + TP("100,000 points is the limit") + ["key enter", "wait 800", "shot 02-map"], tracks="near+rec-limit", gps=True)
scene("recover", "After a power loss: Recovered a track from <date>, Keep (focus) or Discard; Keep makes a real track", [FIX, "wait 600", "shot 01-recovered"] + T("Recovered a track", "Discard", "Keep") + TP("Recovered a track from 2026-12-08 14:32") + ["key enter", "wait 800", "shot 02-kept"] + TP("Track saved") +
      ["key k", "wait 800", "shot 03-list"] + TP(MK_ON + "Track 2026-12-0"), tracks="near+recover", gps=True)
scene("recover-discard", "Recovered track, Discard: asks once more (focus on Cancel, one backup), Cancel goes back to the question, Discard removes it", [FIX, "wait 600", "keyboards 1", "key left", "wait 300", "key enter", "wait 700", "shot 01-confirm"] + T("Discard this track?", "Cancel", "Discard") + TP("Recovered track from 2026-12-08 14:32") +
      ["key tab", "key enter", "wait 800", "shot 02-discarded", "expect notext \"Discard this track?\"", "key k", "wait 800"] + TP("3 of 200 tracks"), tracks="near+recover", gps=True)
scene("recover-two", "Two recordings were left behind: they are asked one after the other (the newest first)", [FIX, "wait 600", "shot 01-first"] + TP("Recovered a track from 2026-12-08 14:32") + ["key enter", "wait 1200", "shot 02-second"] + TP("Recovered a track from 2026-12-06 09:10") + ["key enter", "wait 800", "key k", "wait 800"] + TP("5 of 200 tracks"),
      tracks="near+recover2", gps=True)


def render(group, sizes, ppmm, sc):
    L = []
    L.append("# Deck Atlas, GPX tracks (0.6.0): %s. Synthetic only: tracks and a walk made up round the demonstration GPS's point (src/ui/atlas_tracks_demo.cpp, harness only)." % sc["title"])
    L.append("# Written by tests/tools/gen_tracks_scenes.py.")
    L.append("title Tracks: %s" % sc["title"])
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
            path = os.path.join(OUT, "%s-tracks-%s.scene" % (group, sc["name"]))
            with open(path, "w", encoding="utf-8", newline="\n") as f:
                f.write(render(group, sizes, ppmm, sc))
            n += 1
    print("wrote %d scenes (%d scenes x %d groups)" % (n, len(SCENES), len(GROUPS)))


if __name__ == "__main__":
    main()
