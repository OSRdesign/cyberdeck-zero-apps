/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, GPX tracks: the numbers and the words of the Tracks pages (see tracks_page.hpp).
 */
#include "tracks_page.hpp"

#include "format.hpp"
#include "place.hpp"
#include "places_gpx.hpp"
#include "places_text.hpp"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>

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

std::string group(long v, bool commas)
{
    std::string digits = std::to_string(v < 0 ? -v : v), out;
    for (std::size_t i = 0; i < digits.size(); ++i) {
        if (commas && i && (digits.size() - i) % 3 == 0) out += ',';
        out += digits[i];
    }
    return out;
}

std::string join(const std::vector<std::string> &parts, const char *sep)
{
    std::string s;
    for (const std::string &p : parts) {
        if (p.empty()) continue;
        if (!s.empty()) s += sep;
        s += p;
    }
    return s;
}

std::string cut_chars(const std::string &name, int max_chars)
{
    if (utf8_chars(name) <= max_chars) return name;
    std::size_t k = 0;
    int c = 0;
    while (k < name.size() && c < max_chars) {
        ++k;
        while (k < name.size() && (static_cast<unsigned char>(name[k]) & 0xC0) == 0x80) ++k;
        ++c;
    }
    return name.substr(0, k) + "...";
}

} // namespace

/* ---------------------------------------------------------------------------------------------------- numbers */

std::string trk_distance(double m, Units u)
{
    if (!(m >= 0) || !std::isfinite(m)) return std::string();
    if (u == Units::Mi) {
        const double feet = m * 3.280839895, miles = m / 1609.344;
        if (feet < 528.0) return fmt("%d ft", static_cast<int>(feet + 0.5));
        if (miles < 10.0) return fmt("%.2f mi", miles);
        if (miles < 100.0) return fmt("%.1f mi", miles);
        return fmt("%d mi", static_cast<int>(miles + 0.5));
    }
    if (m < 1000.0) return fmt("%d m", static_cast<int>(m + 0.5));
    if (m < 10000.0) return fmt("%.2f km", m / 1000.0);
    if (m < 100000.0) return fmt("%.1f km", m / 1000.0);
    return fmt("%d km", static_cast<int>(m / 1000.0 + 0.5));
}

std::string trk_duration(std::int64_t s)
{
    if (s < 0) s = 0;
    if (s < 60) return fmt("%d s", static_cast<int>(s));
    std::int64_t h = s / 3600, m = (s % 3600 + 30) / 60;
    if (m == 60) {
        ++h;
        m = 0;
    }
    if (h == 0) return fmt("%d min", static_cast<int>(m));
    return fmt("%d h %02d", static_cast<int>(h), static_cast<int>(m));
}

std::string trk_clock(std::int64_t s)
{
    if (s < 0) s = 0;
    return fmt("%02d:%02d:%02d", static_cast<int>(s / 3600), static_cast<int>(s % 3600 / 60), static_cast<int>(s % 60));
}

std::string trk_chip_clock(std::int64_t s)
{
    if (s < 0) s = 0;
    if (s >= 3600) return fmt("%d:%02d:%02d", static_cast<int>(s / 3600), static_cast<int>(s % 3600 / 60), static_cast<int>(s % 60));
    return fmt("%d:%02d", static_cast<int>(s / 60), static_cast<int>(s % 60));
}

std::string trk_speed(double mps, Units u)
{
    if (!(mps >= 0) || !std::isfinite(mps)) return std::string();
    if (u == Units::Mi) return fmt("%.1f mph", mps * 2.236936);
    const double v = mps * 3.6;
    return v < 100.0 ? fmt("%.1f km/h", v) : fmt("%d km/h", static_cast<int>(v + 0.5));
}

