# VHS: decisions in force

The owner's rulings and the accepted points that shape VHS, newest last within each section. Where the owner spoke, the
owner's words are quoted exactly; everything else says who decided. The study behind the app is the launcher repo's
`docs/dev/reports/062-vhs-plan.md` ("plan n.n" below is a section of it; D1-D38 are its decisions). "Brief n" is a
section of the P1 build brief of 2026-11-15. The settings and the files the app keeps are in
[`SETTINGS.md`](SETTINGS.md).

## Network camera (0.9.0, report 066, 2026-12-16; published 2026-12-17)

The study is the launcher repo's `docs/dev/reports/066-vhs-network-camera.md` ("plan 066 n.n" below). Its decisions **N1 to N22**
(plan 066 section 12.2: the firmware repository `vhs-netcam` and its licence, ESP-IDF through PlatformIO, the `/av` protocol, the picture
defaults, the sound format, the 10 s hold while recording, the USB serial set-up and BOOT pairing, plain viewers with `?t=`, the
connection modes and the second-adapter step, one client at a time, the LED, the release numbers VHS 0.9.0 and firmware 0.1.0, and the
order of the work) are listed there with the plan's recommendation for each; this file does not repeat them. Owner rulings recorded
here are the ones given in the briefs; where a point below is the worker's own, it says so.

### Owner rulings of 2026-12-15 and 2026-12-16 (his words in quotes)

| Id | Point | Owner's ruling | What stands |
|---|---|---|---|
| 066 D1-D5 | The mockups of the network camera's screens (plan 066 12.1, screens 1 to 9) and the five design questions of plan 066 8.2 | Mockups approved with all five recommendations: "go with your recommendations" | **D1:** the network camera has a page of its own (from the chevron of its row), not rows under Camera controls. **D2:** "Add network camera" is the last row of the Camera pick list. **D3:** the Wi-Fi bars glyph marks a network camera (chip and pick list); Scenes rows show no camera. **D4:** the capture page shows only the weak-signal toast ("Weak Wi-Fi: <name> is dropping frames."); signal and frame rate are on the camera's page. **D5:** while recording and the camera is away, the REC tag turns amber and reads "Waiting for <name>", no beep, and the scene ends after 10 s |
| D-45 | The row-marker rule: the network rows of the Camera pick list carry both a radio ring and a chevron (a tap on the row selects the camera, the chevron opens its page) | "Accept the exception" | Network pick-list rows keep the radio and the chevron; USB rows have the radio only |
| D-55 | Camera names in Chinese, Japanese or Korean draw boxes: VHS has no CJK fallback font (scene `netcam-cjk` checks the layout only) | "Waive for 0.9.0" | Waived for 0.9.0; a fix later for all of VHS, not only the network screens |
| D-47 | The red "Forget this camera" label on the network camera's page | "Accept the red" | The label stays red; Forget asks first ("Forget <name>?", Cancel / Forget) |

D-45, D-47 and D-55 are the design QA's finding numbers (the launcher's app-design checklist), as in the earlier design-QA rulings of
this file. D1 to D5 here are plan 066's design questions, not the D1-D38 of plan 062.

### Owner ruling of 2026-12-17

| Point | Owner's ruling | What stands |
|---|---|---|
| The camera chip with one camera (0.1.2 showed it with two or more cameras only) | "chip always shown for a lone network camera" | A network camera in use that is the only camera keeps the chip (Wi-Fi bars and name) on the live view, as with several cameras; a tap opens the Camera pick list (the saved camera, "Add network camera" last). With two or more cameras the chip and C still go to the next camera. A lone USB camera has no chip (unchanged). `net_view.hpp` `camera_chip()`; scenes `netcam-chip-lone*` |

The worker's choice with it: the pick list opened from the chip goes back to the live view (Esc, or a row chosen), as "Pair again" on the capture page does; opened from Settings > Camera it goes back to Settings as before. C with a lone network camera does nothing, as with any single camera.

### The worker's choices (V8; not owner rulings)

