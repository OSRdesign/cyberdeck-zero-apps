#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Writes the scenes of Follow on BLE GPS and the navigation controls (tests/scenes/qa-follow-*.scene, qa-small-follow-*.scene, qa-narrow-follow-*.scene): every
state of the design canvas "Deck Atlas: Follow a route on the BLE GPS" (docs/decisions.md, "Follow route, phase B"), at the Routes scenes' sizes (640x480 800x480
480x480 720x720 480x640 480x800, 480x320 with ppmm 630, 320x480 with ppmm 630). Everything is synthetic: DECKATLAS_ROUTES names the made-up routes of
src/ui/atlas_routes_demo.hpp (longname: a route with a long Latin name), DECKATLAS_T114 the scripted BLE GPS of the harness (src/ui/atlas_t114_demo.cpp,
HARNESS ONLY): flhere, fltwo, flcjk, fllong the copies of the Atlas routes it keeps (as Send makes them), navother / navhere / navpaused / navlast / navgoto /
navcjk / navlong / navlongp what it navigates, navold a firmware without navigation, rtlbusy, rtlfail, readlost, flunknown, stunknown, ctlrefuse its faults.
    python3 -I tests/tools/gen_follow_scenes.py        (run from the app folder; the scene files are committed)

`expect whole` is used for the fixed words of a page; the words of a dialog or of a sheet are checked with `expect text` (the harness's `whole` also fails on the page's
own text under a dialog).
"""
import os

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "scenes")
GROUPS = [("qa", "640x480 800x480 480x480 720x720 480x640 480x800", None),
          ("qa-small", "480x320", 630),
          ("qa-narrow", "320x480", 630)]
PREFIXES = ("qa-follow-", "qa-small-follow-", "qa-narrow-follow-")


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
    """Steps run only at these sizes (the harness's @ prefix)."""
    return ["@%s %s" % (sizes, l) for l in lines]


# where the last row is below the half-row cue (a drag where the list does not scroll would be a tap on its row)
PAGE_CUT = "640x480,800x480,480x480,480x320"    # the route page: Follow on BLE GPS
WIDE = "640x480,800x480"                        # the sizes where the controls' line of Harbour loop is one line


SCENES = []


def scene(name, title, steps, routes="sample", t114="ok+flhere", env=None, gps=True):
    e = {"DECKATLAS_ROUTES": routes, "DECKATLAS_PLACES": "sample", "DECKATLAS_T114": t114, "DECKATLAS_BLE_DEVICE": "T114-GPS"}
    e.update(env or {})
    SCENES.append(dict(name=name, title=title, env=e, steps=steps, gps=gps))


DOWN = "key down"
UP = "key up"
FIX = "wait 2400"      # the GPS has a fix, the places and the routes are read
LINK = "wait 2600"     # the BLE GPS page: the link is up and HELLO answered (the scenes' BLE GPS answers at once)
READ = "wait 1500"     # the device's routes and its state read, the preview built
MK_ON = "● "
LIST_KB = [FIX, "keyboards 1", "key u", "wait 800"]                  # the Routes list by its key (U on the map); by name: Dune walk, Harbour loop, Old town
PAGE_KB = LIST_KB + [DOWN, "key enter", "wait 800"]                  # the page of Harbour loop
TO_FOLLOW = [DOWN] * 4 + ["wait 400"]                                # the fifth row: Follow on BLE GPS (scrolled into view where the list is cut)
FOLLOW_KB = PAGE_KB + TO_FOLLOW + ["key enter", LINK, READ]          # Follow on BLE GPS: the link, the reading, the preview
CONTROLS_KB = PAGE_KB + ["key ctrl+o", "wait 600", "key enter", LINK, READ]   # the options' first row: Navigation controls; the state (and the names) read
PREVIEW_WORDS = T("Follow on the BLE GPS", "Route", "On the BLE GPS", "Direction", "Forward", "Reverse", "Start at", "Nearest leg", "First point", "Cancel", "Follow")
# the sheet's six rows (the controls, then Back) are a finger's height: the highlight starts on Back, the last row, so the list shows its end where not all
# fit (Stop navigation right above Back) and its bar stays at the right (a sheet: `text`, the page under it has text too)
ROWS = T("Stop navigation", "Back")
TO_TOP = [UP] * 5 + ["wait 400"]                                     # from Back up to the first row (Pause or Resume)
NOTES = [DOWN] * 3 + ["wait 400"]                                    # on Cancel, Down scrolls the preview to its end (the amber box, the neutral line)
MENU_TOUCH = ['tap "Menu"', "wait 600"]
PAGE_TOUCH = [FIX] + MENU_TOUCH + ['tap "Routes (3)"', "wait 400", 'tap "Routes (3)"', "wait 800",
                                   'tap "' + MK_ON + 'Harbour loop"', "wait 400", 'tap "' + MK_ON + 'Harbour loop"', "wait 800"]

# ---------------------------------------------------------------------------------------------------- the route page (artboard A)
scene("page", "Route page: Follow on BLE GPS under Send to BLE GPS (a chevron); where not all rows fit the last one is cut (the cue), Down brings Follow into view with the "
      "focus; the line of the hidden actions names Navigation controls first",
      PAGE_KB + ["shot 01-page"] + T("Zoom to route", "Edit points") + WIF("Send to BLE GPS", "Follow on BLE GPS") +
      WIF("More: Navigation controls, Rename, Export GPX, Delete (Ctrl+O or a 3 s hold)", "More: Ctrl+O or a 3 s hold") + TO_FOLLOW + ["shot 02-follow-row"] + W("Follow on BLE GPS") +
      ["key ctrl+o", "wait 600", "shot 03-options"] + T("Navigation controls", "Rename", "Export GPX", "Delete") + ["key esc", "wait 400"])
scene("page-touch", "Route page by touch: the list dragged up shows Follow on BLE GPS; a tap highlights it, a second opens the BLE GPS page, then the preview; a 3 s hold "
      "opens the options with Navigation controls",
      PAGE_TOUCH + ['hold "Zoom to route" 3400', "wait 600", "shot 01-options"] + T("Navigation controls", "Rename") + ["key esc", "wait 400",
      "wait 300"] + AT(PAGE_CUT, ['dragon "Zoom to route" -0.4', "wait 600"]) + ["shot 02-dragged"] + W("Follow on BLE GPS") + ['tap "Follow on BLE GPS"', "wait 400", 'tap "Follow on BLE GPS"', LINK, READ,
      "shot 03-preview"] + PREVIEW_WORDS + ['tap "Reverse"', "wait 500", 'tap "First point"', "wait 500", "shot 04-chosen", 'tap "Cancel"', "wait 900", "shot 05-page"] + T("Zoom to route"))

# ---------------------------------------------------------------------------------------------------- the reading (the route send's listing pattern)
scene("reading", "Follow on BLE GPS: the device's routes and its state are read first: Reading the BLE GPS, the bar, the count, Cancel; Esc cancels (back to the BLE GPS page)",
      PAGE_KB + TO_FOLLOW + ["key enter", "wait 1800", "shot 01-reading"] + T("Reading the BLE GPS", "Cancel") + ["key esc", "wait 2500", "shot 02-cancelled"] + NT("Nothing starts before Follow"),
      t114="ok+slow+rtfull+flhere")

# ---------------------------------------------------------------------------------------------------- the preview (artboard B)
scene("preview", "Follow preview: the route, its copy on the BLE GPS, Direction Forward and Start at Nearest leg chosen, nothing stored changes, Nothing starts before Follow; "
      "Cancel has the focus. Reverse and First point chosen by keys; Esc goes back to the route page",
      FOLLOW_KB + ["shot 01-preview"] + PREVIEW_WORDS + T("Harbour loop") + TP("12 points, ") + NOTES + ["shot 01b-end"] + T("Nothing stored on the device is changed or removed.") +
      WIF("Nothing starts before Follow") + ["key tab", "key tab", "wait 300", "key right", "wait 500", "shot 02-reverse", DOWN, "wait 200", "key right", "wait 500",
      "shot 03-first-point", "key esc", "wait 900", "shot 04-page"] + T("Zoom to route"))
scene("preview-replaces", "Follow preview while the BLE GPS follows another route: the amber line says what it follows (its own numbering) and that Follow replaces it; "
      "the page's bar shows more below and Down on Cancel scrolls it to the end, where the amber text is whole",
      FOLLOW_KB + ["shot 01-replaces"] + PREVIEW_WORDS + NOTES + ["shot 02-notes"] +
      W("The BLE GPS follows Ridge walk now (point 3 of 7). Follow replaces it. Nothing stored on the device is changed or removed.") +
      NT("Nothing stored on the device is changed or removed."), t114="ok+flhere+navother")
scene("preview-same", "Follow preview while the BLE GPS follows this very copy: Follow starts it again with the choices made", FOLLOW_KB + ["shot 01-same"] + NOTES + ["shot 02-notes"] +
      TP("follows Harbour loop now (point 4 of 12). Follow starts it again"), t114="ok+flhere+navhere")
scene("preview-goto", "Follow preview while the BLE GPS goes to a single point (started on the device): Follow replaces it", FOLLOW_KB + ["shot 01-goto"] + NOTES + ["shot 02-notes"] +
      TP("going to a point now. Follow replaces it."), t114="ok+flhere+navgoto")
scene("preview-nofix", "Follow preview when the BLE GPS has no fix yet (Atlas's position stream from it says so): an amber line, Follow stays on",
      FOLLOW_KB + ["shot 01-nofix"] + PREVIEW_WORDS + NOTES + ["shot 02-notes"] + TP("The BLE GPS has no GPS fix yet: it joins the route at its first fix."), t114="ok+flhere+nofix",
      env={"DECKATLAS_GPS": "auto", "DECKATLAS_GPS_SOURCE": "ble", "DECKATLAS_BLE": "search"}, gps=False)
scene("which", "Which route? The BLE GPS holds two copies of this route: the rows by name and points, the highlighted copy's line under the list (an Atlas id first), "
      "Atlas never deletes, Cancel; Enter on a copy opens its preview, whose card says which copy (Copy 2 of 2)",
      FOLLOW_KB + ["shot 01-which"] + TP("routes called") + TP("Which one?") + T("Harbour loop", "Cancel") + TP("sent by Atlas, earlier or from another deck") +
      TP("Atlas never deletes: copies stay until you remove them on the device") + [DOWN, "wait 400", "shot 02-second"] + TP("copy, sent earlier or by another host") +
      ["key enter", "wait 900", "shot 03-preview"] + T("Follow on the BLE GPS", "Route", "On the BLE GPS", "Copy", "2 of 2", "Cancel", "Follow") + NOTES +
      ["shot 04-end"] + T("Nearest leg", "First point"), t114="ok+fltwo")

# ---------------------------------------------------------------------------------------------------- blocked (artboard F)
DUNE_FOLLOW = LIST_KB + ["key enter", "wait 800"] + TO_FOLLOW + ["key enter", LINK, READ]   # Dune walk to the lighthouse: not on the BLE GPS
scene("blocked-notfound", "Follow preview of a route the BLE GPS does not hold: not found (amber), Send it first; Follow dimmed, Back", DUNE_FOLLOW + ["shot 01-notfound"] +
      T("not found", "Back", "Follow") + TP("This route is not on the BLE GPS. Send it first (Send to BLE GPS), then follow it.") + WIF("Nothing starts before Follow"), t114="ok")
scene("blocked-firmware", "Follow preview with a firmware that has routes but no navigation: Firmware too old for navigation, its version; Follow dimmed",
      FOLLOW_KB + ["shot 01-firmware"] + T("Firmware too old for navigation", "not read", "Back") + TP("This BLE GPS has firmware 0.10.4."), t114="ok+flhere+navold")
scene("blocked-busy", "Follow preview when another app holds the BLE GPS (busy to the end): the reason; Follow dimmed", FOLLOW_KB + ["wait 2500", "shot 01-busy"] +
      T("The BLE GPS is busy: another app is connected", "Back"), t114="ok+flhere+rtlbusy")
scene("blocked-linklost", "Follow preview when the link goes while the device is read: Link lost: nothing was started, and the way forward; Follow dimmed",
      FOLLOW_KB + ["shot 01-lost"] + T("Link lost: nothing was started. Check the BLE GPS is on and connected, then try again.", "Back"), t114="ok+flhere+readlost")
scene("blocked-incomplete", "Follow preview when the device's list could not be read to its end: the reason and the way forward; Follow dimmed", FOLLOW_KB + ["shot 01-incomplete"] +
      TP("Could not read every route on the BLE GPS.") + TP("Check the BLE GPS is on and connected, then try again.") + T("Back"), t114="ok+flhere+rtlfail")

# ---------------------------------------------------------------------------------------------------- Follow and its result (artboard D)
scene("start", "Follow: the page while the answer comes (Starting on the BLE GPS), then Following over the route page: what the device started (its numbering), OK and "
      "Controls; Controls opens the navigation controls",
      FOLLOW_KB + ["key tab", "wait 200", "key enter", "wait 150", "shot 01-starting"] + T("Starting on the BLE GPS", "Harbour loop") + ["wait 2000", "shot 02-following"] +
      T("Following", "OK", "Controls") + TP("The BLE GPS follows Harbour loop from the nearest leg: point ") + TP("Use its NAVIGATE page.") +
      ["key enter", LINK, "shot 03-controls"] + ROWS + TP("Following Harbour loop") + ["key esc", "wait 600", "shot 04-page"] + T("Zoom to route"), t114="ok+flhere+slow")
scene("start-first", "Follow from the first point, reversed: the result says the first point", FOLLOW_KB + ["key tab", "key tab", "wait 200", "key right", "wait 300", DOWN, "key right",
      "wait 300", "key tab", "key tab", "wait 200", "key enter", "wait 1500", "shot 01-following"] + T("Following") + TP("from the first point: point 1 of 12."))
scene("start-unknown", "Follow when its answer does not come: No answer, unknown whether it was done: check the BLE GPS; OK and Controls (never Follow again)",
      FOLLOW_KB + ["key tab", "wait 200", "key enter", "wait 3500", "shot 01-unknown"] + T("No answer", "OK", "Controls") + TP("Unknown whether it was done: check the BLE GPS.") +
      NT("Follow again", "Try again"), t114="ok+flhere+flunknown")

# ---------------------------------------------------------------------------------------------------- the controls (artboard E)
STATE_LINE = TP("Following Harbour loop") + TP("point 4 of 12") + TP("2.7 km to go") + AT(WIDE, TP("Following Harbour loop · point 4 of 12 · 2.7 km to go"))
scene("controls", "Navigation controls (options of the route page): the line says what the BLE GPS follows (point N of M, distance; broken only between its parts), Pause, "
      "Next point, Previous point, Reverse, Stop navigation and Back, the highlight on Back; Next point moves on and the highlight stays on it, Stop ends it (no second "
      "question), Esc closes",
      CONTROLS_KB + ["shot 01-controls"] + ROWS + STATE_LINE + [UP] * 4 + ["wait 300", "key enter", "wait 1500", "shot 02-after-next"] +
      TP("point 5 of 12") + T("Next point") + [DOWN, DOWN, DOWN, "wait 300", "key enter", "wait 1500", "shot 03-after-stop"] + T("The BLE GPS is not navigating.", "Back") +
      ["key esc", "wait 600", "shot 04-closed"] + T("Zoom to route"), t114="ok+flhere+navhere")
scene("controls-paused", "Navigation controls while paused: the line says Paused on the route (one line where it fits), the first row is Resume",
      CONTROLS_KB + ["shot 01-paused"] + TP("Paused on Harbour loop") + AT(WIDE, TP("Paused on Harbour loop · point 4 of 12 · 2.7 km to go")) + ROWS + TO_TOP +
      ["shot 02-resume-row"] + T("Resume", "Next point"), t114="ok+flhere+navpaused")
scene("controls-idle", "Navigation controls when the BLE GPS does not navigate: the message and Back only", CONTROLS_KB + ["shot 01-idle"] + T("The BLE GPS is not navigating.", "Back") +
      NT("Pause", "Stop navigation") + ["key enter", "wait 600", "shot 02-closed"] + T("Zoom to route"))
scene("controls-unknown", "Navigation controls when the state cannot be read: the reason (amber) and the way forward, Stop navigation still offered, the highlight on Back "
      "(Enter closes)", CONTROLS_KB + ["wait 6500", "shot 01-unknown"] +
      T("Could not read what the BLE GPS is doing now. Check the BLE GPS is on and connected, then try again.", "Stop navigation", "Back") +
      ["key enter", "wait 600", "shot 02-closed"] + T("Zoom to route"), t114="ok+flhere+stunknown")
scene("controls-error", "Navigation controls: the device refuses Pause (its navigation changed): the reason (amber) under the state, read again; the highlight stays on Pause",
      CONTROLS_KB + TO_TOP + ["key enter", "wait 1500", "shot 01-refused"] + TP("The BLE GPS did not take it: its navigation changed.") + TP("Following Harbour loop") +
      T("Pause"), t114="ok+flhere+navhere+ctlrefuse")
scene("controls-dimmed", "Navigation controls at the last point: Next point is dimmed (the device would refuse it); the highlight can rest on it, Enter there sends nothing",
      CONTROLS_KB + ["shot 01-last"] + TP("point 12 of 12") + ROWS + [UP] * 4 + ["wait 400", "shot 02-next-dimmed"] + T("Next point", "Previous point") +
      ["key enter", "wait 1000", "shot 03-nothing-sent"] + TP("point 12 of 12") + T("Next point") + NT("Sending to the BLE GPS..."), t114="ok+flhere+navlast")
scene("controls-touch", "Navigation controls by touch: the 3 s hold, Navigation controls (Stop navigation in view above Back), a tap on Stop navigation highlights it, a second "
      "stops", PAGE_TOUCH +
      ['hold "Zoom to route" 3400', "wait 600", 'tap "Navigation controls"', LINK, READ, "shot 01-controls"] + ROWS + ['tap "Stop navigation"', "wait 400", 'tap "Stop navigation"',
      "wait 1500", "shot 02-stopped"] + T("The BLE GPS is not navigating.") + ['tap "Back"', "wait 600", "shot 03-page"] + T("Zoom to route"),
      t114="ok+flhere+navhere")

# ---------------------------------------------------------------------------------------------------- a long Latin name (44 characters; the device keeps 24)
LONG_PAGE = LIST_KB + [DOWN, DOWN, "key enter", "wait 800"]   # by name the third row: Lighthouse and dune path via the old harbour
scene("long", "A route with a long Latin name: the preview (the name whole in the card), the amber line with the device's name (its first 24 bytes), and the controls' "
      "line (broken only between its parts)",
      LONG_PAGE + TO_FOLLOW + ["key enter", LINK, READ, "shot 01-preview"] + T("Lighthouse and dune path via the old harbour", "Route", "On the BLE GPS", "Cancel", "Follow") +
      [DOWN] * 5 +
      ["wait 400", "shot 02-warning"] + W("The BLE GPS follows Lighthouse and dune path now (point 4 of 9). Follow starts it again with the choices above. Nothing stored "
      "on the device is changed or removed.") + ["key esc", "wait 900", "key ctrl+o", "wait 600", "key enter", LINK, READ, "shot 03-controls"] +
      TP("Following Lighthouse and dune path") + TP("point 4 of 9") + TP("2.7 km to go") + ROWS, routes="sample+longname", t114="ok+fllong+navlong")
scene("controls-twoline", "Navigation controls paused on a route with a long name: the line takes two lines (broken between its parts), then Reverse is refused: the answer "
      "under it; the highlight stays on Reverse and Stop navigation shows under it",
      LONG_PAGE + ["key ctrl+o", "wait 600", "key enter", LINK, READ, "shot 01-paused"] + TP("Paused on Lighthouse and dune path") + TP("point 4 of 9") + TP("2.7 km to go") +
      ROWS + [UP, UP, "wait 300", "key enter", "wait 1500", "shot 02-refused"] + TP("The BLE GPS did not take it: its navigation changed.") +
      TP("Paused on Lighthouse and dune path") + T("Reverse", "Stop navigation"), routes="sample+longname", t114="ok+fllong+navlongp+ctlrefuse")

# ---------------------------------------------------------------------------------------------------- a Japanese name (the app's fonts: no missing glyph)
CJK_PAGE = LIST_KB + [DOWN, DOWN, DOWN, "key enter", "wait 800"]   # the list is by name: the Japanese name is the fourth row
scene("cjk", "A route with a Japanese name: the preview (the name whole, the copy the BLE GPS keeps, what it follows now) and the controls' line",
      CJK_PAGE + TO_FOLLOW + ["key enter", LINK, READ, "shot 01-preview"] + TP("海辺の散歩道と灯台") + NOTES + ["shot 01b-notes"] + TP("follows 海辺の散歩道と灯 now (point 2 of 3)") + T("Cancel") +
      ["key enter", "wait 900", "key ctrl+o", "wait 600", "key enter", LINK, READ, "shot 02-controls"] + TP("Following 海辺の散歩道と灯") + ROWS,
      routes="cjk", t114="ok+flcjk+navcjk")


def render(group, sizes, ppmm, sc):
    L = []
    L.append("# Deck Atlas, Follow route (0.8.0): %s. Synthetic only: routes and places made up round the demonstration GPS's point (src/ui/atlas_routes_demo.cpp, src/core/places_demo.cpp) and the scripted BLE GPS of the harness (src/ui/atlas_t114_demo.cpp)." % sc["title"])
    L.append("# Written by tests/tools/gen_follow_scenes.py.")
    L.append("title Follow: %s" % sc["title"])
    L.append("sizes %s" % sizes)
    if ppmm:
        L.append("ppmm %d" % ppmm)
    L.append("env DECKATLAS_DEMO 1")
    L.append("env DECKATLAS_VIEW_FIXTURE 14")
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
            path = os.path.join(OUT, "%s-follow-%s.scene" % (group, sc["name"]))
            with open(path, "w", encoding="utf-8", newline="\n") as f:
                f.write(render(group, sizes, ppmm, sc))
            n += 1
    print("wrote %d scenes (%d scenes x %d groups)" % (n, len(SCENES), len(GROUPS)))


if __name__ == "__main__":
    main()
