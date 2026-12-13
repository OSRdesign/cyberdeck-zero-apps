/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Follow route (0.8.0): every fixed string of Follow route and the navigation controls in one place (phase A: the words of
 * the design canvas "Deck Atlas: Follow a route on the BLE GPS", artboards B to F; phase B puts them on the pages). A "%s" is a route
 * name, a "%u" a number: the pages fill them in. Strings the canvas did not draw are marked "added" (proposed: the owner may change
 * them). The user-visible name of the device is "BLE GPS", never the board's name.
 *
 * Numbering (phase B): the canvas said "leg 3 of 9"; the pages say "point N of M" with the device's own numbers, as its NAVIGATE page does:
 * N = the nav state's leg + 1 (the leg is the 0-based index of the target point) and M = its legs (the route's point count).
 */
#pragma once

namespace atlas {
namespace txt {

/* ---- entry points ---- */
constexpr const char *kActFollowGps = "Follow on BLE GPS";          /* the route page's action, next to Send to BLE GPS */
constexpr const char *kActNavControls = "Navigation controls";       /* the route page's options (Ctrl+O, a 3 s hold), above Rename */
constexpr const char *kTitleFollowRoute = "Follow route";            /* the preview's header title */
constexpr const char *kTitleNavControls = "Navigation controls";     /* the controls sheet (its header title is kNavHead, the canvas's) */
constexpr const char *kTitleWhichRoute = "Which route?";             /* the canvas's header; not shown (cut with dots at 640x480): the page says "Which one?" */
constexpr const char *kTitleFollowing = "Following";

/* ---- the preview (artboard B) ---- */
constexpr const char *kFollowHead = "Follow on the BLE GPS";
constexpr const char *kFollowRowRoute = "Route";
constexpr const char *kFollowRowOnGps = "On the BLE GPS";
constexpr const char *kFollowRowDirection = "Direction";
constexpr const char *kFollowForward = "Forward";
constexpr const char *kFollowReverse = "Reverse";
constexpr const char *kFollowRowStart = "Start at";
constexpr const char *kFollowNearestLeg = "Nearest leg";
constexpr const char *kFollowFirstPoint = "First point";
/* added (fix round 1): the card's line when several copies on the device are alike and one was chosen on "Which route?": its place in that list */
constexpr const char *kFollowRowCopy = "Copy";
constexpr const char *kFollowCopyOfFmt = "%u of %u";
/* the amber warning: the device navigates now (name, point, points). Fix round 1: shorter than the canvas's ("is following", "Following this route
 * replaces it"), so that more of it shows above the fold before the page is scrolled */
constexpr const char *kFollowReplacesFmt =
    "The BLE GPS follows %s now (point %u of %u). Follow replaces it. Nothing stored on the device is changed or removed.";
/* added: the same when the device goes to a single point (a go-to started on the device) */
constexpr const char *kFollowReplacesGoto =
    "The BLE GPS is going to a point now. Follow replaces it. Nothing stored on the device is changed or removed.";
/* added: the route it follows is not one it lists (a name is not known) */
constexpr const char *kFollowReplacesOtherFmt =
    "The BLE GPS follows another route now (point %u of %u). Follow replaces it. Nothing stored on the device is changed or removed.";
/* added: it follows this very copy now */
constexpr const char *kFollowSameFmt =
    "The BLE GPS follows %s now (point %u of %u). Follow starts it again with the choices above. Nothing stored on the device is changed or removed.";
/* added: the copy found by the id saved at the send is not the route as it is now in Atlas (changed since) */
constexpr const char *kFollowCopyDiffers = "This route changed in Atlas after it was sent: the BLE GPS follows the copy it holds.";
/* added: no fix (not blocking) */
constexpr const char *kFollowNoFix = "The BLE GPS has no GPS fix yet: it joins the route at its first fix.";
/* added: the state could not be read (not blocking) */
constexpr const char *kFollowNavUnknown = "Could not read what the BLE GPS is doing now. Following this route replaces any navigation in progress.";
/* the neutral line (the canvas's words, shown on their own when no amber warning says them) */
constexpr const char *kFollowNothingChanged = "Nothing stored on the device is changed or removed.";
constexpr const char *kFollowNothingBefore = "Nothing starts before Follow";
constexpr const char *kBtnFollow = "Follow";
constexpr const char *kBtnFollowBack = "Back";

/* ---- several copies (artboard C) ---- */
constexpr const char *kWhichRouteFmt = "The BLE GPS holds %u routes called \"%s\". Which one?";
constexpr const char *kWhichSentHere = "sent from this deck";
/* added: a copy whose id follows Atlas's rule but was not saved here (sent by 0.7.0, or from another deck) */
constexpr const char *kWhichAtlasCopy = "sent by Atlas, earlier or from another deck";
constexpr const char *kWhichCopy = "copy, sent earlier or by another host";
constexpr const char *kWhichNeverDeletes = "Atlas never deletes: copies stay until you remove them on the device";

/* ---- started (artboard D) ---- */
constexpr const char *kFollowingNearestFmt =
    "The BLE GPS follows %s from the nearest leg: point %u of %u. Use its NAVIGATE page. Pause, skip and stop are in the Navigation controls.";
/* added: the same from the first point */
constexpr const char *kFollowingFirstFmt =
    "The BLE GPS follows %s from the first point: point %u of %u. Use its NAVIGATE page. Pause, skip and stop are in the Navigation controls.";
constexpr const char *kBtnControls = "Controls";
/* added: the progress while Follow waits for the device's answer */
constexpr const char *kFollowStartingHead = "Starting on the BLE GPS";
/* added: the dialog when the answer did not come (the write went out: it may have been done; never sent again) */
constexpr const char *kFollowUnknownTitle = "No answer";
/* added: the dialog when nothing was started (the device answered no, or nothing went out) */
constexpr const char *kFollowNotStartedTitle = "Not started";

/* ---- the controls (artboard E) ---- */
constexpr const char *kNavHead = "Navigation";
/* The sheet's line, in parts joined by " · ": "Following Harbour loop · point 4 of 12 · 2.7 km to go" (the canvas's). The page breaks the line only between
 * parts (the break stands for the "·"), so "2.7 km to go" and "point 4 of 12" are never split. Paused (fix round 1, shorter than "Paused · Following"):
 * "Paused on Harbour loop · point 4 of 12 · 2.7 km to go". */
constexpr const char *kNavFollowingFmt = "Following %s";                         /* name */
constexpr const char *kNavPausedOnFmt = "Paused on %s";                          /* added: name */
constexpr const char *kNavPointFmt = "point %u of %u";                           /* point, points */
constexpr const char *kNavToGoFmt = "%s to go";                                  /* distance */
constexpr const char *kNavPaused = "Paused";                                       /* added: before a go-to's parts */
constexpr const char *kNavArrived = "arrived";                                     /* added: after the parts */
constexpr const char *kNavToPoint = "Going to a point";                               /* added: a go-to started on the device */
constexpr const char *kNavOtherRoute = "another route";                            /* added: a route the device does not list */
constexpr const char *kNavSomeRoute = "a route";                                   /* added: its list could not be read */
constexpr const char *kNavPause = "Pause";
constexpr const char *kNavResume = "Resume";
constexpr const char *kNavNext = "Next point";
constexpr const char *kNavPrevious = "Previous point";
constexpr const char *kNavReverse = "Reverse";
constexpr const char *kNavStop = "Stop navigation";
constexpr const char *kNavBack = "Back";                                           /* added: the sheet's last row (fix round 1: also under the controls) */
constexpr const char *kNavIdle = "The BLE GPS is not navigating.";              /* added */
constexpr const char *kNavReading = "Reading the BLE GPS...";                   /* added */
constexpr const char *kNavSending = "Sending to the BLE GPS...";                /* added */
/* added; fix round 1: each lost link and each read that failed says the way forward: "Check the BLE GPS is on and connected, then try again." */
constexpr const char *kNavStateUnknown = "Could not read what the BLE GPS is doing now. Check the BLE GPS is on and connected, then try again.";

/* ---- blocked and failed (artboard F) ---- */
constexpr const char *kFollowNotFound = "not found";
constexpr const char *kFollowNotRead = "not read";                              /* added: the preview's row when the list was not read */
constexpr const char *kFollowNotFoundText = "This route is not on the BLE GPS. Send it first (Send to BLE GPS), then follow it.";
constexpr const char *kFollowFirmwareOld = "Firmware too old for navigation";
/* added: the grey line under it (the firmware's own version text) */
constexpr const char *kFollowFirmwareOldDetailFmt = "This BLE GPS has firmware %s. Update its firmware to follow routes.";
constexpr const char *kFollowBusy = "The BLE GPS is busy: another app is connected";
constexpr const char *kFollowListIncomplete = "Could not read every route on the BLE GPS. Check the BLE GPS is on and connected, then try again.";   /* added */
constexpr const char *kFollowLinkLost = "Link lost: nothing was started. Check the BLE GPS is on and connected, then try again.";
constexpr const char *kNavUnknownDone = "unknown whether it was done: check the BLE GPS";
/* added: a control the device refused now (BAD_STATE: it no longer applies, the state changed on the device); the sheet reads the state again */
constexpr const char *kNavRefused = "The BLE GPS did not take it: its navigation changed.";
constexpr const char *kNavLinkLost = "Link lost: nothing was done. Check the BLE GPS is on and connected, then try again.";   /* added: a control that could not go out */
constexpr const char *kNavNotSent = "Not sent: nothing was done.";              /* added: a control cancelled while the device was busy */
/* added: any other answer than OK (the device's status number) */
constexpr const char *kNavRefusedFmt = "The BLE GPS did not take it (status %u): nothing was done.";
/* added: Follow's own answers other than OK (nothing was started) */
constexpr const char *kFollowGone = "The BLE GPS no longer holds this route: nothing was started.";
constexpr const char *kFollowCancelled = "Cancelled: nothing was started.";
constexpr const char *kFollowRefusedFmt = "The BLE GPS did not start it (status %u): nothing was started.";

} // namespace txt
} // namespace atlas
