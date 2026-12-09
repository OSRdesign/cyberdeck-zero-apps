/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Places: the pages' decisions and words (see places_model.hpp).
 */
#include "places_model.hpp"

#include "format.hpp"
#include "places_gpx.hpp"

#include <linux/input-event-codes.h>

#include <algorithm>
#include <vector>
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace atlas {

namespace {

std::string fmt(const char *f, ...) __attribute__((format(printf, 1, 2)));
std::string fmt(const char *f, ...)
{
    char buf[256];
    va_list ap;
    va_start(ap, f);
    std::vsnprintf(buf, sizeof buf, f, ap);
    va_end(ap);
    return buf;
}

} // namespace

/* ---------------------------------------------------------------- the list */

SortMode default_sort(bool has_pos) { return has_pos ? SortMode::Nearest : SortMode::Newest; }

SortMode next_sort(SortMode m, bool has_pos)
{
    SortMode n = m == SortMode::Nearest ? SortMode::Name : m == SortMode::Name ? SortMode::Newest : SortMode::Nearest;
    if (n == SortMode::Nearest && !has_pos) n = SortMode::Name;
    return n;
}

const char *sort_label(SortMode m) { return m == SortMode::Nearest ? txt::kSortNearest : m == SortMode::Name ? txt::kSortName : txt::kSortNewest; }

std::string count_line(int shown, int stored, bool searching)
{
    if (searching) return fmt("%d of %d match", shown, stored);
    return fmt("%d of %d places", stored, kPlacesMax);
}

std::string row_distance(const Place &p, bool has_pos, double lat, double lon, Units units)
{
    if (!has_pos) return std::string();
    return distance_label(distance_m(lat, lon, p.lat, p.lon), units);
}

/* ---------------------------------------------------------------- the place page */

std::string coord_label(double value, bool is_lat)
{
    const char hemi = is_lat ? (value < 0 ? 'S' : 'N') : (value < 0 ? 'W' : 'E');
    return fmt("%.6f %c", std::fabs(value), hemi);
}

std::string position_text(double lat, double lon) { return fmt("%.6f, %.6f", lat, lon); }

std::string created_label(std::int64_t t)
{
    const std::string iso = format_gpx_time(t); /* 2026-12-05T21:56:03Z */
    if (iso.size() < 16) return std::string();
    return iso.substr(0, 10) + " " + iso.substr(11, 5);
}

std::vector<DetailRow> detail_rows(const Place &p, Units units)
{
    std::vector<DetailRow> rows;
    rows.push_back({txt::kLabelLat, coord_label(p.lat, true)});
    rows.push_back({txt::kLabelLon, coord_label(p.lon, false)});
    rows.push_back({txt::kLabelEle, p.has_ele ? elevation_label(p.ele, units) : std::string(txt::kUnknown)});
    const std::string c = p.has_time ? created_label(p.time) : std::string();
    rows.push_back({txt::kLabelCreated, c.empty() ? std::string(txt::kUnknown) : c});
    return rows;
}

std::string t114_note(const std::string &name)
{
    if (!exceeds_t114(name)) return std::string();
    std::string cut = t114_name(name);
    while (!cut.empty() && cut.back() == ' ') cut.pop_back();   /* no blank before the full stop */
    return std::string("The BLE GPS keeps 24 bytes. It shows: ") + cut + ". Atlas keeps the full name.";
}

std::string delete_title(const std::string &name, int max_chars)
{
    if (utf8_chars(name) > max_chars) return txt::kDeleteLong;
    return "Delete " + name + "?";
}

std::string name_notice(const std::string &name, const char *tail, int max_chars)
{
    std::string n = name;
    if (utf8_chars(n) > max_chars) {
        std::size_t k = 0;
        int c = 0;
        while (k < n.size() && c < max_chars) {
            ++k;
            while (k < n.size() && (static_cast<unsigned char>(n[k]) & 0xC0) == 0x80) ++k;
            ++c;
        }
        n = n.substr(0, k) + "...";
    }
    return n + " " + tail;
}

/* ---------------------------------------------------------------- the map */

MarkerStyle marker_style(int zoom, int in_view)
{
    MarkerStyle s;
    s.dots = zoom < kDotsBelowZoom;
    s.labels = !s.dots && in_view <= kLabelsMaxInView;
    return s;
}

int count_in_box(const std::vector<Place> &places, const Box &box)
{
    int n = 0;
    for (const Place &p : places)
        if (p.lat >= box.south && p.lat <= box.north && p.lon >= box.west && p.lon <= box.east) ++n;
    return n;
}

std::string marker_label(const std::string &name) { return cut_dots(name, 31); }

BubbleText bubble_text(const Place &p, bool has_pos, double lat, double lon, Units units)
{
    BubbleText b;
    b.name = p.name;
    if (has_pos) b.line2 = distance_dir_label(distance_m(lat, lon, p.lat, p.lon), bearing_deg(lat, lon, p.lat, p.lon), units);
    return b;
}

void HoldTracker::press(std::int64_t now_ms, int x, int y)
{
    active_ = true;
    start_ = now_ms;
    x0_ = x;
    y0_ = y;
}

void HoldTracker::move(int x, int y)
{
    if (!active_) return;
    const long dx = x - x0_, dy = y - y0_;
    if (dx * dx + dy * dy > static_cast<long>(slop_) * slop_) active_ = false;
}

void HoldTracker::release() { active_ = false; }

bool HoldTracker::update(std::int64_t now_ms)
{
    if (!active_ || now_ms - start_ < hold_ms_) return false;
    active_ = false;
    return true;
}

double HoldTracker::progress(std::int64_t now_ms) const
{
    if (!active_ || now_ms - start_ < cue_ms_) return 0.0;
    const double p = static_cast<double>(now_ms - start_ - cue_ms_) / static_cast<double>(hold_ms_ - cue_ms_);
    return p < 0 ? 0.0 : p > 1 ? 1.0 : p;
}

/* ---------------------------------------------------------------- adding and editing */

namespace {

struct PosItem {
    double v = 0;
    char hemi = 0;
};

bool plain_number(const std::string &t, double &out)
{
    if (t.empty() || t.size() > 24) return false;
    std::size_t i = 0;
    if (t[i] == '+' || t[i] == '-') ++i;
    bool digit = false, point = false;
    for (; i < t.size(); ++i) {
        if (t[i] >= '0' && t[i] <= '9') digit = true;
        else if (t[i] == '.' && !point) point = true;
        else return false;
    }
    if (!digit) return false;
    out = std::strtod(t.c_str(), nullptr); /* digits, sign and one point only: the locale cannot change what it reads */
    return std::isfinite(out);
}

bool is_hemi(char c) { return c == 'N' || c == 'S' || c == 'E' || c == 'W'; }

} // namespace

PosParse parse_position(const std::string &text)
{
    PosParse r;
    if (text.size() > 80) return r;
    std::string t;
    for (char c : text) {
        if (static_cast<unsigned char>(c) < 0x20) c = ' ';
        t += (c == ',' || c == ';') ? ' ' : static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    std::vector<std::string> tokens;
    for (std::size_t i = 0; i < t.size();) {
        while (i < t.size() && t[i] == ' ') ++i;
        const std::size_t a = i;
        while (i < t.size() && t[i] != ' ') ++i;
        if (i > a) tokens.push_back(t.substr(a, i - a));
    }
    std::vector<PosItem> items;
    char pending = 0;
    for (std::string tok : tokens) {
        if (tok.size() == 1 && is_hemi(tok[0])) {
            if (!items.empty() && items.back().hemi == 0 && pending == 0) items.back().hemi = tok[0];
            else if (pending == 0) pending = tok[0];
            else return r;
            continue;
        }
        char lead = 0, trail = 0;
        if (is_hemi(tok.front())) {
            lead = tok.front();
            tok.erase(0, 1);
        }
        if (!tok.empty() && is_hemi(tok.back())) {
            trail = tok.back();
            tok.pop_back();
        }
        PosItem it;
        if (!plain_number(tok, it.v)) return r;
        if ((lead && trail) || (pending && (lead || trail))) return r;
        it.hemi = lead ? lead : trail ? trail : pending;
        pending = 0;
        items.push_back(it);
        if (items.size() > 2) return r;
    }
    if (pending || items.size() != 2) return r;
    PosItem a = items[0], b = items[1];
    auto lon_h = [](char h) { return h == 'E' || h == 'W'; };
    auto lat_h = [](char h) { return h == 'N' || h == 'S'; };
    if (lon_h(a.hemi) || lat_h(b.hemi)) std::swap(a, b); /* longitude first, said by the letters */
    if (lon_h(a.hemi) || lat_h(b.hemi)) return r;        /* a longitude letter on the latitude or the other way */
    auto signed_value = [](const PosItem &p, bool &ok) {
        ok = true;
        if (p.hemi == 'S' || p.hemi == 'W') {
            if (p.v < 0) ok = false; /* a sign and a letter that say different things */
            return -p.v;
        }
        return p.v;
    };
    bool ok1, ok2;
    const double lat = signed_value(a, ok1), lon = signed_value(b, ok2);
    if (!ok1 || !ok2) return r;
    if (!valid_lat(lat)) {
        r.err = PosError::Lat;
        return r;
    }
    if (!valid_lon(lon)) {
        r.err = PosError::Lon;
        return r;
    }
    r.err = PosError::None;
    r.lat = lat;
    r.lon = lon;
    return r;
}

const char *pos_error_text(PosError e)
{
    switch (e) {
    case PosError::Lat: return txt::kErrLat;
    case PosError::Lon: return txt::kErrLon;
    case PosError::NotPosition: return txt::kErrNotPosition;
    default: return "";
    }
}

EleChoice elevation_after_edit(const std::string &text, const std::string &orig_text, bool orig_has, double orig_ele, bool filled, const std::string &fill_text,
                               bool fill_has, double fill_ele)
{
    EleChoice c;
    if (filled && text == fill_text) {
        c.has = fill_has && std::isfinite(fill_ele);
        c.ele = c.has ? fill_ele : 0;
    } else if (text == orig_text) {
        c.has = orig_has;
        c.ele = orig_has ? orig_ele : 0;
    }
    return c;
}

PosFocus pos_focus_key(PosFocus cur, PosKey key, bool actions_shown)
{
    /* the stops, in order; Cancel and Save are not stops while the on-screen keyboard has pushed them away */
    std::vector<PosFocus> stops = {PosFocus::Centre, PosFocus::Mine, PosFocus::Field};
    if (actions_shown) {
        stops.push_back(PosFocus::Cancel);
        stops.push_back(PosFocus::Save);
    }
    std::size_t i = 0;
    bool found = false;
    for (std::size_t k = 0; k < stops.size(); ++k)
        if (stops[k] == cur) {
            i = k;
            found = true;
        }
    if (!found) return stops[0];   /* a focus on a stop that is away: the first one */
    const std::size_t n = stops.size();
    switch (key) {
    case PosKey::Tab: return stops[(i + 1) % n];
    case PosKey::ShiftTab: return stops[(i + n - 1) % n];
    case PosKey::Down: return stops[i + 1 < n ? i + 1 : i];
    case PosKey::Up: return stops[i > 0 ? i - 1 : i];
    case PosKey::Right:
        if (cur == PosFocus::Centre) return PosFocus::Mine;
        if (cur == PosFocus::Cancel) return PosFocus::Save;
        return cur;
    case PosKey::Left:
        if (cur == PosFocus::Mine) return PosFocus::Centre;
        if (cur == PosFocus::Save) return PosFocus::Cancel;
        return cur;
    }
    return cur;
}

DlgKey delete_dialog_key_of(unsigned key_code, bool shift, bool ctrl, bool alt)
{
    if (ctrl || alt) return DlgKey::Other;
    switch (key_code) {
    case KEY_TAB: return shift ? DlgKey::Back : DlgKey::Forward;
    case KEY_RIGHT:
    case KEY_DOWN: return DlgKey::Forward;
    case KEY_LEFT:
    case KEY_UP: return DlgKey::Back;
    case KEY_ENTER: return DlgKey::Enter;
    default: return DlgKey::Other;
    }
}

DeleteKeyResult delete_dialog_key(bool on_delete, DlgKey key)
{
    DeleteKeyResult r;
    r.on_delete = on_delete;
    switch (key) {
    case DlgKey::Forward: r.on_delete = true; break;
    case DlgKey::Back: r.on_delete = false; break;
    case DlgKey::Enter: r.confirm = on_delete; break;
    default: break;
    }
    return r;
}

AddHere add_here_state(bool gps_on, bool has_fix, bool stale, std::int64_t age_ms)
{
    if (!gps_on) return AddHere::GpsOff;
    if (!has_fix) return AddHere::NoFix;
    if (stale || age_ms > kFixFreshMs) return AddHere::OldFix;
    return AddHere::Ok;
}

AddWords add_here_words(AddHere s)
{
    switch (s) {
    case AddHere::GpsOff: return {txt::kGpsOffTitle, txt::kGpsOffText};
    case AddHere::NoFix: return {txt::kNoFixTitle, txt::kNoFixText};
    case AddHere::OldFix: return {txt::kOldFixTitle, txt::kOldFixText};
    default: return {"", ""};
    }
}

std::string add_position_line(bool centre, double lat, double lon)
{
    return std::string(centre ? "Map centre:\n" : "Your position:\n") + coord_label(lat, true) + "  " + coord_label(lon, false);
}

std::string add_detail_line(bool centre, bool has_ele, double ele, double acc_m, Units units)
{
    if (centre || !has_ele) return txt::kNoElevation;
    std::string s = "Elevation " + elevation_label(ele, units);
    if (acc_m > 0) s += fmt(", accuracy %d m", static_cast<int>(acc_m + 0.5));
    return s + ".";
}

/* ---------------------------------------------------------------- import and export */

std::string places_word(int n) { return n == 1 ? "1 place" : fmt("%d places", n); }

PreviewText preview_text(const ImportPlan &plan, bool list_full)
{
    PreviewText p;
    const int n = static_cast<int>(plan.add.size());
    p.headline = places_word(n);
    p.sub = fmt("%d skipped", plan.skipped());
    if (list_full && n == 0 && plan.skipped() > 0) p.sub += ": the list is full";
    p.rows.push_back({txt::kPreviewNew, fmt("%d", n)});
    p.rows.push_back({txt::kPreviewHere, fmt("%d", plan.already_here)});
    p.rows.push_back({txt::kPreviewNoPos, fmt("%d", plan.no_position)});
    if (plan.over_limit > 0) p.rows.push_back({txt::kPreviewOver, fmt("%d", plan.over_limit)});
    p.can_import = n > 0;
    p.button = n > 0 ? fmt("Import %d", n) : std::string("Import");
    return p;
}

std::string import_notice(int added, int skipped)
{
    std::string s = places_word(added) + " added";
    if (skipped > 0) s += fmt(", %d skipped", skipped);
    return s;
}

std::string export_name_all(std::int64_t now)
{
    const std::string iso = format_gpx_time(now);
    return "places-" + (iso.size() >= 10 ? iso.substr(0, 10) : std::string("1970-01-01")) + ".gpx";
}

std::string export_name_one(const std::string &place_name)
{
    std::string out;
    bool last_dash = false;
    for (unsigned char c : place_name) {
        if (c >= 0x80) { /* any script stays: its bytes are a name a file system holds */
            out += static_cast<char>(c);
            last_dash = false;
            continue;
        }
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.') {
            out += static_cast<char>(c);
            last_dash = false;
        } else if (c >= 'A' && c <= 'Z') {
            out += static_cast<char>(c - 'A' + 'a');
            last_dash = false;
        } else if (c == ' ' || c == '-') {
            if (!last_dash && !out.empty()) out += '-';
            last_dash = true;
        } /* / \ : * ? " < > | and the control characters are dropped */
    }
    while (!out.empty() && (out.back() == '-' || out.back() == '.')) out.pop_back();
    while (!out.empty() && out.front() == '.') out.erase(0, 1);
    if (out.size() > 60) {
        std::size_t k = 60;
        while (k > 0 && (static_cast<unsigned char>(out[k]) & 0xC0) == 0x80) --k;
        out.resize(k);
    }
    if (out.empty()) out = "place";
    return out + ".gpx";
}

std::string unique_file_name(const std::string &name, const std::function<bool(const std::string &)> &exists)
{
    if (!exists(name)) return name;
    const std::size_t dot = name.rfind('.');
    const std::string stem = dot == std::string::npos ? name : name.substr(0, dot), ext = dot == std::string::npos ? "" : name.substr(dot);
    for (int i = 2; i < 1000; ++i) {
        const std::string n = stem + "-" + std::to_string(i) + ext;
        if (!exists(n)) return n;
    }
    return name;
}

ExportTarget default_export_target(const std::vector<BrowserRow> &roots, const std::string &home)
{
    ExportTarget t;
    for (const BrowserRow &r : roots)
        if (r.kind == RowKind::Root && r.value == "USB stick or card") {
            t.dir = r.path;
            t.stick = true;
            return t;
        }
    t.dir = home;
    return t;
}

std::string export_done_text(int count, const std::string &where, const std::string &file)
{
    return places_word(count) + " " + where + " as " + file + ".";
}

std::string where_phrase(const std::string &dir, const ExportTarget &def, const std::string &home)
{
    if (def.stick && dir == def.dir) return "on the USB stick";
    if (dir == home) return "in the Home folder";
    return "in " + ellipsize_middle(path_display(dir, home), 40);
}

std::string where_label(const std::string &dir, const ExportTarget &def, const std::string &home)
{
    if (def.stick && dir == def.dir) return txt::kExpWhereStick;
    if (dir == home) return txt::kExpWhereHome;
    return path_display(dir, home);
}

bool is_gpx_name(const std::string &name)
{
    if (name.size() < 5) return false;
    std::string ext = name.substr(name.size() - 4);
    for (char &c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return ext == ".gpx";
}

namespace {
bool entry_less(const DirEntry &a, const DirEntry &b) { return fold_case(a.name) < fold_case(b.name) || (fold_case(a.name) == fold_case(b.name) && a.name < b.name); }
} // namespace

std::vector<BrowserRow> gpx_browser_rows(Lister &lister, const std::string &path, bool at_top, std::string *error)
{
    std::vector<BrowserRow> rows;
    if (error) error->clear();
    const BrowserRow up{RowKind::Up, at_top ? "Back to the start" : "Up one level", "", at_top ? "" : path_parent(path)};
    std::vector<DirEntry> es;
    std::string why;
    if (!lister.list(path, es, &why)) {
        if (error) *error = "Cannot open this folder: " + why;
        rows.push_back(up);
        return rows;
    }
    rows.push_back(up);
    std::sort(es.begin(), es.end(), entry_less);
    int shown = 0, more = 0;
    for (const DirEntry &e : es) {
        if (e.name.empty() || e.name[0] == '.' || !e.dir) continue;
        if (shown >= kMaxEntries) { ++more; continue; }
        rows.push_back({RowKind::Folder, e.name, "", path_join(path, e.name)});
        ++shown;
    }
    for (const DirEntry &e : es) {
        if (e.name.empty() || e.name[0] == '.' || e.dir || !is_gpx_name(e.name)) continue;
        if (shown >= kMaxEntries) { ++more; continue; }
        rows.push_back({RowKind::Archive, e.name, bytes_label(e.size), path_join(path, e.name)});
        ++shown;
    }
    if (more) rows.push_back({RowKind::Note, count_label(static_cast<std::uint64_t>(more)) + " more not shown", "", ""});
    if (shown == 0) rows.push_back({RowKind::Note, txt::kNoGpxHere, "", ""});
    return rows;
}

std::vector<BrowserRow> folder_browser_rows(Lister &lister, const std::string &path, bool at_top, std::string *error)
{
    std::vector<BrowserRow> rows;
    if (error) error->clear();
    const BrowserRow up{RowKind::Up, at_top ? "Back to the start" : "Up one level", "", at_top ? "" : path_parent(path)};
    std::vector<DirEntry> es;
    std::string why;
    if (!lister.list(path, es, &why)) {
        if (error) *error = "Cannot open this folder: " + why;
        rows.push_back(up);
        return rows;
    }
    rows.push_back({RowKind::ImportFolder, txt::kUseFolder, "", path});
    rows.push_back(up);
    std::sort(es.begin(), es.end(), entry_less);
    int shown = 0, more = 0;
    for (const DirEntry &e : es) {
        if (e.name.empty() || e.name[0] == '.' || !e.dir) continue;
        if (shown >= kMaxEntries) { ++more; continue; }
        rows.push_back({RowKind::Folder, e.name, "", path_join(path, e.name)});
        ++shown;
    }
    if (more) rows.push_back({RowKind::Note, count_label(static_cast<std::uint64_t>(more)) + " more not shown", "", ""});
    return rows;
}

} // namespace atlas