std::string trk_vert(double m, Units u, int sign)
{
    if (!std::isfinite(m)) return std::string();
    const long v = std::lround(u == Units::Mi ? m * 3.280839895 : m);
    const char *unit = u == Units::Mi ? " ft" : " m";
    const long mag = v < 0 ? -v : v;
    std::string s = group(mag, u == Units::Mi);
    if (sign > 0) return "+" + s + unit;
    if (sign < 0) return (mag == 0 ? "" : "-") + s + unit;
    return (v < 0 ? "-" : "") + s + unit;
}

const char *trk_dist_unit(Units u) { return u == Units::Mi ? "mi" : "km"; }
const char *trk_speed_unit(Units u) { return u == Units::Mi ? "mph" : "km/h"; }
const char *trk_vert_unit(Units u) { return u == Units::Mi ? "ft" : "m"; }

std::string trk_hhmm(std::int64_t t)
{
    const std::string iso = format_gpx_time(t);
    return iso.size() >= 16 ? iso.substr(11, 5) : std::string();
}

std::string trk_date(std::int64_t t)
{
    const std::string iso = format_gpx_time(t);
    return iso.size() >= 10 ? iso.substr(0, 10) : std::string();
}

std::string trk_points(int points, int segments)
{
    return count_label(static_cast<std::uint64_t>(std::max(0, points))) + ", " + std::to_string(segments) + (segments == 1 ? " segment" : " segments");
}

std::string trk_ago(std::int64_t ms)
{
    if (ms < 0) return std::string();
    const std::int64_t s = ms / 1000;
    if (s < 60) return fmt("Saved %d s ago", static_cast<int>(s));
    if (s < 3600) return fmt("Saved %d min ago", static_cast<int>(s / 60));
    return fmt("Saved %d h ago", static_cast<int>(s / 3600));
}

/* ---------------------------------------------------------------------------------------------------- the list */

ListText track_list_text(const TrackInfo &i, bool shown, Units u)
{
    ListText t;
    t.label = std::string(shown ? txt::kMarkOn : txt::kMarkOff) + i.name;
    t.value = trk_distance(i.distance_m, u);
    std::vector<std::string> full, shrt;
    if (i.has_start) full.push_back(trk_date(i.start_time));
    full.push_back(t.value);
    shrt.push_back(t.value);
    if (i.has_time) {
        full.push_back(trk_duration(i.time_s));
        shrt.push_back(trk_duration(i.time_s));
    }
    if (i.has_ele) {
        full.push_back(trk_vert(i.up_m, u, 1));
        shrt.push_back(trk_vert(i.up_m, u, 1));
    }
    t.detail_full = join(full, "   ");
    t.detail_short = join(shrt, ", ");
    return t;
}

const char *rec_state_word(RecState st)
{
    switch (st) {
    case RecState::Paused: return txt::kStatePaused;
    case RecState::WaitingForFix: return txt::kStateWaiting;
    default: return txt::kStateRecording;
    }
}

ListText recording_list_text(const std::string &name, RecState st, const TrackStats &s, std::int64_t elapsed_ms, Units u)
{
    ListText t;
    t.label = std::string(txt::kMarkOn) + name;
    t.value = st == RecState::Paused ? txt::kStatePaused : st == RecState::WaitingForFix ? txt::kStateNoFix : txt::kStateRec;   /* short: the name keeps its room */
    std::vector<std::string> full = {rec_state_word(st), trk_distance(s.distance_m, u), trk_duration(elapsed_ms / 1000)};
    std::vector<std::string> shrt = {rec_state_word(st), trk_distance(s.distance_m, u), trk_duration(elapsed_ms / 1000)};
    if (s.has_ele) full.push_back(trk_vert(s.up_m, u, 1));
    t.detail_full = join(full, "   ");
    t.detail_short = join(shrt, ", ");
    return t;
}

std::vector<std::string> trk_count_variants(int n, int shown)
{
    const std::string tr = n == 1 ? "track" : "tracks";
    return {fmt("%d of %d %s, %d on the map", n, kTracksMax, tr.c_str(), shown), fmt("%d %s, %d shown", n, tr.c_str(), shown), fmt("%d %s", n, tr.c_str())};
}

