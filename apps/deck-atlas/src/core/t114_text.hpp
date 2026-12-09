/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, T114 waypoints (0.5.0, phase B): every fixed string of the T114 pages in one place (the strings table of the design
 * canvas "Deck Atlas P2 'T114 waypoints'" and of docs/decisions.md is this file). Short plain words, sentence case. Texts with a
 * number or a name in them are built by t114_model.cpp. Strings the canvas did not draw are marked "added".
 * Wording (0.6.0, docs/decisions.md "Wording: BLE GPS, not T114"): the device is any capable Bluetooth GPS, so the texts say "BLE GPS";
 * only the firmware texts that name the T114 firmware's versions keep "T114". The identifiers keep their T114 names.
 */
#pragma once

namespace atlas {
namespace txt {

/* page titles and entry points */
constexpr const char *kTitleT114 = "BLE GPS";                    /* the header title (design QA: short); the menu row keeps "BLE GPS waypoints" */
constexpr const char *kTitleSendT114 = "Send places";           /* the header title: short, "Send to BLE GPS" does not fit before the Esc at 640x480 */
constexpr const char *kTitleReceiveT114 = "Receive";
constexpr const char *kTitleBackupT114 = "GPS backup";      /* the header title (design QA D-11; short); the row keeps "Back up the BLE GPS to a file" */
constexpr const char *kTitlePickPlaces = "Pick places";
constexpr const char *kRowT114 = "BLE GPS waypoints";               /* the Map menu's row, key T */
constexpr const char *kActSendT114 = "Send to BLE GPS";             /* the place page's row and the list sheet's row */

/* the BLE GPS page */
constexpr const char *kRowSendPlaces = "Send places to BLE GPS";
constexpr const char *kRowSendShort = "Send places";                  /* added: a row's shorter words, used only when the full ones do not fit the row at a big text size */
constexpr const char *kRowBackupShort = "Back up to a file";
constexpr const char *kRowBackupShort2 = "Back up";
constexpr const char *kRowReceive = "Receive from BLE GPS";
constexpr const char *kRowReceiveShort = "Receive";                     /* added (0.6.0): as above, "Receive from BLE GPS" is cut at 480x480 */
constexpr const char *kRowBackup = "Back up the BLE GPS to a file";
constexpr const char *kPairNote = "Pair the BLE GPS in Settings > Bluetooth. Atlas never pairs or switches Bluetooth on.";
constexpr const char *kLabFirmware = "Firmware";
constexpr const char *kLabWaypoints = "Waypoints";
constexpr const char *kLabFree = "Free space";
constexpr const char *kLabBattery = "Battery";
constexpr const char *kDeviceFallback = "BLE GPS";               /* added: no name is known */
constexpr const char *kNoDeviceName = "No device";

/* the link card's states and their one-line help (a dimmed row shows the help as a notice) */
constexpr const char *kStConnected = "Connected";
constexpr const char *kHelpConnected = "Ready to send and receive.";
constexpr const char *kStConnecting = "Connecting...";
constexpr const char *kHelpConnecting = "Trying the remembered BLE GPS. A few seconds.";
constexpr const char *kStNotConnected = "Not connected";
constexpr const char *kHelpNotConnected = "Switch the BLE GPS on and keep it close. Atlas tries again every few seconds.";
constexpr const char *kStInUse = "In use by another device";
constexpr const char *kHelpInUse = "The BLE GPS talks to one device at a time. Close the other app, then wait.";
constexpr const char *kStBtOff = "Bluetooth is off";
constexpr const char *kHelpBtOff = "Switch it on in Settings > Bluetooth.";
constexpr const char *kStNone = "No BLE GPS chosen";
constexpr const char *kHelpNone = "Pair the BLE GPS in Settings > Bluetooth, then choose it in Settings > GPS receiver > Device.";
constexpr const char *kStNotPaired = "Not paired";                                /* added */
constexpr const char *kHelpNotPaired = "Pair the BLE GPS in Settings > Bluetooth, then open this page again.";   /* added */
constexpr const char *kStFwOld = "Firmware too old";                              /* added: the canvas drew it as a dialog (9a) */
constexpr const char *kHelpFwOld = "Atlas needs firmware 0.10.0 or newer to send places. Update the T114.";   /* added; keeps "T114": the versions are the T114 firmware's */

/* send, step 1 */
constexpr const char *kSecWhich = "Which places?";
constexpr const char *kRowAll = "All places";
constexpr const char *kRowMapView = "Places on the map view";
constexpr const char *kRowPickPlaces = "Pick places";
constexpr const char *kRowMapViewShort = "Map view";                   /* added: as above */
constexpr const char *kRowPickShort = "Pick";
constexpr const char *kNoPlacesNote = "No places yet. Add one first.";                /* added */
constexpr const char *kNoneInView = "No places in the map view.";                   /* added */
constexpr const char *kChooseNote = "You see what will be sent before anything is written.";
constexpr const char *kKeySend = "Ctrl+S send";
constexpr const char *kKeySpace = "Space picks";
constexpr const char *kBtnAll = "All";
constexpr const char *kBtnNone = "None";
constexpr const char *kBtnClose = "Close";
constexpr const char *kBtnTryAgain = "Try again";
constexpr const char *kBtnSendAgain = "Send again";

/* the preview's counts and groups */
constexpr const char *kCntNew = "New";
constexpr const char *kCntCut = "Name cut to 24 bytes";
constexpr const char *kCntThere = "Already there";
constexpr const char *kCntSkipped = "Skipped";
constexpr const char *kCntMarks = "Marks made on the BLE GPS";
constexpr const char *kCntHere = "Already here";
constexpr const char *kCntNoPos = "No position";
constexpr const char *kCntNoRoom = "No room";                     /* "No room (128 limit)" is built */
constexpr const char *kNothingToSend = "Nothing to send";
constexpr const char *kValTwice = "twice";
constexpr const char *kValNotValid = "not valid";                 /* added: a place that cannot be sent at all (never from the store) */
constexpr const char *kValAlreadyHere = "already here";
constexpr const char *kValNoPosition = "no position";
constexpr const char *kValNoDate = "no date";

/* progress and reading */
constexpr const char *kSendingHead = "Sending to the BLE GPS";
constexpr const char *kReadingHead = "Reading the BLE GPS";
constexpr const char *kStopping = "Stopping...";
constexpr const char *kAfterThis = "after this place";   /* "Esc cancels" is kEscCancels of places_text.hpp */
constexpr const char *kNow = "Now";

/* results (dialogs) */
constexpr const char *kSentTitle = "Sent";
constexpr const char *kLinkLostTitle = "Link lost";
constexpr const char *kCancelledTitle = "Cancelled";
constexpr const char *kAddedTitle = "Added";
constexpr const char *kStoppedTitle = "Send stopped";             /* added: any other end of a send */
constexpr const char *kCannotReadTitle = "Cannot read the BLE GPS";  /* added */
constexpr const char *kCannotReadText = "The BLE GPS did not answer as it should. Nothing was changed. Try again in a moment.";   /* added */
constexpr const char *kLostReadText = "The link went down while reading. Nothing was changed.";   /* added */
constexpr const char *kNoRoomTitle = "No room on the BLE GPS";
constexpr const char *kBusyTitle = "BLE GPS in use";
constexpr const char *kBusyText = "Another device is connected to the BLE GPS. Close it there, then try again.";
constexpr const char *kBtOffTitle = "Bluetooth is off";
constexpr const char *kBtOffText = "Switch it on in Settings > Bluetooth. Atlas does not switch it on.";
constexpr const char *kNoneTitle114 = "No BLE GPS chosen";
constexpr const char *kNoneText114 = "Pair the BLE GPS in Settings > Bluetooth. Then choose it in Settings > GPS receiver > Device.";
constexpr const char *kFwOldTitle = "Firmware too old";
constexpr const char *kNothingToReceive = "Nothing to receive";
constexpr const char *kNoWaypoints = "The BLE GPS has no waypoints.";
constexpr const char *kPlacesFullNote = "Places are full. 2000 is the limit. Delete some places, then receive again.";

/* back up */
constexpr const char *kBkWhat = "What";
constexpr const char *kBkWhere = "Where";
constexpr const char *kBkFile = "File";
constexpr const char *kBkSave = "Save file";

} // namespace txt
} // namespace atlas
