/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Routes (0.7.0, P5a): every fixed string of the Routes core and pages in one place (phase A: the core's own texts; phase B: the pages'
 * strings of the design canvas "Deck Atlas P5a: Routes" and of docs/decisions.md "Routes, P5a, phase B"). Texts with a number or a name in them are
 * built by routes_page.cpp and route_send_model.cpp. Strings the canvas did not draw are marked "added". The user-visible name of the device is
 * "BLE GPS", never the board's name.
 */
#pragma once

namespace atlas {
namespace txt {

/* the auto name: "Route 2026-12-10 14:32" (22 bytes: it fits the BLE GPS's 24 whole) */
constexpr const char *kRouteAutoPrefix = "Route";
constexpr const char *kRouteFallbackName = "Route";      /* a route with no name and no clock */

/* the answers of the core (phase A's proposed words; phase B shows them on the Send preview) */
constexpr const char *kRouteFitTooManyNamed = "Too many named points";        /* routes_fit: more named points than the BLE GPS keeps */
constexpr const char *kRoutePlanNoRoutes = "Firmware too old for routes";     /* HELLO: no route feature */
constexpr const char *kRoutePlanNoSlot = "No free route on the BLE GPS";      /* max_rt reached */
constexpr const char *kRoutePlanNoSpace = "Not enough space on the BLE GPS";  /* free_bytes too small */
constexpr const char *kRoutePlanLegTooLong = "A leg is longer than 200 km";   /* the device refuses such a route */
constexpr const char *kRouteNameCutNote = "The BLE GPS keeps 24 bytes of a route name and 12 of a point name.";

/* ---- phase B: titles and entry points (header titles are short: they stand before the Esc at 640x480) ---- */
constexpr const char *kTitleRoutes = "Routes";
constexpr const char *kTitleRoute = "Route";                 /* the route page at every size (the canvas's header had the route's name; the header's font has no glyphs for
                                                                every script: the name is the card's head, in the app's fonts) */
constexpr const char *kTitleEditRoute = "Edit route";
constexpr const char *kTitleRoutePoints = "Points";
constexpr const char *kTitleAddPlace = "Add place";
constexpr const char *kTitleSendRoute = "Send route";
constexpr const char *kRowRoutes = "Routes";                 /* the Map menu's row, key U: "Routes (2)" */

/* the list */
constexpr const char *kRtLoading = "Reading routes...";      /* added */
constexpr const char *kRtEmptyTitle = "No routes yet";
constexpr const char *kRtEmptyText = "A route is an ordered list of points: saved places or spots you pick on the map. Straight legs, with the length.";
constexpr const char *kBtnImportGpx = "Import GPX";
constexpr const char *kBtnNewRoute = "New route";
constexpr const char *kRtFullNote = "Routes are full. 100 is the limit. Export or delete some routes first.";   /* added */
constexpr const char *kOnGpsNotSent = "not sent";
constexpr const char *kOnGpsSent = "sent";                   /* "sent 2026-12-10" is built */
constexpr const char *kOnGpsChanged = "changed since";       /* added: "sent 2026-12-10, changed since" */

/* the route page */
constexpr const char *kCardLength = "Length";
constexpr const char *kCardPoints = "Points";
constexpr const char *kCardLegs = "Legs";
constexpr const char *kCardOnGps = "On BLE GPS";
constexpr const char *kActShowMapShort = "On map";    /* added: the page's "Show on map" where it and Shown / Hidden do not fit (big type) */
constexpr const char *kActZoomRoute = "Zoom to route";
constexpr const char *kActEditPoints = "Edit points";
constexpr const char *kActSendRoute = "Send to BLE GPS";
constexpr const char *kActExportGpx = "Export GPX";
constexpr const char *kActExportRoute = "Export this route";  /* added: the list's options (the Tracks pattern) */
constexpr const char *kActExportRoutes = "Export all routes"; /* added */
constexpr const char *kActHideAllRoutes = "Hide all routes";  /* added */
constexpr const char *kMoreKeys = "More: Navigation controls, Rename, Export GPX, Delete (Ctrl+O or a 3 s hold)";   /* 0.8.0: the controls first */
constexpr const char *kMoreTouch = "More: Navigation controls, Rename, Export GPX, Delete (a 3 s hold)";       /* added: no keyboard */
constexpr const char *kMoreKeysShort = "More: Ctrl+O or a 3 s hold";                       /* added: a narrow screen */
constexpr const char *kMoreTouchShort = "More: a 3 s hold";                                /* added */
constexpr const char *kRtRenameTitle = "Rename route";       /* added */
constexpr const char *kRtRenameHint = "Up to 100 characters.";   /* a name over 24 bytes: the Places' note of what the BLE GPS keeps */   /* added */
constexpr const char *kRtDeleteTitle = "Delete this route?"; /* added (the Tracks pattern) */
constexpr const char *kRtDeleteText = "The file is removed. One backup copy stays as last-deleted.gpx.bak until the next delete. A copy on the BLE GPS stays there.";
constexpr const char *kNoticeRtDeleted = "deleted";
constexpr const char *kNoticeRtSaved = "Route saved";
constexpr const char *kNoticeRtAllHidden = "All routes hidden";
constexpr const char *kNoticeRtCannotShow = "Cannot read this route";
constexpr const char *kNoticeRtTooLong = "This route has more than 5000 points: it cannot be opened";

/* the editor */
constexpr const char *kBtnAddHere = "Add here";
constexpr const char *kBtnAddPlace = "Add place";
constexpr const char *kBtnPoints = "Points";
constexpr const char *kBtnUndo = "Undo";
constexpr const char *kBtnDone = "Done";
constexpr const char *kNewRouteName = "New route";            /* added: the plate of a route not saved yet (it gets the auto name) */
constexpr const char *kNoticeAdded = "Point added";           /* added */
constexpr const char *kNoticeNothingUndo = "Nothing to undo"; /* added */
constexpr const char *kNoticeUndone = "Undone";               /* added */
constexpr const char *kNoticeRtPointsFull = "5000 points is the limit of a route";   /* added */
constexpr const char *kNeed2Title = "A route needs two points";                      /* added */
constexpr const char *kNeed2New = "Add another point, or discard this route.";       /* added */
constexpr const char *kNeed2Edit = "Add a point, or leave without saving the changes.";   /* added */
constexpr const char *kBtnKeepEditing = "Keep editing";
constexpr const char *kBtnDiscard = "Discard";
constexpr const char *kRtSaveFailTitle = "Cannot save the route";    /* added */
constexpr const char *kRtSaveFailText = "The card is full or read-only. The points stay in the editor: try Done again.";
constexpr const char *kRtFullTitle = "Routes are full";               /* added */
constexpr const char *kRtFullText = "100 routes is the limit. Delete or export some, then make a new one.";

/* points */
constexpr const char *kPointOnMap = "Point on the map";
constexpr const char *kPointOnMapShort = "Map point";        /* added: a row where the long words and the distance do not fit */
constexpr const char *kActMoveUp = "Move up";
constexpr const char *kActMoveDown = "Move down";
constexpr const char *kActRemovePoint = "Remove point";
constexpr const char *kNoPointsYet = "No points yet";        /* added */
constexpr const char *kHintPointsKeys = "hold or Ctrl+O for options";
constexpr const char *kHintPointsTouch = "hold 3 s for options";   /* added: no keyboard */

/* add place */
constexpr const char *kNoPlacesToAdd = "No places yet";       /* added */

/* the send preview */
constexpr const char *kSendHead = "Send 1 route to the BLE GPS";
constexpr const char *kPrevRoute = "Route";
constexpr const char *kPrevPointsSent = "Points sent";
constexpr const char *kPrevFreeRoutes = "Free routes on the device";
constexpr const char *kPrevAddedAs = "Added as";
constexpr const char *kAddedNew = "a new route";
constexpr const char *kAddedCopy = "a second copy";          /* added: the device lists a route of the same name */
constexpr const char *kSendNote = "Nothing on the device is changed or removed. Its waypoints stay: the route holds its own points.";   /* shorter than the canvas's: the
                                                                notes fit more screens before they scroll */
constexpr const char *kSendFooter = "Nothing is written before Send";
constexpr const char *kBtnSendRoute = "Send 1 route";
constexpr const char *kRtAfterThis = "after this part";        /* added: Cancel of a send stops between two requests */
constexpr const char *kRtSendingHead = "Sending to the BLE GPS";   /* the same words as the places' (t114_text.hpp kSendingHead) */

/* import and export (the Tracks pages' pattern), added */
constexpr const char *kPrevRoutesNote = "Routes keep their points and names. Places and tracks of the file are left out. The file is never changed.";
constexpr const char *kPrevRoutesList = "Routes in this file";
constexpr const char *kImportingRoutes = "Importing routes...";
constexpr const char *kExpRoutesNote = "A GPX 1.1 file with %s and the names of %s points. Other GPX programs can open it.";   /* "the route" + "its", "every route" + "their" */
constexpr const char *kExpAllRoutes = "All routes";

/* results (dialogs), added */
constexpr const char *kRtSentTitle = "Sent";
constexpr const char *kRtCancelledTitle = "Cancelled";
constexpr const char *kRtLinkLostTitle = "Link lost";
constexpr const char *kRtStoppedTitle = "Send stopped";
constexpr const char *kRtNoRoomTitle = "No room on the BLE GPS";

} // namespace txt
} // namespace atlas