std::vector<std::string> trk_hint_variants(bool keyboard)
{
    if (keyboard) return {txt::kHintKeys, txt::kHintKeysShort, txt::kHintKeysOpt};
    return {txt::kHintTouch, txt::kHintTouchShort};
}

std::string trk_short_name(const std::string &name, int max_chars) { return cut_chars(name, max_chars); }

/* ---------------------------------------------------------------------------------------------------- the track page */

bool trk_has_elevation(const TrackInfo &i) { return i.has_ele; }

std::vector<StatRow> trk_stat_rows(const TrackInfo &i, Units u)
{
    std::vector<StatRow> rows;
    const char *dash = txt::kDash;
    rows.push_back({txt::kStatDistance, trk_distance(i.distance_m, u)});
    rows.push_back({txt::kStatTime, i.has_time ? trk_duration(i.time_s) : std::string(dash)});
    std::string avg = dash;
    if (i.has_time && i.time_s > 0) avg = trk_speed(i.distance_m / static_cast<double>(i.time_s), u);
    rows.push_back({txt::kStatAvg, avg});
    rows.push_back({txt::kStatPoints, trk_points(i.points, i.segments)});
    rows.push_back({txt::kStatClimb, i.has_ele ? trk_vert(i.up_m, u, 1) : std::string(dash)});
    rows.push_back({txt::kStatDescent, i.has_ele ? trk_vert(i.down_m, u, -1) : std::string(dash)});
    rows.push_back({txt::kStatLowest, i.has_ele ? trk_vert(i.min_ele, u, 0) : std::string(dash)});
    rows.push_back({txt::kStatHighest, i.has_ele ? trk_vert(i.max_ele, u, 0) : std::string(dash)});
    return rows;
}

std::string trk_sub_line(const TrackInfo &i)
{
    if (!i.has_start) return std::string();
    return trk_date(i.start_time) + ", started " + trk_hhmm(i.start_time);
}

std::string trk_summary_stats(const TrackStats &s, std::int64_t time_s, Units u)
{
    std::vector<std::string> parts = {trk_distance(s.distance_m, u)};
    if (s.has_time) parts.push_back(trk_duration(time_s));
    parts.push_back(count_label(static_cast<std::uint64_t>(s.points)) + (s.points == 1 ? " point" : " points"));
    return join(parts, ", ");
}

std::string trk_summary(const TrackInfo &i, Units u, bool with_date)
{
    std::vector<std::string> parts = {trk_distance(i.distance_m, u)};
    if (i.has_time) parts.push_back(trk_duration(i.time_s));
    parts.push_back(count_label(static_cast<std::uint64_t>(i.points)) + (i.points == 1 ? " point" : " points"));
    if (with_date && i.has_start) parts.push_back(trk_date(i.start_time));
    return join(parts, ", ");
}

std::string trk_file_name(const std::string &id) { return id + ".gpx"; }

/* ---------------------------------------------------------------------------------------------------- the Recording page */

