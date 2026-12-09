/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, GPX tracks (0.6.0, P4 phase B): every decision and every text of the Tracks pages that is not drawing: the numbers as the pages show them (the
 * Units setting decides km or mi), the list rows and their detail line, the track page's card, the Recording page's tiles and status, the chip's words, the
 * start rules and refusals, the Stop / leave / return / trouble dialogs, the import preview and the export file names. Pure (no LVGL, no engine, no disk), unit
 * tested (tests/test_tracks_page.cpp); src/ui/atlas_tracks*.cpp only draws what these return.
 */
#pragma once

#include "places_model.hpp"
#include "settings.hpp"
#include "tracks_recorder.hpp"
#include "tracks_store.hpp"
#include "tracks_text.hpp"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace atlas {

/* ---------------------------------------------------------------------------------------------------- numbers */

/* "420 m", "3.42 km", "11.8 km", "132 km"; miles: "420 ft" up to 0.1 mi, then "2.13 mi", "11.8 mi", "132 mi" */
std::string trk_distance(double metres, Units u);
/* "40 s", "52 min", "2 h 41", "2 h 00" (the list's time) */
std::string trk_duration(std::int64_t seconds);
/* "00:41:07" (the Recording page's time tile) */
std::string trk_clock(std::int64_t seconds);
/* "41:07", "1:02:03" (the REC chip) */
std::string trk_chip_clock(std::int64_t seconds);
/* "4.8 km/h", "3.0 mph"; "" for a negative (unknown) speed */
std::string trk_speed(double mps, Units u);
/* a height difference or a height: "+38 m", "-35 m", "12 m" (sign +1, -1, 0); feet with miles */
std::string trk_vert(double metres, Units u, int sign);
/* the unit words of the Recording tiles: "km", "mi", "km/h", "mph", "m", "ft" */
const char *trk_dist_unit(Units u);
const char *trk_speed_unit(Units u);
const char *trk_vert_unit(Units u);
/* "14:58" and "2026-12-08" (UTC, as every time of the app) */
std::string trk_hhmm(std::int64_t utc);
std::string trk_date(std::int64_t utc);
/* "312, 1 segment", "412, 3 segments" */
std::string trk_points(int points, int segments);
/* "Saved 12 s ago", "Saved 3 min ago" */
std::string trk_ago(std::int64_t ms);

/* ---------------------------------------------------------------------------------------------------- the list */

struct ListText {
    std::string label;          /* the mark and the name */
    std::string value;          /* the distance (grey; dropped when it would cut the name) */
    std::string detail_full;    /* the highlighted row's line: "2026-12-08   4.20 km   52 min   +38 m" */
    std::string detail_short;   /* "4.20 km, 52 min, +38 m" */
};
ListText track_list_text(const TrackInfo &i, bool shown, Units u);
/* the row of the recording itself: the red mark, the state as the value, the live numbers as the detail */
ListText recording_list_text(const std::string &name, RecState st, const TrackStats &s, std::int64_t elapsed_ms, Units u);
/* "6 of 200 tracks, 1 on the map", "6 tracks, 1 shown", "6 tracks": longest first, the page takes the first that fits */
std::vector<std::string> trk_count_variants(int n, int shown);
std::vector<std::string> trk_hint_variants(bool keyboard);
/* a name cut at max_chars characters with "..." (UTF-8 whole) for a title or a notice */
std::string trk_short_name(const std::string &name, int max_chars);

/* ---------------------------------------------------------------------------------------------------- the track page */

struct StatRow {
    std::string name, value;
};
/* Distance, Time, Average speed, Points, Climb, Descent, Lowest, Highest (a dash where the track has none) */
std::vector<StatRow> trk_stat_rows(const TrackInfo &i, Units u);
bool trk_has_elevation(const TrackInfo &i);
/* "2026-12-08, started 08:14" ("" without a time) */
std::string trk_sub_line(const TrackInfo &i);
/* a track of the list as the delete dialog and the discard dialog name it: "4.20 km, 52 min, 312 points" */
std::string trk_summary(const TrackInfo &i, Units u, bool with_date);
std::string trk_summary_stats(const TrackStats &s, std::int64_t time_s, Units u);
/* The id of the file for the Track page's last line: "track-20261208-081412.gpx" */
std::string trk_file_name(const std::string &id);

/* ---------------------------------------------------------------------------------------------------- the Recording page */

struct RecTile {
    std::string name, value, unit, detail;
};
/* Distance, Time, Speed (now and average), Points, Climb, Altitude. speed_now < 0: "--" and "no fix". alt_has: the fix's altitude (else the dash). */
std::vector<RecTile> rec_tiles(const TrackStats &s, std::int64_t elapsed_ms, double speed_now_mps, bool has_fix, bool alt_has, double alt_m, Units u,
                               bool paused_note);
