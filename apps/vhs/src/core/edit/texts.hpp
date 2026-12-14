/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.8.0 (Edit and Merge, report 065 of the launcher repo): every word of the pure edit plan in one place, as
 * app/notice_queue.hpp holds the other notices. All wording is proposed (report 065 sections 2-4, or the E1 worker's),
 * none is an owner ruling; the owner's mockups may change it. LVGL-free.
 */
#pragma once

namespace vhs {

/* ---- the Edit page */
constexpr const char *kEditSplit = "Split";   /* the Split button ... */
constexpr const char *kEditRemove = "Remove"; /* ... reads Remove on a mark (report 065 3.1) */
/* the key-frame note of an H.264 (or other key-frame) scene: the codec's name first ("H.264 scenes are cut ...") */
constexpr const char *kEditKeyframeNote = " scenes are cut at key frames, about every second.";
constexpr const char *kEditPiece = " piece";   /* "1 piece, 0:10 kept" */
constexpr const char *kEditPieces = " pieces"; /* "3 pieces, 2:29 kept" */
constexpr const char *kEditKept = " kept";

/* ---- the refusals of a mark (toasts) */
constexpr const char *kEditTooClose = "Too close to another mark.";
constexpr const char *kEditTooCloseKey = "Too close to another mark: pieces are at least one key frame apart.";
constexpr const char *kEditStartAfterEnd = "The start must come before the end.";
constexpr const char *kEditEndBeforeStart = "The end must come after the start.";
constexpr const char *kEditStartPastSplit = "The start must come before the first split.";
constexpr const char *kEditEndBeforeSplit = "The end must come after the last split.";
constexpr const char *kEditSplitOutside = "Splits go between the start and the end.";
constexpr const char *kEditTooMany = "Up to 99 pieces.";
constexpr const char *kEditNothing = "Nothing to save: set a start, an end or a split.";

/* ---- why Edit or Replace is refused (toasts) */
constexpr const char *kEditInQueue = "That scene is in the convert queue."; /* the existing P3a toast */
constexpr const char *kEditDamaged = "That scene is damaged.";
constexpr const char *kEditUnsupported = "This scene cannot be edited.";
constexpr const char *kEditLocked = "The scene is locked."; /* Replace original dimmed */

/* ---- Merge: the reasons a row cannot join (report 065 4.2), shown after kMergeNotAvailable */
constexpr const char *kMergeNotAvailable = "Not available: ";
constexpr const char *kMergeDamaged = "Damaged scene";
constexpr const char *kMergeInQueue = "In the convert queue";
constexpr const char *kMergeFormat = "Different format: "; /* + the other scene's format chip ("H.264 720p") */
constexpr const char *kMergeSize = "Different size: ";     /* + "1920x1080" */
constexpr const char *kMergeRate = "Different frame rate: "; /* + "15 fps" */
constexpr const char *kMergeNoSound = "No sound";
constexpr const char *kMergeHasSound = "Has sound";
constexpr const char *kMergeSound = "Different sound: ";   /* + "48 kHz stereo" */
constexpr const char *kMergeSettings = "Recorded with other settings";
constexpr const char *kMergeUnknown = "Not checked yet";    /* the facts are still being read */
constexpr const char *kMergeNeedsTwo = "Merging needs two scenes.";

/* ---- space (Convert's words) */
constexpr const char *kSpaceFree = " free, ";   /* "<free> free, <need> needed." */
constexpr const char *kSpaceNeeded = " needed.";

/* ---- the cut engine's failures (E3; report 065 2.6 and 2.7 where it has words, else the E3 worker's; all proposed) */
constexpr const char *kCutSourceChanged = "The scene changed while it was being saved."; /* report 065 2.6 */
constexpr const char *kCutDiskFull = "Disk almost full: nothing was saved.";            /* report 065 2.7 */
constexpr const char *kCutNoFrame = "A piece holds no frame.";
constexpr const char *kCutReadFailed = "The scene could not be read.";
constexpr const char *kCutWriteFailed = "The new scene could not be written.";
constexpr const char *kCutCheckFailed = "The new scene did not pass its check.";

/* ---- the join engine's own (E4; the E4 worker's, proposed): a scene VHS cannot join although the join rule passes (two video
 * or sound streams, sound other than AAC, an AudioSpecificConfig the silent fill cannot match). The others are the cut engine's
 * words above and the join rule's reasons. */
constexpr const char *kJoinUnsupported = "These scenes cannot be merged.";

/* ---- the commit and its recovery at start (E5). The two notices are the brief's of 2026-12-13 (report 065 2.6 proposed the
 * first); the others are the E5 worker's, proposed. A refusal or an error before the commit record uses the cut engine's words
 * above (kCutSourceChanged, kCutDiskFull, kCutWriteFailed) and kEditLocked. */
constexpr const char *kEditRecovered = "The last edit was finished.";
constexpr const char *kEditRolledBack = "The last edit was cancelled.";
constexpr const char *kCommitReadOnly = "The folder cannot be written: nothing was saved.";
constexpr const char *kCommitPending = "The edit will be finished at the next start."; /* the results are safe; a step failed twice */

/* ---- the Controller's flows (E7; the E7 worker's unless marked, all proposed; the mockups of E8-E10 may change them) */
constexpr const char *kEditRecording = "Stop the recording to edit or merge.";
constexpr const char *kEditTimelapse = "Stop the time-lapse to edit or merge.";
constexpr const char *kEditBusy = "Another save or copy is running.";
constexpr const char *kMergeUnsupported = "This scene cannot be merged.";
constexpr const char *kEditLeaveTitle = "Leave without saving?";  /* report 065 3.2; the owner's canvas I */
constexpr const char *kEditLeaveText = "The marks are lost.";      /* report 065 3.2; canvas I adds " 3 pieces were not saved." */
/* E9 (the owner's canvas G, 2026-12-13): "Scene <name> will be replaced by the edited scene." + kEditReplaceText */
constexpr const char *kEditReplaceTitle = "Replace the original?";
constexpr const char *kEditReplaceText = "This cannot be undone. The original is deleted only after the new files are written and checked.";
/* "Delete the 3 original scenes?" + kMergeDeleteText (report 065 4.1; E10: the owner's canvas L adds the locked sentence) */
constexpr const char *kMergeDeleteText = "They are deleted only after the new scene is written and checked. A locked scene stays.";
constexpr const char *kSaveSaving = "Saving";   /* the progress title; "Saving 2 of 3" with several pieces (report 065 2.7) */
constexpr const char *kSaveMerging = "Merging"; /* "Merging 2 of 3" (scene 2 of 3 being read) */
constexpr const char *kSaveChecking = "Checking";
/* the done toasts: "Saved 3 new scenes.", "The original scene was replaced.", "The original scene was replaced by 3 scenes.",
 * "Merged 3 scenes into scene_022." (report 065 4.1) + " 1 locked scene stays." */
constexpr const char *kEditSavedNew = "Saved ";
constexpr const char *kEditReplaced = "The original scene was replaced";
constexpr const char *kMergeDone = "Merged ";
constexpr const char *kMergeLockedStays = " locked scene stays.";
constexpr const char *kMergeLockedStay = " locked scenes stay.";

/* ---- the Edit page and its dialogs (E8 / E9): the owner's approved canvas of 2026-12-13 (vhs4, boards A to I) unless marked */
constexpr const char *kEditTitle = "Edit";                                  /* the header */
constexpr const char *kEditExactNote = "MJPEG scene: cuts are frame-exact."; /* canvas A: the note of a scene cut on any frame */
constexpr const char *kEditKeyframeShows = " The picture shows the key frame a mark will use."; /* canvas B: after the key-frame note */
constexpr const char *kEditPlay = "Play";
constexpr const char *kEditPause = "Pause";
constexpr const char *kEditStart = "Start";
constexpr const char *kEditEnd = "End";
constexpr const char *kEditSave = "Save";
constexpr const char *kEditPiecesHead = "PIECES";   /* the inline list's and the sheet's head (canvas A, E) */
constexpr const char *kEditRemoveMark = "Remove mark"; /* the sheet (canvas E) */
constexpr const char *kEditClose = "Close";
/* the save box (canvas F) */
constexpr const char *kSaveBoxTitle = "Save";
constexpr const char *kSaveAsNew = "Save as new files";
constexpr const char *kSaveReplace = "Replace original";
constexpr const char *kSaveOriginalStays = " The original stays.";  /* after the summary: "3 new scenes, 2:29, about 820 MB. The original stays." */
constexpr const char *kSaveReplaceNote = "The original is replaced by the first piece; the others are new scenes.";
constexpr const char *kSaveReplaceOne = "The original is replaced by the edited scene."; /* one piece (the E8 worker's, from canvas G's words) */
constexpr const char *kSaveCancel = "Cancel";
/* the progress dialog (canvas H) */
constexpr const char *kSaveGoesOn = "You can leave VHS; the save goes on.";
/* the leave question (canvas I) */
constexpr const char *kEditKeepEditing = "Keep editing";
constexpr const char *kEditLeave = "Leave";

/* ---- Merge mode and its dialogs (E10): the owner's approved canvas of 2026-12-13 (vhs4, boards J to M) unless marked */
constexpr const char *kMergeTitle = "Merge";        /* the header (canvas J), the sheet's row (canvas M), the strip's and the box's button */
constexpr const char *kMergeCancel = "Cancel";      /* the strip (canvas J) */
constexpr const char *kMergeBoxScenes = " scenes";  /* the box's title: "Merge 2 scenes" (canvas K) */
constexpr const char *kMergeNewScene = "New scene: "; /* "New scene: scene_022" (canvas K) */
constexpr const char *kMergeLength = "Length ";     /* "Length 1:57, about 62 MB." (canvas K) */
constexpr const char *kMergeAbout = ", about ";
constexpr const char *kMergeKeep = "Keep originals";
constexpr const char *kMergeDeleteOriginals = "Delete originals";
constexpr const char *kMergeKeepBoth = "Both scenes stay.";      /* canvas K (two scenes) */
constexpr const char *kMergeKeepAll = " scenes stay.";           /* E10 worker's for three and more: "The 3 scenes stay." */
constexpr const char *kMergeDefault = " (default)";              /* canvas K */
constexpr const char *kMergeAsksAgain = "Asks once more. ";      /* canvas K */
constexpr const char *kMergeLockedAlways = "Locked scenes always stay."; /* canvas K */
constexpr const char *kMergeAllLocked = "The scenes are locked: they always stay."; /* E10 worker's: Delete originals dimmed (D-81) */
constexpr const char *kMergeAndDelete = "Merge and delete";      /* canvas L */
constexpr const char *kMergeGoesOn = "You can leave VHS; the merge goes on."; /* E10 worker's: canvas H's line for the merge's progress */

} // namespace vhs