std::vector<RecTile> rec_tiles(const TrackStats &s, std::int64_t elapsed_ms, double speed_now, bool has_fix, bool alt_has, double alt_m, Units u, bool paused_note)
{
    std::vector<RecTile> t;
    auto num = [](const std::string &s2, const char *unit) {   /* "3.42 km" -> value "3.42", unit "km" */
        const std::size_t sp = s2.find(' ');
        (void)unit;
        return sp == std::string::npos ? s2 : s2.substr(0, sp);
    };
    const std::string dist = trk_distance(s.distance_m, u);
    const std::size_t sp = dist.find(' ');
    t.push_back({txt::kTileDistance, num(dist, ""), sp == std::string::npos ? std::string(trk_dist_unit(u)) : dist.substr(sp + 1), ""});
    t.push_back({txt::kTileTime, trk_clock(elapsed_ms / 1000), "", paused_note ? "" : txt::kTileTimeNote});
    const std::string now = (has_fix && speed_now >= 0) ? trk_speed(speed_now, u) : std::string();
    std::string avg_line = "no fix";
    if (!now.empty()) {
        const std::string avg = elapsed_ms > 1000 ? trk_speed(s.distance_m / (static_cast<double>(elapsed_ms) / 1000.0), u) : std::string();
        avg_line = avg.empty() ? std::string() : "average " + avg.substr(0, avg.find(' '));
    }
    t.push_back({txt::kTileSpeed, now.empty() ? std::string("--") : now.substr(0, now.find(' ')), trk_speed_unit(u), avg_line});
    t.push_back({txt::kTilePoints, count_label(static_cast<std::uint64_t>(std::max(0, s.points))), "", std::to_string(s.segments) + (s.segments == 1 ? " segment" : " segments")});
    const std::string climb = s.has_ele ? trk_vert(s.up_m, u, 1) : std::string(txt::kDash);
    const std::size_t cs = climb.find(' ');
    t.push_back({txt::kTileClimb, s.has_ele ? climb.substr(0, cs) : climb, s.has_ele ? trk_vert_unit(u) : "", s.has_ele ? "down " + trk_vert(s.down_m, u, 0) : std::string()});
    std::string low = s.has_ele ? "low " + trk_vert(s.min_ele, u, 0).substr(0, trk_vert(s.min_ele, u, 0).find(' ')) + ", high " + trk_vert(s.max_ele, u, 0).substr(0, trk_vert(s.max_ele, u, 0).find(' ')) : std::string();
    const std::string altv = alt_has ? trk_vert(alt_m, u, 0) : std::string(txt::kDash);
    t.push_back({txt::kTileAltitude, alt_has ? altv.substr(0, altv.find(' ')) : altv, alt_has ? trk_vert_unit(u) : "", low});
    return t;
}

RecStatus rec_status(RecState st, PauseReason why, std::int64_t since_fix_ms, std::int64_t since_save_ms, SaveError save_error)
{
    RecStatus r;
    (void)why;
    switch (st) {
    case RecState::Paused:
        r.left = txt::kStatePaused;
        r.left_tone = RecTone::Warn;
        r.dot = false;
        break;
    case RecState::WaitingForFix:
        r.left = txt::kStateWaiting;
        r.left_tone = RecTone::Warn;
        r.dot = false;
        r.right = fmt("GPS: no fix for %d s", static_cast<int>(since_fix_ms / 1000));
        r.right_tone = RecTone::Warn;
        break;
    default:
        r.left = txt::kStateRecording;
        r.left_tone = RecTone::Bad;
        r.dot = true;
        break;
    }
    if (save_error != SaveError::None) {
        r.right = "Cannot save";
        r.right_tone = RecTone::Bad;
    } else if (r.right.empty()) {
        r.right = since_save_ms >= 0 ? trk_ago(since_save_ms) : std::string();
    }
    return r;
}

const char *rec_note(RecState st)
{
    if (st == RecState::WaitingForFix) return txt::kRecNoteNoFix;
    if (st == RecState::Paused) return txt::kRecNotePaused;
    return txt::kRecNote;
}

std::string rec_chip_text(RecState st, std::int64_t elapsed_ms, bool compact)
{
    const std::string clock = trk_chip_clock(elapsed_ms / 1000);
    switch (st) {
    case RecState::Paused: return compact ? std::string(txt::kChipPaused) : std::string(txt::kChipPaused) + " " + clock;
    case RecState::WaitingForFix: return txt::kChipNoFix;
    default: return std::string(txt::kChipRec) + " " + clock;
    }
}

std::string rec_menu_label(std::int64_t elapsed_ms) { return std::string(txt::kRowRecordingNow) + "  " + trk_chip_clock(elapsed_ms / 1000); }

/* ---------------------------------------------------------------------------------------------------- starting */