enum class RecTone { Normal, Ok, Warn, Bad, Muted };
struct RecStatus {
    std::string left, right;
    RecTone left_tone = RecTone::Bad, right_tone = RecTone::Muted;
    bool dot = true;   /* the red dot before the left text (recording) */
};
RecStatus rec_status(RecState st, PauseReason why, std::int64_t since_fix_ms, std::int64_t since_save_ms, SaveError save_error);
const char *rec_note(RecState st);
/* The chip: "REC 41:07" (the state's word and the recorded time), "PAUSED 41:07", "NO FIX"; compact: "PAUSED" without the time */
std::string rec_chip_text(RecState st, std::int64_t elapsed_ms, bool compact);
/* the Map menu's row: "Recording  41:07" */
std::string rec_menu_label(std::int64_t elapsed_ms);
/* the state word of the Tracks list's row */
const char *rec_state_word(RecState st);

/* ---------------------------------------------------------------------------------------------------- starting */

/* The refusals of Recorder::start in the same order (so the question is never asked for a start that cannot be made). */
StartRefusal trk_check_start(const RecSample &s, bool tracks_full, bool no_folder);
struct Words {
    std::string title, text;
};
Words start_refusal_words(StartRefusal r);
/* The lines of "Record a track?": the name, the source, the fix quality and the rule; `compact` (small screens) drops the long ones. source_text e.g. "USB receiver
 * (u-blox)" or "Bluetooth GPS (name)". */
std::vector<std::string> start_question_lines(const std::string &name, const std::string &source_text, int fix_kind, double accuracy_m, bool compact);

/* ---------------------------------------------------------------------------------------------------- stop, leave, return, trouble */

/* a track too short to be a walk: fewer than 10 points or under 50 m */
bool trk_is_short(const TrackStats &s);
std::vector<std::string> stop_lines(const std::string &name, const TrackStats &s, std::int64_t time_s, Units u, bool compact);
std::vector<std::string> discard_lines(const std::string &name, const TrackStats &s, std::int64_t time_s, Units u, bool compact);
std::vector<std::string> leave_lines(const std::string &name, const TrackStats &s, std::int64_t time_s, Units u, bool compact);
std::vector<std::string> away_lines(std::int64_t from_utc, std::int64_t to_utc, std::int64_t away_ms, bool compact);
/* "Recovered a track from 2026-12-08 14:32:" / "3.42 km, 41 min, 412 points." / "Atlas was closed before it was saved. Keep it?" (three lines: the numbers are not in the middle of a sentence) */
std::vector<std::string> recover_lines(const RecoverInfo &r, Units u);
std::vector<std::string> recover_discard_lines(const RecoverInfo &r, Units u);
/* The words for a save that failed while recording (CannotWrite, DiskFull, NoStick) */
Words write_failed_words(SaveError e);

/* The two- and three-button dialogs' key ring: Tab, Right and Down go forward; Left, Up and Shift+Tab back (no wrap). */
int dialog_ring_step(int current, int count, DlgKey key);

/* ---------------------------------------------------------------------------------------------------- import and export */

enum class ImportWhat { Both, PlacesOnly, TracksOnly };
struct ImportCardText {
    std::string headline, sub, button;
    std::vector<std::pair<std::string, std::string>> place_rows, track_rows;
    bool has_places = false, has_tracks = false;
    bool can_import = false;
};
/* places / tracks: null when the file has none of that kind (or the choice leaves it out) */
ImportCardText import_card(const ImportPlan *places, const TracksImportPlan *tracks, bool places_full, bool tracks_full);
/* what the file offers: the choices the Import row cycles through ("Places and tracks", "Places only", "Tracks only") */
const char *import_what_label(ImportWhat w);
/* "38 places and 4 tracks added, 3 skipped", "4 tracks added", "1 track added, 2 skipped" */
std::string import_both_notice(int places_added, int tracks_added, int skipped);
std::string tracks_word(int n);
/* The "Tracks in this file" list: (name, "4.2 km, new") in file order, at most `limit` rows */
std::vector<std::pair<std::string, std::string>> import_track_list(const TracksGpxResult &file, const TracksImportPlan &plan, Units u, int limit);
/* "tracks-2026-12-08.gpx" or the one track's file name */
std::string export_tracks_file(const std::string &track_name, bool all, std::int64_t now_utc);
/* "1 track on the USB stick as x.gpx." / "6 tracks in the Home folder as x.gpx." */
std::string export_tracks_done(int tracks, const std::string &where_phrase, const std::vector<std::string> &files);
/* The words of an export that did not work */
Words export_failed_words(const ExportOutcome &o, bool dest_is_stick);

/* "<id>.gpx was damaged. A copy is kept as <id>.gpx.damaged" */
std::string damaged_track_notice(const std::string &id);

} // namespace atlas
