/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas tests, Places: what the pages decide and say: the sort cycle, counts, rows, the place page, the marker rules, the
 * bubble, the 3 s hold, positions typed by hand, the Add here gate, the import preview, the export's names and target, and the
 * file browser's rows for GPX files and folders.
 */
#include "check.hpp"
#include "format.hpp"
#include "places_model.hpp"
#include "places_text.hpp"

#include <linux/input-event-codes.h>

#include <cmath>
#include <map>

using namespace atlas;

namespace {

Place P(const char *name, double lat, double lon)
{
    Place p;
    p.name = name;
    p.lat = lat;
    p.lon = lon;
    return p;
}

class FakeLister : public Lister {
public:
    std::map<std::string, std::vector<DirEntry>> dirs;
    bool list(const std::string &path, std::vector<DirEntry> &out, std::string *why) override
    {
        auto it = dirs.find(path);
        if (it == dirs.end()) {
            if (why) *why = "No such file or directory";
            return false;
        }
        out = it->second;
        return true;
    }
};

void list_words()
{
    CHECK(default_sort(true) == SortMode::Nearest);
    CHECK(default_sort(false) == SortMode::Newest);
    CHECK(next_sort(SortMode::Nearest, true) == SortMode::Name);
    CHECK(next_sort(SortMode::Name, true) == SortMode::Newest);
    CHECK(next_sort(SortMode::Newest, true) == SortMode::Nearest);
    CHECK(next_sort(SortMode::Newest, false) == SortMode::Name);               /* Nearest is skipped without a position */
    CHECK(next_sort(SortMode::Name, false) == SortMode::Newest);
    CHECK_EQ(std::string(sort_label(SortMode::Nearest)), "Nearest");
    CHECK_EQ(std::string(sort_label(SortMode::Name)), "Name");
    CHECK_EQ(std::string(sort_label(SortMode::Newest)), "Newest");
    CHECK_EQ(count_line(47, 47, false), "47 of 2000 places");
    CHECK_EQ(count_line(0, 0, false), "0 of 2000 places");
    CHECK_EQ(count_line(2000, 2000, false), "2000 of 2000 places");
    CHECK_EQ(count_line(3, 47, true), "3 of 47 match");
    const Place cafe = P("Cafe", 12.3456, 65.4321);
    CHECK_EQ(row_distance(cafe, false, 0, 0, Units::Km), "");
    CHECK_EQ(row_distance(cafe, true, 12.3456, 65.4321 + 0.0011, Units::Km), "120 m");
    CHECK_EQ(row_distance(cafe, true, 12.3456, 65.4321 + 0.0011, Units::Mi), "390 ft");
}

void place_page()
{
    CHECK_EQ(coord_label(12.3456, true), "12.345600 N");
    CHECK_EQ(coord_label(-3.1, true), "3.100000 S");
    CHECK_EQ(coord_label(65.4321, false), "65.432100 E");
    CHECK_EQ(coord_label(-170.25, false), "170.250000 W");
    CHECK_EQ(coord_label(0, true), "0.000000 N");
    CHECK_EQ(position_text(12.3456, -65.4321), "12.345600, -65.432100");
    CHECK_EQ(created_label(1796507763), "2026-12-05 21:56");
    CHECK_EQ(created_label(-5), "");
    Place p = P("Cafe", 12.3456, 65.4321);
    std::vector<DetailRow> r = detail_rows(p, Units::Km);
    CHECK_EQ(static_cast<int>(r.size()), 4);
    CHECK_EQ(r[0].label, "Latitude");
    CHECK_EQ(r[0].value, "12.345600 N");
    CHECK_EQ(r[1].label, "Longitude");
    CHECK_EQ(r[2].label, "Elevation");
    CHECK_EQ(r[2].value, "unknown");
    CHECK_EQ(r[3].label, "Created");
    CHECK_EQ(r[3].value, "unknown");
    p.has_ele = true;
    p.ele = 412;
    p.has_time = true;
    p.time = 1796507763;
    r = detail_rows(p, Units::Km);
    CHECK_EQ(r[2].value, "412 m");
    CHECK_EQ(r[3].value, "2026-12-05 21:56");
    CHECK_EQ(detail_rows(p, Units::Mi)[2].value, "1,352 ft");
    CHECK_EQ(t114_note("Cafe"), "");
    CHECK_EQ(t114_note(std::string(24, 'a')), "");
    CHECK_EQ(t114_note(std::string(30, 'a')), "The BLE GPS keeps 24 bytes. It shows: " + std::string(24, 'a') + ". Atlas keeps the full name.");
    /* the cut falls after a blank: no blank before the full stop */
    CHECK_EQ(t114_note("12345678901234567890123 and more"), "The BLE GPS keeps 24 bytes. It shows: 12345678901234567890123. Atlas keeps the full name.");
    CHECK_EQ(delete_title("Cafe", 24), "Delete Cafe?");
    CHECK_EQ(delete_title(std::string(40, 'a'), 24), "Delete this place?");
    CHECK_EQ(name_notice("Cafe", "deleted", 24), "Cafe deleted");
    CHECK_EQ(name_notice(std::string(40, 'a'), "deleted", 10), std::string(10, 'a') + "... deleted");
    CHECK_EQ(name_notice("\xE5\x92\x96\xE5\x95\xA1\xE9\xA6\x86", "added", 2), "\xE5\x92\x96\xE5\x95\xA1... added");
}

void map_rules()
{
    CHECK(marker_style(10, 5).dots && !marker_style(10, 5).labels);
    CHECK(marker_style(13, 0).dots && !marker_style(13, 0).labels);
    CHECK(!marker_style(14, 30).dots && marker_style(14, 30).labels);
    CHECK(!marker_style(14, 31).dots && !marker_style(14, 31).labels);          /* more than 30 in view: names dropped */
    CHECK(!marker_style(18, 2000).labels);
    CHECK(marker_style(18, 1).labels);
    CHECK(marker_style(0, 0).dots);
    std::vector<Place> v = {P("a", 1, 1), P("b", 2, 2), P("c", 3, 3), P("d", 1.5, 1.5)};
    Box box;
    box.west = 0.5; box.east = 2.2; box.south = 0.5; box.north = 2.2;
    CHECK_EQ(count_in_box(v, box), 3);
    box.west = 10; box.east = 11;
    CHECK_EQ(count_in_box(v, box), 0);
    CHECK_EQ(marker_label("Cafe"), "Cafe");
    CHECK(marker_label(std::string(100, 'x')).size() == 31);
    CHECK_EQ(marker_label(std::string(100, 'x')).substr(28), "...");
    const std::string cjk = marker_label("\xE5\x92\x96\xE5\x95\xA1\xE9\xA6\x86\xE5\x8C\x97\xE9\x97\xA8\xE8\x80\x81\xE5\x9F\x8E\xE5\x8C\xBA\xE5\x81\x9C\xE8\xBD\xA6\xE5\x9C\xBA");
    CHECK(cjk.size() <= 31);
    CHECK_EQ(utf8_chars(cjk) * 3 >= static_cast<int>(cjk.size()) - 3, true);
    const Place cafe = P("Cafe", 12.3456, 65.4321);
    BubbleText b = bubble_text(cafe, true, 12.3456, 65.4321 + 0.0011, Units::Km);
    CHECK_EQ(b.name, "Cafe");
    CHECK_EQ(b.line2, "120 m, west");
    b = bubble_text(cafe, false, 0, 0, Units::Km);
    CHECK_EQ(b.line2, "");
    CHECK_EQ(bubble_text(cafe, true, 12.3456, 65.4321 - 0.0011, Units::Km).line2, "120 m, east");
    CHECK_EQ(bubble_text(cafe, true, 12.3456 + 0.0011, 65.4321, Units::Km).line2, "120 m, south");
    CHECK_EQ(bubble_text(cafe, true, 12.3456 - 0.0011, 65.4321, Units::Km).line2, "120 m, north");
}

void hold()
{
    HoldTracker h(12);
    CHECK(!h.active());
    CHECK(!h.update(5000));
    h.press(1000, 100, 100);
    CHECK(h.active());
    CHECK_NEAR(h.progress(1000), 0.0, 1e-9);
    CHECK_NEAR(h.progress(1499), 0.0, 1e-9);                                    /* no ring for the first half second */
    CHECK(h.progress(2000) > 0.0 && h.progress(2000) < 1.0);
    CHECK(!h.update(3999));
    CHECK(h.update(4000));                                                      /* 3 s after the press */
    CHECK(!h.active());
    CHECK(!h.update(4100));                                                     /* once only */
    /* a lift cancels */
    h.press(0, 5, 5);
    h.release();
    CHECK(!h.update(5000));
    /* moving more than the slop cancels, a little does not */
    h.press(0, 100, 100);
    h.move(105, 105);
    CHECK(h.active());
    h.move(100 + 12, 100);
    CHECK(h.active());
    h.move(100 + 13, 100);
    CHECK(!h.active());
    CHECK(!h.update(9000));
    h.press(0, 100, 100);
    h.move(100, 100 - 13);
    CHECK(!h.active());
    /* a new press starts again */
    h.press(10000, 1, 2);
    CHECK_EQ(h.x(), 1);
    CHECK_EQ(h.y(), 2);
    CHECK(h.update(13000));
    h.press(0, 0, 0);
    h.cancel();
    CHECK(!h.active());
    CHECK_NEAR(h.progress(2000), 0.0, 1e-9);
    HoldTracker q(12, 1000, 100);
    q.press(0, 0, 0);
    CHECK_NEAR(q.progress(1000), 1.0, 1e-9);
    CHECK_NEAR(q.progress(5000), 1.0, 1e-9);
}

void typed_positions()
{
    auto ok = [](const char *t, double lat, double lon) {
        const PosParse p = parse_position(t);
        const bool good = p.err == PosError::None && std::fabs(p.lat - lat) < 1e-9 && std::fabs(p.lon - lon) < 1e-9;
        if (!good) std::fprintf(stderr, "position \"%s\" read as err %d, %.6f %.6f\n", t, static_cast<int>(p.err), p.lat, p.lon);
        return good;
    };
    CHECK(ok("12.3456, 65.4321", 12.3456, 65.4321));
    CHECK(ok("12.3456 65.4321", 12.3456, 65.4321));
    CHECK(ok("12.3456,65.4321", 12.3456, 65.4321));
    CHECK(ok("  12.3456 ;  65.4321  ", 12.3456, 65.4321));
    CHECK(ok("-12.3456, -65.4321", -12.3456, -65.4321));
    CHECK(ok("+12.3456, +65.4321", 12.3456, 65.4321));
    CHECK(ok("12.345600, 65.432100", 12.3456, 65.4321));
    CHECK(ok("N 12.3456 E 65.4321", 12.3456, 65.4321));
    CHECK(ok("N12.3456, E65.4321", 12.3456, 65.4321));
    CHECK(ok("12.3456N 65.4321E", 12.3456, 65.4321));
    CHECK(ok("12.3456 N, 65.4321 E", 12.3456, 65.4321));
    CHECK(ok("12.3456 S, 65.4321 W", -12.3456, -65.4321));
    CHECK(ok("s 12.3456 w 65.4321", -12.3456, -65.4321));
    CHECK(ok("65.4321 E, 12.3456 N", 12.3456, 65.4321));                       /* longitude first, said by the letters */
    CHECK(ok("65.4321E 12.3456S", -12.3456, 65.4321));
    CHECK(ok("90, 180", 90, 180));
    CHECK(ok("-90 -180", -90, -180));
    CHECK(ok("0 0", 0, 0));
    CHECK(parse_position("12,3456, 65,4321").err == PosError::NotPosition);    /* a decimal comma: four numbers, not a position */
    CHECK(parse_position("12.3456").err == PosError::NotPosition);
    CHECK(parse_position("").err == PosError::NotPosition);
    CHECK(parse_position("   ").err == PosError::NotPosition);
    CHECK(parse_position("abc, def").err == PosError::NotPosition);
    CHECK(parse_position("12.3456, 65.4321, 5").err == PosError::NotPosition);
    CHECK(parse_position("12.3456, 65.4321x").err == PosError::NotPosition);
    CHECK(parse_position("12.3.4, 65").err == PosError::NotPosition);
    CHECK(parse_position("--12, 65").err == PosError::NotPosition);
    CHECK(parse_position("1e1, 2").err == PosError::NotPosition);               /* no exponents */
    CHECK(parse_position("nan, 2").err == PosError::NotPosition);
    CHECK(parse_position("0x10, 2").err == PosError::NotPosition);
    CHECK(parse_position("N 12 N 13").err == PosError::NotPosition);
    CHECK(parse_position("E 12 E 13").err == PosError::NotPosition);
    CHECK(parse_position("N N 12 13").err == PosError::NotPosition);
    CHECK(parse_position("-12 S, 65 E").err == PosError::NotPosition);          /* a sign and a letter that disagree */
    CHECK(parse_position("12 NE, 65").err == PosError::NotPosition);
    CHECK(parse_position("12 N").err == PosError::NotPosition);
    CHECK(parse_position("N").err == PosError::NotPosition);
    CHECK(parse_position("91, 10").err == PosError::Lat);
    CHECK(parse_position("-90.5, 10").err == PosError::Lat);
    CHECK(parse_position("10, 181").err == PosError::Lon);
    CHECK(parse_position("10, -180.1").err == PosError::Lon);
    CHECK(parse_position("95 N, 200 E").err == PosError::Lat);                  /* latitude is reported first */
    CHECK(parse_position(std::string(100, '1')).err == PosError::NotPosition);
    CHECK_EQ(std::string(pos_error_text(PosError::NotPosition)), "Not a position. Use two numbers: 12.3456, 65.4321.");
    CHECK_EQ(std::string(pos_error_text(PosError::Lat)), "Latitude must be from -90 to 90.");
    CHECK_EQ(std::string(pos_error_text(PosError::Lon)), "Longitude must be from -180 to 180.");
    CHECK_EQ(std::string(pos_error_text(PosError::None)), "");
    /* what the field shows is what it reads back */
    const PosParse back = parse_position(position_text(-33.123457, 151.5));
    CHECK(back.err == PosError::None);
    CHECK_NEAR(back.lat, -33.123457, 1e-9);
}

void elevation_and_delete_keys()
{
    /* the elevation after an edit: a typed move clears it, the map centre clears it, my position sets it from the fix (or clears it), no move keeps it */
    EleChoice c = elevation_after_edit("12.000000, 65.000000", "12.345600, 65.432100", true, 412, false, "", false, 0);
    CHECK(!c.has);                                                              /* typed */
    c = elevation_after_edit("12.345600, 65.432100", "12.345600, 65.432100", true, 412, false, "", false, 0);
    CHECK(c.has);
    CHECK_NEAR(c.ele, 412.0, 1e-9);                                             /* nothing moved */
    c = elevation_after_edit("1.000000, 2.000000", "12.345600, 65.432100", true, 412, true, "1.000000, 2.000000", false, 0);
    CHECK(!c.has);                                                              /* Use map centre */
    c = elevation_after_edit("1.000000, 2.000000", "12.345600, 65.432100", true, 412, true, "1.000000, 2.000000", true, 41.5);
    CHECK(c.has);
    CHECK_NEAR(c.ele, 41.5, 1e-9);                                              /* Use my position with a 3D fix */
    c = elevation_after_edit("1.000000, 2.000000x", "12.345600, 65.432100", true, 412, true, "1.000000, 2.000000", true, 41.5);
    CHECK(!c.has);                                                              /* filled, then typed over */
    c = elevation_after_edit("1.000000, 2.000000", "12.345600, 65.432100", false, 0, true, "1.000000, 2.000000", true, NAN);
    CHECK(!c.has);                                                              /* a fix without a usable elevation */

    /* the delete dialog's keys: Cancel first, Enter alone does not confirm */
    DeleteKeyResult r = delete_dialog_key(false, DlgKey::Enter);
    CHECK(!r.on_delete && !r.confirm);
    r = delete_dialog_key(false, DlgKey::Forward);
    CHECK(r.on_delete && !r.confirm);
    r = delete_dialog_key(r.on_delete, DlgKey::Enter);
    CHECK(r.on_delete && r.confirm);
    r = delete_dialog_key(true, DlgKey::Back);
    CHECK(!r.on_delete && !r.confirm);
    r = delete_dialog_key(false, DlgKey::Back);
    CHECK(!r.on_delete);                                                        /* Back on Cancel stays */
    r = delete_dialog_key(true, DlgKey::Forward);
    CHECK(r.on_delete);
    CHECK(delete_dialog_key_of(KEY_TAB, false, false, false) == DlgKey::Forward);
    CHECK(delete_dialog_key_of(KEY_TAB, true, false, false) == DlgKey::Back);
    CHECK(delete_dialog_key_of(KEY_TAB, false, false, true) == DlgKey::Other);      /* Alt+Tab: the launcher's */
    CHECK(delete_dialog_key_of(KEY_TAB, true, false, true) == DlgKey::Other);
    CHECK(delete_dialog_key_of(KEY_TAB, false, true, false) == DlgKey::Other);      /* Ctrl+Tab */
    CHECK(delete_dialog_key_of(KEY_ENTER, false, false, true) == DlgKey::Other);
    CHECK(delete_dialog_key_of(KEY_RIGHT, false, false, false) == DlgKey::Forward);
    CHECK(delete_dialog_key_of(KEY_DOWN, false, false, false) == DlgKey::Forward);
    CHECK(delete_dialog_key_of(KEY_LEFT, false, false, false) == DlgKey::Back);
    CHECK(delete_dialog_key_of(KEY_UP, false, false, false) == DlgKey::Back);
    CHECK(delete_dialog_key_of(KEY_ENTER, false, false, false) == DlgKey::Enter);
    CHECK(delete_dialog_key_of(KEY_A, false, false, false) == DlgKey::Other);
    r = delete_dialog_key(true, DlgKey::Other);
    CHECK(r.on_delete && !r.confirm);
}

void edit_position_keys()
{
    using F = PosFocus;
    using K = PosKey;
    CHECK(pos_focus_key(F::Field, K::Up, true) == F::Mine);
    CHECK(pos_focus_key(F::Mine, K::Up, true) == F::Centre);
    CHECK(pos_focus_key(F::Centre, K::Up, true) == F::Centre);                  /* Up does not wrap */
    CHECK(pos_focus_key(F::Field, K::Down, true) == F::Cancel);
    CHECK(pos_focus_key(F::Cancel, K::Down, true) == F::Save);
    CHECK(pos_focus_key(F::Save, K::Down, true) == F::Save);                    /* Down does not wrap */
    CHECK(pos_focus_key(F::Save, K::Tab, true) == F::Centre);                   /* Tab wraps */
    CHECK(pos_focus_key(F::Centre, K::ShiftTab, true) == F::Save);
    CHECK(pos_focus_key(F::Field, K::Tab, true) == F::Cancel);
    CHECK(pos_focus_key(F::Field, K::ShiftTab, true) == F::Mine);
    CHECK(pos_focus_key(F::Centre, K::Right, true) == F::Mine);
    CHECK(pos_focus_key(F::Mine, K::Right, true) == F::Mine);
    CHECK(pos_focus_key(F::Mine, K::Left, true) == F::Centre);
    CHECK(pos_focus_key(F::Cancel, K::Right, true) == F::Save);
    CHECK(pos_focus_key(F::Save, K::Left, true) == F::Cancel);
    CHECK(pos_focus_key(F::Field, K::Left, true) == F::Field);                  /* the caret's */
    CHECK(pos_focus_key(F::Field, K::Right, true) == F::Field);
    /* with the keyboard up Cancel and Save are away: the walk is Centre, Mine, Field and round */
    CHECK(pos_focus_key(F::Field, K::Tab, false) == F::Centre);
    CHECK(pos_focus_key(F::Field, K::Down, false) == F::Field);
    CHECK(pos_focus_key(F::Centre, K::ShiftTab, false) == F::Field);
    CHECK(pos_focus_key(F::Cancel, K::Tab, false) == F::Centre);                /* a stale focus on a hidden stop falls back to the first */
    /* every stop is reachable from the field with Tab alone */
    F f = F::Field;
    int seen = 0;
    for (int i = 0; i < 5; ++i) {
        f = pos_focus_key(f, K::Tab, true);
        ++seen;
        if (f == F::Field) break;
    }
    CHECK_EQ(seen, 5);
}

void add_here()
{
    CHECK(add_here_state(false, true, false, 0) == AddHere::GpsOff);
    CHECK(add_here_state(false, false, false, 0) == AddHere::GpsOff);
    CHECK(add_here_state(true, false, false, 0) == AddHere::NoFix);
    CHECK(add_here_state(true, true, true, 6000) == AddHere::OldFix);
    CHECK(add_here_state(true, true, false, 10001) == AddHere::OldFix);
    CHECK(add_here_state(true, true, false, 10000) == AddHere::Ok);
    CHECK(add_here_state(true, true, false, 0) == AddHere::Ok);
    CHECK_EQ(std::string(add_here_words(AddHere::GpsOff).title), "GPS is off");
    CHECK_EQ(std::string(add_here_words(AddHere::NoFix).title), "No position yet");
    CHECK_EQ(std::string(add_here_words(AddHere::OldFix).title), "Position is old");
    CHECK_EQ(std::string(add_here_words(AddHere::NoFix).text), "Waiting for a fix. Try again in a moment, or add the place at the map centre.");
    CHECK_EQ(add_position_line(false, 12.3456, 65.4321), "Your position:\n12.345600 N  65.432100 E");
    CHECK_EQ(add_position_line(true, 12.3456, 65.4321), "Map centre:\n12.345600 N  65.432100 E");
    CHECK_EQ(add_detail_line(false, true, 412, 8, Units::Km), "Elevation 412 m, accuracy 8 m.");
    CHECK_EQ(add_detail_line(false, true, 412, 0, Units::Km), "Elevation 412 m.");
    CHECK_EQ(add_detail_line(false, false, 0, 8, Units::Km), "No elevation.");
    CHECK_EQ(add_detail_line(true, true, 412, 8, Units::Km), "No elevation.");
}

void import_export()
{
    ImportPlan plan;
    plan.add.resize(38);
    plan.already_here = 6;
    plan.no_position = 3;
    plan.total = 47;
    PreviewText p = preview_text(plan, false);
    CHECK_EQ(p.headline, "38 places");
    CHECK_EQ(p.sub, "9 skipped");
    CHECK_EQ(p.button, "Import 38");
    CHECK(p.can_import);
    CHECK_EQ(static_cast<int>(p.rows.size()), 3);
    CHECK_EQ(p.rows[0].first, "New");
    CHECK_EQ(p.rows[0].second, "38");
    CHECK_EQ(p.rows[1].first, "Already here");
    CHECK_EQ(p.rows[2].first, "No position");
    plan.over_limit = 4;
    p = preview_text(plan, false);
    CHECK_EQ(static_cast<int>(p.rows.size()), 4);
    CHECK_EQ(p.rows[3].first, "Over the limit");
    CHECK_EQ(p.sub, "13 skipped");
    ImportPlan none;
    none.over_limit = 47;
    p = preview_text(none, true);
    CHECK_EQ(p.headline, "0 places");
    CHECK_EQ(p.sub, "47 skipped: the list is full");
    CHECK_EQ(p.button, "Import");
    CHECK(!p.can_import);
    ImportPlan one;
    one.add.resize(1);
    CHECK_EQ(preview_text(one, false).headline, "1 place");
    CHECK_EQ(preview_text(one, false).button, "Import 1");
    CHECK_EQ(import_notice(38, 9), "38 places added, 9 skipped");
    CHECK_EQ(import_notice(38, 0), "38 places added");
    CHECK_EQ(import_notice(1, 0), "1 place added");

    CHECK_EQ(export_name_all(1796507763), "places-2026-12-05.gpx");
    CHECK_EQ(export_name_one("Cafe"), "cafe.gpx");
    CHECK_EQ(export_name_one("Car park (blue)"), "car-park-blue.gpx");
    CHECK_EQ(export_name_one("a/b\\c:d*e?f\"g<h>i|j"), "abcdefghij.gpx");
    CHECK_EQ(export_name_one("  ..hidden.. "), "hidden.gpx");
    CHECK_EQ(export_name_one("../../etc/passwd"), "etcpasswd.gpx");               /* no path tricks */
    CHECK_EQ(export_name_one("???"), "place.gpx");
    CHECK_EQ(export_name_one(""), "place.gpx");
    CHECK_EQ(export_name_one("\xE5\x92\x96\xE5\x95\xA1"), "\xE5\x92\x96\xE5\x95\xA1.gpx");
    CHECK(export_name_one(std::string(200, 'a')).size() == 64);
    CHECK(export_name_one(std::string(200, 'a')).find('/') == std::string::npos);
    CHECK_EQ(export_name_one("A  B -- C"), "a-b-c.gpx");
    std::map<std::string, bool> have = {{"cafe.gpx", true}, {"cafe-2.gpx", true}};
    auto exists = [&](const std::string &n) { return have.count(n) != 0; };
    CHECK_EQ(unique_file_name("cafe.gpx", exists), "cafe-3.gpx");
    CHECK_EQ(unique_file_name("other.gpx", exists), "other.gpx");
    CHECK_EQ(unique_file_name("noext", exists), "noext");

    std::vector<BrowserRow> roots = {{RowKind::Root, "Home folder", "~", "/home/u"}, {RowKind::Root, "usb0", "USB stick or card", "/media/u/usb0"},
                                     {RowKind::Root, "usb1", "USB stick or card", "/media/u/usb1"}};
    ExportTarget t = default_export_target(roots, "/home/u");
    CHECK_EQ(t.dir, "/media/u/usb0");
    CHECK(t.stick);
    t = default_export_target({roots[0]}, "/home/u");
    CHECK_EQ(t.dir, "/home/u");
    CHECK(!t.stick);
    t = default_export_target({}, "");
    CHECK_EQ(t.dir, "");
    const ExportTarget stick = default_export_target(roots, "/home/u"), home = default_export_target({roots[0]}, "/home/u");
    CHECK_EQ(where_label("/media/u/usb0", stick, "/home/u"), "USB stick");
    CHECK_EQ(where_label("/home/u", stick, "/home/u"), "Home folder");
    CHECK_EQ(where_label("/home/u/Walks", stick, "/home/u"), "~/Walks");
    CHECK_EQ(where_label("/home/u", home, "/home/u"), "Home folder");
    CHECK_EQ(where_phrase("/media/u/usb0", stick, "/home/u"), "on the USB stick");
    CHECK_EQ(where_phrase("/home/u", home, "/home/u"), "in the Home folder");
    CHECK_EQ(where_phrase("/home/u/Walks", home, "/home/u"), "in ~/Walks");
    CHECK_EQ(export_done_text(47, "on the USB stick", "places-2026-12-06.gpx"), "47 places on the USB stick as places-2026-12-06.gpx.");
    CHECK_EQ(export_done_text(1, "in the Home folder", "cafe.gpx"), "1 place in the Home folder as cafe.gpx.");
}

void browsers()
{
    CHECK(is_gpx_name("a.gpx"));
    CHECK(is_gpx_name("A.GPX"));
    CHECK(is_gpx_name("trip.Gpx"));
    CHECK(!is_gpx_name(".gpx"));
    CHECK(!is_gpx_name("a.gpx.txt"));
    CHECK(!is_gpx_name("gpx"));
    FakeLister l;
    l.dirs["/m"] = {{"Walks", true, 0}, {"b.GPX", false, 2048}, {"a.gpx", false, 100}, {"pic.png", false, 5}, {".hidden.gpx", false, 5}, {".cache", true, 0}, {"Old", true, 0}};
    std::string err;
    std::vector<BrowserRow> r = gpx_browser_rows(l, "/m", false, &err);
    CHECK_EQ(err, "");
    CHECK_EQ(static_cast<int>(r.size()), 5);
    CHECK(r[0].kind == RowKind::Up);
    CHECK_EQ(r[0].label, "Up one level");
    CHECK_EQ(r[0].path, "/");
    CHECK_EQ(r[1].label, "Old");                                                /* folders first, sorted ignoring case */
    CHECK_EQ(r[2].label, "Walks");
    CHECK(r[3].kind == RowKind::Archive);
    CHECK_EQ(r[3].label, "a.gpx");
    CHECK_EQ(r[3].value, "100 B");
    CHECK_EQ(r[4].label, "b.GPX");
    CHECK_EQ(r[4].value, "2 KB");
    CHECK_EQ(r[4].path, "/m/b.GPX");
    r = gpx_browser_rows(l, "/m", true, &err);
    CHECK_EQ(r[0].label, "Back to the start");
    l.dirs["/empty"] = {{"x.txt", false, 1}};
    r = gpx_browser_rows(l, "/empty", false, &err);
    CHECK_EQ(static_cast<int>(r.size()), 2);
    CHECK(r[1].kind == RowKind::Note);
    CHECK_EQ(r[1].label, "No folders or .gpx files here");
    r = gpx_browser_rows(l, "/missing", false, &err);
    CHECK(err.find("Cannot open this folder") == 0);
    CHECK_EQ(static_cast<int>(r.size()), 1);
    std::vector<DirEntry> big;
    for (int i = 0; i < 1100; ++i) big.push_back({"f" + std::to_string(1000 + i) + ".gpx", false, 1});
    l.dirs["/big"] = big;
    r = gpx_browser_rows(l, "/big", false, &err);
    CHECK_EQ(static_cast<int>(r.size()), 1 + kMaxEntries + 1);
    CHECK(r.back().kind == RowKind::Note);
    CHECK_EQ(r.back().label, "100 more not shown");

    r = folder_browser_rows(l, "/m", false, &err);
    CHECK_EQ(static_cast<int>(r.size()), 4);
    CHECK(r[0].kind == RowKind::ImportFolder);
    CHECK_EQ(r[0].label, "Use this folder");
    CHECK_EQ(r[0].path, "/m");
    CHECK(r[1].kind == RowKind::Up);
    CHECK_EQ(r[2].label, "Old");
    CHECK_EQ(r[3].label, "Walks");
    r = folder_browser_rows(l, "/missing", false, &err);
    CHECK(!err.empty());
    CHECK_EQ(static_cast<int>(r.size()), 1);
}

void texts()
{
    /* the strings the pages say: every one is short, plain and has no trailing blank */
    const char *all[] = {txt::kTitlePlaces, txt::kTitlePlace, txt::kTitlePosition, txt::kTitleImport, txt::kTitleExport, txt::kMenuTitle,
                         txt::kRowPlaces, txt::kRowAddHere, txt::kRowAddCentre, txt::kRowImport, txt::kRowExport, txt::kActShow, txt::kActRename,
                         txt::kActEditPos, txt::kActExportOne, txt::kActExportAll, txt::kActDelete, txt::kButtonAdd, txt::kSave, txt::kCancel, txt::kEnterSaves};
    for (const char *s : all) {
        CHECK(s && *s);
        const std::string t = s;
        CHECK(t.back() != ' ' && t.front() != ' ');
        CHECK(t.find("  ") == std::string::npos);
    }
    /* no word the owner ruled out */
    CHECK_EQ(std::string(txt::kRowSort), "Sort");
}

} // namespace

void test_places_model()
{
    list_words();
    place_page();
    map_rules();
    hold();
    typed_positions();
    elevation_and_delete_keys();
    edit_position_keys();
    add_here();
    import_export();
    browsers();
    texts();
}