StartRefusal trk_check_start(const RecSample &s, bool tracks_full, bool no_folder)
{
    if (!s.gps_on) return StartRefusal::GpsOff;
    if (!s.has_fix) return StartRefusal::WaitingForFix;
    if (s.mono_ms - s.fix_ms > kStartMaxAgeMs) return StartRefusal::OldFix;
    if (no_folder) return StartRefusal::NoFolder;
    if (tracks_full) return StartRefusal::TracksFull;
    return StartRefusal::None;
}

Words start_refusal_words(StartRefusal r)
{
    switch (r) {
    case StartRefusal::GpsOff: return {txt::kRefOffTitle, txt::kRefOffText};
    case StartRefusal::WaitingForFix: return {txt::kRefWaitTitle, txt::kRefWaitText};
    case StartRefusal::OldFix: return {txt::kRefOldTitle, txt::kRefOldText};
    case StartRefusal::TracksFull: return {txt::kRefFullTitle, txt::kRefFullText};
    case StartRefusal::NoFolder: return {txt::kRefFolderTitle, txt::kRefFolderText};
    case StartRefusal::AlreadyRecording: return {txt::kRefWaitTitle, txt::kRefBusyText};
    default: return {"", ""};
    }
}

std::vector<std::string> start_question_lines(const std::string &name, const std::string &source_text, int fix_kind, double accuracy_m, bool compact)
{
    std::vector<std::string> l;
    if (!compact) l.push_back("Name: " + name);
    l.push_back("GPS: " + source_text);
    std::string fix = fix_kind == 3 ? "Fix: 3D" : "Fix: 2D";
    if (accuracy_m > 0) fix += fmt(", accuracy %d m", static_cast<int>(accuracy_m + 0.5));
    fix += compact ? "." : ". " + std::string(txt::kStartRuleLong);
    l.push_back(fix);
    l.push_back(compact ? txt::kStartFrontShort : txt::kStartFront);
    return l;
}

/* ---------------------------------------------------------------------------------------------------- stop, leave, return, trouble */

bool trk_is_short(const TrackStats &s) { return s.points < 10 || s.distance_m < 50.0; }

std::vector<std::string> stop_lines(const std::string &name, const TrackStats &s, std::int64_t time_s, Units u, bool compact)
{
    /* the numbers are on a line of their own: the toolkit breaks a line at a full stop, so "3.42 km" must not be in the middle of a sentence */
    std::vector<std::string> l;
    if (trk_is_short(s)) {
        l.push_back(fmt("Only %d %s, %s. ", s.points, s.points == 1 ? "point" : "points", trk_distance(s.distance_m, u).c_str()) + txt::kStopShortText);
        l.push_back(txt::kStopShortAsk);
        return l;
    }
    l.push_back(name);
    std::string sm = trk_summary_stats(s, time_s, u);
    if (s.has_ele) sm += ", " + trk_vert(s.up_m, u, 1);
    l.push_back(sm + ".");
    if (!compact) l.push_back(txt::kStopSaveText);
    return l;
}

std::vector<std::string> discard_lines(const std::string &name, const TrackStats &s, std::int64_t time_s, Units u, bool compact)
{
    std::vector<std::string> l;
    l.push_back(name);
    l.push_back(trk_summary_stats(s, time_s, u) + ".");
    l.push_back(txt::kDiscardText2);
    if (!compact) l.push_back(txt::kDiscardText3);
    return l;
}

std::vector<std::string> leave_lines(const std::string &name, const TrackStats &s, std::int64_t time_s, Units u, bool compact)
{
    std::vector<std::string> l;
    if (compact) {
        l.push_back(txt::kLeaveTextShort);
        return l;
    }
    std::vector<std::string> parts = {trk_distance(s.distance_m, u)};
    if (s.has_time) parts.push_back(trk_duration(time_s));
    l.push_back(txt::kLeaveTextLong);
    l.push_back(name);
    l.push_back(join(parts, ", "));
    l.push_back(txt::kLeaveText2);
    return l;
}

