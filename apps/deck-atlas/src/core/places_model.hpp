/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Places: what the pages decide and say, as pure functions (unit tested; the pages in src/ui only draw them): the
 * sort cycle, the count line, the texts of a row, of the place page, of the map bubble and of the import preview, the marker rules
 * (dots below zoom 14, names from 14, none when more than 30 places are in view), the 3 s hold, the position typed by hand, the
 * "Add here" gate (a fix younger than 10 s, never a last known position), the export's file names and target, and the file
 * browser's rows for GPX files and for a folder. No LVGL, no engine.
 */
#pragma once

#include "browser.hpp"
#include "geo.hpp"
#include "place.hpp"
#include "places_geo.hpp"
#include "places_store.hpp"
#include "places_text.hpp"
#include "settings.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace atlas {

/* ---------------------------------------------------------------- the list */

SortMode default_sort(bool has_pos);                    /* Nearest with a position, else Newest */
SortMode next_sort(SortMode m, bool has_pos);           /* Nearest -> Name -> Newest -> Nearest; Nearest is skipped without a position */
const char *sort_label(SortMode m);
/* "47 of 2000 places"; while searching "3 of 47 match" */
std::string count_line(int shown, int stored, bool searching);
/* the distance of a row ("120 m"), "" without a position */
std::string row_distance(const Place &p, bool has_pos, double lat, double lon, Units units);

/* ---------------------------------------------------------------- the place page */

std::string coord_label(double value, bool is_lat);     /* "12.345600 N", "65.432100 E", "3.100000 S" */
std::string position_text(double lat, double lon);      /* "12.345600, 65.432100" (the edit field's text) */
std::string created_label(std::int64_t t);              /* "2026-12-05 21:56" (UTC) */
struct DetailRow {
    std::string label, value;
};
/* Latitude, Longitude, Elevation, Created (the info rows) */
std::vector<DetailRow> detail_rows(const Place &p, Units units);
/* "The BLE GPS keeps 24 bytes. It shows: <cut>. Atlas keeps the full name." only when the name is over 24 bytes, else "" */
std::string t114_note(const std::string &name);
/* "Delete Cafe?", or "Delete this place?" when the name does not fit max_chars */
std::string delete_title(const std::string &name, int max_chars);
/* "Cafe deleted" etc. cut to max_chars characters with dots when the name is long */
std::string name_notice(const std::string &name, const char *tail, int max_chars);

/* ---------------------------------------------------------------- the map */

constexpr int kDotsBelowZoom = 14;
constexpr int kLabelsMaxInView = 30;
struct MarkerStyle {
    bool dots = false;     /* below zoom 14: a small dot, no label */
    bool labels = false;   /* from zoom 14, and only while at most 30 places are in view */
};
MarkerStyle marker_style(int zoom, int in_view);
int count_in_box(const std::vector<Place> &places, const Box &box);
/* the engine's label: 31 bytes at most (CP0_MAP_LABEL_MAX with the 0), cut at a character with dots */
std::string marker_label(const std::string &name);
/* the bubble of the selected marker: the name, and the distance with the direction when a position is known */
struct BubbleText {
    std::string name, line2;
};
BubbleText bubble_text(const Place &p, bool has_pos, double lat, double lon, Units units);

/* A finger held in place: after hold_ms (3000) the hold is done; moving more than slop px or lifting cancels it. progress() is 0 until
 * cue_ms (the ring appears), then 0..1 up to hold_ms. */
class HoldTracker {
public:
    explicit HoldTracker(int slop_px = 12, std::int64_t hold_ms = 3000, std::int64_t cue_ms = 500)
        : slop_(slop_px), hold_ms_(hold_ms), cue_ms_(cue_ms) {}
    void press(std::int64_t now_ms, int x, int y);
    void move(int x, int y);
    void release();
    void cancel() { active_ = false; }
    /* true once, when the hold time has passed (the tracker is then idle) */
    bool update(std::int64_t now_ms);
    bool active() const { return active_; }
    double progress(std::int64_t now_ms) const;
    int x() const { return x0_; }
    int y() const { return y0_; }

private:
    int slop_;
    std::int64_t hold_ms_, cue_ms_, start_ = 0;
    int x0_ = 0, y0_ = 0;
    bool active_ = false;
};

/* ---------------------------------------------------------------- adding and editing */

/* The elevation a place has after its position was edited (owner: "Clear it on a typed move; Use my position sets it from the fix"): the text of the field is
 * what was filled by a button (Use map centre: no elevation; Use my position: the fix's, none without a 3D fix), else the original text (nothing was moved: the
 * old elevation stays), else it was typed: none. */
struct EleChoice {
    bool has = false;
    double ele = 0;
};
EleChoice elevation_after_edit(const std::string &text, const std::string &orig_text, bool orig_has, double orig_ele, bool filled, const std::string &fill_text,
                               bool fill_has, double fill_ele);

