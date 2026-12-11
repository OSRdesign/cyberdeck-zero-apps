/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Places: every fixed string of the Places pages in one place (the strings table of docs/decisions.md is this file).
 * Short plain words (owner ruling "Shorter words"); texts with a number or a name in them are built by places_model.cpp.
 */
#pragma once

namespace atlas {
namespace txt {

/* page titles */
constexpr const char *kTitlePlaces = "Places";
constexpr const char *kTitlePlace = "Place";
constexpr const char *kTitlePosition = "Position";
constexpr const char *kTitleImport = "Import";
constexpr const char *kTitleExport = "Export";
constexpr const char *kTitleFolder = "Folder";

/* the Map menu and the hold sheet */
constexpr const char *kMenuTitle = "Map";
constexpr const char *kSheetHint = "Esc closes";
constexpr const char *kRowPlaces = "Places";               /* "Places (47)" */
constexpr const char *kRowAddHere = "Add here";
constexpr const char *kRowAddCentre = "Add at map centre";
constexpr const char *kRowImport = "Import GPX";
constexpr const char *kRowExport = "Export places";
constexpr const char *kRowGpsStatus = "GPS status";
constexpr const char *kRowFollow = "Follow me";
constexpr const char *kHoldAddHere = "Add place here";
constexpr const char *kHoldAddMine = "Add at my position";
constexpr const char *kHoldTitle = "This point";            /* "This point: 12.345600, 65.432100" */

/* the list */
constexpr const char *kButtonAdd = "Add";
constexpr const char *kRowSort = "Sort";
constexpr const char *kSortNearest = "Nearest";
constexpr const char *kSortName = "Name";
constexpr const char *kSortNewest = "Newest";
constexpr const char *kSearch = "Search";
constexpr const char *kHintHold = "Hold 3 s: options";
constexpr const char *kHintCtrl = "Ctrl+O: options";
constexpr const char *kNoMatch = "No place matches.";
constexpr const char *kNoPosition = "No position, so no distances. Sorted by newest.";
constexpr const char *kEmptyTitle = "No places yet";
constexpr const char *kEmptyText = "Add one from the map menu or with Add, or import a GPX file. Places stay on this device.";
constexpr const char *kFullTitle = "Places are full";
constexpr const char *kFullListText = "2000 is the limit. Delete some places, then add more.";
constexpr const char *kLoading = "Reading places...";
constexpr const char *kDamagedNote = "places.gpx was damaged; a copy is kept next to it as places.gpx.damaged.";
constexpr const char *kUnreadableNote = "places.gpx cannot be read, so nothing is saved. Fix or move it.";

/* the row options and the list's own options */
constexpr const char *kActShow = "Show on map";
constexpr const char *kActRename = "Rename";
constexpr const char *kActEditPos = "Edit position";
constexpr const char *kActExportOne = "Export this place";
constexpr const char *kActExportAll = "Export all places";
constexpr const char *kActDelete = "Delete";
constexpr const char *kActAsks = "Asks";

/* the place page */
constexpr const char *kLabelLat = "Latitude";
constexpr const char *kLabelLon = "Longitude";
constexpr const char *kLabelEle = "Elevation";
constexpr const char *kLabelCreated = "Created";
constexpr const char *kUnknown = "unknown";
constexpr const char *kLabelNote = "Note";

/* delete */
constexpr const char *kDeleteLong = "Delete this place?";
constexpr const char *kDeleteText1 = "It is removed from Atlas. A copy on the BLE GPS is not touched.";
constexpr const char *kDeleteText2 = "This cannot be undone.";
constexpr const char *kCancel = "Cancel";
constexpr const char *kOk = "OK";

/* rename, position, add */
constexpr const char *kRenameTitle = "Rename";
constexpr const char *kRenameHint = "Up to 100 characters.";
constexpr const char *kNameNeeded = "A name is needed.";
constexpr const char *kSave = "Save";
constexpr const char *kPosLabel = "Latitude, longitude";
constexpr const char *kPosHint = "Two numbers, latitude then longitude. Example: 12.3456, 65.4321. Signs or N S E W.";
constexpr const char *kEnterSaves = "Enter saves";
constexpr const char *kUseCentre = "Use map centre";
constexpr const char *kUseMine = "Use my position";
constexpr const char *kErrNotPosition = "Not a position. Use two numbers: 12.3456, 65.4321.";
constexpr const char *kErrLat = "Latitude must be from -90 to 90.";
constexpr const char *kErrLon = "Longitude must be from -180 to 180.";
constexpr const char *kAddTitle = "Add place";
constexpr const char *kAddButton = "Add";
constexpr const char *kNoElevation = "No elevation.";
constexpr const char *kGpsOffTitle = "GPS is off";
constexpr const char *kGpsOffText = "The GPS is off. Turn it on in Settings > GPS receiver, or add the place at the map centre.";
constexpr const char *kNoFixTitle = "No position yet";
constexpr const char *kNoFixText = "Waiting for a fix. Try again in a moment, or add the place at the map centre.";
constexpr const char *kOldFixTitle = "Position is old";
constexpr const char *kOldFixText = "The last fix is more than 10 s old. Try again in a moment, or add the place at the map centre.";
constexpr const char *kAddAtCentre = "Add at centre";
constexpr const char *kFullDialogText = "2000 places is the limit. Delete some places, then try again.";

/* import */
constexpr const char *kPickWhere = "Where is your GPX file?";
constexpr const char *kOnlyGpx = "Only .gpx files are shown.";
constexpr const char *kOnlyGpxShort = "Only .gpx files";   /* a row too narrow for the sentence (big type) */
constexpr const char *kNoGpxHere = "No folders or .gpx files here";
constexpr const char *kPreviewNew = "New";
constexpr const char *kPreviewHere = "Already here";
constexpr const char *kPreviewNoPos = "No position";
constexpr const char *kPreviewOver = "Over the limit";
constexpr const char *kPreviewNote = "Only places are read. Tracks, routes and extra tags are left out. The file is never changed.";
constexpr const char *kReadingFile = "Reading file";
constexpr const char *kEscCancels = "Esc cancels";
constexpr const char *kBadFileTitle = "Cannot read this file";
constexpr const char *kBadFileText = "It is not a valid GPX file, or it is damaged. Nothing was changed.";
constexpr const char *kBigFileText = "It is bigger than 16 MB. Nothing was changed.";
constexpr const char *kNoneTitle = "No places in this file";
constexpr const char *kNoneText = "It has tracks or routes only. Atlas reads places (waypoints) for now.";
constexpr const char *kEmptyFileText = "It has no places. Nothing was changed.";

/* export */
constexpr const char *kExpWhat = "What";
constexpr const char *kExpWhere = "Where";
constexpr const char *kExpFile = "File";
constexpr const char *kExpSave = "Save file";
constexpr const char *kExpNote = "A GPX 1.1 file with name, position, elevation, time, symbol and note of each place.";
constexpr const char *kExpAll = "All places";
constexpr const char *kExpWhereStick = "USB stick";
constexpr const char *kExpWhereHome = "Home folder";
constexpr const char *kUseFolder = "Use this folder";
constexpr const char *kSavedTitle = "Saved";
constexpr const char *kSaveFailTitle = "Cannot save the file";
constexpr const char *kNoStickText = "No USB stick found. Choose another place.";   /* a save under /mnt, /media or /run/media where nothing is mounted */
constexpr const char *kSaveFailText = "The stick is full or read-only. Nothing was written. Choose another place.";

/* notices */
constexpr const char *kNoticeRenamed = "Renamed";
constexpr const char *kNoticePosition = "Position changed";
constexpr const char *kNoticeReadOnly = "Cannot save: read-only";

} // namespace txt
} // namespace atlas