std::vector<std::string> away_lines(std::int64_t from_utc, std::int64_t to_utc, std::int64_t away_ms, bool compact)
{
    std::vector<std::string> l;
    const std::int64_t mins = std::max<std::int64_t>(1, (away_ms + 30000) / 60000);
    const std::string a = trk_hhmm(from_utc), b = trk_hhmm(to_utc);
    if (compact) {
        l.push_back("Atlas was away from " + a + " to " + b + ". No points were saved; the track has a gap.");
        l.push_back(txt::kAwayAsk);
        return l;
    }
    l.push_back("Atlas was not in front from " + a + " to " + b + " (" + std::to_string(static_cast<long long>(mins)) + " min), so no points were saved. The track has a gap there.");
    l.push_back(txt::kAwayAsk);
    return l;
}

std::vector<std::string> recover_lines(const RecoverInfo &r, Units u)
{
    std::vector<std::string> parts = {trk_distance(r.distance_m, u)};
    if (r.has_time) parts.push_back(trk_duration(r.time_s));
    parts.push_back(count_label(static_cast<std::uint64_t>(r.points)) + (r.points == 1 ? " point" : " points"));
    const std::string when = r.has_start ? trk_date(r.start_time) + " " + trk_hhmm(r.start_time) : std::string();
    return {std::string("Recovered a track") + (when.empty() ? "" : " from " + when) + ":", join(parts, ", ") + ".", txt::kRecoverNote};
}

std::vector<std::string> recover_discard_lines(const RecoverInfo &r, Units u)
{
    const std::string when = r.has_start ? trk_date(r.start_time) + " " + trk_hhmm(r.start_time) : std::string();
    return {std::string("Recovered track") + (when.empty() ? "" : " from " + when) + " (" + trk_distance(r.distance_m, u) + ").", txt::kRecoverBackupNote};
}

Words write_failed_words(SaveError e)
{
    (void)e;
    return {txt::kWriteTitle, txt::kWriteText};
}

int dialog_ring_step(int current, int count, DlgKey key)
{
    if (count <= 0) return 0;
    if (key == DlgKey::Forward) return std::min(count - 1, current + 1);
    if (key == DlgKey::Back) return std::max(0, current - 1);
    return current;
}

/* ---------------------------------------------------------------------------------------------------- import and export */

std::string tracks_word(int n) { return n == 1 ? "1 track" : fmt("%d tracks", n); }

ImportCardText import_card(const ImportPlan *places, const TracksImportPlan *tracks, bool places_full, bool tracks_full)
{
    ImportCardText c;
    int skipped = 0, np = 0, nt = 0;
    if (places) {
        c.has_places = true;
        np = static_cast<int>(places->add.size());
        skipped += places->skipped();
        c.place_rows.push_back({txt::kPreviewNew, fmt("%d", np)});
        c.place_rows.push_back({txt::kPreviewHere, fmt("%d", places->already_here)});
        c.place_rows.push_back({txt::kPreviewNoPos, fmt("%d", places->no_position)});
        if (places->over_limit > 0) c.place_rows.push_back({txt::kPreviewOver, fmt("%d", places->over_limit)});
    }
    if (tracks) {
        c.has_tracks = true;
        nt = static_cast<int>(tracks->add.size());
        skipped += tracks->skipped();
        c.track_rows.push_back({txt::kPrevTracksNew, fmt("%d", nt)});
        c.track_rows.push_back({txt::kPrevTracksHere, fmt("%d", tracks->already_here)});
        c.track_rows.push_back({txt::kPrevTracksNoPoints, fmt("%d", tracks->no_points)});
        c.track_rows.push_back({txt::kPrevTracksLong, fmt("%d", tracks->too_long)});
        if (tracks->over_limit > 0) c.track_rows.push_back({txt::kPrevTracksOver, fmt("%d", tracks->over_limit)});
    }
    if (places && tracks) c.headline = places_word(np) + ", " + tracks_word(nt);
    else if (places) c.headline = places_word(np);
    else c.headline = tracks_word(nt);
    c.sub = fmt("%d skipped", skipped);
    if (np + nt == 0 && skipped > 0) {
        if ((places && places_full) || (tracks && tracks_full)) c.sub += ": the list is full";
    }
    c.can_import = np + nt > 0;
    if (!c.can_import) c.button = txt::kPrevRowImport;
    else if (places && tracks) c.button = fmt("Import %d + %d", np, nt);
    else c.button = fmt("Import %d", np + nt);
    return c;
}