- **The pairing page's title is the fixed word "Pairing"**: short, never cut at any size; the page's own text names the camera ("Hold
  the BOOT button on <name> for 3 seconds.").
- Two facts on one line are joined with " - " (the mockups' middle dot is not in the toolkit's built-in Montserrat).
- The Format page's rate note is "About N fps over Wi-Fi": the size's `fps_max` from `/info`, capped by `fps_cap`, times 0.92, rounded
  down (`net_rate_note`).

## Network camera after the routerless board test (0.9.1, 2026-12-17; published 2026-12-18)

The routerless board test of 2026-12-17 (the camera on its own network, the deck's second Wi-Fi adapter joined to it) found a wrong
toast and a display that spoke of Wi-Fi where there is none. The camera network's display was decided by the orchestrator on the
owner's side; the rest are the worker's choices, marked so.

| Point | Decided by | What stands |
|---|---|---|
| The fallback toast after a pick (the board test's e10: "<name> is not reachable: using C270 HD WEBCAM." over the network camera's live picture) | Worker (a fault) | A camera switch's outcome is only a streaming session newer than the one running when it was asked (`CaptureStatus::gen`, kept by `select_camera` as `switch_gen_`). Before, the old camera's status, still readable until the reopen and with its fallback flag from the start, ended the pending switch at once and, the pick having cleared the announced fallback, made the toast again. Remembering the camera and adopting its sizes wait for the new session too. Unit test `netfind` `pick_after_fallback` (it fails without the fix) |
| How VHS knows the camera network | Worker (the brief preferred an explicit field) | The firmware's own field: `/info` `active_mode` "ap" (else `mode`; `net_on_camera_network()`), the one the pick list's "Camera network" already used. Not an rssi of 0 (the firmware's "no station signal", but also any unknown) nor the address 10.44.0.1 (`ap address` changes it). Without the stream's `/info`, the pick list's state |
| The camera network's display | Orchestrator, owner side (2026-12-17) | The chip shows the name only, no bars; never the Weak Wi-Fi toast, and the journal says "frames skipped (N): camera network" without dBm; Sound input's trail "16 kHz - link" (rulings the same day: "16 kHz - camera network" was cut with dots at 480x480, the portrait sizes and 320x480, "16 kHz - direct" still at 320x480; "link" fits every size class); the Format rows "About N fps over the camera network" ("over Wi-Fi" otherwise); the Camera page's row keeps "Camera network" |
| The Format page's note under the list on the camera network | Orchestrator, owner side (2026-12-17) | "Rates are measured with this camera and depend on the camera network." (the Wi-Fi sentence otherwise; `net_format_footer()`) |
| The network camera's sound queue on overflow (`NetAudioQueue::push` read the dropped chunk's track after `pop_front`) | Worker (a fault found by AddressSanitizer in the new `netfind` tests); kept by the orchestrator's ruling | The dropped chunk's length and track are copied before it goes; the behaviour is unchanged |
| The guide's routerless troubleshooting | Orchestrator | A camera restart can leave the deck "connected" without traffic for minutes: `nmcli con up vhs-cam`, or the stick out and in; a camera in a warm room reaches 65 C and halves its rate by design (the thermal guard) |

## Edit and Merge: the design-QA points left as the worker's choices (owner ruling of 2026-12-16)

Five points of the 0.8.0 Edit and Merge design QA (2026-12) were still labelled "worker choices" in the sections "Edit: the page and its
dialogs" and "Merge: the merge mode and its dialogs" below. The owner ruled on them on 2026-12-16: **"Accept 3, 4 and 5, keep the rest"**.

- **Accepted (points 3, 4 and 5):**
  - the dialog scrim dims the header too;
  - the Edit page's step arrows are the toolkit's chevrons (LV_SYMBOL_LEFT / RIGHT), not the canvas's triangles;
  - the layout deviations from the canvas at 800x480 (Save in the Start / Split / End row, the narrower picture) and at 480x320
    (five buttons in the action row, with Pieces (n)).
- **Kept as built (the rest):**
  - merge mode's pick rows with the numbered badge (a blue number, or an empty ring when dimmed) as the row's affordance;
  - Up / Down seek ten seconds back and on, on the Edit page.

Nothing in the build changes with this ruling; the points are owner decisions now.

## Release 0.8.0 (2026-12-14)

The owner's go for the release came on 2026-12-14 through the Controller. 0.8.0 bundles three parts: **Edit and Merge** (E1 to E10,
the sections below), **Screen off during the run** and **the remembered capture mode** (the 0.7.0~draft.1 work, "Screen off during the run
(0.7.0)" and "Remembered capture mode" below). There is no separate 0.7.0 package. Points settled at the release (the release worker's,
not owner rulings):

- The user-facing docs (README, user guide, SETTINGS) say 0.8.0 for the two 0.7.0 parts; the section titles of this file and of
  DEVELOPMENT.md keep the draft versions they were written under.
- The Store description is the 0.6.0 one: it is at the 500-character limit (summary and description) and does not name Edit and Merge.
- The cross build maps the build paths out itself (`build.sh`): the 0.8.0~draft.1 binary held six `thorvg/rapidjson` header paths of the
  launcher tree under the home folder, because that build was run without the caller's `-ffile-prefix-map` flags.
- Board status: the remembered mode (B113) passed; Screen off passed on seveninch except the race fixed after it (PC-tested); Edit and
  Merge (B122 to B131) passed on seveninch, 2026-12-14, with the 0.8.0~draft.1 package (the clap sync, the 1080p merge refusal and a disk
  full during a save not tested). The 0.8.0 packages themselves are not board-tested.

## Merge: the merge mode and its dialogs (0.8.0, E10, 2026-12-14)

The design is the owner's canvas of 2026-12-13 (boards J to M). **The E10 worker's choices of 2026-12-14, not owner rulings** (for the
owner's review):

- **The 7 mm rule over the canvas:** canvas J's Cancel and Merge are 52 px high at 800x480, under its 64 px TARGET: they are TARGET high
  (64 px at 800x480, 79 at 640x480). Rows are TARGET high at least (65 px at 800x480, canvas 66).
- **The strip in two rows** where its line does not fit beside the buttons (640x480, 480x480, 320x480 and the tall portraits): the line
  "2 scenes - 1:57 - 62 MB" on top, Cancel and Merge under it, half the width each. Canvas J draws one row at 800x480 only.
- **The reason line is grey,** as the build brief asks ("a readable grey line"), not canvas J's amber (#f0b84a): the dimmed row's name is
  #666, its line the meta's grey (#9a9a9a). Canvas J's wording is kept: "Not available: different size: 1920x1080" (the reason's first
  word in lower case); the toast of a tap on a dimmed row keeps the capital ("Different size: 1920x1080."). A row whose facts are still
  read says "Not checked yet" alone.
- **Two lines for the grey line** where a long reason ("Not available: different format: H.264 1080p") does not fit one (320x480); rows
  grow to hold them.
- **No thumbnails, no date, no chevron in merge mode** (canvas J): the badge (a blue number, or an empty ring #777 / #444 when dimmed) is
  the row's affordance. The "locked" mark of the Scenes rows is not shown either (canvas J has none); the box says how many locked scenes
  stay.
- **One tap picks or drops** (owner ruling O10 via report 065 4.1; not the list's tap-to-select rule). The focus band and blue ring follow
  the finger; keys: Up / Down, Enter or Space pick, Tab / Shift+Tab list -> Cancel -> Merge, Left / Right between the buttons, M Merge, Esc
  Cancel.
- **The filter:** merge mode shows Movies (the chips and the pinned "Convert queue" row are not shown); the list's own filter comes back
  when merge mode ends, with the new scene selected after a merge, else the scene merge mode came from.
- **The box (canvas K):** its title "Merge 2 scenes" and the canvas's lines. Mine: "The 3 scenes stay. (default)" for three and more;
  "Asks once more. 1 locked scene stays." when some chosen scenes are locked; when every one is locked Delete originals is dimmed (D-81)
  with "The scenes are locked: they always stay." (also the toast of a tap on it). The disk-short line and the parts note are E7's.
- **The confirmation (canvas L):** "Delete the 2 original scenes?", "They are deleted only after the new scene is written and checked.
  A locked scene stays." (the second sentence shows even when no scene is locked, as on the canvas), Cancel focused, "Merge and delete".
- **The progress:** E9's dialog, titled "Merging"; its line reads "You can leave VHS; the merge goes on." (mine, after canvas H).
- **The options sheet (canvas M):** the movie form has eight rows: Play, Edit (T), Merge (M), then E8's order Rename, Lock, Convert, Copy,
  Delete (canvas M orders Convert, Lock, Rename, Copy to USB; E8 kept the existing order and so does E10). Where the eight rows do not fit
  (640x480, 480x320, 320x480, 480x480) the rows' box scrolls, the note stays; Up / Down scroll with the highlight.
- **Contrast:** white words on #4C8DFF (Merge) as in E8 / E9: an open question for the owner.

## Edit: the page and its dialogs (0.8.0, E8 and E9, 2026-12-13)

The design is the owner's canvas of 2026-12-13 (boards A to I). **The E8 / E9 worker's choices of 2026-12-13, not owner rulings** (for the
owner's review):

- **800x480 (canvas A):** at TARGET (64 px) the column cannot hold canvas A's rows and the list. Save joins the Start | Split | End row, as
  on canvas C, so the PIECES list keeps two rows. The picture narrows (368 px wide at 800x480; the canvas has 480) until the MJPEG step
  words fit the column; an H.264 scene's page has the same picture, and its step words are the short ones that fit ("-key", "+key").
- **640x480 (canvas B):** canvas B's column of five 44 px buttons cannot hold buttons TARGET high (79 px). The page is in rows instead:
  - the picture at the left, the time and the note beside it;
  - the bar;
  - the row of five steps (back a second, back a frame, Play, on a frame, on a second);
  - the action row with Pieces (n).
- **480x320 (canvas C):** the action row has five buttons, with Pieces (n) (canvas C has four). The H.264 note has no line here, nor in the
  small squares: it is a toast when the page opens.
- **The Square class (no canvas):** the picture across the page, a chip with the name, one row of five steps and one action row with
  Pieces (n). There is no inline list (plan 3.3 had one at 720x720). The type is 14 px at least, not CAPTION, as on the Capture and
  Playback pages' Square forms (D-53).
- **Words that are mine:**
  - "Pieces" without the count where "Pieces (9)" does not fit.
  - The short H.264 step words ("-key", "key", "-k").
  - The chip "Edit: <title>" (canvas A; canvas B's format chip is not shown).
  - "The original is replaced by the edited scene." (Replace with one piece).
  - The leave text "The marks are lost. N pieces were not saved." (canvas I's words with the count).
  - The canvas's dialog words are used over E7's proposals: "Replace the original?", "This cannot be undone. The original is deleted
    only after the new files are written and checked.", "You can leave VHS; the save goes on.".
- **The step arrows:** the canvas draws the triangles U+25C0 / U+25B6. The toolkit's built-in Montserrat has neither (they render as
  boxes), so the steps use the nearest glyphs it has: LVGL's chevrons (LV_SYMBOL_LEFT / RIGHT).
- **Focus:** Play carries a static blue ring, as the canvas draws it. The page's buttons are not in the keyboard group: Enter is Split
  (plan 3.2) and must not also press a button. The save box has no ring on its buttons: the chosen row has the ring, and Enter saves
  (canvas F).
- **The options sheet:** the movie form has seven rows (Play, Edit, Rename, Lock, Convert, Copy, Delete; canvas M's order), so it is taller
  than the photo form, which is unchanged. Every existing movie-sheet screenshot changes.
- **The 7 mm rule over the canvas's 44 px:** every button is TARGET high at least (64 px at 800x480, 79 at 640x480), so the forms above
  differ from the canvas where its 44 px rows do not fit.
- **Contrast:** white words on #4C8DFF (Save, Close, the dialogs' second button) are about 3.2:1. That passes only the large-text rule
  (3:1). The canvas's colours are kept: an open question for the owner.

## Edit and Merge: the Controller's flows (0.8.0, E7, 2026-12-13)

The owner's rulings in force (2026-12-13, final): save as new files by default; Replace original is a choice in the save box plus ONE
confirmation; Merge keeps the originals by default, Delete originals asks once more and locked scenes always stay; the Edit page's marks are
never dragged; H.264 cuts snap to key frames; the sources are MJPEG MKV, H.264 fMP4 and the time-lapse MKV (H.265, AV1 and .mov refused for
now); merges with different sound are refused; no dropping of a middle piece; Esc on the Edit page with marks asks "Leave without saving?";
the save runs in a modal progress dialog with Cancel and goes on while VHS is hidden; Edit and Merge are refused during a recording or a
time-lapse, for scenes in the convert queue (the existing toast) and while another edit, merge or copy runs.

**The E7 worker's choices of 2026-12-13, not owner rulings** (for the Controller's and the owner's review):

- The Edit page is the Playback page's movie (`playback_open`: picture, clock and sound as for playback) plus an `EditModel`; it opens
  paused on the first frame (from the Playback page with T: at the frame shown). Leaving Edit closes the movie, except when it was opened
  from the Playback page: then the movie stays open and paused (E8 decides where the page goes). After a save the movie is closed and the
  Scenes list selects the result (`ScenesView::select`, `select_seq`).
- H.264: the model is given the key frames really read (the movie's index plus every key frame a step showed) and rebuilt with the same
  marks when that list grows, and a mark on any other frame (after playback) first steps to the key frame at or before it and is set
  there. So a mark is always a real key frame; the 1 s grid is never used for a mark. Frame steps are key-frame steps, the bar's tap is
  `AtKey`, Tab goes to the mark's own frame.
- The leave question counts any mark (a Start on the first frame too), not only a change.
- Esc on the Edit page: a save box or the confirmation goes back one step; the open leave question closes (staying); during the progress
  Esc presses Cancel (Copy's rule).
- One save at a time for both flows (`SaveView`). A failed or cancelled save goes back to the Edit page with its marks (or to merge
  mode); a cancel says nothing (as Copy); a full disk gives the red toast.
- While hidden nothing is shown: the save and its commit go on, and the done toast and the rescan come at the next `step()` when VHS is
  shown again (report 065 2.7: "showing VHS again shows the dialog or the done toast"); the launcher's own toast is not used. The close
  (the destructor) cancels a save still writing (its temporaries go) and lets a commit already handed to the scenes worker finish.
- Merge: the first scene's own refusals use the Edit words ("That scene is damaged.", the convert queue's) and "This scene cannot be
  merged." for another format. A tap on a dimmed row repeats its reason without "Not available: ". Merge with one scene says "Merging
  needs two scenes.". The box's name is the number the merge would get now (the counter is not written until the save starts).
- A one-frame scene whose rate the probe cannot read stays "Not checked yet" unless the row already has a rate (accepted by the owner).
- Known limit: a merge over 4 GiB with Split long scenes Off into a FAT folder is not refused; `FileOps` cannot tell the folder's file
  system (no `statfs`), so the write fails at 4 GiB with the cut engine's words and nothing is kept.
- Words added (proposed, `edit/texts.hpp`): "Stop the recording to edit or merge.", "Stop the time-lapse to edit or merge.", "Another
  save or copy is running.", "This scene cannot be merged.", "Replace the original scene?" with "It is deleted only after the new scene is
  written and checked.", "They are deleted only after the new scene is written and checked." (report 065 4.1), the summary "Replaces the
  original: 3 scenes, 2:29, about 820 MB", "Saved 3 new scenes.", "The original scene was replaced." / "... replaced by 3 scenes.",
  "Checking 2 of 3", "Merging 2 of 3". The mockups of E8-E10 may change any of them.
- `VHS_FAKE_EDIT_KBPS` (the fake camera only) and `ControllerConfig::edit_kbps` slow the save through the engines' write hook (report
  065 6.2).

## Edit: the decoder's exact steps (0.8.0, E6, 2026-12-13)

The owner's rulings in force (2026-12-13, final): marks are never dragged; frame and second steps and a tap on the seek bar position the
picture; MJPEG cuts are frame-exact; H.264 marks snap to key frames and the picture shows the key frame the mark will really use; the
sources are MJPEG MKV, H.264 fMP4 and the time-lapse MKV.

**The E6 worker's choices of 2026-12-13, not owner rulings** (for the Controller's and the owner's review):

- A step is one request to the movie thread (`Movie::step`), done in order; up to 32 wait, older ones go. Each shows one picture and then
  the thread decodes nothing ahead until playback runs again or a seek comes (a seek drops the steps not done yet). Without steps playback
  is unchanged; the file's first video packet is now read at open and put back, so playback reads the same packets.
- Second steps: MJPEG the frame at or before the target, but at least one frame (a gap longer than a second moves one frame); H.264 the key
  frame at or after the target (on) or at or before it (back), as report 065 3.1 says. Past the end the last key frame / frame, before the
  start the first; when that is the frame on show the step stays (a no-op).
- The seek bar's tap offers both: `At` (the frame at or before the position, any codec) and `AtKey` (the key frame at or before it: H.264's
  mark). Which one the Edit page uses for an H.264 tap is E8's (the mockups').
- A step that cannot move (the first or last frame, no key frame that way) is `Stayed`: the picture stays, the status says first / last.
  The UI may dim the buttons or say nothing; no words were added.
- The frame's number in the file is reported when the decoder read on from the file's first packet to it, else -1 (no counting scan).
  The pts is always exact.
- A damaged MJPEG frame is passed over in the step's direction (a position or a step back: the frame before; a step on: the next one);
  32 damaged in a row end the step as `Failed`, so a damaged file never hangs the page.
- The key frames are learned from the packets the decoder reads (no scan of the file), at most 65536 of them; E7 decides whether to give
  them to EditModel or to keep the mark at the shown key frame's pts (EditModel's 1 s grid is right only for files with exact 1 s GOPs).

## Edit and Merge: the commit and its recovery (0.8.0, E5, 2026-12-13)

The owner's rulings in force (2026-12-13, final): an edit is saved as new files by default; Replace original is a choice in the save box with one
confirmation (the UI comes later); Merge keeps the originals by default or deletes them; a locked scene is never deleted and Replace is refused for a
locked original; no "drop a middle piece".

**The E5 worker's choices of 2026-12-13, not owner rulings** (for the Controller's and the owner's review):

- Replace with several pieces: piece 1 takes the original's name by a rename over it (atomic: no moment without a file), pieces 2 .. take the next
  free `-cutN` names (so `-cut1`, `-cut2` ...); the original is never deleted separately. This follows the brief of 2026-12-13; report 065 5.1 had
  `-cut1..N` with the original deleted.
- A name taken between the engine and the commit gets the next free `-cutN`; a merge whose name (or one part's) is taken gets a new number from the
  counter for every part.
- The sources' size and mtime are checked again before the record in every mode (report 065 2.6 step 2), not only for Replace and Delete: a changed
  or missing source refuses the save with "The scene changed while it was being saved." and nothing is kept.
- An unreadable lock file counts as "every source locked": Replace is refused, Delete originals deletes none.
- A failure after the record is complete is tried once more at once; if it fails again the results stay safe and the record is finished at the next
  start (proposed words "The edit will be finished at the next start."). A new commit first finishes a record left this way, never overwrites it.
- A read-only folder before the record: proposed words "The folder cannot be written: nothing was saved."
- Thumbnails and MetaCache entries are dropped best effort (they are keyed by size and mtime); the result's thumbnail is made from its first frame
  by the normal scan. A recording's journal is left as it is on Replace (its "repaired" mark stays on the name); a time-lapse's gets the new count.
- The recovery leaves a record or a temporary whose mtime is at or after the run's start (an edit of this run); an unreadable record deletes
  nothing and renames the temporaries not newer than it to the names they stand for.
- The commit loads, edits and saves the MetaCache and deletes thumbnails, so it must run on the scenes worker (one thread for every cache
  read-modify-write, as the recovery at start already does); E7 posts run_commit there once the engine returns, the engines keep their own thread.

## Merge: the join engine (0.8.0, E4, 2026-12-13)

The owner's rulings in force (D35; 2026-12-13, final): Merge joins the scenes picked, in the order picked; only scenes of the same codec, size,
frame rate and sound join, and a different sound is refused with the reason (no silent fill for a scene without sound); the originals are kept
or deleted (E5), a locked scene always stays; a result over 4 GiB is split in `_pN` parts like the recordings (plan O11).

**The E4 worker's choices of 2026-12-13, not owner rulings** (for the Controller's and the owner's review):

- The silent fill is measured against the sound played back to back (the part's first sound packet plus 1024 samples a packet), not against
  the timestamps: each join is then off by at most half an AAC frame for a player that plays the packets back to back, and the error does not
  add up over joins (the unit test: +15, +10 and -20 ms at three joins at 16 kHz, 0 ms by the timestamps).
- A scene's sound after its own last frame is dropped (the last scene's is kept), so the next scene's first sound is not lost under it.
- The silent frame is made by FFmpeg's AAC encoder; when its AudioSpecificConfig is not the scenes' own (a foreign AAC file), the merge is
  refused before any write with the proposed words "These scenes cannot be merged." The same words for two video or sound streams and for
  sound other than AAC.
- The join rule runs twice before any write: on the row's facts (a "Not checked yet" there is left to the files) and on the facts read from
  the files, refused with the rule's own words; the sound's AudioSpecificConfig and (H.264) the video's extradata are also compared byte for
  byte.
- A scene is called damaged ("Damaged scene") when it does not open or does not read in its first 2 s or its last 3 s; the middle is read
  only during the copy (a read error there fails the merge and removes everything written).
- A one-frame scene has no frame interval: its fps comes from its packet duration, then the stream's average rate, then the row's fps.
- At a split the part before stays open for 2.5 s more of video, for the sound an MP4 fragment carries after its video.
- Progress counts packet bytes against the sources' sizes (equal at the end); the read-back of each part shows as the phase Checking.
- The join engine has its own copy of the cut engine's reader and read-back (`cut.cpp` was left untouched); a shared helper can come later.
- Not done: the vfat refusal of a merge over 4 GiB with Split Off (report 065 2.5) needs the folder's file system, which VHS does not read yet.

## Edit: the cut engine (0.8.0, E3, 2026-12-13)

The owner's rulings in force (D34; 2026-12-13): MJPEG cuts are frame-exact with no re-encoding; H.264 cuts snap to key frames; the sources are
MJPEG MKV (with or without AAC), H.264 fragmented MP4 and the time-lapse MKV; H.265, AV1 and .mov are refused for now; results are new files by
default; no "drop a middle piece".

**The E3 worker's choices of 2026-12-13, not owner rulings** (for the Controller's and the owner's review):

- The engine snaps H.264 piece starts to the key frame at or before them itself, read from the file, and the piece before ends there, so a cut
  is right even when the model only knew the nominal one-second grid; two pieces that land on one key frame are refused with the model's
  key-frame words. The last piece's end is not snapped (no B-frames).
- A piece from the scene's start keeps the sound before the first frame (the encoder's priming), and the last piece the sound after the last
  frame, as in the source; elsewhere the overlap rule of report 065 2.3.
- The read-back reads the first and last packets and a middle seek, not every packet: the packet count is the writer's own. A full read would add
  about half the copy's time on an SD card.
- An MJPEG frame passes the read-back when its SOF parses (any size), not when it decodes: the engine never decodes MJPEG.
- Proposed words: "A piece holds no frame.", "The scene could not be read.", "The new scene could not be written.", "The new scene did not pass
  its check." (with report 065's "The scene changed while it was being saved." and "Disk almost full: nothing was saved.").
- Progress counts the copy only; the read-back of each piece shows as the phase Checking with no bytes of its own.

## Screen off during the run (0.7.0, 2026-12-13)

**The owner's decisions of 2026-12-13** (report 064, `docs/dev/reports/064-screen-off-request.md` in the launcher repo): the screen goes off only while a
time-lapse is running in front, only at intervals of 30 s or more, after 10 s without a touch or a key; shorter intervals never switch it off. The set-up page
has one switch row, "Screen off during the run", Off first, one tap flips it; it is stored in `settings.json` as `timelapse_screen_off`, written only when On (old
files stay as they are). The row is hidden where board.state's `requests=` does not offer `screen`; under 30 s it is shown dimmed (D-81) with its grey line
saying it works from 30 s intervals. No launcher changes (the T1 / T2 hardening of the report declined).

**The Controller's (orchestrator's) design choices of 2026-12-13, not owner rulings**; the owner has not reviewed them yet:

- A black cover on top while the screen is off (the display's top layer). The first touch wakes the screen and the cover stays until the finger lifts (the
  waking touch presses nothing).
- Any key wakes the screen and does nothing else, except the volume, mute and media keys: they go on as always (the launcher acts on them) and wake it too. The
  brightness keys wake it (and do nothing else).
- While off, VHS draws nothing and the preview is not decoded (the camera and the shots go on).
- The screen comes back at once (`screen on`) when the run ends for any reason (Stop and save, Space, R, the stop, the disk nearly full, the camera lost, Esc,
  hidden, quit; a crash is the launcher's own rule), when a dialog or a notice must show, and when VHS is not in front.
- No wake for the shots.
- While armed, the running page says so in the existing caption style: "Screen off in N s. A touch or a key wakes it." in place of the note's last sentence (the
  Square class's status line: "Screen off in N s").

**Resolved during the build (the worker; for the Controller's and the owner's review, none of these is an owner ruling):**

- No info line on the row when it is live. On the dimmed row only the label and the switch are dimmed; the grey line "Works from 30 s intervals."
  stays readable (the Controller's polish round, 2026-12-13).
- A toast or a dialog counts as "not in front": the screen is lit while it shows and the 10 s start again after it.
- A refused request (`err busy`, an older launcher, no answer within 1.5 s) shows "Screen off is not available." once; the screen stays on for the rest of that
  run, the next run tries again.
- A finger held on the screen never lets it go off; the count starts at the release.
- A key's release, when the key was pressed before the screen went off, goes on (the keypad must see it) and does not wake.

**Fixed after the board test (seveninch, 2026-12-13; the Controller's instructions, not owner rulings):** a key or a touch within about 100 ms
of `screen off` left the screen dark (journal: `on asked`, `off: ok`, `on: refused`; the cover was already down). Now:

- The request worker is strictly serial and keeps the wished state: a wish that comes while a call is on its way is sent right after that
  call's reply (on after off, and off after on); only the newest wish counts.
- A refused (or unanswered) `on` is tried again after 100, 200, 400 and 800 ms, within about 2 s, until a newer wish comes.
- The black cover stays up until `on` is confirmed (the model's Waking state; input only wakes meanwhile). If the tries all fail, or no
  answer comes within 4 s, the cover goes anyway and the page shows (the backlight may stay off; logged), and the next touch or key sends
  `on` again (it acts as usual). The launcher's own cause of the refusal was not found in its source at the pinned version
  (ScreenGate answers `err busy` only to another pid); the fix does not depend on it.

## Remembered capture mode (0.7.0~draft.1, drafted as 0.6.1~draft.1, 2026-12-13)

The Controller's (orchestrator's) decisions of 2026-12-13, **not owner rulings**; the owner has not reviewed them yet.

- VHS reopens in the capture mode last used (Photo, Video, Time-lapse). It is stored silently when the user changes it (Tab, the mode
  button; the Square class's three buttons step through the modes and write once at the end) and restored at start. No Settings row.
- Where: `settings.json`, key `capture_mode` (`video` | `timelapse`, absent for Photo, written only when it differs from Photo, as the 0.6.0
  keys). Not `cameras.json`: that file holds per-camera controls, the mode belongs to the app. A file of 0.6.0 (no key) and an unknown or
  badly typed value read as Photo; other keys stay as they are.
- Restoring Time-lapse only selects the mode (its stream, the ready line); a run starts only by Space or the shutter.
- The saved mode is checked at the first camera answer: no camera (or a camera that fails to open), or a camera that cannot record in the mode
  (YUYV only: no MJPEG Video size or time-lapse stream), falls back to Photo with no toast and no error. Busy or no access waits for the next
  answer. A change by the user before the camera answers ends the check.
- The fallback is in memory only: the file keeps the stored mode (as a stored `format` the board does not offer is kept), so a start without
  the camera does not lose it; the user's next change is stored as usual. So the file holds the mode at quit except after such a fallback.
- A time-lapse run and its saving never change the stored mode: the mode cannot change while either lasts (the toggle is refused, as in
  0.6.0), so Time-lapse is stored before the run and is what the file holds at quit.
- The scenes' `VHS_SET capture_mode=timelapse` starts the fake camera in that mode (read-only store, never written).
- Board test B113 passed on seveninch, 2026-12-13, with the 0.6.1~draft.1 package: Photo, Video and Time-lapse restored after quit and reopen,
  nothing started, `capture_mode` removed on Photo. The mode button was used (Tab not tested); the no-camera fallback could not be tested on
  the board and is covered by the unit tests.

## P3c: the other camera controls (0.6.0, 2026-12-13)

### Owner decisions (final, from the brief of 2026-12-13; canvas "VHS 0.6.0: time-lapse and camera controls", boards I and J)

Settings > Camera controls shows every control the camera reports (QUERYCTRL; disabled, read-only and button controls skipped; menu, integer and boolean
handled) beyond Exposure, White balance, Zoom and Power line: Focus (its automatic switch and its value), Brightness, Contrast, Saturation, Sharpness, Gain,
Backlight compensation, and any other integer, boolean or menu control of the user and camera classes, by a plain name (the V4L2 ids mapped to short words; an
unknown one by the driver's name trimmed), with a cap on the rows. A control is shown only when the camera has it; a dependent value follows the camera's
INACTIVE flag (greyed while its automatic switch is on). A number opens a stepper page (minus, the value, plus; the range with the camera default; Left / Right
a step; Auto where the camera has the switch; a reset of that control); a menu a list page (a tap sets it and goes back, as Power line); a boolean toggles.
Saved per camera and written at every open like the four; old `cameras.json` files keep working; only changed values are saved. The list scrolls. The four
rows and their behaviour stay as they were (the time-lapse lock uses exposure and white balance).

### Resolved during the build (P3c worker; for the owner's review, none of these is an owner ruling)

| Point | Resolution |
|---|---|
| The order | Board I: Exposure, White balance, Zoom, the others, Power line last, then Reset (a camera without other controls: as 0.4.0). The others: Focus, Brightness, Contrast, Saturation, Sharpness, Gain, Backlight compensation, then Hue, gamma, the colour balances, Colour effect, Mirror, Upside down, pan, tilt, iris and the rest of the known ones, then a driver's own by id. |
| The cap | 24 rows with the four (so 20 others at most on a camera with all four). The known ones rank first, so a cap leaves out a driver's own last ones; the log says how many were left out. A saved change of a left-out control is still written and goes with Reset. |
| The stepper page | The 0.4.0 edit page (as Zoom), not board J's single minus / value / plus row: the value above two buttons labelled with the step ("-5", "+5"), the bar, the button **Default** (not "Reset": the 0.4.0 page's word for one control; Reset is the list's word for all). Auto is the 0.4.0 Auto switch row, shown when the camera has the automatic switch of that value (focus, gain, hue, brightness). The range line reads "0 to 255, camera default 128" and takes its own line under the name at every size. |
| The step | The smallest of 1, 2, 5 x 10^k that gives at most 64 steps over the range, on the camera's grid (Brightness 0..255: 5; Hue -180..180: 10; a 0..1 control: 1); Up / Down move five steps (the edit page's big step). |
| Booleans | A switch row in the list, flipped by one tap or Enter (as the Microphone page's switches); no page of its own. Its state is the switch knob (no value text). |
| An automatic switch | The switch whose value is present is that value's Auto (Focus's Auto is the continuous autofocus), not a row; alone (a camera with autofocus and no focus value) it is a switch row ("Autofocus"). |
| Greyed | Focus while its Auto is on: the row opens (the page has the Auto switch), the number and the buttons are greyed. A value the camera marks inactive with no switch VHS knows: the row is dimmed and does nothing. Gain while an Exposure stop is on: dimmed (the stops set the gain themselves); the user's gain is the one Auto gives back. |
| Names | Plain words: Focus, Autofocus, Brightness, Auto brightness, Contrast, Saturation, Sharpness, Gain, Auto gain, Backlight (backlight compensation; was "Backlight compensation" until fix round 1), Hue, Auto hue, Gamma, Red balance, Blue balance, Colour effect, Colour gain, Mirror, Upside down, Pan, Tilt, Iris, Privacy, Dynamic range (wide_dynamic_range), Stabilisation, Lighting (white_balance_preset), Sensitivity, Auto sensitivity, Light metering, Scene mode, Focus range. Values: the number, "Auto", "On" / "Off", the camera's menu entry (its own words). |
| Left out | Controls VHS handles itself or that make no sense on the page: the white balance pair, power line, zoom, the exposure controls, the relative and speed controls, the 3A locks, focus start / stop / status, the orientation; and anything disabled, read-only, write-only, a button, a string, with no range or with one menu entry. |
| `cameras.json` | An entry's `"extra"` object: v4l2-ctl's name of the control (`brightness`), or `cid_` and 8 hex digits; unknown keys and bad values inside it are kept. |
| The menu page | The Power line pick list as it is: the header keeps "Controls" and the page does not name the control (as Power line). |

## P3b: time-lapse (0.6.0, 2026-12-13)

### Owner decisions (final, from the brief of 2026-12-13; canvas "VHS 0.6.0: time-lapse and camera controls", boards A to H)

D22 is built as the owner decided it: **Time-lapse is a third capture mode** beside Photo and Video (Tab cycles, the mode button shows its name, Space or
the shutter starts). Set up (the button, S, the Settings row) opens the set-up page: Interval 1, 2, 5, 10, 30 s, 1, 5, 10, 30 min (5 s); Stop after By
hand (default), 10 min, 30 min, 1 h, 2 h, 100, 500, 1000 frames; Lock exposure and colour (locked after the first frame; Off); Keep the single pictures (Off);
radio lists as on the Format and Sound input pages. One camera JPEG every interval into a series folder, nothing decoded or encoded (a YUYV-only camera:
"needs MJPEG"). Under 30 s the camera streams; from 30 s it stops streaming between shots and wakes 1.5 s early (the picture dimmed, "Camera asleep / Wakes
1.5 s before the shot"). Every end (by hand, the stop, an unplug, VHS hidden or closed) makes an MJPEG MKV at 30 fps by copying the JPEGs, tagged TIME-LAPSE
with its frames in Scenes, then "Time-lapse saved" OK / Play; the pictures go once the movie is checked unless Keep is On. A kill's leftovers are finished at
the next start. "Shot now" adds a picture (it counts as a frame). Foreground only. A run with a stop is refused when the free space is under its estimate (plus a
margin) with a notice that says what to do; by hand a warning under 100 MB. The 4 GiB split (D32) holds. The screen stays on (the launcher's L2 is not part); 0.7.0 adds Screen off during the run, a
switch (see "Screen off during the run (0.7.0)" above).

### Resolved during the build (P3b worker; for the owner's review, none of these is an owner ruling)

| Point | Resolution |
|---|---|
| The estimate's margin | A run with a stop needs **twice** its pictures above the disk floor (500 MB): the pictures and the movie copied from them exist together until the pictures are deleted. By hand: refused under the floor (as REC), warned under 100 MB above it. During a run VHS stops (red notice) when free space falls under the floor plus the pictures written. |
| Board A's "8 GB free is about 22 hours" | Not reproducible from 100 KB a frame at 5 s (720 frames an hour, 72 MB an hour: 8 GB is days). The line is computed honestly (the frames that fit above the floor, twice each): "8.0 GB free is about 2 days". |
| The frame size | 100 KB a frame until a run has been made; after that the last movie's own average (bytes / frames) for the rest of the session. Replaced at the release (below): 160 KB at 1280x960 in proportion to the pixels, then the last run's own rate. |
| Board G's line | The Scenes meta keeps the app's separators and duration form: "TIME-LAPSE - 240 frames - 00:08 - 24 MB - MJPEG 1080p". |
| Wording the boards do not give | The ready line with a stop ("Every 5 s for 10 min: 120 frames, a movie of 4 s, about 12 MB."), the set-up note per day for 5 min and more ("288 frames a day..."), "Saving" / "The movie is being made from the pictures.", the notices (`kNoticeTl*` in `notice_queue.hpp`), the Square class's status line. |
| Lock exposure and colour | Done by switching the camera's automatic exposure to Manual and automatic white balance off after the first picture (the camera keeps the values it had); a UVC camera may jump to a stale value: board test. Back on at the end of the run. |
| The Square class | No board draws it. Its row keeps the owner's 720x720 canvas sizes: the two stacked mode buttons became Photo \| Video side by side over Time-lapse, and in Time-lapse mode the Settings button splits into Set up \| Settings (the portrait rows split their Settings row the same way). The column gets a fourth button: the shutter gives way first (to TARGET), then the gaps, then the buttons. |
| The mode button (unchanged in fix round 1) | Shows "Time-lapse" in Time-lapse mode; in Photo and Video mode it keeps "Photo \| Video" (65 scenes expect it; "shows its name" read as the new mode's name). |
| R in Time-lapse mode | R stops a running time-lapse; with none running it records a video, as in Photo mode. |
| The Settings row | One row "Time-lapse" (value "Every 5 s"), the last one, as each version's rows came; it opens the set-up page. |
| Leftovers | A series left open by a kill or a power cut is finished automatically at the next start (the recordings' repair pattern) with the notice "The last time-lapse was saved from its pictures."; no question. A failed movie keeps the pictures and marks the journal damaged (not tried again). |
| Esc during a run | Superseded by the owner's decision of 2026-12-13 below (Esc asks first). |
| 640x480 at the deck's density (11.3 px/mm) | In Time-lapse mode the column holds the shutter and four buttons: 5 x 79 px does not fit its 375 px, so the four buttons are 69 px high (6.1 mm; the shutter keeps 79). Under the owner's rule R-4 the scenes `timelapse-*` (main sizes) carry `allow-small` and report them as WARN lines. Accepted by the owner on 2026-12-13 (below). |

### Fix round 1 (2026-12-13): owner decisions after the design QA

The Controller's recommendations, confirmed by the owner ("go with your recommendations", 2026-12-13):

| # | Point | Decision built |
|---|---|---|
| 1 | Esc during a running time-lapse | It asks first: a dialog in the convert-leave form, "Stop the time-lapse and save it?", **Keep going** (focused, the Cancel role) and **Stop and save**. Esc again (or Enter on Keep going, or its tap) closes it and the run goes on; Stop and save ends the run, the movie is made and VHS quits. If the run ends by itself while it shows, the question goes. The launcher's close cannot ask (the toolkit quits the app at once): a close during a run stops and saves, as a hide does (the movie is made on the scenes worker, and the teardown joins the worker after its last job). |
| 2 | 640x480 Time-lapse buttons at 6.1 mm | **Accepted** (owner rule R-4, 2026-12-13): the column cannot hold the shutter and four buttons at 7 mm (5 x 79 px in 375 px), and every control is still reachable (by touch at 69 x 158 px, and by its key: Tab, S, Space, R). The main `timelapse-*` scenes keep `allow-small`; the WARN lines are this case only. |
| 3 | The Camera controls list (24 rows, no scroll cue) | The list shows its scrollbar at rest (LV_SCROLLBAR_MODE_AUTO with the toolkit's list scrollbar, as RSS Reader and Net Toolbox), and so do the time-lapse's set-up page and Interval list. "Backlight compensation" is **Backlight**; the other long names are shortened the same way: white_balance_preset **Lighting**, wide_dynamic_range **Dynamic range** (the Controller's words). In this list a row's value never wraps: an Item row keeps its value whole on the label's line, and a long name (a driver's own) is made smaller by the shared fit, then cut with dots on the name only. The other lists of rows keep the owner's 2026-12-04 rule ("Stack buttons under label": the app's own label stays whole and the value goes under it, the Microphone page's "Input level" / "Not applicable" at 480x480). |
| 4 | Red shutter and red tag of a running time-lapse | Accepted as REC has them (the red stop button, the red "TIME-LAPSE hh:mm:ss" tag). |
| 5 | Lock exposure and colour, Keep the single pictures | One-tap **switches** in the set-up list, as Mirror in the Camera controls list and the Microphone page's switches; no Off / On pick list. Interval and Stop after stay pick lists with chevrons. |
| 6 | The stepper page by keys | A key focus over the step buttons, the number (with its bar), Auto and Default, in that order. Tab / Shift+Tab move it; it starts on the number, not drawn (the first Tab draws the app's 2 px focus ring); on the number Left / Right a step and Up / Down a big step as before; off the number the arrows move the focus and Enter / Space press the focused control; A and D keep working; a tap hides the ring. |
| 7 | Scenes and measurements | `lifecycle-timelapse` (a run in front, hidden: stopped and saved; shown: "Time-lapse saved"; closed during a run: stopped and saved), `timelapse-leave` (the Esc question), `camera-controls-cjk` (a driver's menu control named in Japanese with Japanese entries, and the long names), `camera-controls-focus` (the key focus). The stepper page's small texts are logged against CAPTION at every size (`[vhs] edit page: ...`). |
| 8 | Controls that are dimmed and do nothing (D-81) | Accepted: Gain while the exposure is automatic (or an Exposure stop is on), Scenes and Settings during a run (and a recording), the greyed step buttons at the end of a range or while Auto is on. They take the highlight or the tap and do nothing, as dimmed rows do. |
| 9 | Board A's "22 hours" | The line keeps the computed "about 2 days" form as built. (With the release's estimate the same computation gives "8.0 GB free is about 43 hours" at 1280x720: the form is unchanged, the frame size is.) |

Resolved while building fix round 1 (the worker; for review, not owner rulings): a switch row's own words that do not fit beside the switch even at the
smallest label size wrap onto a second line and the row grows, as a radio row's name does ("Lock exposure and colour" at 320x480 and 480x480), never
cut; the two-button dialogs put their buttons one under the other (Cancel role on top, the box's width each) where the two words do not fit side by side
at their size (320x480: "Keep going" / "Stop and save"); the stepper page's key ring is the app's focus ring (2 px, the text colour); during a run the frames chip goes under the
TIME-LAPSE timer where it would pass the picture's right edge (640x480: the timer is longer than REC's), as the Square class already puts it
under the timer near the Sound-on lamp.

### Release 0.6.0 (2026-12-13): after the board test

The board test of the 0.6.0~draft.1 package passed on one Pi 4B (seveninch, 2026-12-13). The owner approved the release with two fixes
(the Controller's brief); both are tested on the PC only:

| Point | Decision built |
|---|---|
| A greyed Gain showed a wrong number | The board showed "Gain 0" (the stored number) while an Exposure stop had set the camera's gain to 255. A greyed number that is not on its own Auto (Gain while an Exposure stop drives it, a value the camera marks inactive) now shows the number the camera holds; the stored one comes back when the row is live again, and it is still what is saved. The capture thread reads the gain back after each exposure write (not for a photo's own shutter), so the list sees the stop's gain. Unit tests in group `p3c`. |
| The space estimate before a first run | It was 100 KB a frame at every size; the board's MJPEG frames were 80 to 157 KB at 1280x720 and 1280x960 (a 10 min run at 5 s made 120 frames in 9 MB, 75 KB a frame, in a dim room). The estimate is now the top of that range, 160 KB a frame at 1280x960, in proportion to the picture's pixels (120 KB at 1280x720, 270 KB at 1920x1080), so a run's space is over-estimated a little, never under. After a run, the run's own rate (bytes a frame per million pixels) at the next run's size. The ready line, the set-up note, the space check and the red toast use it (`tl_frame_estimate`, unit tests in group `p3b`; scenes `timelapse-ready*`, `timelapse-setup*`, `timelapse-disk*`). |
| Not fixed (follow-ups) | The mode (Photo, Video, Time-lapse) is not remembered when VHS starts again: it opens in Photo. A first-tap oddity seen once on the board was not confirmed and is not changed. |

## P3a: the convert queue (0.5.0, 2026-12-05)

### Owner ruling

The design is the owner's canvas **"VHS P3a Convert queue"** (https://claude.ai/artifact/Cmag1ZpwPZvcNhTywcQ2HC, boards 1 to 7; plan 062 sections 5 and 6, D13 and D14). To its 15
questions (each with a recommended answer) the owner said **"Accept all recommendations (Recommended)"** (2026-12-05). The build follows the recommended answers:

| Question | Answer built |
|---|---|
| 1 where the queue lives | a pinned first row "Convert queue" (value "2 jobs", chevron) in Scenes, shown only while a job exists (not on the Photos filter); Settings keeps only two rows |
| 2 what Convert does | the options sheet's Convert (key C) always opens the Convert page with the default target chosen; no instant start |
| 3 default target | Small (H.264) 720p on the Zero 2 W, Pi 3A+ and Pi 4B, Small (H.264) 1080p on the Pi 5 class; one Settings row "Convert to" overrides it; no "ask each time" |
| 4 Replace original | a choice of the Convert page; Keep both is the default on every open and never remembered; Settings cannot make Replace the default |
| 5 the confirmation | asked when Convert is pressed with Replace chosen, Cancel focused, Cassette's wording "Delete the original scene?"; a locked scene has Replace dimmed |
| 6 leaving VHS | (draft.2: Esc at the top page with a conversion going asks first, see "Board test of 0.5.0~draft.1", D2) Esc ends VHS on a board without background and the queue is saved: the jobs wait ("VHS was closed. Goes on now.") and go on by themselves at the next open; on a multitasking board (X-Background=run, the launcher's lifecycle) a hidden VHS keeps converting (plan D13 and D18 win over the stale sentence of 5.3); the line "Conversions run only while VHS is open." shows once in the Convert page on a board without background |
| 7 recording | a recording pauses the queue at once (toast "Conversions paused while recording."), 10 s after it stops the queue goes on ("Conversions go on.") |
| 8 Fast | on every board except the Pi 4B (hardware encoder); dimmed with "Needs mains power" on battery |
| 9 Only while charging | a Settings row on battery boards only, default Off; a waiting job says "on battery. Starts when charging." |
| 10 long conversions | over 60 minutes the time is amber with a suggestion; over 4 hours the message and the PC line, in red; Convert stays usable |
| 11 H.265 and AV1 | Pi 5 class only, "Smaller (H.265) 1080p" and "Smaller (AV1) 720p", and only when FFmpeg has libx265 / libsvtav1; the Pi 4B stays on hardware H.264 |
| 12 the result | the same name with the codec's tag ("scene_007_20261114-190000-h264.mp4", "-h264-2" when taken) as a scene of its own marked "Converted"; no target larger than the source is offered; a scene already H.264 is offered only something smaller |
| 13 cancel | a waiting job cancels at once; a running job asks first ("Cancel this conversion?"); the unfinished .part file is deleted |
| 14 disk | checked at the Convert page too: Convert is dimmed with "<free> free, <need> needed."; a toast only when a running job meets a full disk |
| 15 notices | toasts only for done, failed, disk and recording pause; heat, battery and "VHS was closed" show on the queue row only; a failed job stays listed as "Failed: reason" until cancelled or run again |

### What was built (plan 5.3)

- **One worker thread inside VHS** (`core/convert/service.*`): libavformat and libavcodec through the `AvLibs` table (no new dependency, no codec code shipped);
  nice 10 and the idle I/O class on the worker thread (`env.cpp`), whose encoder threads inherit both; 2 encoder threads, all the cores for Fast. One job runs at
  a time, in the order queued; a pause (recording, heat, battery, the user) stops the feed of frames at the next frame boundary and costs nothing to resume.
- **The queue is a pure state machine** (`core/convert/queue.*`, a fake clock in the tests) with the holds User, Recording, Thermal (above 75 C, back under 65 C,
  `/sys/class/thermal/thermal_zone0/temp`), Battery (the launcher's `status.state`: `battery` and `battery_state` Discharging), Disk and Closed, and the file
  `~/.config/vhs/queue.json` (atomic writes, only when something changes; progress is not stored). A job that was running comes back Waiting from zero.
- **The engine** (`core/convert/libav_engine.cpp`): decode (MJPEG, H.264, anything FFmpeg decodes in 4:2:0 or 4:2:2) to I420 in the video range, own
  area-average scaler (`scale.*`, no libswscale), `H264Encoder` (now also x265, SVT-AV1 and the Pi 4B's `h264_v4l2m2m`), the AAC copied, fragmented MP4 in
  `.<result>.part.mp4` (keyframe every second: a cut leaves every fragment playable). The result is checked (`verify.cpp`: duration within 0.5 s of the original,
  the first frame decodes, the last frame decodes and lies within 0.5 s of the scene's end), the file synced, the .part renamed and the folder synced; only then,
  and only when the user chose Replace original and the scene is not locked, the original is deleted. A result that fails the check is deleted, nothing is
  replaced, the job fails.
- **Estimates** (`core/convert/targets.*`): minutes of work per minute of video = cost / cores; the cost is plan 5.2's table split into the MJPEG decode (grows
  with the source) and the encode (grows with the result); Background 2 cores, Fast 4. The sizes: the result's rate times the time; the disk: that times 1.1 plus
  500 MB. Checked against plan 5.2's rows in `tests/test_p3a.cpp` (`estimates`); the Pi 4B's hardware rows are measured since draft.2 (below: which numbers are [M] and which [I]).
- **Board facts**: Zero 2 W and Pi 3A+ run x264 ultrafast, the Pi 4B its hardware encoder (x264 veryfast without the codec node), the Pi 5 class and others x264
  veryfast; H.265 (x265 ultrafast CRF 28) and AV1 (SVT-AV1 preset 10, CRF 35) on the Pi 5 class.

### Key C: the one invented key

The canvas gives the sheet's new row the key **C** ("proposed"). It is the only key invented: C opens the Convert page from the Scenes list as well as from the sheet
(on the live view C is still "next camera"). Keys of the new pages: Up / Down, Enter, Left / Right on a two-choice row, Esc; on the Queue page P / R (pause,
resume) and Del (cancel conversion) act on the selected job; in the job's sheet P, R and Del; in the dialogs Y confirms and Enter or Esc keeps.

### Where the words come from (every new string)

| String | Source |
|---|---|
| Converting 42 % (a scene row; the queue row's first words) | plan 5.3, exact |
| Waiting to convert (scene row), Paused 42 %, Convert failed | **proposed** (canvas notes table; the last two are new: the canvas draws no row for them) |
| Convert queue, 2 jobs / 1 job (the pinned row) | canvas notes table, **proposed** (question 1) |
| Convert (the sheet's row, the page's title, the button), key C | plan 6 and D21; the key **proposed** |
| CONVERT TO (the section head) | **proposed** |
| Small (H.264) 640x480 / 720p / 1080p | VHS Format page, exact |
| Smaller (H.265) 1080p, Smaller (AV1) 720p | **proposed** (canvas: VHS says "Small" for H.264; plan D10) |
| Default (the mark) | VHS today, exact |
| about 10 min, over 7 h, about 1 h 08 min, under 1 min (the time at a row's right) | **proposed**; the numbers are plan 5.2's |
| About 150 MB (a target's second line) | pattern of "About 0.9 GB per hour" (VHS); the size of this scene **proposed** |
| Speed, Background, Fast | plan 5.3's words; the row's label **proposed** |
| Original, Keep both, Replace original | owner's brief; Cassette's REPLACE ORIGINAL |
| About 15 min in the background, About 8 min with Fast | **proposed** ("with Fast" is new: the canvas draws only Background) |
| Keeps Trip and adds a 300 MB copy. | **proposed** |
| Original deleted after converting. | Cassette: "original deleted after saving" |
| That takes over an hour. 640x480 takes about 38 min, or choose Fast while the board is on mains power. | plan 5.3 and D14 (the 60-minute rule); wording **proposed**; its three forms (a smaller target and Fast, only one of them, neither) are new |
| This takes about 4 h 36 min on this board. A computer does it much faster. On a PC: + the ffmpeg line | plan 5.3 and D14; wording **proposed**; the ffmpeg line is written from the real tool and run on a real scene by the unit tests (README, USER-GUIDE) |
| Delete the original scene? It is deleted only after the new file is written and synced. Y = Delete, Enter or Esc = Cancel; Cancel, Delete | Cassette's "Delete the original take?" and "It is deleted only after every new file is written and synced."; VHS's delete dialog |
| Needs mains power | canvas notes table |
| Queue (the page's title), Pause all, Resume all | **proposed** |
| Converting 42 % - about 9 min left; Waiting - about 6 min | plan 5.3 ("elapsed and an ETA"); wording **proposed** |
| a recording started. Goes on after it. / too warm (79 C). Goes on under 65 C. / VHS was closed. Goes on now. / 1.2 GB free, 3.6 GB needed. / on battery. Starts when charging. | plan 5.3 rows; wording **proposed**; no word "thermal" on screen |
| Paused - by you. | **new** (the user's own pause; the canvas draws a grey bar only) |
| Failed: not enough space (the reason after it) | ruling 15; the reasons are **proposed**: the encoder could not start, the scene could not be opened, the scene has no picture, the sound is not AAC, the result could not be written, the result did not pass the check, ... |
| Pause (P), Resume (R), Cancel conversion (Del) | **proposed**; the sheet is the scene options' style |
| Cancel this conversion? The unfinished file is deleted. Keep / Cancel conversion, Y = Cancel conversion, Enter or Esc = Keep | canvas notes table (**proposed**); the buttons and the keys line are new |
| Tap to select, tap again to open | VHS Scenes, exact |
| Fast: off (the Queue page's footer), Fast: on | canvas ("Fast: off"); "on" is new |
| Convert to, Only while charging (Settings) | plan 5.3 ("only while charging"); names **proposed** |
| Trip converted: 150 MB. / Trip converted. The original is deleted. / Converting Trip failed: not enough space. / Disk almost full: conversions wait. / Conversions paused while recording. / Conversions go on. | canvas notes table (**proposed**), patterns of "Sound input <name> failed: <reason>." and "Disk almost full: recording stopped." |
| Trip converted: 150 MB. The original is kept. | **new** (Replace was chosen and the scene was locked meanwhile: the result stays, the original too) |
| Nothing smaller to convert to. | **new** (a movie that is already small H.264) |
| That scene is already in the queue. / That scene is in the convert queue. | **new** (a second job for one scene; Rename and Delete of a scene that is converting) |
| Conversions run only while VHS is open. | canvas notes table |
| Converted (after the codec in a row's line) | canvas question 12 |
| No conversions. | **new** (an empty Queue page while its last row goes) |

### Departures from the canvas (and facts it does not give)

- **The result's size is the whole frame fitted into the target's box, never larger.** A 16:9 scene in the "640x480" box becomes 640x360, not 640x480 with bars or a
  stretch (the whole-frame rule of 2026-11-15). The row still reads "Small (H.264) 640x480" (the VHS Format page's name); its time and size are those of the
  640x360 picture, so they differ a little from the canvas's.
- **Sizes of the result follow the encoder that runs.** The canvas drew the hardware encoder's rates (150 and 300 MB for 10 minutes) with x264's times. The Zero 2 W
  and the Pi 3A+ run x264 ultrafast here (so that Fast means something, ruling 8: Fast on every board but the Pi 4B), whose rates are estimates ([I]: 1.8, 3.5, 7 Mbit/s
  at 640x480, 720p, 1080p; the Pi 5's x264 veryfast 2.3 and 4.4, x265 2.3, SVT-AV1 1.7, the canvas's own numbers). The P3 probe on a board replaces them; the
  hardware encoder of the Zero 2 W (plan 16.2: twice as fast as x264) is a later change of the table.
- **Speed and Original are two-choice rows with chips, as drawn, but they are rows of the list**: Left / Right or a tap on a chip chooses, Enter on the row takes the other
  one; at the narrow sizes the chips go under the label (one under the other when two do not fit side by side).
- **At the deck's density (640x480 at 11 px/mm, 79 px rows, 34 px labels) the page scrolls**: the bar with the estimate and the Convert button is pinned under the
  list, the rows above it scroll by touch and by Up / Down (the canvas drew 54 px rows, about 7 px/mm, where everything fits).
- **The Settings pick page "Convert to" has no sentence and no Default mark** ("The picker starts with this choice. You can still change it there."): the Settings
  page is the toolkit's list, which has no note under its pick lists; the rows show "About N GB per hour". "Only while charging" is an item with an Off / On pick list in
  place of the canvas's switch (the same pattern as "Split long scenes"; the toolkit's list draws no switch).
- **The pinned "Convert queue" row has no thumbnail**, its count at the right where the date goes (the portrait rows put it in the second line).
- **Toasts while VHS is hidden** go to the launcher's own toast (`launcher.sock toast`, APP-CONTRACT section 14); without a launcher they are not shown.
- **A user's pause keeps the slot** of a running job: the other jobs do not start meanwhile (one encoder at a time).
- **A restart from zero**: a job interrupted by a close, a power cut or a full disk starts again from the first frame (plan 5.3: resuming from the last fragment is a
  later refinement); its `.part` file is deleted at the next start, with any other `.<name>.part.mp4` of the scenes folder.

### What the tests cover and what only a board can

PC tests (group `p3a`): the converted name and its tag, the targets per board class, what a source is offered, the estimates against plan 5.2, the Convert page's model
with every rule (default, Settings override, Fast on battery and on the Pi 4B, Replace on a locked scene, over an hour, over four hours, the disk, nothing smaller, the
once line), the queue's state machine and its file (every pause reason, the hysteresis of the heat, the recording's 10 s, the battery, the disk, cancel, failed and
run again, a crash and a restart, a damaged file), the scaler, the board facts, the service on a fake engine (done, replaced, a locked original kept, a failed check,
a failing encoder, recording, heat, battery, a full disk, cancel, a close in the middle and the next start, several threads), and the real engine on the build box's
libavcodec (x264, x265, SVT-AV1, MJPEG and H.264 sources, 720p to 360p, 1080p to 720p, the sound copied, the check, a result cut in half, the hardware encoder missing)
and the PC's ffmpeg line on a real scene. **Only a board can say** how long a conversion really takes on each board (the estimates are plan 5.2's rows, [I] for the
parts split off), what the Pi 4B's hardware encoder does with the scaled frames, whether the nice 10 and idle I/O class leave the live view and the UI smooth, the
heat of a long conversion on a Zero 2 W, the disk's behaviour at the floor, the launcher's toast while hidden, and how the new pages feel under a finger.

### Design QA of the P3a draft: owner rulings of 2026-12-05 and what was fixed

The design QA of 0.5.0~draft.1 (finding numbers D-n are the QA report's) had findings the owner ruled on (2026-12-05, his words in quotes):

| Finding | Owner's ruling | What stands |
|---|---|---|
| D-29: Left and Right change the Speed and Original chips on the Convert page (elsewhere Left goes back) | "Keep Left/Right on chips, waive" | Left and Right keep changing the chips; Esc and the header's Esc go back |
| D-45: the chip rows (Speed, Original) and the target radio rows have no chevron or other row marker | "Waive, no marker" | unchanged: no marker on them |
| D-81: Fast dimmed on battery (with its reason), Convert dimmed when the disk is too full (the reason on the bar), Replace original dimmed on a locked scene (the reason shown) | "Accept" | unchanged: dimmed controls take the highlight and do nothing, the reason is shown |

Fixed in the same pass (the QA's blockers):

- D-18 (1): the question "Cancel this conversion?" cut its button "Cancel conversion" at 480x480, 480x640, 480x800 and 320x480 (the toolkit gives both buttons
  one width). `fit_dialog_buttons` (`ui/vhs_app_convert.cpp`) gives each button the width its text needs and takes it from the other button's slack; the strings are unchanged.
- D-18 (2): at 480x480 a focused target row wrapped its name to four lines beside a wide time. A row whose name would wrap beside the time now puts the time
  under the name and gives the name the whole row (only when that needs fewer lines).
- D-18 (3): the Queue footer "Tap to select, tap again to open" was cut at 320x480 beside "Fast: off". It now wraps, and "Fast: ..." goes under it when both do not fit one line;
  the scenes of the queue and of every pause reason expect `whole` on the footer.
- D-53: the state lines of all job rows of the Queue page are one kind of row: one size, the smallest at which the longest of them fits (a line that does not fit then wraps).
- D-01 / D-55: scenes `convert-cjk`, `convert-cjk-small`, `convert-cjk-narrow` (CJK scene names on the Convert page, the Queue page, the job's sheet and the question).
- D-37, D-78 to D-80: the README and USER-GUIDE key tables have the Convert page and Queue keys; `docs/img/convert-720x720.png` and `queue-640x480.png`.
- D-66: scene `convert-hidden` (a conversion that finishes while VHS is hidden). It found a fault: the rescan of the scenes folder after a result was dropped when the result came
  while hidden (the hidden tick took the event); the Controller now remembers it (`conv_rescan_`) and rescans when VHS is shown.
- D-65 (read, not changed): the launcher's `toast` goes through `LauncherLink::request_async` to a worker thread (`LauncherRequests`); the call is a non-blocking
  socket with a 200 ms deadline (`launcher_call`), a failed call stops further sends for 5 s, and the UI thread only pushes to a queue. One thing to know: the queue keeps
  one request per verb, so two toasts within one send cycle leave only the later one.
- D-33: the Convert page's chips and button were measured in the harness (`[vhs] convert controls:` lines): the chips are 7.0 mm high (6.9 mm at 800x480) at every size
  (11.3 px/mm at 640x480: 79 px; 9.2 px/mm at 800x480: 64 px; 11.4 px/mm at 480x480: 80 px), the narrowest chip (Fast) is 8.0 mm wide at 480x480 and 9.2 to 9.6 mm at the others,
  and the Convert button is 14 mm wide or more at the same heights; none is under the toolkit's TARGET.

### Board test of 0.5.0~draft.1 (seveninch, a Pi 4B, 2026-12-05): what was fixed in draft.2

The first board run (the owner's Pi 4B, MJPEG 1280x720 source, the hardware encoder `h264_v4l2m2m`, Background) gave real numbers and six findings (D1 to D6).

**D1: the Pi 4B's times are now measured, and the running ETA is finer.** Measured: a 20 s scene took 9 s (0.45 minutes of work per minute of video), 60 s took 23 s (0.38), 5 min took
109 s (0.36); a 1080p scene of 60 s to 1080p took 40 s (0.67). The picker had said "under 1 min" and "about 1 min" for the 5 min scene (real 1.8 min). The model now gives 0.40 at 720p and 0.70 at
1080p (`kPi4Hw` in `targets.cpp`: the decode 0.3e-6 s per source pixel and the encode 0.52 / 0.78 s per video second of the box, which still scales with the pixels written; a 1080p scene to 720p is
0.57). The result sizes were within 10 % of the picker (9 / 28 / 139 MB against about 10 / 30 / 150: the encoder wrote 3.7 Mbit/s for the 4 Mbit/s asked), so the rate is unchanged (the estimate stays on the
safe side for the disk check). The running ETA ("left") was already taken from the measured progress (the time this run took for the frames done, from 2 % and 2 s on; before that the model); it now reads
to 5 seconds under 5 minutes ("about 1 min 40 s left", "about 40 s left", "under 10 s left"), in whole minutes from 5 minutes ("about 12 min left") and "1 h 08 min" above an hour (`left_phrase`).
The picker's own time ("about 2 min") stays in whole minutes. The amber (over 60 minutes of work) and red (over 4 hours) thresholds are in minutes of work, not of video, so they are unchanged and still
right: on a Pi 4B they now begin at 2.5 h and 10 h of 720p video (tests `estimates`, the Pi 4B cases at 59.6 / 60.4 and 237.6 / 242 minutes). Which numbers are measured:

| Number | Status |
|---|---|
| Pi 4B hardware encoder, minutes per minute of video: 0.4 at 720p, 0.7 at 1080p (MJPEG source, Background) | **[M]** measured on a board, 2026-12-05 (seveninch) |
| Pi 4B hardware encoder, size of a 720p result (the rate, 4 Mbit/s asked, 3.7 written) | **[M]** within 10 % (9 / 28 / 139 MB) |
| Pi 4B hardware encoder, 1080p result size (8 Mbit/s) | [I] not measured |
| Pi 4B, a 1080p source to 720p (0.57) | [I] derived from the two measured points |
| Pi 4B without the codec node (x264 veryfast), Pi 5 class and other boards (x264 veryfast, x265, SVT-AV1) | [I] plan 5.2's rows; no board has run them |
| Zero 2 W and Pi 3A+ (x264 ultrafast), their Fast (all cores) | [I] plan 5.2's rows; the P3 probe on those boards replaces them |
| every software rate (1.8, 3.5, 7, 2.3, 4.4, 1.7 Mbit/s) | [I] estimates |
| the ETA while a job runs | **[M]** by construction: the measured rate of the job itself |

**D2: Esc at the top page with a conversion going asks first** (owner ruling of 2026-12-05, "Ask first"; the strings were proposed and accepted by the owner on 2026-12-05, see "Owner rulings of 2026-12-05 at the publish"). When Esc would end VHS from the top page and the queue is active (a job running
or waiting, held by the heat or a recording too; not a queue paused by the user, not only failed jobs: `Queue::any_active`, `leave_question`):

| Where | Question | Buttons | Result |
|---|---|---|---|
| a multitasking launcher (VHS has a control socket) | "A conversion is running." / "Keep it going in the background?" | **Keep going** (focused; Enter, Esc, a tap) / **Stop** | Keep going: the "home" message to the launcher, which hides VHS exactly as Super does (X-Background=run: the queue goes on, toasts go to the launcher's); Stop: VHS quits and the queue is saved as it always did (a running job restarts from zero) |
| no multitasking (a short side under 480, an old launcher) | "Leaving VHS pauses the conversion." / "It starts again, from the beginning, the next time VHS opens." | **Stay** (focused; Enter, Esc, a tap) / **Leave** | Stay: nothing; Leave: VHS quits and the queue is saved |

The question is the same two-button dialog as "Recording is falling behind" (`behind_dialog.*`, re-worded by `set_texts`): the safe button has the focus, Left / Right / Tab move the ring. With no active job, and while recording
(Esc finishes the scene first, as before) the behaviour is unchanged. If the launcher link is missing, Keep going leaves VHS open. Scenes: `convert-leave*` (multitasking) and `convert-leave-pause*` (not), each also `-small` and `-narrow`.

**D3: which targets each board class offers** (the USER-GUIDE and a comment in `targets.hpp` said "720p and 1080p, and 640x480 on every board"; the code is the rule and the documents now match it):

| Board class | Targets offered (before the source is looked at) |
|---|---|
| Zero 2 W, Pi 3A+ | Small (H.264) 640x480, 720p, 1080p |
| Pi 4B (hardware encoder, or x264 veryfast without the codec node) | Small (H.264) 720p, 1080p; no 640x480, never H.265 or AV1 |
| Pi 5 class | Small (H.264) 1080p, 720p; and, when FFmpeg has libx265 / libsvtav1, Smaller (H.265) 1080p and Smaller (AV1) 720p |
| other boards (the tablet) | Small (H.264) 1080p, 720p |

Then the source: a target is offered only when it does not enlarge the picture, so a 1280x720 scene on a Pi 4B is offered 720p only (an MJPEG scene to the same size still gains: H.264 is a tenth of the size);
a 720p scene that is already H.264 is offered nothing on a Pi 4B ("Nothing smaller to convert to."); a source smaller than every target keeps the board's smallest H.264 target.

**D4: over 4 hours is red.** The Convert page shows a time over 4 hours (and the bar's line) in the app's red with the message and the PC's ffmpeg line, not in a plain colour; the documents said "plain". BOARD-TESTS B95 and the
documents say red. (The code was right: `Advisory::Huge` is `col::kHot`.)

**D5: `queue.json` and the holds.** Chosen: a pause by the user is written ("paused": true), the board's own holds (a recording, the heat, the battery, the disk) are **not** written and the documents (`DEVELOPMENT.md`,
`queue.hpp`) say so. The cheaper correct way: a hold is a fact about the board at that moment, `plan()` finds it again within 100 ms of the next start, and a stored one could only be stale (a job "too warm" in a
file would wait for a temperature nobody reads). A job in the file is "waiting" (waiting, or held by the board), "running" (it was running when VHS closed) or "failed" with its reason.

**D6: the toasts while VHS is hidden and "Conversions go on."** Traced, no app fault found. The request path: `convert_pump(hidden)` sends `request_async("toast <text>")` per event; `LauncherRequests::send` keeps one
request per verb in its queue (a later one replaces an earlier one that was not sent yet) and its worker sends it with a 200 ms deadline. On the board the launcher's journal shows both jobs' toasts arriving
(`[req] vhs: toast scene_007_... converted: 139 MB.` at 15:13:10 and `scene_905_... 8 MB.` at 15:14:22), one request each, nothing replaced, nothing refused. So VHS delivered. The launcher says it "draws nothing over a fullscreen app, so the toast waits
and shows when the launcher is in front" (APP-CONTRACT section 14): the 15:13:10 toast arrived while the launcher showed its idle clock, which is the launcher's side (a request for `launcher-dev`: show a pending toast over the
idle clock, or on the first wake). "Conversions go on." fired 11 s after the recording stopped (15:07:16, the journal line is the proof that the event was made and pushed to the toast line); the 4 s toast shows on the live view or any page with a toast line. The
one-per-second limit of the launcher's `toast` verb and the one-request-per-verb queue could swallow a second toast within a second while hidden (two jobs finishing together): not seen, not a bug of this path.

### Owner rulings of 2026-12-05 at the publish (0.5.0)

- **Strings accepted as written.** The owner accepted every string proposed in the P3a table above (the rows marked **proposed**, including the key **C** for Convert and the four strings of the Esc question:
  "A conversion is running." / "Keep it going in the background?" with Keep going / Stop, and "Leaving VHS pauses the conversion." / "It starts again, from the beginning, the next time VHS opens." with Stay / Leave).
  They ship in 0.5.0 unchanged.
- **Launcher request queued as a follow-up:** "show a pending toast over the idle clock" (D6 above; a request for `launcher-dev`). It is not part of 0.5.0: a toast sent while VHS is hidden and the launcher shows its idle
  clock waits until the launcher is in front.
- **Published with a gap.** Board-tested on one Pi 4B (draft.1 and the draft.2 fixes). Not tested on a board: touch on the Convert and Queue pages; the Zero 2 W and Pi 3A+ (x264, Fast, their times); the battery row
  "Only while charging"; H.265 and AV1 on a Pi 5; real CJK glyphs; the toast over the idle clock is on the launcher's side.

## P2c and P2d: camera controls and the microphone (0.4.0 draft, 2026-12-03 and 2026-12-04)

### Owner ruling

The design is the owner's canvas **CC9A4LBJQ4cg8HmTc5kxjq** ("VHS camera and sound screens", boards 1a to 7). To its 19 questions (each with a
recommended answer) the owner said **"Accept all recommendations"** (2026-12-03). The build follows the recommended answers:

| Question | Answer built |
|---|---|
| 1 where the controls live | their own page, opened from one Settings row |
| 2 where, which value | "Camera controls" under Camera, "Microphone" under Sound input; the value is Default or Changed |
| 3 on the live view | no (only today's Exposure row in Photo mode) |
| 4 camera open on the pages | yes, on the controls pages only; a small live picture at 640 wide, none at 480x320 |
| 5 apply and save | every step applies live and saves at once, no Set button, Esc goes back |
| 6 per camera, Reset | saved per camera (vendor:product and serial, else by-id); Reset sets all of that camera's controls back at once with a notice and no question; Default on an edit page does one control |
| 7 zoom on a camera without it | the row is hidden; no software zoom |
| 8 exposure | stops, Auto in the middle, no Auto switch (the same setting as the Photo-mode row) |
| 9 page title | "Controls" in the header, "Camera controls" in the row |
| 10 switches | Cassette's switch for Mic mute, Low cut, Limiter and Auto |
| 11 sound input first row | "Camera microphone" (Default); absent without a camera microphone, then the first capture card is the Default |
| 12 Bluetooth wording | Cassette's line kept exactly, plus the call-mode line |
| 13 meter on the Microphone page | yes, the page opens the microphone while it shows |
| 14 meter on the live view | no (meter while recording only) |
| 15 lamp | the Sound on lamp stays, the meter is added |
| 16 mute while recording | a tap on the tag or M mutes and unmutes, saved; a muted scene starts muted |
| 17 gain steppers on the recording screen | no |
| 18 silence notice | the same sentence with the chosen input's name; not shown while muted |
| 19 units | Input level 0-100 % in steps of 5; Soft gain 0 to +24 dB in steps of 1 dB; White balance 100 / 500 K; Zoom 10 / 50 %; Exposure one stop |

### Design QA of the P2c / P2d draft: owner rulings of 2026-12-04 and what was fixed

The design QA of the draft packages (finding numbers D-n are the QA report's) had three findings the owner ruled on (2026-12-04, his words in quotes):

| Finding | Owner's ruling | What stands |
|---|---|---|
| D-45: Input level and Soft gain rows have a minus and a plus button, no chevron | "Keep buttons, waive" | the Stepper rows keep the buttons and take no chevron |
| D-29: Left and Right step the value on the edit and Microphone pages (elsewhere Left goes back) | "Keep Left/Right stepping, waive" | Left and Right keep stepping; Esc and the header's Esc go back |
| D-81: the paired headset that is off is dimmed and does nothing | "Accept" | unchanged |

The other findings were fixed in the code:

- D-18: the edit page's name is never cut before the range line gives way (the range shrinks to a caption size first, then the name; the scenes
  check `expect whole "White balance"` at every size); the Sound input chooser's detail line ("Bluetooth headset - speech quality") shrinks, down to
  CAPTION (14 px at least; it was 12 px before the ruling of 2026-12-04), until it fits one line; while a notice shows, a list page ends above the toast and scrolls the selected row into view, so the toast no longer
  covers the Reset row.
- D-18 (third pass, 2026-12-04, a design QA fix, not an owner ruling; the owner's rulings above and below stay as they were): on the
  Settings page a label is never cut while a value is shown ("Sound in..." beside "Camera microph...", "Cam..." beside "UGREEN FineCam 1...",
  "Playback out..." beside "Automatic", "Camera contr..." beside "Changed"). The value gives way first: it is cut with dots to what its own label
  leaves it. Only when a label would not be whole beside a value of a minimal width (six times the value size, or the whole value when it is
  shorter) is the label made smaller, once for the whole page and never below the value size; never per row. Every label is measured in the face
  the toolkit's list draws it in, Medium unselected and Bold selected, and the wider counts. A value that cannot keep even one character and its
  dots is left out, so the label stays whole. Where the label is already at the value size and still leaves too little (480x480: "Camera
  controls" beside "Changed"), the value is cut ("Chang...") and the scene checks `expect textpart "Chang"`. No wording was changed. The scenes walk the whole list with the keys at every size and check
  `expect whole` for the selected row and `expect wholeif` for every Settings label in view (unselected and selected), and after each shot of
  the page in a later state (`wholeifunder` where a notice lies over the bottom rows).
- D-68: with the Microphone page open, hiding the app (X-Background=run) closes the microphone and showing it opens it again (unit test in group
  `p2d`, scene `lifecycle-mic`).
- D-53: the meter's TARGET and PEAK labels and the chooser's Default mark are the CAPTION size (1.6 mm at the deck's density) at least.
- D-33: the scenes check the steppers' minus and plus buttons with `expect key ... target`.
- D-55: scene `sound-input-cjk*` (a card named in Chinese, Japanese and Korean).
- D-78: the README table and a 320x480 picture.

### Design QA fourth pass: owner rulings of 2026-12-04 (his words)

The fourth design-QA pass was READY. Three questions were left to the owner; he answered:

- **"Accept the dots (Recommended)"** for the Settings values that are cut with dots where the label is kept whole ("Chang..." at 480x480, "Automa..."
  at 480x480 and 480x640, the Name prefix value left out at 320x480 on a density the harness defaults to). The full names stay in the pick lists. Two-line
  rows or a marquee are a later launcher / toolkit task (follow-ups below), not 0.4.0.
- **"Accept for 480x480 (Recommended)"** for the D-53 WARN of the Square class at 480x480 only (the type floors of 12 px at k 0.67 stay there; 720x720
  holds CAPTION). The Square layouts get their own redesign later.
- **"Yes, run all apps' scenes (Recommended)"** for the shared-harness check: every other app of the apps repo that uses `apps/_common/headless` runs its
  unit tests and scenes with this tree's headless directory, one app at a time, before the publish (the newline matching in the harness's label lookup
  and the new `cp0_font_service` include touch every app).

Scene change of the same pass: `x1-typed-select` ran its 320x480 size at the harness's default density, where the bold "Name prefix" leaves "Holiday"
no room, and expected `notext "Holiday"`, which is false on a real 320x480 panel. A scene's `ppmm` is the same for every size, so 320x480 moved to its own
scene, `x1-typed-select-narrow` (`ppmm 667`, the zero8 upright); there "Holiday" is shown and the scene expects it. `x1-typed-select` keeps the other six sizes.

Follow-ups (not 0.4.0):

- the toolkit's list: a two-line row (the value under the label) and a label size per row (`launcher-dev`); with them the cut values above go away;
- reserve trailing width on the Info rows: at 480x640 the list's scrollbar is drawn over the end of "Automatic" (Playback output).

### One text size per kind of row (owner ruling of 2026-12-04, before the 0.4.0 publish)

A design-QA audit of the draft found the same kind of row at different sizes on different pages (at 640x480 the Settings label was 30 px, the Camera
controls label 34 px, the Power line and Sound input lines 28 px; at 480x480 Settings 16 px against 34 px on the Controls page; and below the
CAPTION size at the small screens: the Format page's Default mark 10 px, its detail line 12 px, the edit page's range 12 px). The owner ruled
(2026-12-04, his words): **"Comfortable everywhere"** (every list page takes the toolkit's comfortable list sizes, Settings included, not the compact
ones) and **"Into 0.4.0 before publish"** (the fix goes into 0.4.0, not a later version).

The rule (`core/layout/list_text.hpp` holds the struct and the fit, `ui/list_text.hpp` fills it from the toolkit: one helper for every page):

| Kind of text | Size | Where |
|---|---|---|
| label | `text_px` of the toolkit's comfortable list (`cp0_ui_list_layout`, `CP0_UI_LIST_COMFORTABLE`) | every list row's name: Settings, Camera controls, Power line, Sound input, Microphone, the Format page's format name; the edit page's control name and its Auto label |
| value, detail, second line, warning line | `value_px` | the grey value at a row's right, "Default" / "Changed", the grey line under a name, "May drop frames on this board", the chooser's note under the list |
| section head | `section_px` | "VHS SETTINGS", "SAVED FOR THIS CAMERA" |
| badge, mark | `value_px`, and never under CAPTION (`small_px`, 14 px at least) | the Format badge (OK, Borderline, Too slow), the Default mark, a radio row's trailing "16 kHz" |
| range, small text | CAPTION (`small_px`, 14 px at least) | the edit page's range line, its minimum and maximum, the picture's caption, its key hints, the meter's TARGET and PEAK, the Settings hint line (Square class) |
| the big number | its own size | the edit page's value display ("4600 K") |

A label is made smaller **only when it does not fit** its room, by one shared fit (`fit_px`), down to `value_px` (this replaces the earlier floor of three
quarters of its size and 12 px). A radio row's name (the Format page, Power line, Sound input) or grey line that does not fit even then wraps onto a
second line (three at most; the row grows) at the largest size that needs two, and the Default mark goes under the name (after the grey line, or on a line of
its own), rather than being cut with dots (at 640x480 "Full quality (MJPEG) 1080p" at 32 px is wider than the row beside the badge); an item row's
label, which cannot wrap, is cut with dots only when even the value size does not fit. A detail line shrinks the same way, down to CAPTION. The
toolkit's own list (the Settings page and the pick lists) draws all its labels at one size, so SettingsPage makes the label shrink once for the page:
the largest size at which every Settings label fits beside its value (and, where even `value_px` is too wide, the insets and the gap give way); a long
value is cut with dots before it costs a label room. A pick list's choices (a camera's long name) are cut by the toolkit's list at a narrow width;
the scenes check them with `expect textpart`. The Scenes list is out of the ruling.

The sizes this gives (the app logs them at start: `[vhs] list text: label L, value V, section S, badge B, small C px; row R`; the harness's densities):

| Screen | ROW | label | value, detail, warning | section | badge, mark | small (CAPTION) | two-line row |
|---|---|---|---|---|---|---|---|
| 640x480 | 79 | 34 | 32 | 26 | 32 | 18 | 108 |
| 800x480 | 64 | 28 | 26 | 22 | 26 | 18 | 87 |
| 720x720 | 70 | 30 | 28 | 24 | 28 | 20 | 100 |
| 480x800 | 60 | 26 | 24 | 20 | 24 | 18 | 82 |
| 480x640 | 63 | 28 | 26 | 22 | 26 | 18 | 87 |
| 480x480 | 80 | 34 | 32 | 26 | 32 | 20 | 100 |
| 480x320 | 44 | 20 | 18 | 16 | 18 | 14 | 61 |
| 320x480 | 47 | 20 | 18 | 16 | 18 | 14 | 61 |

The same row type has the same px on every page at each of these sizes. `tests/scenes/list-text*.scene` assert it (`pxmark` and `expect samepx`, two new
commands of the headless harness, compare the nominal px of the labels' fonts on the Settings page, the Camera controls list, the Power line pick
list, the Format page, the Sound input chooser and the Microphone page), and `tests/test_formats.cpp` and `tests/test_p2c.cpp` check the layouts at
these sizes. One fact the ruling does not touch: the toolkit's list (Settings) draws in Montserrat Medium (a FreeType face) and the app's own rows in the
builtin Montserrat regular at the same nominal px, so their line heights differ a little (41 against 38 at 34 px).

What changed in the layouts: the Format page's rows are two lines of the list's text high (name line, detail line and 14u, at least ROW; 61 px at 480x320
where they were 50), so fewer rows fit under the first screen and the list scrolls sooner; the Settings rows are ROW high (44 px at 480x320 where they were
34); the edit page's range is 14 to 20 px (it was 12 px at 480x320), its name and Auto label the list's label size, and where "White balance" and its
range would not share a line (640x480) the range stays under the name and the number and the gaps give way.

### Design QA rulings on the new text size (owner, 2026-12-04, his words)

After the text-size change a design-QA pass found cuts at 480x480 (Settings "Camera contr..." beside "Changed", the Microphone page's "Input l..." and
"Soft g...") and a bad wrap inside "H.264" ("Small (H." / "264) 720p" at 320x480). The owner answered:

- **"Stack buttons under label (Recommended)"** for the 480x480 cuts. Built: a Stepper row (Input level, Soft gain) whose label does not fit whole at the
  row's label size beside its value and its two buttons puts the minus and the plus under the label (TARGET high, the value between them), the row grows
  by their height and the label keeps its px (one px per kind of row). An item row whose label does not fit beside its value even at the value size
  (the Microphone page's greyed "Input level" / "Not applicable" on a headset) puts the value under the label, same grey. The Settings row "Camera controls" beside
  "Changed" is the toolkit's list (cp0::ui::CompactList draws one line per row; a row has no second line), so it is **not** stacked: it needs a launcher
  change (a two-line row), see the follow-ups.
- **"Yes, wrap (Recommended)"** for long Format names: a name wraps **at spaces only**; a token such as "H.264" or "720p" is never split
  (`wrap_at_spaces`, `core/layout/list_text.hpp`, unit-tested; LVGL's own wrap also breaks after a "." or a "-"). The wrapped label carries a newline at
  each break; the harness finds a label by its text with each newline read as a space.
- **"Accept (Recommended)"** for the Settings labels being about 2 px smaller than the other pages at 480x640, 480x480 and 320x480 (the toolkit draws one label
  size per list).

Follow-ups (not 0.4.0): per-row label sizes in the toolkit's list, and a two-line row there (the value under the label), both a task for the launcher
(`launcher-dev`); with the second, the Settings "Camera controls" / "Changed" cut at 480x480 goes away.

D-53 follow-up (the remaining type floors of the layouts, 10 or 12 px): taken from CAPTION (`CaptureLayoutIn::caption`, `FullscreenIn::caption`, the toolkit's
CAPTION token, 14 px at least) where the layout holds it: the countdown number, the camera chip and the Exposure label of the landscape and portrait
Capture page, and every type of the Full screen overlay (its "Window" button is now wide enough for its label). **Not done, needs a redesign:** the floors of the
Square class (`capture_layout.cpp` the type `F()`, the countdown number and the review's button type; `scenes_layout.cpp`, `playback_layout.cpp`): at 480x480
(k = 0.67, CAPTION 20 px on that density) the held type makes the status line ("UGREEN FineCam 1080P CM969 - MJPEG"), the Scenes hint and the file names
too wide for their places (7 scene families failed when it was tried); the square pages need their own layout at that size first.

### Where the words come from (every new string)

| String | Source |
|---|---|
| Camera controls, Microphone (Settings rows); Default, Changed (their values) | canvas notes table (Plan 14.2, D31; the values proposed in the canvas) |
| Controls (the page title), Saved for this camera, Exposure, White balance, Zoom, Power line, Reset, Auto | canvas notes table |
| 2300 to 6500 K (the range line), -500 -100 +100 +500, Default, Live picture, "- / + : a step", "Up / Down: a big step", "Esc: back" | canvas boards 3a, 3b |
| Input level, Soft gain, Mic mute, Low cut 80 Hz, Limiter, TARGET, PEAK | Cassette and the canvas (percent instead of dB; "(card)" dropped) |
| Camera microphone, No sound, Default (the mark) | canvas, plan 3.6 |
| Bluetooth headset - speech quality, 16 kHz, The headset microphone is off, Bluetooth headsets record speech quality (16 kHz) | Cassette (the middle dot is a hyphen: the font has none, decisions of 2026-11-17) |
| The headset switches to call mode while VHS records. | the one line the canvas proposes |
| Mic muted, Microphone muted. Stop with R, Space or the red button; it asks nothing and saves the scene., With sound. | canvas boards 6a to 6c |
| No sound from <input name>. | canvas board 6c (today: "No sound from the camera microphone.") |
| Camera controls: Default. (the Reset notice) | **composed** from two canvas words; the canvas has no text for it (the owner asked for a notice) |
| Sound input <name> failed: <reason>., Sound input <x> is not here: using Default. | the app's existing toasts ("Automatic" became "Default", the word of the new rows) |

### Departures from the canvas (the toolkit or the app's layout does not allow it) and facts the canvas does not give

- **The meter sits on a dark strip at the picture's bottom, not under it** (board 6a, 6c). The canvas draws a 276x155 picture at 480x320; the app's
  picture there is the P1 layout's 352x198 (the owner's boards of P1), and under it there is room for the note only. The strip carries the
  bars, the TARGET bracket and the PEAK lamp; the Sound on lamp / Mic muted tag sits above it; one touch box (TARGET high at least) holds
  the strip and the tag. In the Square class the toast lies over the picture's bottom, so the strip gives way while a notice shows, and the
  lamp stays at the picture's top right (a tap there is not a mute: the strip is).
- **Input level and Soft gain have a minus and a plus button (and Left / Right) in place of the canvas's chevron.** The chevron means "opens a
  page" in the toolkit and there is no page to open; the buttons are TARGET wide and high at touch.
- **The edit page's size rules** follow TARGET, not the canvas's pixels (the harness' 640x480 is 11 px/mm, the canvas drawing is about 7): the step
  buttons are exactly TARGET high; two columns (the live picture, its caption and the key hints in the right one) from a panel 560 px wide;
  the stack gives way in this order: the range beside the name, the number's size, the bar, the gaps, the name's size (down to the list's value
  size; since 2026-12-04 the name is the list's label size, the range and the small texts the CAPTION size, the Auto label the list's label size). The picture goes
  under the stack in a tall panel (480x640) and is absent at 480x320 and 320x480 where the stack fills the panel (the canvas's own board 3b).
- **A paired headset that is off says "The headset microphone is off"** (the canvas), not Cassette's longer "Not connected: connect it in
  Settings > Bluetooth", which stays in the toast when you try to record from it.
- **Zoom needs a 100-based range** (a camera whose zoom_absolute starts under 100 has an optical or unitless zoom, which VHS does not offer);
  **Power line** offers 50 Hz, 60 Hz and Off, and Auto only where the camera lists it as a menu entry.
- **Input level is reduced from Cassette's mixer**: the capture level control is found by name ("Mic Capture Volume", else "Capture Volume") and
  set as a percent of its raw steps; the mic boost, the auto gain and Cassette's sound-server path (pactl) are not taken over, and a dB scale is
  not assumed linear (the percent is of the steps). A level is written to a card only when you changed it (plan 3.6: the CM969's level is left
  as found), and written again when that card opens.
- **Soft gain** goes through Cassette's engine (half dB steps); the page moves it a whole dB.
- **The Bluetooth microphone** is opened on the LVGL thread (when the chooser or the Microphone page opens, and at REC): a scan of the sound
  server and, at REC, the open of the stream (up to the first frame, 3 s). Cassette does it on a worker; a stall of the UI up to about a second at REC
  with a headset is the known cost. The stream is opened with PA_STREAM_DONT_MOVE and PipeWire's dont-reconnect and dont-fallback, on the exact
  source name, with the identity check once a second; a stream the server moved or killed ends the sound (video goes on) and no frame of another
  input is ever recorded.
- **The sound input is chosen by name** (the card's descriptor, never an index) or by the headset's address; the first capture card is named in the
  setting only when you pick it, the Default is stored as "".
- The notice for a silent camera microphone names the card ("No sound from UGREEN camera.") where it said "the camera microphone"; the recording note
  said "With the camera microphone" for it and now says "With sound", as the canvas does for every input.
- The keys A (Auto), D (Default) and M (mute) are not written on the screen (the canvas draws only "- / + : a step", "Up / Down: a big step",
  "Esc: back"); they are in the user guide.

### What the tests cover and what only a board can

PC tests (group `p2c`, `p2d`): the four controls read from a fake V4L2 backend (absent controls, the inactive switch, a camera without the
switch), the model's ranges and steps, the camera file (keys, load, save, migration, by-id fallback, a damaged file, read-only), the saved values
written at every open and again after a re-enumeration, every step applied and saved at once, the edit page's geometry in eight sizes, the
processing chain on known vectors, the mute that keeps the length, the silence detector, the card's level through a fake mixer, the sound input
rows and plans, the Bluetooth open and guards through a fake sound server, the Microphone page through the controller. The headless scenes
cover every canvas board at the QA sizes. **Only a board can say** whether the C270's and the FineCam's real controls behave as the fake ones do
(value ranges, which control is inactive when, whether a UVC camera accepts the temperature while Auto is on), whether a Bluetooth
headset opens and records (the call-mode switch, the rate, the identity guard on a real server), what the meter shows from a real card, and
how the new pages feel under a finger.

## P2b: full-screen playback (0.3.0, 2026-12-03)

### Owner rulings of 2026-12-03 (his words in quotes, as relayed by the Controller)

- **Which design:** "Build from the P1 board" (the canvas board `PlaybackFullscreen-480x320`; no new canvas).
- **Turning the picture:** "No, letterbox only": no "turn to fill" rotation; a portrait panel shows the landscape picture as a strip.
- **How full screen is entered:** "F key, a button, double tap" (the F key, a button on the overlay or the windowed page, and a double
  tap on the picture).
- **Leaving:** Esc or the overlay's Close always returns to the windowed player (not to the Scenes list); the 3 s Esc hold still ends the
  app (the launcher's watchdog: nothing built). The live capture view does not go full screen (a separate question, out of scope).
- **Volume keys:** "Accept volume in both": Up / Down (and `+` / `-`) set the volume in the windowed player and in full screen.
- **Close cross and the overlay's type:** "Accept both": the Close cross is drawn 30 to 40 px with a TARGET tap area, and the overlay's
  text is about 1.4 to 1.6 mm high.
- **Double tap on the full-screen picture:** "No, only shows overlay": it does not leave full screen; it only shows the overlay.
- **Outline (design QA finding 1, the owner's ruling of the same day):** every overlay button, and the windowed page's Full screen chip,
  has a faint light outline (a thin line, 27 % white, one width from the canvas unit) so that it keeps its shape over the black letterbox
  bars; the Close cross's box is outlined the same way, so its edge no longer shows only where its 60 % black overlaps the picture.

### How each condition of ruling R-7 is met

| R-7 condition | How the build meets it |
|---|---|
| Entered only by a deliberate action | F, the **Full screen** button (windowed page), a double tap on the windowed picture (two taps within 350 ms and one TARGET of each other; one tap does nothing). Opening a scene always starts windowed. A movie that did not open cannot go full screen. |
| Esc and Close always leave full screen; the 3 s hold still ends the app | `FormState::esc()`: Esc in full screen leaves to the windowed page, the next Esc closes the movie (Scenes). Close (the cross), **Window** and F do the same as Esc. The hold is the launcher's; the scene `fullscreen-esc` proves the two Esc levels; board test B57 proves the hold. |
| Every overlay control has a key; the seek bar works by tap and by drag | Pause / Play: Space (Enter too in full screen); -5 s / +5 s and the bar: Left / Right (Shift: 30 s); "-" / "+": Up / Down and `+` / `-`; Window: F; Close: Esc. The bar is Vinyl's `SeekScrub` (a tap seeks to the finger, a drag follows it, one seek on release); its touch box is ROW high at least. Nothing is drag-only or hold-only. Scene `fullscreen-keys` walks every control by keys alone, `fullscreen` by touch. |
| The overlay appears on any tap or key and shows volume changes from `status.state` | `OverlayTimer`: any tap on the layer, any key (the launcher's volume keys are not named in the code, D-70: they are keys like the others), and a change of `status.state`'s volume or mute (the controller reads it once a second through Vinyl's `LauncherStatusReader`, D-71) show it; the level then reads the launcher's value for 2 s ("Mute" when muted). VHS never sets the system volume on those keys. |
| Nothing else is drawn when the overlay is hidden | The toolkit's page (header, Esc, strip) and the windowed page are hidden (`LV_OBJ_FLAG_HIDDEN`, so the keyboard group does not reach them either); the layer holds the picture on black and the hidden overlay. The scenes assert `expect notext` for every overlay text and "Esc" in that state. |

Rules of the overlay the ruling leaves open: it shows 3 s from the last input while playing and stays while paused, ended, or while a
notice shows (the toast is drawn in the overlay: "This board drops frames at this size." keeps it up); coming back from paused to
playing counts as an input (3 s from then); entering full screen shows it for 3 s. A hide by the launcher pauses the movie as in the
windowed player (existing rule) and the overlay is up when VHS is shown again. D-72: `dim deny` is sent while playing and `dim allow`
when paused, ended or closed, as before (`send_dim`, unchanged; fullscreen does not change it).

### The paused-frame bug of the first board test (seveninch, Pi 4B, 2026-12-03)

An MJPEG scene paused or ended in the windowed player and F pressed kept its windowed picture (608x342 centred on black) on the full
screen; H.264 happened to pass, an MJPEG scene paused while already full screen drew right, and playing again fixed it. **Root cause:**
the movie thread skips the frames before a seek's target and shows the first one after it. A paused position is never on a frame (nor
is a tap on the bar, nor the end, where the container's duration, 10.067 s for a 10 s picture, is longer than the last frame at 9.966 s),
so the frame at or before the position was skipped and the next one was not yet due: with the clock stopped no picture ever came, and
the page kept the old one. It was already true of a seek while paused (a tap on the bar between two frames showed nothing new); the
log line "the paused frame is decoded again" said it was asked, not that it came. **Fix:** (1) `Controller::movie_seek` starts the
movie one frame period before the position, so the frame at or before it is among the first pictures and due at once (the
newest due one is shown last); (2) `VideoDecoder`, when the end comes while a seek is still skipping (a position past the last
frame), seeks once to the last frame it saw, so a seek past the end shows the last frame. Tests: `paused_resize` in
`tests/test_fullscreen.cpp` (MJPEG and H.264: five unaligned positions, one past the end, and played to the end; windowed to full and
back; it failed before the fix at every unaligned position and past the end), and the scenes `fullscreen-paused*` (a test hook, the
label `pic WxH` of the picture the layer draws, `VHS_DEBUG_PICTURE`, with the fake camera only, is asserted equal to the fit of the
movie in the panel at all sizes, paused, past the end by Shift+Right, and ended). The earlier scenes could not see it: the harness
reads no pixels and the picture's size was in no label.

### What is exempt, and what is not

Exempt (R-7): D-02, D-03, D-07, D-08, D-10, D-12 for the full-screen layer: no header band, title or strip. Not exempt, and met: D-28
(keys and touch), D-30 (Esc goes back one level), D-34 and D-35 (no drag-only or gesture-only action: the double tap has the button and
F; the drag has the tap), the 7 mm rule (every overlay button TARGET high; the seek bar's touch box ROW high), D-70 and D-71 (volume).
The Close cross is the one control under TARGET drawn height: it has the header Esc's place and size mirrored (the bar's height minus its
margins, the 9 mm toolbar key wide) so that the harness's header rule holds, and its tap area reaches TARGET (`lv_obj_set_ext_click_area`).

### Departures from the board (`PlaybackFullscreen-480x320`) and the build's own choices

| Point | Board | Build | Why |
|---|---|---|---|
| Close | a "×" glyph in a 44x36 button | a drawn cross (two lines) in the header Esc's size, tap area TARGET (accepted by the owner, above) | the launcher font has no multiplication sign (a box was drawn) |
| Button heights | 38 | TARGET (44 at 480x320 and above) | the 7 mm rule |
| Level | "72%" over "USB Audio" | the same: the output's % over its label (`volume_label()`; the first-use note "was off" joins the label); "Volume" alone without an output, as the windowed page | |
| Time labels | grey `#9a9a9a` total | light `#ddd` both | a bright picture lies under the band (the board's black was the test card's) |
| Bands | gradients .75 / .8 to clear | the same gradients, the bottom one starting at .27 | legibility of the times on a bright picture |
| Seek bar touch box | 6 px bar | ROW high, the times inside it | the 7 mm rule; no touch boxes overlap |
| Narrow panels | one row only | two rows when one does not fit (the transport and Window, then the volume group): 320x480, 480x480, 640x480, 720x720, 480x640, 480x800 | the board is 480x320; every control must fit whole |
| Full screen button | 88x40u under the volume line | landscape: the board's place at TARGET height; portrait: a full-width row under the volume line; Square class: a chip over the picture's top right (no room under it), as the live view's camera chip | no invented layout for the classes the canvas does not draw |
| Button edge | none (60 % black faces) | a faint light outline on every overlay button (owner, above) | the faces vanish over the black bars |
| Picture of the old size | not drawn | the picture on the screen stays (entering) or goes (leaving: a larger one would be cut) until one of the new size comes | no hitch |

New strings (short, none else): **Full screen** (the canvas's), **Window**, **-5 s**, **+5 s** (the canvas's), the level's **Mute**
(the output volume model's word). Every other text is reused.

### Decode path and the switch (what was done)

The movie thread already fits each picture to a box at decode: the MJPEG path decodes at the largest 1/d (d in 1, 2, 4, 8) that still
covers the fit (TurboJPEG's scaling, the live view's rule), and every other codec is decoded at its own size and fitted by VHS's own
YUV conversion (nearest sample) in one pass; LVGL never scales. So full screen only changes the box: `VideoDecoder::set_box`
(one atomic pair, each picture reads it once) through `Movie::set_box` and `Controller::playback_set_box`. Pictures already queued for
the old box are not handed to the page (`Picture::box_w/h` against the current box: three frames at most); a paused or ended movie
decodes its current frame again with a seek of the movie thread alone (the position, the picture's clock and the sound are not
touched); a playing movie just goes on. No decoder is reopened and the audio engine is not asked anything. On the build box (x86, NOT a
board): MJPEG 1080p source decodes in 1.3 ms a frame for a 480x320 panel (1/4 scale), 3.2 ms for 800x480 (1/2), 7.7 ms for 1280x720
(1/1); H.264 720p 0.8 ms for 480x320, 1.3 ms for 800x480 (the decode is at full size whatever the panel; the fit is the part that grows
with the panel). A switch under a 30 fps picture clock showed a longest gap of 100 ms and no frame dropped late. The board's numbers
are B60. Software H.264 beyond 720p on the Zero 2 W and Pi 3A+ stays "too slow" as the plan says: full screen does not make it cheaper.

## P2a: H.264 recording and the Format page (2026-12-02)

The owner's rulings of 2026-12-02 on the P2a draft screens (canvas boards 1a to 5, published as the artifact "VHS P2a format
screens") and on report 16.3. Where a line says "the build", it is not a ruling.

- **Build order.** P2a first: H.264 recording and the recording-format picker. Not in it: full-screen playback, white balance, zoom
  and power-line, the microphone controls, the Bluetooth microphone, the convert queue, Edit and Merge (later parts of P2 and P3).
- **Defaults accepted (report 16.3).** Zero 2 W hardware H.264 640x480 from YUYV (position B; position A has no YUYV: hardware from
  MJPEG 480x640), Pi 3A+ and Pi 4B hardware H.264 720p at 4 Mbit/s, Pi 5 and HackBerry x264 veryfast 1080p. The Zero 2 W's default is
  shown as 640x480, not 480p. The badge table is data per board class, seeded with the measured numbers of 16.3; Unknown formats
  are hidden, Too slow ones are not selectable, Borderline ones say "May drop frames on this board".
- **Existing users keep their format.** A user with a 0.1.3 settings file keeps MJPEG copy (shown as their current format, no
  Default mark) and gets the one-time hint row "Smaller files available" (a chevron to the picker), which goes once they open
  the picker or pick a format; no separate dismiss. New installs start on the board default.
- **Video size is replaced by Format.** One row decides the codec and the size; the camera's mode follows from the format.
- **Where two rows differ only by the encoder (hardware or software), the picker shows the one the board will use.** No
  "Hardware" or "Software" words in the rows, no third "Smallest" level. MJPEG shows "up to 12 GB per hour".
- **The recording screen** has the format chip beside the timer (variant A of the boards); the status line drops the format word.
- **One tap on a Format row sets the format and goes back** (as originally approved; the Enter key does the same). A first build
  used the toolkit's two-tap rule; the owner ruled on 2026-12-02 that one tap is right.
- **Design QA rulings, 2026-12-02.** D-61 (the dialog's focus): the owner WAIVES it: "Keep Cancel focused, waive". Cancel is
  focused when the dialog opens, so Enter alone is Cancel, and Switch is the gold primary. D-45: every selectable Format row
  shows the toolkit's white action dot at the right edge (the markers and the trailing width come from the cp0_ui_list
  helpers), and keeps its radio circle. D-81: the Too slow rows (dimmed, a dim ring, the word "Too slow", the line "Too slow for
  this board", a tap or Enter does nothing, no action dot) are the owner-approved design: the owner approved the drawn canvas.
  D-18: the Settings value is cut with dots so that its label stays whole (the Camera row's "UGREEN FineCam 1080P CM969" had
  cut the label to "C..."); no wording was changed.
- **The "falling behind" dialog never switches by itself.** Cancel (focused when the dialog opens) keeps recording in the same
  format; after Cancel the dialog may come back once, after a minute. Switch (the primary) finishes the scene and continues in
  full quality (MJPEG copy) as a new scene; the notice "Fell behind: new scene now in full quality" shows 5 s, the same line
  whoever switched, and the chip then reads MJPEG.
- **Scenes rows** show time, size and format, in today's order; old MJPEG scenes show their format too.

### The first board test of H.264 (seveninch, Pi 4B, 2026-12-03): the header

The hardware encoder ran well (5 min, no frame dropped, 0.75 core, 16 MB a minute) but its MP4 did not play: the moov's avcC was an
empty 8-byte box, the first sample was a bare IDR slice (length-prefixed, NAL type 5, no SPS or PPS before it), and no SPS or PPS
is anywhere in the file. Reading of the sample (`tests/fixtures_seveninch.hpp` holds its real bytes): with the global-header flag
FFmpeg's `h264_v4l2m2m` takes the SPS and PPS out of the packets and puts them in the codec context, lazily, after the first packet;
the MP4 header had been written before that, and the probe (which looked in the packets) found none. The sample cannot show the
context's extradata, so the fix reads it where it is expected and has a second way:

- the probe encoder (a second context, opened and closed before the real one) is fed grey frames and, after each packet, the
  context's extradata is read through a scratch `AVCodecParameters`; failing that, a second probe without the flag takes the SPS and PPS
  from the NAL units before the first slice of a packet (Annex B, 3- or 4-byte start codes); the real encoder then runs the same way;
- an encoder that gives neither is treated as an encoder failure at the start: no MP4 is begun, the scene goes on as MJPEG copy at
  once, the log says why (`encoder: ... gave no SPS and PPS` or `the H.264 encoder gave no SPS and PPS for the MP4 header`);
- the muxer refuses any MP4 whose stream has no extradata, the finished file's avcC is checked (`recorder: ... has no avcC ...: it
  will not play`, the scene's journal says "damaged", so the Scenes list does too), and a repair that cannot give a header says
  "damaged" instead of "repaired".

Which of the two ways the Pi 4B's encoder takes is for the next board run to say: the log line `encoder: h264_v4l2m2m: SPS and PPS from
the encoder's extradata, N bytes` (or `from the first keyframe`), and a playable file.

What the build chose where the boards and the rulings are silent (for the owner to confirm):

| Point | What the build does | Basis |
|---|---|---|
| Board classes | Zero 2 W and Pi 3A+ share the BCM2837 id; the device tree's first matching `compatible` entry splits them (a table in `soc.cpp`); other boards and the tablet are class "other" | rule 4.1: data per SoC class |
| The tablet and other boards | MJPEG copy is listed there (OK: a copy needs no encoder), H.264 is not (Unknown: not measured, P0-l not done) | 16.3 says Unknown for the tablet; hiding MJPEG too would leave no format and break 0.1.3's recording |
| 640x480 rows | listed on the Zero 2 W and the Pi 3A+ only (the approved screens show no 480p on the Pi 4B and Pi 5, although x264 480p is measured OK there) | the boards 2a to 2d |
| Which software row | x264 veryfast on the Pi 5 and CM5, ultrafast where veryfast is too slow (the best badge of the software rows, veryfast at a tie); used when a board has no hardware encoder node | plan 16.3 table |
| Disk per hour | hardware 640x480 0.9, 720p 1.8, 1080p 3.6 (the set rates); x264 480p 0.5, 720p 1, 1080p 2 (plan 3.4's range); MJPEG up to 12 (720p) and 13 (1080p), 3.4's highest; rounded, shown as "About" or "Up to" | plan 3.4 |
| Timeline and GOP | one keyframe a second, no B-frames, fragments of 2 s at least cut at a keyframe, `delay_moov` so the hardware encoder needs no extradata at the header; the encoder's time base is 1 / fps and the frame's slot is its time times fps, strictly increasing | plan 3.3 |
| Range and chroma | the camera's full-range MJPEG is squeezed to the video range in the conversion (no libswscale); 4:2:2 chroma is averaged to 4:2:0 | the encoders take I420 |
| Watchdog rule | the encoder's input queue (ring plus writer list) at a third of its capacity or more and grown by 3 frames or more over 6 s without ever shrinking by more than 2 between samples, or 8 frames dropped in 6 s; asks once, once more a minute after Cancel | "keeps growing"; tuned on a board in B53 |
| Switch | the same size, MJPEG copy (the camera streams its MJPEG at that size; the Zero 2 W's YUYV 640x480 default goes to MJPEG 640x480); the setting is not changed, the next scene is the format's again | "continues in full quality" |
| The encoder fails | at the start (libx264 missing, no V4L2 device) or in the middle: a new scene in MJPEG copy at once, in the log; the notice only when a scene was cut | plan 4.1 "fall back" |
| Photo now | dimmed in a scene recorded from YUYV (no JPEG to keep); the Zero 2 W's 640x480 default has that | the camera's own JPEG is the photo |
| Group labels | Settings stays one list: no Video and Sound labels (the owner's rulings do not mention them) | board 1a, open question 3 |
| The hint row's look | a chevron row with the value "H.264" in the warning tone (no gold dot, no tinted row: the list widget has neither) | board 1a |
| Dashed circle | a Too slow row's circle is a dim ring (no dashed border in the toolkit); owner-approved (D-81) | board 2a |
| Names that do not fit | a label that does not fit its row is made smaller only then, by one shared fit, down to the list's value size (0.4.0; it was three quarters, never under 12 px), before it is cut with dots | boards 2a to 2d; owner ruling of 2026-12-04 ("One text size per kind of row", above) |

## Name

- **2026-11-14: the name and id `vhs` ("VHS").** Plan D1 ("Name and id: VHS, id `vhs`", not in the launcher's built-in
  tile list), accepted with D1-D29 (below). No wording of the owner about the name is recorded here.

## Plan decisions D1-D29 (accepted 2026-11-14)

The owner answered the decision list of plan 15.3 on 2026-11-14 with: "go with your recommendations on VHS". D1 to D29
are accepted as recommended, each as worded in 15.3 (plan section 17). Plan section 17 names D1, D2, D3, D8, D15
(ruling R-7, below), D24, D26 and D28 in particular; no other wording of the owner is recorded for them. The lines
below are that list's wording, one per decision, without its "Rec: yes".

- **D1 Name and id:** VHS, id `vhs` (not in the built-in tile list). See "Name" above.
- **D2 Interpretation:** the points (a) to (h) at the top of the plan.
- **D3 One camera:** the CM969 only; the code finds cameras by capability, others "may work, unsupported"; more UVC,
  tablet and CSI cameras later.
- **D4 Capture:** own V4L2 code; no libv4l, GStreamer, libavdevice or the toolkit's camera service.
- **D5 Decode for the live view and MJPEG playback:** TurboJPEG (Depends `libturbojpeg0`) with DCT scaling; stb_image
  fallback; VideoCore hardware decode later if P0 shows the need.
- **D6 Photos on the Zero class and Pi 3A+:** full resolution by mode switch (about 1-1.5 s) plus a Quick photo
  setting; instant 1080p elsewhere and during recordings. **Revised by the owner's ruling of 2026-11-15: see "D6
  ruling" below.**
- **D7 Files:** one folder `~/VHS/` (setting), Cassette-style names (`scene_`, `photo_`), `nodate` until the clock is
  set, mode 0700.
- **D8 Containers:** MKV + AAC for MJPEG, fragmented MP4 + AAC for H.264; FFmpeg as hard Depends from P1 (recording with
  sound and playback both need it).
- **D9 Codec picker:** the badge rules of 4.1, the table of 4.2, the defaults per board, the live encoder watchdog.
  P2: plan 16.3 proposes revisions of D5 and D9 that the owner has not accepted yet (brief 1.2, answer to Q3).
- **D10 H.265 and AV1:** conversion targets on the Pi 4/5 class only, never live, hidden on the Zero class and the
  Pi 3A+.
- **D11 Sound input:** Cassette's list and guards, camera mic first and default, "No sound" as a choice, the mic's
  level left as found and shown as a percentage. P1 camera mic only, the chooser in P2.
- **D12 A/V sync:** the audio clock as master, video timestamps mapped onto it.
- **D13 Convert queue:** inside VHS (in front, or hidden with `run`), no daemon; nice 10 and idle I/O on 2 threads,
  Fast optional; pause above 75 C, optional "only while charging"; disk check; keep the original by default, Replace
  after verification with one confirmation; a crashed job restarts from zero.
- **D14 Long conversions:** show the ETA; above 60 minutes suggest a lower resolution or Fast; above 4 hours show the PC
  alternative.
- **D15 Full-screen playback:** adopt ruling **R-7** as worded in 8.2 and record it in `apps/vhs/docs/decisions.md` and
  the checklist's rulings. See "Ruling R-7" below.
- **D16 Playback decode:** FFmpeg software, hardware H.264 on VideoCore boards and HEVC hardware on the Pi 4/5 where
  the Pi's FFmpeg supports it; audio-master frame dropping with a hint to convert; MJPEG exact seeks, H.264 keyframe
  seeks while scrubbing and exact on release.
- **D17 Audio output:** Vinyl's stack (outputs, per-output volume, Bluetooth, media keys, seek bar).
- **D18 Multitasking:** `X-Background=run`; on hide: finish recordings, release the camera, pause playback, keep
  converting; background recording later. (The answer to Q1 below settles the recording part.)
- **D19 Switch and unplug:** finish the file, notice, reopen by USB identity in the new orientation.
- **D20 Power:** read the Pi's under-voltage alarm when present and give supply or powered-hub advice; ask for L3.
- **D21 Scene actions:** play, convert, rename (Cassette's rules), delete (asks), lock, copy to a mounted drive; photos
  also "Send to Notes". (Send to Notes: see the entry of 2026-11-16 under "Resolved during the build".)
- **D22 Time-lapse** as a recording mode in P3, with the camera idle between shots of 30 s or more.
- **D23 Camera controls:** basic in P2, full in P3, saved per camera and re-applied.
- **D24 Phase order:** the owner's P1-P3 with basic controls moved to P2 and the queue first in P3 (plan 13.1).
- **D25 Launcher requests:** L1 with VHS 1.0, L2 with P3, L3 any time, L4-L6 later; none for full screen.
- **D26 Memory:** accept VmRSS above the 25 MB guideline while recording, playing or converting on the Zero 2 W (as
  Vinyl does with FFmpeg); measure in P1.
- **D27 Screen sizes:** Vinyl's classes (Small, Medium, Portrait with `X-Portrait=320x480`, Square, Large), no
  `X-MinSize`; layouts are the coordinator's design.
- **D28 P0 permissions:** the temporary static ffmpeg and two test tools on zero8, Pi 3A+, Pi 4B, RPI52, HackBerry and
  the tablet (removed after, with a rollback list); a few saved frames; the owner flips the camera.
- **D29 Later items:** QR, document scan, motion, LAN stream and Home Assistant, baby monitor, geotag, magnifier, more
  cameras, each decided on its own after 1.0 (plan section 14).

## Cassette features carried over (D30-D38, owner, 2026-11-14)

The owner: "basically VHS is like cassette for videos (+ it can take photos)". The Controller listed the features of
Cassette 0.3.1 that carry over and the owner placed each (plan 17.1). The owner's answers are quoted; the rest of each
cell is the plan's wording.

| # | Decision | Owner's answer | Release |
|---|---|---|---|
| D30 | **Self-timer** for photos and video (Cassette's Record timer): Off / 3 / 5 / 10 s, a big countdown over the picture, a tap, Esc or the stop key cancels, no beep, a brief flash at zero for a photo. The owner asked for it: "timer to start recording/take photos 3 / 5 / 10 secs" | "Off/3/5/10 s in P1" | P1 |
| D31 | **Camera microphone controls** (Input level, SOFT gain up to +24 dB, Mic mute, Low cut 80 Hz, Limiter, the LED meter with its target zone) | "All of them in P2" | P2 |
| D32 | **Auto-split** of long scenes at 4 GiB (part files, Cassette's `_pN` rule, seamless to a frame or two; Off for ext4 folders) | "In P1, default 4 GiB" | P1 |
| D33 | **Copy a scene to a USB drive**, reusing the mount-on-request code of Vinyl 0.3.0 (udisks, the launcher's polkit rule) | "P1, reuse Vinyl's mount-on-request" | P1 |
| D34 | **Edit** (trim and split: several split points, no dragging, 'save as new files' by default, 'replace original' asks twice; for MJPEG in MKV the cuts need no re-encoding) | "Its own release after P3" | after P3 (0.4.0) |
| D35 | **Merge** scenes (pick in order, only the same codec, size and rate join, keep or delete originals) | "Together with Edit" | with D34 |
| D36 | **Live monitor** (hear the microphone in the headphones while filming) | "Not wanted" | dropped |
| D37 | **Background recording**: foreground only, as Cassette's D10 (the app owns the screen while recording); this replaces the plan's `X-Background=run` for recording | "Foreground only in P1" | P1, revisit on multitasking boards later |
| D38 | **Sound-on lamp** in P1 (a small lamp on the recording screen that lights while the camera microphone delivers a signal above a noise floor; no meter and no gain controls, those come in P2 with D31). The Controller offered it because D31 leaves P1 without any sound level display | "ok for sound on" | P1 |

- The plan's remark under D31 that the P1 recording screen draws a meter without the target zone is overtaken by D38:
  P1 has the lamp and no meter (brief 1.1).
- D37 and the answer to Q1 (below) together: nothing records in the background; on a hide the scene is finished and
  saved.
- Still open in the plan after the owner's answers (plan 17.1): Cassette's scene look (a VHS look of its own, a design
  call of the Controller), the 5x scan and 5 s jump keys in playback, and the take number page. Brief 10 builds
  Left / Right as 5 s and Shift as 30 s seeks in playback; brief 20 leaves the take number page out of P1 (a P2
  candidate). No decision on the look is recorded in the sources of this file.

## D6 ruling (owner, 2026-11-15): Instant / Light

The plan's spike showed the 1080p preview is affordable on every board measured (0.64 core on the Zero 2 W, 0.70 on the
Pi 3A+). The plan proposed a Photo setting with Instant and Light; the owner ruled (plan 16.5): "accepted as
proposed, Instant on boards that previewed 1080p under 0.75 core (RPI52, Pi 4B, palmpi, zero8), Light elsewhere; the
setting is shown in Settings > Photo." No other wording of the owner is recorded.

- **Instant:** the preview streams the Photo size and a photo is the next good frame. **Light:** the preview streams the
  Light stream (the listed MJPEG mode nearest 1280x720 in the Photo size's orientation, at most 1280 on the long side)
  and a photo switches the stream: stop, set the Photo size, start, drop 15 frames, keep one, switch back (brief 4.1
  rule 3). During a recording a photo is the recording's current frame, in both.
- **The "Quick photo" row of the canvas becomes "Photo: Instant / Light"** (settings key `photo_mode`; brief 11 and 20).
  A choice the user stores always wins; absent, the default follows the board's SoC class from a table, never a board
  name: Instant on BCM2712, BCM2711 and BCM2837 (the Pi 5 and CM5, the Pi 4B, the Pi 3A+ and the Zero 2 W), Light
  elsewhere (brief 4.1 rule 4). The ruling named RPI52, Pi 4B, palmpi and zero8; extending Instant to the deck, the
  HackBerry, RPI53 and pi5b because they share those SoCs is the brief's inference, not a measurement. The amd64
  tablet gets Light (not measured).
- On the Logitech C270 (largest mode 1280x960, no 1080p) Light is a real stream switch: see the entry of 2026-11-15
  under "Resolved during the build".

## Ruling R-7: full-screen playback (D15, accepted 2026-11-14; recorded now, used in P2)

The owner accepted D15 with the rest of D1-D29, "as worded" in plan 8.2 (plan section 17). Full-screen playback is P2
(the answer to Q2); 0.1.0 has windowed playback only. The ruling is recorded here, as the plan asks, and goes into the
Design QA checklist's rulings in its next revision (plan 17.1). Why it is needed: a full-screen page without the
toolkit's header and strip fails the checklist's D-02, D-03, D-07, D-08, D-10 and D-12 (plan 8.2); D-28, D-30, D-34 and
D-35 still apply and can be met.

The wording (plan 8.2):

"Full-screen video playback is exempt from the header-band rules (D-02, D-03, D-07, D-08, D-10, D-12). Conditions:
- it is entered only by a deliberate action (a key, a button, a double tap);
- Esc and the overlay's Close always leave full screen (back to the windowed page); the 3 s Esc hold still ends the app;
- every overlay control has a key (Space play/pause, Left/Right seek, Up/Down or +/- volume through the launcher, F
  toggle, Esc leave), and the seek bar works by tap as well as drag;
- the overlay appears on any tap or key and shows volume changes from `status.state`;
- nothing else is drawn when the overlay is hidden."

Whether the live capture view may also go full screen is a separate question (plan 12); R-7 does not cover it. The
canvas board `PlaybackFullscreen` is the P2 reference.

## The whole frame (the Controller's design call, 2026-11-15)

Plan 16.5: "the preview always shows the **whole frame**; a camera preview that crops the field of view misleads
framing." The page takes the smallest TurboJPEG scale whose output covers the picture box, then fits it during the
RGB565 or XRGB8888 conversion (a border to the box where the shape differs). The spike's "auto" crops, which was fine for
measuring.

- Built as brief 4.1 rule 7 says: fit the whole frame inside the picture box with the same aspect ratio; decode at the
  largest denominator d in {1, 2, 4, 8} whose scaled size is still at least the fit size; resample to the fit size
  during the conversion (box filter or bilinear, fixed point), centred, with a border; LVGL never scales. The pixel
  format follows the display (RGB565 on 16-bit panels, XRGB8888 on the Pi 5).
- The same rule fits a photo in the review page and a movie in playback.

## Resolutions of brief section 20

The points the plan and the canvas left open, and how the brief settled them.

| Point | Resolution | Basis |
|---|---|---|
| Recording codec in P1 | MJPEG copy only; detection of the hardware codec nodes built and logged | D24, plan 1.1, canvas "MJPEG"; Q3 (answered, below) |
| Full-screen playback | P2; the canvas board is the reference | D24; Q2 (answered, below) |
| Instant / Light for unmeasured boards | by SoC class (brief 4.1 rule 4); the tablet is Light | plan 4.1 "data per SoC class"; D6 ruling |
| "Quick photo" canvas row | becomes "Photo: Instant / Light" | D6 ruling text |
| Camera discovery | by capability, not by name (the spike matched UGREEN only) | D3, C270 in the test set |
| Camera mic | matched by USB ancestry; `hw:` only; busy means video-only + toast | C14 (separate card), plan 3.6 |
| AAC rate | the card's (16 kHz on the CM969), 64 kbit/s at <= 24 kHz | P0-b / P0-f; D8 |
| Journal and repair | in P1 (plan 13.3 lists them); power-pull test optional | plan 13.3 |
| Parts | separate rows and files, Cassette labels | Cassette precedent |
| Counter and prefix | one counter for scenes and photos; prefix for movies only, photos `photo` | canvas names |
| Seconds in names | `YYYYMMDD-HHMMSS` | canvas, plan 6 |
| Foreign files | listed; rename refused | Cassette precedent |
| Camera while off the Capture page | released | CPU on the slow boards |
| Playback demux | two demuxers (Vinyl's decoder unchanged for audio) | simplest reuse; checked at G5 |
| No libswscale | own YUV-to-RGB with fit | not in plan 13.3 Depends |
| HEVC in P1 | FFmpeg software; drop rule + notice on slow boards | P0-m numbers; DRM hwaccel is P2 (plan 16.4) |
| Test hooks | hidden `split_mib`, `min_free_mb` | Cassette's `split_bytes` override precedent |
| Out of P1 | burst, 60 fps, take-number page (P2 candidate), shutter beep, YUYV recording, PCM option, Eject button, automatic Instant-to-Light fallback | not in the owner's P1 lists or the canvas; quality bar "main path first" |
| Send to Notes | optional end of M6 (then hidden until built: see the entry of 2026-11-16 below) | D21 accepted, canvas shows it, but it is not in the plan's P1 tier |
| `X-MinSize` | none | D27 (Vinyl declares 480x320; D27 chose none for VHS) |

## Owner answers to Q1-Q3 (2026-11-15, final)

Brief 21 asked three questions; the owner's answers, in the brief's words:

- **Q1 (D37 "foreground only"): what happens on Super or three fingers during a recording?** Options: (a)
  `X-Background=run`: the scene is finished and saved, VHS hides with the camera released and comes back live; (b)
  Cassette's way, no `X-Background`: Super does nothing and three fingers freeze VHS mid-scene behind a "Close VHS?"
  sheet. Answer: "D37: Super or three fingers during a recording = finish and save the scene, hide with the camera
  released, come back live (`X-Background=run`)." Built that way: the `.desktop` has `X-Background=run`. Why not freeze
  or none (brief 13): `freeze` SIGSTOPs the writer right after the ack, mid-trailer; with no `X-Background` three
  fingers freeze VHS mid-scene and the file has a gap or depends on SIGTERM handling. SIGTERM finishing the file is
  built either way.
- **Q2: full-screen playback.** The canvas drew it among the P1 screens, but D24 places it in P2. Answer: "Full-screen
  playback stays in P2 (D24)."
- **Q3: hardware H.264 recording on the Zero 2 W, Pi 3A+ and Pi 4B.** Answer: "P1 records MJPEG copy only; hardware
  H.264 is P2 (after D5/D9 revisions are accepted)."

## Later (not built)

From brief 1.2; none of these is in 0.1.0.

- **P2 (0.2.0):** the codec picker with badges (D9); H.264 recording in fragmented MP4 (hardware `h264_v4l2m2m` on the
  Zero 2 W, Pi 3A+ and Pi 4B, x264 elsewhere); the live encoder watchdog; the sound input chooser (USB and Bluetooth
  mics, server routing, "No sound" as a choice); the microphone controls (D31: level, SOFT gain, mute, low cut,
  limiter, the LED meter with its target zone); full-screen playback with the tap overlay (R-7); basic camera controls
  (exposure, white balance, zoom, power line) saved per camera; hardware decode (H.264 `h264_v4l2m2m`, HEVC through the
  DRM hwaccel); the owner's acceptance of the D5/D9 revisions of plan 16.3. Zoom (Up / Down, +/-) and F come with them.
- **P3 (0.3.0):** the convert queue; time-lapse; the full controls page.
- **0.4.0:** Edit (trim, split) and Merge (D34, D35).
- **Later or dropped:** QR, document scan, motion clips, LAN stream and Home Assistant, baby monitor, geotag, magnifier,
  CSI and other cameras, the launcher requests L1-L6, background recording. The live monitor is dropped (D36).
- **Not in P1 (settled in the table above):** burst; 60 fps modes; a take-number settings page; a shutter beep;
  recording from YUYV-only cameras; a PCM audio option; an Eject button; an automatic fallback from Instant to Light.

## Resolved during the build

| Date | Point | Resolution | By |
|---|---|---|---|
| 2026-11-15 | C270 and the Light rule (brief 4.1 rule 3) | Kept exactly as rule 3 reads: Light streams the listed MJPEG mode nearest 1280x720 in the Photo size's orientation with at most 1280 on the long side. On the Logitech C270 that is 1280x720 while its Photo size (the largest mode) is 1280x960, so Light is a real stream switch there. The brief's note "Instant = Light, Light-like by construction" is about cost, not the rule. Instant stays the default by SoC class, so the C270's default behaves as 1280x960 (the preview streams the Photo size). | Controller, G1 review |
| 2026-11-15 | Capture page in the Square class (480x480, 720x720) | The side column and the text block left the 480x480 picture far too small: in the layout service's Square class the buttons go in one row under the picture (Photo / Video, the shutter, Scenes, Settings, each TARGET high) and the picture takes the panel's width (432x243 at 480x480, 8 px/mm; 672x378 at 720x720). 640x480 (4:3, not Square) keeps the column: the row would give it a smaller picture. The canvas sizes (480x320, 320x480) are unchanged. | Controller, G1 review |
| 2026-11-15 | Settings in M2 | The Settings page is M6: until then Photo (`photo_mode`), Photo size and the self-timer (`self_timer_s`) are read from `~/.config/vhs/settings.json` only. M6 built the page and docs/SETTINGS.md. | Controller, M2 brief |
| 2026-11-15 | REC start indicator (owner idea, camcorder style; M4 item 1) | From the REC press (or the self-timer's zero) until the first frame is written the REC tag's red dot blinks, 500 ms on / 500 ms off starting lit (app/rec_indicator.hpp: the phase from a passed-in clock, the UI's frame timer drives it); the tag reads "REC 00:00:00", Sound on is hidden, Photo now is dimmed and inert. At the first written frame the dot is solid and the timer runs. The stop button works during the start: with nothing written the empty file and its journal are removed (no row, no toast); with frames written it is a normal stop. A hide ends the recording, so the blink never applies after a show or reopen; no new text. | Controller, G3 |
| 2026-11-15 | REC start delay (M4 item 2) | One `[vhs] rec-start:` line per REC: stream close, reopen, mode set, controls, buffers + STREAMON, first camera frame, warm-up (15 frames), mic open and writer open (both run while the stream switches), first frame written. A mode change now switches on the open device (STREAMOFF, REQBUFS 0, S_FMT, S_PARM, new buffers, STREAMON; the controls kept) instead of closing and reopening it; any refusal falls back to the full reopen. The warm-up stays 15 frames (no evidence for less). | Controller, G3 |
| 2026-11-15 | Mic log on a normal stop (M4 item 3) | A user stop no longer logs "the microphone stopped (none)"; the line is for a real microphone loss only, with its reason. | Controller, G3 |
| 2026-11-15 | Preview stream per mode (owner; replaces brief 4.1 rules 5 / 6 for the preview) | Video mode previews the Video size stream (default 1280x720); Photo mode previews the Photo size (Instant) or the Light stream (Light). No mode picking by window size. Tab switches the stream (in place; the last picture stays until the new one comes, the existing behaviour). R in Video mode needs no switch, so the scene starts from a warm stream; R in Photo mode still switches (the rec-start line says which). A photo during a recording ("Photo now") stays the recording's current frame. | Owner via the Controller, milestone 5 |
| 2026-11-16 | The drops toast (G6 item 1) | It auto-hides after the toasts' 4 s (NoticeQueue) and fires again only after a new 2 s of continuous drops that start after it hid (DropWindow ignores drops for 4 s after it fired). It appeared on the build box because of the clock bug below, not the harness or a missing sound device. | Controller, G6 |
| 2026-11-16 | Skipping playback on the boards (owner, G5 build; Pi 5 "337 dropped late, 192 not shown" in 24 s, CPU 0.15 core) | Cause: with sound, the picture's clock was the sound's heard position as play_step() last read it, and play_step() runs on the 250 ms status timer: the clock stood still for 250 ms, then jumped 250 ms. At each jump the presenter skipped the due pictures ("not shown") and the movie thread dropped the frames more than a period behind ("dropped late"); the unit test called play_step() every few ms and never saw it. Fix: the picture's clock is computed at every call (monotonic) and steered toward the sound (a difference over 300 ms moves it at once, a smaller one is taken out at most 5 % faster or slower); it waits at 0 (or a seek's target) until the first picture is decoded; the sound steers only after a 1 s window found its position moving at real time within 15 % (three bad windows: never for that movie) and never on the sound server's null sink (Dummy Output); a picture up to two frame periods late is still shown, the drop rule drops only beyond two periods. A stats line once a second: clock, the sound's position and delay, the clock's mode and rate, the shown pts, shown / not shown / dropped late, decode ms, queue. Build box, fake outputs (real time, a stepping delay, an instant sink, the null sink), the app's cadence: 0 dropped late, 0 not shown in 5 s (before: the harness's 60 dropped late, 36 not shown in 8 s). | Controller, G6 |
| 2026-11-16 | First use of a silent output (owner, Pi 4B mixer at 0 %) | An output (a card's mixer or a sink) found at 0 % or muted for which VHS has no line in output-levels starts at the level nearest 50 % and the volume line reads "Volume 50% (was off)"; a level above 0 is kept as found. Either way the output's level goes into output-levels (and at every press of "-" / "+"), so a silent output known to VHS is left alone later. | Controller, G6 |
| 2026-11-16 | "Send to Notes" row (D21's photo action; brief 9.4, optional) | Hidden in the options sheet until the action is built; it is a P2 candidate. This replaces the M6 provisional row ("the sheet's row still shows (canvas) and only logs"). | Owner via the Controller, G6 |
| 2026-11-16 | Tap rule in Settings | The Settings rows keep the toolkit's two-tap rule: a tap selects a row, a tap on the selected row opens it (cp0::ui::CompactList; Vinyl's own pages act on the first tap). Owner ruling; it replaces the M6 provisional row "Tap rule in Settings". | Owner via the Controller, G6 |
| 2026-11-16 | The icon | Drawn by the Controller, the owner picked the camcorder: a 100x100 RGBA PNG, byte-identical in `icon.png` and `root/usr/share/APPLaunch/share/images/vhs.png` (installed at M7; the spike's placeholder is gone; brief 12.4 item 8). | Owner via the Controller, G6 / M7 |
| 2026-11-16 | A cancelled copy's empty folder | The empty `VHS/` folder on the drive is removed when the copy made it and it is still empty (the `.part` is deleted by the cancel, as before). | Owner via the Controller, G6 |

## Provisional defaults (for the Controller at the gates)

What each milestone's build does where the brief or the canvas is silent, newest first. The Controller confirms or
changes each at its gate; none is an owner question.

### Provisional in M6 (for the Controller at G6)

| Point | What the build does now | Basis |
|---|---|---|
| Settings rows | the toolkit's list (cp0::ui::CompactList; LIST_ROW rows: the canvas's 34 px at 480x320 until 0.4.0 draft 1, comfortable ROW rows since the owner's ruling of 2026-12-04, see "One text size per kind of row") under the canvas's head line; a row's value grey, then the chevron (Edit); Playback output without a chevron (canvas), drawn with Info's look though it opens Vinyl's chooser | canvas Settings-480x320 |
| Pick lists | the choices replace the rows under the row's name in capitals ("SELF-TIMER", "PHOTO SIZE" ...), Vinyl's dots (white, the chosen one blue); a choice applies and closes the list; Esc closes it unchanged | Vinyl's pick list (owner-approved 2026-11-13) |
| Folder choices | the current folder and `~/VHS` (Cassette's rule) | brief 11 |
| Photo size / Video size without a camera | the stored or last selected size only; "Largest" when nothing is known | brief 11 |
| Name prefix box | the rename's text box, title "Name prefix", label "Prefix"; refused: "Not saved: <the rename's reason>." | Cassette's prefix rule |
| Settings and the camera | opening Settings releases the camera (as Scenes does); leaving it reopens it with the new values | brief 11 "apply at the next open" |
| Toast on Settings | the Scenes page's place (the panel's bottom) | no canvas toast there |
| Drive list | "Copy to which drive?" over the dimmed list; Vinyl's row values ("not mounted", "<size>, mounted", "mounted by VHS"); a tap or Enter picks; Esc or a tap outside closes it | brief 12.4 item 5 |
| Copy notices | "No USB drive found.", "Copied to SANDISK."; Vinyl's "Mounting SANDISK...", "Could not mount it: <reason>.", "Drives need the udisks2 package."; "Not copied: <reason>." | brief 9.3, Vinyl |
| A name already on the drive | refused: "Not copied: a file of that name is on the drive." (no "(2)" names) | brief 9.3 is silent |
| Copy dialog keys | Esc and Enter press Cancel (the toolkit's Dialog with one button); a tap outside does nothing | toolkit Dialog |
| Cancel button height | at least TARGET (the canvas's 34u is under the touch rule) | harness touch rule |
| Settings head line | the list's section row (upper case, grey) cut with dots where it does not fit: the canvas's head read "VHS SETTINGS. SOUND: THE CAMERA MICROPHONE (CONTROLS IN P2)", which the section font cut with dots; since 0.1.2 (Sound input is a row) it reads "VHS SETTINGS" | canvas Settings-480x320 |
| Copy progress before the size is known | "Preparing" for the first moment, then "630 MB of 1.4 GB, about 40 s left" ("almost done" under 1 s) | canvas CopyToUsb |
| Copy dialog on narrow panels | the canvas's places; a line that wraps to more rows moves the bar, the bytes line and Cancel down | brief 12.4 item 7 |
| Volume line after a first use | "Volume 50% (was off)" until the next press of "-" / "+" | G6 owner item |

### Provisional in milestone 5 (for the Controller at G5)

| Point | What the build does now | Basis |
|---|---|---|
| "Cannot be played" toast | "This video cannot be played." (no decoder, a pixel format the own converter does not take, a file that does not open) | brief 4.4 "wording: Controller" |
| Space on Playback | pauses / plays (Vinyl's habit); Left / Right 5 s, Shift 30 s (brief) | brief 12.3 has no playback row for Space |
| Volume line without an output | "Volume" alone (no percent) while the engine has no output (the harness, a board without sound) | canvas "Volume 72%" |
| The end of a movie | pauses on the last frame; Play starts again from the beginning | Vinyl's QueueEnd pause |
| "-" and "+" height | at least TARGET (the canvas's 40u is under the 44u touch rule); "Volume" moves 4u down | harness touch rule |
| Playback in the undrawn classes | portrait / square: one row under the picture (Pause half, "-" and "+" a quarter each), then volume, seek bar, times, name | brief 12.4 item 7 |
| Toast place on Playback | over the picture's bottom (the seek bar, the times and the name stay readable) | no canvas toast there |
| Output setting | Settings > Playback output read from settings.json (`output`, Vinyl's target string) until the Settings page (M6) | coordinator, milestone 5 |

## The Square class layout (2026-11-17)

The owner, on the HackBerry (720x720, 6.68 px/mm, touch target 47 px): the texts were far too small (the hint line 11 px,
1.6 mm) and the lower 40 percent of the panel was empty; the owner asked for a proposed layout, and the Controller drew a
design canvas of six boards at 720x720 (live view, recording, Scenes, playback, options sheet, Settings). This build
implements the canvas as drawn; the owner has not commented on it yet, so everything here is the canvas's, not a ruling.

- **Cause:** the layouts scale by `u = TARGET / 44`, the 480x320 canvas's unit. At a 47 px target `u` is 1.07, so the type
  stayed at the canvas's 10 to 14 px (1.5 to 2.1 mm at 6.7 px/mm) while the Square panel is 720 px across: the picture,
  16:9 and a multiple of 16, was 624 px wide and the lower 40 percent held nothing.
- **Rule for the Square class only:** `k = min(w, h) / 720` (kept between 0.4 and 2.5); every size is the canvas's 720x720
  px times `k`, rounded. Type: 20 px at 720 as the smallest, 24 body, 26 buttons, 28 to 34 names and the REC time; below
  720 in proportion, never under 12 px (13 px at 480x480). Targets: 56 px times `k`, never under the launcher's TARGET
  (so at 480x480 the buttons are TARGET high and the control row grows to hold two of them). The older pages that still
  scale by `u` (the copy dialog, the toast, the NoCamera block, the review) get `u = 2k` in this class, which doubles their
  canvas-480 sizes (11 to 14 px become 22 to 28 at 720). The other classes keep `u = TARGET / 44` and are unchanged
  (checked by comparing the harness's PNGs of the 480x320, 320x480, 640x480, 800x480, 480x800 and 480x640 sizes before and
  after).
- **Live view:** picture box the panel's width, 688x440 at 720 (the frame is centred in it, pillarboxed); one control row
  120 px high: Photo and Video as two stacked 56 px buttons (the chosen one grey with an amber ring), the 120 px shutter,
  Scenes (with its count beside it, "Scenes 7") and Settings stacked; a 40 px status line under it. Recording: the REC tag (34 px,
  26 px dot) at the top left, the Sound-on lamp at the top right, "Photo now" as a 270x120 button in the left column.
- **Scenes:** filter chips 56 px (equal width: the layout code cannot measure text), "N scenes" at the right, rows 92 px
  (a 96 px pitch) with a 104x78 thumbnail, a 26 px name, a 20 px detail line, the date at the right and the "locked"
  mark after the name; the hint line under the list. **Options sheet:** across the panel's bottom, five rows of 72 px
  (76 px pitch), 28 px labels, 22 px key letters in `#4A4535` (darker than the other classes' `#6B6552`, for contrast), the
  name and its detail in the header, no note line. **Playback:** picture 688x400, name line (the codec at the right), a
  seek row (times 24 px at both ends, a 56 px touch area, a 32 px knob), Pause 230x80, volume buttons 80x80 with "Volume N%".
  **Settings:** rows 68 px, labels 26 px, values 24 px, a 30 px "SETTINGS" head, the hint line at the bottom.
- **Not on the canvas, scaled the same way (provisional):** the photo review (the picture as the live view's, Previous /
  Next / Delete 80 px high under it, the name at 28 px, the note 22 px); the copy dialog, the delete question, the toast
  (24 px, 56 px high, over the picture's bottom), the countdown (a 192 px ring, a 104 px number, Cancel in Scenes' place),
  the NoCamera page (36 px title, 26 px text, 22 px hint); the status line's texts for the countdown ("Photo in 3 s" and
  "A tap, Esc or Stop cancels"), the turned camera ("The camera switch was moved" and "Back in about 3 s") and the
  recording ("MJPEG 720p - 148 MB written", "2 h 10 min left on disk").
- **Departures from the canvas** (the toolkit or the code cannot do them, or the other classes' rules say otherwise):
  the Scenes rows have no chevron (the canvas draws none; the owner's row-affordance rule would add one); "locked" sits
  after the name, not under the date; the filter chips have one width; the sheet's highlighted row spans the sheet,
  not 12 px inside it; the Settings head is the toolkit's grey upper-case section line, not 30 px white bold; the toolkit's
  list draws its own chevrons; the font has one weight (the canvas's 600 weight is not used) and no middle dot, so the canvas's "Â·" is a hyphen ("C270 HD WEBCAM - MJPEG") and the Scenes count is grey beside the name; the status line's key hints fall back to "Space - Tab - R" when the camera's name and the full hints do not fit one line.
- **Tests:** `tests/test_layout.cpp` (the canvas's numbers at 720x720; the invariants of every page at 480, 640, 720, 800
  and 1024 squares and five touch targets); the host scenes `*-square.scene` at 720x720 (6.68 px/mm), 640x640 and 480x480;
  board tests B33 to B38.

## The camera and sound input choosers (0.1.2, 2026-11-21)

The owner's report of 2026-11-21 on the Panasonic FZ-M1 (amd64, Armbian / Ubuntu 26.04, desktop launcher): VHS works with
the front camera but there is no way to switch to the back one, and it does not use the integrated microphone, which
Cassette can. Facts read on the tablet (coordinator): two UVC cameras on the internal hub, `USB FHD Webcam` (13d3:5224, no
serial, port 9.3, nodes video0 capture + video1 metadata) and `USB2.0 Camera` (5986:0656, no serial, port 9.4, video2 +
video3), neither with an audio function and no front / back label anywhere; one ALSA capture card, `HDA Intel PCH` (id
`PCH`, ALC256 Analog). The plan's P2 "sound input chooser" (D11: Cassette's list and guards, camera mic first and default,
"No sound" as a choice) is pulled forward for ALSA cards; Bluetooth inputs are still P2.

The old notes: nothing in `decisions.md` or `BOARD-TESTS.md` says that two cameras on one board were examined (D3 is "one
camera, the CM969"; row 4C of the board table is a second camera model). What exists is code: `pick_camera` takes the
remembered identity (`camera_id`), else the first by-id name, and the settings remembered the last camera used. This build
adds the user's choice on top of that. Everything below is the build's, not an owner ruling, until the owner says so.

| Point | What the build does | Basis |
|---|---|---|
| Which nodes are cameras | a node whose `device_caps` has VIDEO_CAPTURE and STREAMING (not M2M) and that lists MJPG or YUYV; the by-id `-video-index0` links, then the `uvcvideo` nodes of index 0; a metadata node (index 1) and a second node of one device are never candidates (one row per id) | D3 "by capability"; the FZ-M1's even / odd node pairs |
| Identity | `CamIdentity::stable_key()`: `vid:pid:serial`, else `vid:pid@usb-path`, else `sys:<sysfs device path>` for a node that is not USB; never `/dev/videoN` (D-15) | brief 3.4, identity.hpp |
| Name | the USB product, else the card; `X: X` is cut to `X`. Twins: "(front)" / "(back)" / "(external)" when every twin reports `V4L2_CID_CAMERA_ORIENTATION`, else "(USB 9.3)" when every twin has a distinct port, else "#1", "#2". The FZ-M1 needs none: its names differ | coordinator's note |
| Settings > Camera | the first row; a pick list scanned when Settings opens; a choice is remembered at once and the camera opens when Settings closes | two-tap rule |
| The chip | a button over the picture's top right (the format chip is at the top left), TARGET high at least (Square: 52 px at 720 times k), as wide as the name up to half the picture; only while the live view runs with two or more cameras; hidden while recording and during the countdown. A tap takes the next camera (with three or more it cycles); C does the same from the keyboard. The status line / note says "C changes the camera." only then, so the single-camera layouts are byte-identical to 0.1.1 | the brief's "follow the existing layout classes" |
| Switching | `Capture::reopen()`: the old stream is closed cleanly, the finder is told the new preference, the new camera opens with its best mode (or its stored sizes). Refused while recording ("Stop the recording to change the camera.") or counting down ("Cancel the self-timer to change the camera.") | brief |
| Remembered camera missing | with two or more cameras present the first one is used, `camera_id` stays, and the toast "<name> is not plugged in: using <name>." comes once per run. With one camera present it is used and remembered silently (0.1.1's behaviour: swapping the only camera needs no toast) | brief; "Pi with one camera unchanged" |
| Sizes per camera | `camera_sizes` by id; photo_size / video_size mirror the camera in use; a camera with no entry takes its best mode; a stored size the camera does not list falls to the nearest (existing `remap_size`) | brief |
| Settings > Sound input | Automatic, every ALSA capture card (labels distinct: the USB port or by-id tail when names repeat; value "Built-in" or "USB"), No sound | D11, Cassette |
| Automatic | the camera's own card (USB ancestry, `hw:` only, busy = video only, as 0.1.1), else the first capture card, else no sound with 0.1.1's toast | brief |
| Opening a card | Cassette's `hw:` policy with 16-bit wanted (a card with only 32 or 24-bit formats is cut to 16 bits: new conversions in the copied open_policy); refused by `hw:` for a reason other than busy: `plughw:` at 48 kHz stereo; busy: the sound server's `default` device at 48 kHz (a desktop session's PipeWire holds the built-in card). Mono is kept mono: the recorder and AAC take any channel count | brief, coordinator's "plughw" note |
| A chosen card that fails | the toast "Sound input <name> failed: <reason>." and nothing is recorded; Automatic never blocks (video only + a toast, as the camera microphone did). A stored card that is gone: Automatic, with a toast. No sound: silent, no toast | brief |
| Not done | Bluetooth inputs, the mic controls (D31), a non-UVC platform camera (not listed; see the README) | scope |

## Exposure row, 8 MP photo size and focus wait (0.1.2 draft 2, 2026-11-21)

The owner's tablet tests (FZ-M1): the back camera (USB2.0 Camera, 9.4) offers MJPG 3264x2448 / 2592x1944 / 2048x1536 at 15 fps
and 1600x1200 / 1920x1080 at 30; it has `auto_exposure` (Manual Mode, Aperture Priority) and `exposure_time_absolute` 50..10000
(100 us, default 166); the front camera (USB FHD Webcam) has no exposure, gain or white-balance controls. UVC in automatic mode
reports a stale `exposure_time_absolute` (measured), so "auto x 2^N" cannot be computed from the control. Everything below is
the build's, not an owner ruling.

| Point | What the build does | Basis |
|---|---|---|
| Stop set | **-2, -1, Auto, +1, +2** with Auto in the middle (0 = Auto): [-] label [+], so the stepper walks through Auto and the label brings it back with one tap. Two stops each way cover the measured range (auto picked about 1000 of 50..10000) | the least confusing set: no "0" next to "Auto" |
| Where | over the picture's bottom, centred, at the camera chip's inset, every part TARGET high (the chip is at the top, so the two never meet); in the keypad group; `-` `+` (`=`) `0` keys in Photo mode | same style as the camera chip |
| When | Photo mode, live, not recording, not counting down, and the camera passes the capability test (menu has Manual Mode, `exposure_time_absolute` writable, range sane); a camera that fails it gets no row and no write | brief |
| Metering | L0 = mean luma of the live picture (about every 4th pixel of every 4th row of the decoded picture, BT.601) when the user leaves Auto, kept until Auto; target = L0 x 2^N kept in 8..245; manual shutter by `next = cur x target / luma` (x4 at most), then the secant through the last two (value, luma) pairs; done within 8 % (or 2 levels), or at the control's end, or after 6 steps or 10 s. A luma only counts when its frame is at least 5 frames after the write (frame sequence of the capture thread) | measured: luma 10 / 17 / 25 / 47 / 80 / 137 at 50 / 100 / 166 / 400 / 1000 / 3000 |
| Threads | the capture thread writes the controls (a request, then again after every start of streaming); the LVGL thread only sets the request and reads the picture's luma; nothing blocks the UI. A stop from another stop starts from the last value x 2^(difference) | brief |
| Persistence | per camera and per run, not stored in the settings: kept through the Photo size switch (the shutter is written again after each STREAMON), Photo / Video and a reopen; another camera opening (or the finder's fallback) brings Auto; close leaves the camera on Aperture Priority. In Video mode the row is hidden but the stop stays: the chip reads "EV +1" in both modes | brief: "choose and document" |
| Photo | the same manual value as the preview, written again after the switch to the photo size (a photo is not darker or brighter than the preview; the 15-frame warm-up covers the camera taking it) | brief |
| Photo size row | every MJPEG size at any rate (a 15 fps size runs at its highest listed rate), "3264x2448 (8 MP)" from 3 MP up; the default is still the largest at 30 fps (so no board starts to preview at 15 fps unasked); the Video size row is unchanged (30 fps sizes) | brief |
| Refused size | a held size (the Light photo's) that S_FMT, REQBUFS or STREAMON refuses (any error, EBUSY and ENOSPC included) falls back on the open device to the next smaller listed MJPEG size (by area, up to 8 tries); the photo is taken there and the toast says so; the refusals are forgotten at release and the preview comes back | brief |
| Instant and focus | the focus wait applies to Instant too, but a stream that has been warm has settled sizes, so Instant loses nothing; it can wait (up to 1.5 s) only when the autofocus is moving. Sizes of the last 6 frames within 5 % of their mean = settled. A camera without `focus_automatic_continuous` never waits. No manual focus (owner) | brief |

### Draft 3: a smooth preview at +1 and +2 (2026-11-21)

The owner found the preview laggy with **+**. Audit of our code first: the controls are written by the capture thread (a few
ioctls of a few ms between two frames), the LVGL thread only sets a request under a mutex and reads one luma, the luma of a
picture is a sample of about 4,400 pixels per decoded frame, the loop writes only when a new luma asks for it (at most 6 times),
and the stream is not restarted for a stop. Nothing blocks the UI or the capture. What was left is the camera's own physics: the
back camera's automatic exposure in a dim room is already about 100 ms (10 fps), +1 = 200 ms and +2 = 400 ms, and each step of
the loop needed 5 frames to show up, so at 2-5 fps one step took 1-2 s and the loop hunted for 6-12 s (jumping picture). So the
lag is inherent to a long shutter, and the loop made it last longer. Draft 3 splits preview and photo.

| Point | What the build does | Basis |
|---|---|---|
| Preview cap | the preview's shutter never goes past `kPreviewShutterCap` = 660 (66 ms, about 15 frames a second); a camera whose control starts above it uses its minimum | owner: smooth preview |
| Gain | when the camera has a gain control (the tablet: 0..128, default 64) the preview makes up what the cap takes away with it: shutter at the cap, gain raised; the gain's multiplier is not assumed: at the first need the loop measures the luma at the cap with the default gain and with the largest (2 samples) and takes the ratio as the multiplier of the largest gain, linear in between; the effective exposure is shutter x multiplier | measured, per camera and per run |
| Loop | the same loop (5 frames per step, at most 6 steps, within 8 %, the secant), on the effective exposure and the PREVIEW's luma; at 15 fps a step is about 0.4 s | brief |
| Photo | the true shutter (the effective exposure the target needs) with the default gain is written when the photo is taken (Instant: at the press; Light: with the switch to the photo size), the photo waits 5 frames (at most 4 s) for it, and the preview's shutter and gain are written again at once when the frame is taken (or the photo is cancelled or fails) | brief |
| Trade-off | the preview is an approximation of the photo: it matches the luma target as far as the gain reaches (a gain of 128 is often 2x or less, so about one stop beyond the cap; the journal says "at the end of the shutter cap and the gain: the preview is dimmer than the photo will be"); the photo's shutter is exact where the preview reached the target and a linear extrapolation where it did not (a camera that is less than linear at long shutters, like the tablet's, gives a photo a little darker than the target); the photo takes 1-2 s longer at +2 (the frames of a long shutter are slow) | honest limit |
| No gain control | the preview is capped without compensation (as bright as the cap allows); the photo still gets the true shutter | brief |
| Gain restore | the gain read at open goes back when Auto comes back and at close (written while Manual is still on: it is inactive in automatic modes); a gain that is not touched (stops of -1, -2, or +1 within the cap) is never written | safety |
| On screen | nothing: the preview is not marked (no layout room asked for) | not required |

### Provisional in M4 (for the Controller at G4)

| Point | What the build does now | Basis |
|---|---|---|
| Empty Scenes page | one grey line: "No scenes yet. Record with R or take a photo with Space." | no canvas board; brief 12.4 item 3 |
| Head count | "SCENES, N" counts the whole folder, whatever the filter | canvas "SCENES, 14" |
| Toast place on Scenes | the toast line at the panel's bottom | the canvas draws toasts on the Capture page only |
| Tab on Scenes | the next filter (All, Movies, Photos) | brief 12.3 has no filter key |
| Sheet "Lock" on a locked file | reads "Unlock" | brief 9.2 "toggles" |
| Rename on a photo | refused: "Not renamed: photos keep the name photo." (the grammar keeps photos "photo") | brief 8 |
| Refusal toasts | "Not renamed: <Cassette's reason>.", "Not deleted: the file is locked." | Cassette's pattern |
| Delete question | "Delete this scene?" / "Delete this photo?" with "Y = Delete, Enter or Esc = Cancel" | M2's photo dialog |
| Play on a movie, Copy, Send to Notes | log only until milestone 5 (playback) and M6 (copy, notes) | milestones |
| Thumbnails of other codecs | none until milestone 5 (FFmpeg's decoder comes with playback): the empty box | brief 9.1, milestone order |
| Tap rule on rows | a tap selects, a tap on the selected row opens (the toolkit's list rule) | cp0::ui::CompactList |

### Provisional in M3 (for the Controller at G3)

| Point | What the build does now | Basis |
|---|---|---|
| Toast texts not on the canvas | "Camera microphone busy: recording without sound." (the brief's example), "No camera microphone: recording without sound.", "Camera microphone failed: recording without sound.", "Recording needs a camera that sends MJPEG.", "Recording needs FFmpeg: its libraries are missing.", "Recording stopped: <reason>." | brief 5.4 "wording: Controller", 12.4 item 3 |
| Sound-on lamp while off | the tag is hidden while the lamp is off (and never drawn without a microphone); the canvas draws only the lit state | canvas Recording-480x320, brief 6.6 |
| Recording note without a microphone | "MJPEG 720p without sound. Stop with R, Space or the red button; it asks nothing and saves the scene." (the canvas's note with "without sound") | canvas note, brief 12.4 item 3 |
| Size and time left before the rate is known | the size alone ("4.2 MB") for the first 2 s; then "1.4 GB, 3 h 20 min left" | brief 6.4 (rate over the last 10 s) |
| R in Photo mode | starts a scene in either mode (canvas: "R records"); the Photo / Video mode is kept: after the stop Space takes photos again | brief 12.3 |
| Self-timer and R | the self-timer runs before every video start (R, Space in Video mode, the red shutter); "Video in N s" | brief 6.7, D30 |
| "Camera turned: recording stopped" | a loss stops the scene at once ("Camera unplugged." with the loss); the turned toast follows when the camera comes back turned within 15 s | brief 5.5 |
| Scenes and Settings while recording | dimmed (canvas) and they do nothing | canvas Recording-480x320 |
| Startup repair | the repair (record/journal.*) is built and tested; running it at start on the scenes worker is the M4 "startup repair hookup" | brief section 18, M4 row |

## Design QA for the 0.1.3 publish (2026-11-30)

- **2026-11-30: the app design QA is waived for this publish (owner).** The app design QA
  (`docs/dev/checklists/app-design.md` in the launcher repo) was not run for 0.1.3 and is waived for this publish. To the
  Controller's question about the publish gate the owner chose the option "Quick checks, waive QA", described to them
  as: "You run the 5 short checks on seveninch (installed already) while the launcher builds, and waive design QA for
  this publish since no screen design changed. I record your waiver in the publish PR."

## Not tested on a board at the 0.3.0 release (2026-12-03)

Full-screen playback was board-tested on **one Pi 4B (800x480, a 7-inch panel), by key**: the Controller-led run found one failure
(an MJPEG scene paused or ended in the windowed player and then F kept the windowed picture; fixed, see "The paused-frame bug"), and
the retest of the fixed build passed (paused and ended with F for MJPEG and H.264, the scrub test, the Esc hold, Alt+Tab, the CPU).
These were **not tested on any board**, and the release goes out with that gap:

- all touch: the double tap on the picture, the seek bar by tap and by drag, the Close cross and its tap area, the Full screen
  button (B58); the owner's touch tests are pending;
- a 2 minute run of the sound across many switches in and out of full screen (the scenes ran 21 to 30 s);
- the overlay's output-name line (the second line under the level);
- the Pi 3A+, the Zero 2 W, the Pi 5, the HackBerry and every other board and screen size (B60 and the portrait and Square layouts of
  full screen ran in the PC harness only);
- ASan and TSan were not re-run on the final seek fix (they were clean on the build before it);
- the launcher's volume reading in full screen (B59) beyond what the Controller's run showed.

## Not tested on a board at the 0.2.0 publish (2026-12-03)

0.2.0 was published after a board test on one Pi 4B (seveninch: hardware H.264 720p at 4 Mbit/s, a playable MP4, a 30 minute
recording without throttling, a scene cut by a power pull repaired). Hardware H.264 was verified on that Pi 4B only. These were
**not tested on any board**, and the publish goes out with that gap:

- touch on the Format page (B54);
- the "Recording is falling behind" dialog, Cancel and Switch (B53);
- the Borderline and Too slow rows (B16, on a Pi 3A+ and a Zero 2 W): their badges are the measured numbers of the plan (16.3);
- the clap and sound sync of B13 (video and sound within about a frame);
- the x264 path on a Pi 5 and a HackBerry;
- the YUYV path (the Zero 2 W's 640x480 default, recorded without decoding);
- builds against FFmpeg 7.x headers.
