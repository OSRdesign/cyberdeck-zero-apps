/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, GPX tracks (0.6.0, P4 phase B): every fixed string of the Tracks pages in one place (the strings table of the design canvas "Deck Atlas P4
 * 'GPX tracks'", docs/decisions.md "GPX tracks, P4, phase B"). Short plain words; texts with a number or a name in them are built by tracks_page.cpp.
 */
#pragma once

namespace atlas {
namespace txt {

/* page titles (short: they must fit before the Esc at 480x320 and 640x480) */
constexpr const char *kTitleTracks = "Tracks";
constexpr const char *kTitleTrack = "Track";
constexpr const char *kTitleRecording = "Recording";

/* the Map menu */
constexpr const char *kRowTracks = "Tracks";               /* "Tracks (6)" */
constexpr const char *kRowRecord = "Record track";
constexpr const char *kRowRecordingNow = "Recording";      /* "Recording  41:07" */

/* the list */
constexpr const char *kButtonRecord = "Record";
constexpr const char *kButtonOpenRec = "Open recording";
constexpr const char *kTrkLoading = "Reading tracks...";
constexpr const char *kTrkEmptyTitle = "No tracks yet";
constexpr const char *kTrkEmptyText = "Press Record to save your walk from the GPS, or import a GPX file. Tracks are saved only while Atlas is open and in front. They stay on this device.";
constexpr const char *kTrkFullNote = "Tracks are full. 200 is the limit. Export or delete some tracks, then record again.";
constexpr const char *kHintKeys = "Space: show or hide   Ctrl+O: options";
constexpr const char *kHintKeysShort = "Space: show or hide";
constexpr const char *kHintKeysOpt = "Ctrl+O: options";
constexpr const char *kHintTouch = "Tap the mark: show or hide   Hold 3 s: options";
constexpr const char *kHintTouchShort = "Hold 3 s: options";
constexpr const char *kMarkOn = "\xE2\x97\x8F ";           /* U+25CF, shown on the map */
constexpr const char *kMarkOff = "\xE2\x97\x8B ";          /* U+25CB, hidden */
constexpr const char *kStateRecording = "Recording";
constexpr const char *kStatePaused = "Paused";
constexpr const char *kStateWaiting = "Waiting for fix";
constexpr const char *kStateAway = "Paused";
constexpr const char *kStateRec = "REC";            /* the list row's short value */
constexpr const char *kStateNoFix = "No fix";

/* the row options */
constexpr const char *kActShowMap = "Show on map";
constexpr const char *kActHideMap = "Hide from map";
constexpr const char *kActHideAll = "Hide all tracks";
constexpr const char *kActExportTrack = "Export this track";
constexpr const char *kActExportTracks = "Export all tracks";
constexpr const char *kActZoom = "Zoom to track";
constexpr const char *kActExport = "Export";
constexpr const char *kActOpenRec = "Open recording";
constexpr const char *kActImportGpx = "Import GPX";
constexpr const char *kShown = "Shown";
constexpr const char *kHidden = "Hidden";

/* the track page */
constexpr const char *kStatDistance = "Distance";
constexpr const char *kStatTime = "Time";
constexpr const char *kStatAvg = "Average speed";
constexpr const char *kStatPoints = "Points";
constexpr const char *kStatClimb = "Climb";
constexpr const char *kStatDescent = "Descent";
constexpr const char *kStatLowest = "Lowest";
constexpr const char *kStatHighest = "Highest";
constexpr const char *kStatFile = "File";
constexpr const char *kNoEleNote = "No elevation in this track.";
constexpr const char *kDash = "-";
constexpr const char *kTrkReading = "Reading the track...";
constexpr const char *kTrkGone = "This track is gone.";

/* delete and rename */
constexpr const char *kTrkRenameTitle = "Rename track";
constexpr const char *kTrkRenameHint = "Up to 100 characters. The file name stays.";
constexpr const char *kTrkDeleteText2 = "The file is removed. One backup copy stays as last-deleted.gpx.bak until the next delete.";
constexpr const char *kTrkDeleteText3 = "This cannot be undone after the next delete.";
constexpr const char *kNoticeTrkDeleted = "deleted";
constexpr const char *kNoticeTrkSaved = "Track saved";
constexpr const char *kNoticeTrkDiscarded = "Track discarded";
constexpr const char *kNoticeAllHidden = "All tracks hidden";
constexpr const char *kNoticeRecKept = "Recording goes on. Open it from the REC chip or the Tracks list.";
constexpr const char *kNoticeSaveOk = "Saving works again";
constexpr const char *kNoticeKeepTried = "Atlas tries again in 30 s";
constexpr const char *kNoticeNoFixAgain = "The fix is back";
constexpr const char *kNoticeBigShown = "Too many points shown: some tracks stay hidden";
constexpr const char *kNoticeCannotShow = "Cannot read this track";

/* start */
constexpr const char *kStartTitle = "Record a track?";
constexpr const char *kStartButton = "Start";
constexpr const char *kStartRuleLong = "A point every 5 s or 10 m moved; nothing while you stand still.";
constexpr const char *kStartFront = "Atlas records only while it is open and in front. If you leave Atlas, recording stops and the track is saved up to then.";
constexpr const char *kStartFrontShort = "Atlas records only while it is open and in front. Leaving Atlas stops the recording.";
constexpr const char *kRefWaitTitle = "Cannot start yet";
constexpr const char *kRefWaitText = "Recording needs a GPS fix. Atlas is waiting for one. Try again in a moment.";
constexpr const char *kRefOffTitle = "GPS is off";
constexpr const char *kRefOffText = "Recording needs the GPS. Turn it on in Settings > GPS receiver, then press Record again.";
constexpr const char *kRefOldTitle = "Position is old";
constexpr const char *kRefOldText = "The last fix is more than 10 s old. Wait for a fresh fix, then press Record again.";
constexpr const char *kRefFullTitle = "Tracks are full";
constexpr const char *kRefFullText = "200 tracks is the limit. Export or delete some, then record again.";
constexpr const char *kRefFolderTitle = "No place to save";
constexpr const char *kRefFolderText = "Atlas cannot use the Tracks folder, so nothing was started.";
constexpr const char *kRefBusyText = "A recording is going already.";

/* the recording page */
constexpr const char *kRecPause = "Pause";
constexpr const char *kRecResume = "Resume";
constexpr const char *kRecStop = "Stop";
constexpr const char *kRecMap = "Map";
constexpr const char *kRecNote = "Atlas records only while it is open and in front. Leaving Atlas stops the recording; the track is saved up to then.";
constexpr const char *kRecNoteNoFix = "No fix: no points are saved. When the fix is back, a new segment starts (a gap, no straight line).";
constexpr const char *kRecNotePaused = "Paused: no points are saved. Resume starts a new segment (a gap, no straight line).";
constexpr const char *kRecKeys = "Space pause, S stop, M map";
constexpr const char *kRecEsc = "Esc: back, recording goes on";
constexpr const char *kRecEscShort = "Esc: back";
constexpr const char *kTileDistance = "Distance";
constexpr const char *kTileTime = "Time";
constexpr const char *kTileSpeed = "Speed";
constexpr const char *kTilePoints = "Points";
constexpr const char *kTileClimb = "Climb";
constexpr const char *kTileAltitude = "Altitude";
constexpr const char *kTileTimeNote = "paused time not counted";
constexpr const char *kTileTimeNote2 = "pauses not counted";
constexpr const char *kTileTimeNote3 = "no pauses";
constexpr const char *kChipRec = "REC";
constexpr const char *kChipPaused = "PAUSED";
constexpr const char *kChipNoFix = "NO FIX";

/* stop, leave, away, trouble */
constexpr const char *kStopTitle = "Stop recording?";
constexpr const char *kStopKeep = "Keep recording";
constexpr const char *kStopSave = "Save";
constexpr const char *kStopDiscard = "Discard";
constexpr const char *kStopSaveText = "It is saved as a GPX file in the Tracks folder.";
constexpr const char *kStopShortText = "That is probably not a walk.";
constexpr const char *kStopShortAsk = "Save it anyway, or discard it?";
constexpr const char *kStopSaveFailTitle = "Cannot save the track";
constexpr const char *kStopSaveFailText = "Nothing was saved. The recording goes on. You can discard it, or try Save again.";
constexpr const char *kDiscardTitle = "Discard this track?";
constexpr const char *kDiscardText2 = "It is removed. One backup copy is kept as last-deleted.gpx.bak until the next delete.";
constexpr const char *kDiscardText3 = "This cannot be undone after the next delete.";
constexpr const char *kDiscardButton = "Discard";
constexpr const char *kLeaveTitle = "Leave Atlas?";
constexpr const char *kLeaveStay = "Stay";
constexpr const char *kLeaveSave = "Save and leave";
constexpr const char *kLeaveText2 = "Stay to keep recording.";
constexpr const char *kLeaveTextLong = "Atlas has no background mode. If you leave, recording stops and the track is saved up to now:";
constexpr const char *kLeaveTextShort = "Atlas has no background mode. Leaving stops the recording; the track is saved up to now.";
constexpr const char *kAwayTitle = "Recording was paused";
constexpr const char *kAwayStop = "Stop and save";
constexpr const char *kAwayResume = "Resume";
constexpr const char *kAwayAsk = "Resume recording, or stop and save?";
constexpr const char *kWriteTitle = "Cannot save the track";
constexpr const char *kWriteText = "The disk is full or read-only. Atlas tries again every 30 s. Until then the newest points are only in memory.";
constexpr const char *kWriteStop = "Stop recording";
constexpr const char *kWriteKeep = "Keep trying";
constexpr const char *kLostTitle = "GPS receiver lost";
constexpr const char *kLostText = "The USB receiver was unplugged. Recording is paused (a gap). Plug it in again; recording goes on when the fix is back.";
constexpr const char *kLostStop = "Stop and save";
constexpr const char *kLostWait = "Wait";
constexpr const char *kPtsFullTitle = "Track is full";
constexpr const char *kPtsFullText = "100,000 points is the limit. The track was saved. Start a new one with Record.";
constexpr const char *kPtsFullFailText = "100,000 points is the limit. The track could not be saved yet; Atlas tries again every 30 s.";
constexpr const char *kRecoverTitle = "Recovered a track";
constexpr const char *kRecoverKeep = "Keep";
constexpr const char *kRecoverDiscard = "Discard";
constexpr const char *kRecoverDiscardAsk = "Discard this track?";
constexpr const char *kRecoverNote = "Atlas was closed before it was saved. Keep it?";
constexpr const char *kRecoverBackupNote = "One backup copy stays as last-deleted.gpx.bak until the next delete.";
constexpr const char *kRecoverFull = "The list is full, so it was not kept. Delete a track, then start Atlas again.";
constexpr const char *kDamagedTrackSuffix = ".gpx was damaged. A copy is kept as ";

/* import and export of tracks */
constexpr const char *kPlacesCaption = "PLACES";
constexpr const char *kTracksCaption = "TRACKS";
constexpr const char *kPrevTracksNew = "New";
constexpr const char *kPrevTracksHere = "Already here";
constexpr const char *kPrevTracksNoPoints = "No points";
constexpr const char *kPrevTracksLong = "Too long";
constexpr const char *kPrevTracksOver = "Over the limit";
constexpr const char *kPrevTracksNote = "Tracks keep their points, time and elevation. Routes and extra tags are left out. The file is never changed.";
constexpr const char *kPrevRowImport = "Import";
constexpr const char *kPrevBoth = "Places and tracks";
constexpr const char *kPrevPlacesOnly = "Places only";
constexpr const char *kPrevTracksOnly = "Tracks only";
constexpr const char *kPrevChoiceTitle = "Import what?";
constexpr const char *kPrevTracksList = "Tracks in this file";
constexpr const char *kPrevListNew = "new";
constexpr const char *kPrevListHere = "already here";
constexpr const char *kPrevListEmpty = "no points";
constexpr const char *kPrevListLong = "too long";
constexpr const char *kPrevListOver = "over the limit";
constexpr const char *kNothingTitle = "Nothing to import";
constexpr const char *kNothingRoutes = "It has routes only. Import it from the Routes list.";
constexpr const char *kNothingEmpty = "It has no places or tracks. Nothing was changed.";
constexpr const char *kReadingPoints = "points so far";
constexpr const char *kExpAllTracks = "All tracks";
constexpr const char *kExpTracksNote = "A GPX 1.1 file with %s, time and elevation. Other GPX programs can open it.";
constexpr const char *kExpNoStickTitle = "No USB stick found";
constexpr const char *kExpNoStickText = "Plug in the stick, or choose Where > Home folder.";
constexpr const char *kExpNoSpaceTitle = "Not enough space";
constexpr const char *kExpNothing = "There is no track to export.";
constexpr const char *kExpReadFail = "A track could not be read. Nothing more was written.";

} // namespace txt
} // namespace atlas