/* The keys of the delete dialog: focus starts on Cancel (Enter alone cancels); Tab, Right and Down go to Delete; Left, Up and Shift+Tab back; Enter acts on the focus. */
enum class DlgKey { Forward, Back, Enter, Other };
struct DeleteKeyResult {
    bool on_delete = false;   /* the focus after the key */
    bool confirm = false;     /* Enter on Delete */
};
DeleteKeyResult delete_dialog_key(bool on_delete, DlgKey key);
/* The keyboard path of the Edit position page: the focus ring walks Use map centre, Use my position, the field, Cancel, Save (the page's own order, top to bottom).
 * Tab and Shift+Tab step through them and wrap; Down and Up step without wrapping; Left and Right move inside a row of two (the two fills, Cancel and Save) and do
 * nothing on the field (there they are the caret). Enter acts on the focus (a button's action, the field: edit, or save while editing). */
enum class PosFocus { Centre = 0, Mine, Field, Cancel, Save };
enum class PosKey { Tab, ShiftTab, Up, Down, Left, Right };
PosFocus pos_focus_key(PosFocus cur, PosKey key, bool actions_shown);

/* Which of those a physical key is (an evdev KEY_* code): Tab (Shift+Tab back), Right and Down forward, Left and Up back, Enter. A key held with Ctrl, Alt or Logo is none
 * of them: Alt+Tab stays the launcher's. */
DlgKey delete_dialog_key_of(unsigned key_code, bool shift, bool ctrl, bool alt);

enum class PosError { None, NotPosition, Lat, Lon };
struct PosParse {
    PosError err = PosError::NotPosition;
    double lat = 0, lon = 0;
};
/* "12.3456, 65.4321", "12.3456 65.4321", "N 12.3456 E 65.4321", "12.3456N, 65.4321W", "65.4321 E, 12.3456 N" */
PosParse parse_position(const std::string &text);
const char *pos_error_text(PosError e);

enum class AddHere { Ok, GpsOff, NoFix, OldFix };
constexpr std::int64_t kFixFreshMs = 10000;
/* the live fix gate: GPS on, a 2D or 3D fix, not stale, not older than 10 s; a last known position is never a fix */
AddHere add_here_state(bool gps_on, bool has_fix, bool stale, std::int64_t age_ms);
struct AddWords {
    const char *title, *text;
};
AddWords add_here_words(AddHere s);

/* the lines of the Add dialog: "Your position: 12.345600 N  65.432100 E" / "Map centre: ...", and the detail line */
std::string add_position_line(bool centre, double lat, double lon);
std::string add_detail_line(bool centre, bool has_ele, double ele, double acc_m, Units units);

/* ---------------------------------------------------------------- import and export */

struct PreviewText {
    std::string headline, sub, button;
    std::vector<std::pair<std::string, std::string>> rows;
    bool can_import = false;
};
PreviewText preview_text(const ImportPlan &plan, bool list_full);
/* "38 places added, 9 skipped" / "38 places added" / "1 place added" */
std::string import_notice(int added, int skipped);
/* "1 place" / "47 places" */
std::string places_word(int n);

/* the file name of an export: "places-2026-12-06.gpx" (UTC), and "cafe.gpx" for one place (lower case ASCII, nothing a file name cannot
 * hold, at most 60 bytes, "place" when nothing is left) */
std::string export_name_all(std::int64_t now);
std::string export_name_one(const std::string &place_name);
/* name, name-2.gpx, name-3.gpx ... the first that does not exist */
std::string unique_file_name(const std::string &name, const std::function<bool(const std::string &)> &exists);
struct ExportTarget {
    std::string dir;
    bool stick = false;
};
/* the first USB stick or card of browser_roots(), else the home folder */
ExportTarget default_export_target(const std::vector<BrowserRow> &roots, const std::string &home);
/* "47 places on the USB stick as places-2026-12-06.gpx." / "1 place in the Home folder as cafe.gpx." / in the folder "~/Walks" */
std::string export_done_text(int count, const std::string &where_phrase, const std::string &file);
/* "the USB stick" / "the Home folder" / "~/Walks" with the word in front: "on the USB stick", "in the Home folder", "in ~/Walks" */
std::string where_phrase(const std::string &dir, const ExportTarget &def, const std::string &home);
/* "USB stick" / "Home folder" / a path as the page shows it */
std::string where_label(const std::string &dir, const ExportTarget &def, const std::string &home);

/* the rows of the GPX file browser: Up, folders, .gpx files (any case) with their size; a note when nothing is here */
std::vector<BrowserRow> gpx_browser_rows(Lister &lister, const std::string &path, bool at_top, std::string *error);
/* the rows of the folder chooser of Export > Where: "Use this folder", Up, folders */
std::vector<BrowserRow> folder_browser_rows(Lister &lister, const std::string &path, bool at_top, std::string *error);
bool is_gpx_name(const std::string &name);

} // namespace atlas