const char *import_what_label(ImportWhat w)
{
    switch (w) {
    case ImportWhat::PlacesOnly: return txt::kPrevPlacesOnly;
    case ImportWhat::TracksOnly: return txt::kPrevTracksOnly;
    default: return txt::kPrevBoth;
    }
}

std::string import_both_notice(int places_added, int tracks_added, int skipped)
{
    std::string s;
    if (places_added > 0 && tracks_added > 0) s = places_word(places_added) + " and " + tracks_word(tracks_added);
    else if (tracks_added > 0) s = tracks_word(tracks_added);
    else s = places_word(places_added);
    s += " added";
    if (skipped > 0) s += fmt(", %d skipped", skipped);
    return s;
}

std::vector<std::pair<std::string, std::string>> import_track_list(const TracksGpxResult &file, const TracksImportPlan &plan, Units u, int limit)
{
    std::vector<std::pair<std::string, std::string>> out;
    std::size_t next = 0;
    int here_left = plan.already_here;
    int index = 0;
    for (const ParsedTrack &p : file.tracks) {
        ++index;
        if (static_cast<int>(out.size()) >= limit) break;
        std::string name = clean_track_name(p.track.name);
        if (name.empty()) name = p.track.stats.has_start ? auto_track_name(p.track.stats.start_time) : "Track " + std::to_string(index);
        std::string state;
        if (p.no_points()) state = txt::kPrevListEmpty;
        else if (p.too_long) state = txt::kPrevListLong;
        else if (next < plan.add.size() && plan.add[next].name == name && plan.add[next].point_count() == p.points_total) {
            state = txt::kPrevListNew;
            ++next;
        } else if (here_left > 0) {
            state = txt::kPrevListHere;
            --here_left;
        } else {
            state = txt::kPrevListOver;
        }
        std::string v = state;
        if (!p.no_points() && !p.too_long) v = trk_distance(p.track.stats.distance_m, u) + ", " + state;
        out.push_back({name, v});
    }
    return out;
}

std::string export_tracks_file(const std::string &track_name, bool all, std::int64_t now_utc)
{
    if (!all) return export_name_one(track_name);
    std::string date = trk_date(now_utc);
    if (date.empty()) date = "1970-01-01";
    return "tracks-" + date + ".gpx";
}

std::string export_tracks_done(int tracks, const std::string &where, const std::vector<std::string> &files)
{
    std::string f = files.empty() ? std::string() : files.front();
    if (files.size() > 1) return tracks_word(tracks) + " " + where + " as " + f + " and " + std::to_string(files.size() - 1) + " more.";
    return tracks_word(tracks) + " " + where + " as " + f + ".";
}

Words export_failed_words(const ExportOutcome &o, bool dest_is_stick)
{
    switch (o.error) {
    case ExportError::NoStick: return {txt::kExpNoStickTitle, txt::kExpNoStickText};
    case ExportError::NoSpace:
        return {txt::kExpNoSpaceTitle, std::string("The ") + (dest_is_stick ? "stick" : "folder") + " has " + bytes_label(o.free) + " free; this file needs " + bytes_label(o.needed) +
                                           ". Nothing was written. Choose another place."};
    case ExportError::Nothing: return {txt::kSaveFailTitle, txt::kExpNothing};
    case ExportError::ReadFailed: return {txt::kSaveFailTitle, txt::kExpReadFail};
    default: return {txt::kSaveFailTitle, txt::kSaveFailText};
    }
}

std::string damaged_track_notice(const std::string &id) { return id + txt::kDamagedTrackSuffix + id + ".gpx.damaged"; }

} // namespace atlas
