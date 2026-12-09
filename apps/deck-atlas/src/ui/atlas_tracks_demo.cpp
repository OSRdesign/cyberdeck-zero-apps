/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, GPX tracks: the scenes' made-up tracks and walk (see atlas_tracks_demo.hpp). HARNESS ONLY: compiled only where CDK_APP_DIR is defined.
 */
#include "atlas_tracks_demo.hpp"

#ifdef CDK_APP_DIR

#include "places_gpx.hpp"
#include "tracks_gpx.hpp"
#include "tracks_model.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace atlasui {

/* A disk that is the real one until the scenario says it is full or read-only. */
class DemoFaultIo : public atlas::TrackFileIo {
public:
    explicit DemoFaultIo(std::unique_ptr<atlas::TrackFileIo> inner) : inner_(std::move(inner)) {}
    void arm(atlas::IoError e) { armed_ = e; }
    void set_free(std::uint64_t bytes) { free_ = bytes; has_free_ = true; }

    bool read(const std::string &path, std::string &out, std::size_t max_bytes) override { return inner_->read(path, out, max_bytes); }
    bool write_atomic(const std::string &path, const std::string &data) override { return fails(path) ? false : inner_->write_atomic(path, data); }
    bool exists(const std::string &path) override { return inner_->exists(path); }
    bool make_dirs(const std::string &path) override { return inner_->make_dirs(path); }
    bool append(const std::string &path, const std::string &data) override { return fails(path) ? false : inner_->append(path, data); }
    bool remove(const std::string &path) override { return inner_->remove(path); }
    bool rename_file(const std::string &from, const std::string &to) override { return inner_->rename_file(from, to); }
    bool list(const std::string &dir, std::vector<std::string> &names) override { return inner_->list(dir, names); }
    bool file_size(const std::string &path, std::uint64_t &out) override { return inner_->file_size(path, out); }
    bool free_bytes(const std::string &path, std::uint64_t &out) override
    {
        if (has_free_) {
            out = free_;
            return true;
        }
        return inner_->free_bytes(path, out);
    }
    atlas::IoError last_error() const override { return failed_ ? armed_ : inner_->last_error(); }

private:
    bool fails(const std::string &path)
    {
        failed_ = false;
        if (armed_ == atlas::IoError::None || path.find("/tracks/") == std::string::npos) return false;   /* the Tracks folder only: never the stick of an export */
        failed_ = true;
        return true;
    }
    std::unique_ptr<atlas::TrackFileIo> inner_;
    atlas::IoError armed_ = atlas::IoError::None;
    bool failed_ = false, has_free_ = false;
    std::uint64_t free_ = 0;
};

bool DemoTracks::token(const char *t) const
{
    const std::string needle = t;
    std::size_t i = 0;
    while (i <= scenario.size()) {
        std::size_t j = scenario.find('+', i);
        if (j == std::string::npos) j = scenario.size();
        if (scenario.compare(i, j - i, needle) == 0 && j - i == needle.size()) return true;
        i = j + 1;
    }
    return false;
}

std::unique_ptr<atlas::TrackFileIo> demo_tracks_io(std::unique_ptr<atlas::TrackFileIo> inner) { return std::make_unique<DemoFaultIo>(std::move(inner)); }

namespace {

constexpr double kPi = 3.14159265358979323846;

struct Spec {
    const char *name;
    const char *start;   /* UTC */
    double length_m, duration_s, climb_m;
};

std::int64_t utc_of(const char *iso)
{
    std::int64_t t = 0;
    atlas::parse_gpx_time(iso, t);
    return t;
}

/* A walk in local metres (x east, y north) that turns gently: a path of the given length, drawn from its anchor (the first point, or the last when from_end). */
atlas::Track make_track(const std::string &name, double lat, double lon, bool anchor_is_end, double length_m, double duration_s, double climb_m, std::int64_t start_utc, bool ele,
                        bool timed, double step_m, int seed, double heading0)
{
    const int n = std::max(2, static_cast<int>(length_m / step_m) + 1);
    std::vector<double> xs(static_cast<std::size_t>(n)), ys(static_cast<std::size_t>(n));
    double x = 0, y = 0, h = heading0 * kPi / 180.0;
    const double ds = length_m / (n - 1);
    for (int i = 0; i < n; ++i) {
        xs[static_cast<std::size_t>(i)] = x;
        ys[static_cast<std::size_t>(i)] = y;
        const double f = static_cast<double>(i) / (n - 1);
        h += (0.035 * std::sin(f * 2 * kPi * (2 + seed % 3) + seed) + 0.012 * std::sin(f * 2 * kPi * 7 + 2 * seed)) * (ds / 15.0) * 2.0;
        x += std::sin(h) * ds;
        y += std::cos(h) * ds;
    }
    const double ox = anchor_is_end ? xs.back() : xs.front(), oy = anchor_is_end ? ys.back() : ys.front();
    atlas::Track t;
    t.name = name;
    atlas::TrackSegment seg;
    const double k = 111320.0;
    for (int i = 0; i < n; ++i) {
        atlas::TrackPoint p;
        const double dx = xs[static_cast<std::size_t>(i)] - ox, dy = ys[static_cast<std::size_t>(i)] - oy;
        p.lat = lat + dy / k;
        p.lon = lon + dx / (k * std::cos(lat * kPi / 180.0));
        const double f = static_cast<double>(i) / (n - 1);
        if (ele) {
            p.has_ele = true;
            p.ele = 40.0 + climb_m * (0.5 - 0.5 * std::cos(4 * kPi * f)) * 0.5 - 0.06 * climb_m * f + 0.4 * std::sin(f * 90.0 + seed);
        }
        if (timed) {
            p.has_time = true;
            p.time = start_utc + static_cast<std::int64_t>(std::llround(f * duration_s));
        }
        seg.pts.push_back(p);
    }
    t.segs.push_back(std::move(seg));
    t.recompute();
    return t;
}

void save(atlas::TracksStore &store, atlas::Track t)
{
    const bool has_start = t.segs.empty() || t.segs[0].pts.empty() ? false : t.segs[0].pts[0].has_time;
    const std::int64_t start = has_start ? t.segs[0].pts[0].time : 0;
    const std::string id = store.new_id(has_start, start);
    (void)store.save_track(std::move(t), id, false);
}

std::string rec_text_of(const atlas::Track &t)
{
    std::string s = atlas::tracks_gpx_head() + atlas::track_open_xml(t.name);
    for (const atlas::TrackSegment &seg : t.segs) {
        s += "    <trkseg>\n";
        for (const atlas::TrackPoint &p : seg.pts) s += atlas::trkpt_xml(p);
    }
    return s;   /* never closed: what the recorder's autosave file looks like after a power loss */
}

} // namespace

std::shared_ptr<DemoTracks> demo_tracks_start(const std::string &dir, atlas::TrackFileIo &io, double lat, double lon)
{
    auto d = std::make_shared<DemoTracks>();
    const char *sc = std::getenv("DECKATLAS_TRACKS");
    d->scenario = sc && *sc ? sc : "";
    d->lat = lat;
    d->lon = lon;
    d->fault = dynamic_cast<DemoFaultIo *>(&io);
    d->rec = d->token("rec") || d->token("rec-paused") || d->token("rec-nofix") || d->token("rec-gap") || d->token("rec-short") || d->token("rec-limit");
    d->paused = d->token("rec-paused");
    d->nofix = d->token("rec-nofix");
    d->gap = d->token("rec-gap");
    d->is_short = d->token("rec-short");
    d->limit = d->token("rec-limit");
    d->walk_on = d->token("walkon") || d->limit;
    d->late_fail = d->token("late-fail");
    d->old_fix = d->token("old-fix");
    d->script_feed = d->rec || d->old_fix;
    d->base_utc = utc_of("2026-12-08T14:32:00Z");
    d->cur_lat = lat;
    d->cur_lon = lon;
    if (d->limit) d->speed_mps = 12.0;

    /* the folder starts empty: a run of the harness has its own tracks */
    io.make_dirs(dir);
    std::vector<std::string> names;
    if (io.list(dir, names))
        for (const std::string &n : names) (void)io.remove(dir + "/" + n);

    atlas::TracksStore store(dir, io);
    store.load();
    const Spec sample[] = {{"Morning walk", "2026-12-08T08:14:00Z", 4200, 3120, 38},
                           {"Harbour loop", "2026-12-07T10:05:00Z", 11800, 9660, 120},
                           {"\xE3\x82\xAB\xE3\x83\x95\xE3\x82\xA7\xE5\xB7\xA1\xE3\x82\x8A", "2026-12-05T13:20:00Z", 3100, 2880, 12},
                           {"\xE5\x92\x96\xE5\x95\xA1\xE9\xA6\x86\xE7\x8E\xAF\xE7\xBA\xBF", "2026-12-03T09:40:00Z", 7500, 5760, 64},
                           {"Ridge path to the north pass", "2026-11-29T07:30:00Z", 14900, 15120, 612},
                           {"Bike to the lake", "2026-11-21T15:00:00Z", 32400, 7080, 210}};
    const char *longname = "Evening loop around the old harbour, past the lighthouse and back via the market square";
    if (d->token("sample")) {
        int i = 0;
        for (const Spec &s : sample) save(store, make_track(s.name, lat + 0.002 * i, lon - 0.003 * i, false, s.length_m, s.duration_s, s.climb_m, utc_of(s.start), true, true, 40.0, i + 1, 40.0 + 25 * i)), ++i;
    }
    if (d->token("near")) {
        const Spec near[] = {{"Morning walk", "2026-12-08T08:14:00Z", 1800, 1500, 22}, {"Harbour loop", "2026-12-07T10:05:00Z", 1300, 1100, 14}, {"Park path", "2026-12-05T13:20:00Z", 900, 780, 6}};
        const double off[3][2] = {{-0.004, -0.006}, {0.0035, -0.002}, {-0.002, 0.005}};
        int i = 0;
        for (const Spec &s : near) {
            save(store, make_track(s.name, lat + off[i][0], lon + off[i][1], false, s.length_m, s.duration_s, s.climb_m, utc_of(s.start), true, true, 12.0, i + 2, 20.0 + 70 * i));
            ++i;
        }
    }
    if (d->token("one")) save(store, make_track("Morning walk", lat, lon, false, 4200, 3120, 38, utc_of("2026-12-08T08:14:00Z"), true, true, 40.0, 1, 40));
    if (d->token("noele")) save(store, make_track("Morning walk", lat, lon, false, 4200, 3120, 0, utc_of("2026-12-08T08:14:00Z"), false, true, 40.0, 1, 40));
    if (d->token("notime")) save(store, make_track("Imported walk", lat, lon, false, 2600, 0, 30, 0, true, false, 40.0, 2, 120));
    if (d->token("cjk")) {
        const char *n[] = {"\xE6\x9C\x9D\xE3\x81\xAE\xE6\x95\xA3\xE6\xAD\xA9 \xE5\x85\xAC\xE5\x9C\x92",
                           "\xE5\x92\x96\xE5\x95\xA1\xE9\xA6\x86\xE7\x8E\xAF\xE7\xBA\xBF \xE8\x80\x81\xE5\x9F\x8E\xE5\x8C\xBA\xE5\x8C\x97\xE9\x97\xA8\xE5\x88\xB0\xE6\xB2\xB3\xE8\xBE\xB9\xE5\x86\x8D\xE5\x9B\x9E\xE6\x9D\xA5", longname, "Harbour loop"};
        const char *t0[] = {"2026-12-08T08:14:00Z", "2026-12-07T10:05:00Z", "2026-12-05T13:20:00Z", "2026-12-03T09:40:00Z"};
        const double len[] = {4200, 11800, 3100, 7500};
        for (int i = 0; i < 4; ++i) save(store, make_track(n[i], lat + 0.001 * i, lon, false, len[i], len[i] / 1.3, 20 + 10 * i, utc_of(t0[i]), true, true, 40.0, i + 1, 30 + 40 * i));
    }
    if (d->token("long")) {
        save(store, make_track(longname, lat, lon, false, 4200, 3120, 38, utc_of("2026-12-08T08:14:00Z"), true, true, 40.0, 1, 40));
        save(store, make_track("Harbour loop", lat, lon, false, 11800, 9660, 120, utc_of("2026-12-07T10:05:00Z"), true, true, 40.0, 2, 90));
    }
    if (d->token("many")) {
        for (int i = 0; i < 60; ++i) {
            char name[48];
            std::snprintf(name, sizeof name, "Walk %02d", 60 - i);
            const double len = 800 + 53.0 * (i % 17) * 7;
            save(store, make_track(name, lat + 0.0004 * (i % 9), lon + 0.0005 * (i % 7), false, len, len / 1.3, 5 + (i % 11) * 6, utc_of("2026-12-08T08:14:00Z") - 86400LL * i, true, true, 80.0, i + 1, 15.0 * i));
        }
    }
    if (d->token("full")) {
        for (int i = 0; i < atlas::kTracksMax; ++i) {
            char name[48];
            std::snprintf(name, sizeof name, "Track %03d", atlas::kTracksMax - i);
            save(store, make_track(name, lat, lon, false, 300, 240, 3, utc_of("2026-12-08T08:14:00Z") - 3600LL * i, true, true, 60.0, i + 1, 11.0 * i));
        }
    }
    if (d->token("import")) {   /* the files of the Import scenes, next to the Tracks folder: the browser starts there */
        d->import_dir = dir.substr(0, dir.rfind('/')) + "/import";
        io.make_dirs(d->import_dir);
        std::vector<std::string> old;
        if (io.list(d->import_dir, old))
            for (const std::string &n : old) (void)io.remove(d->import_dir + "/" + n);
        auto head = [](const std::string &body) { return atlas::tracks_gpx_head() + body + atlas::tracks_gpx_tail(); };
        auto wpt = [](const char *name, double la, double lo) {
            char b[200];
            std::snprintf(b, sizeof b, "  <wpt lat=\"%.6f\" lon=\"%.6f\"><name>%s</name></wpt>\n", la, lo, name);
            return std::string(b);
        };
        std::string places;
        places += wpt("Cafe", lat + 0.001, lon + 0.001);
        places += wpt("Car park", lat - 0.001, lon + 0.002);
        places += wpt("Viewpoint", lat + 0.002, lon - 0.001);
        places += wpt("Fountain", lat - 0.002, lon - 0.002);
        places += wpt("Bridge", lat + 0.003, lon + 0.003);
        places += wpt("Station", lat - 0.003, lon + 0.001);
        std::string both = places, only = "";
        std::vector<atlas::Track> ts;
        ts.push_back(make_track("Morning walk", lat - 0.004, lon - 0.006, false, 1800, 1500, 22, utc_of("2026-12-08T08:14:00Z"), true, true, 12.0, 2, 20));   /* the same as the sample's: already here */
        ts.push_back(make_track("Old river path", lat + 0.004, lon + 0.002, false, 2400, 1900, 30, utc_of("2026-11-14T09:00:00Z"), true, true, 12.0, 3, 80));
        ts.push_back(make_track("Hill climb", lat - 0.001, lon + 0.006, false, 1500, 1500, 90, utc_of("2026-11-09T10:30:00Z"), true, true, 12.0, 4, 140));
        ts.push_back(make_track("Forest loop", lat + 0.002, lon - 0.005, false, 1100, 900, 12, utc_of("2026-11-02T07:50:00Z"), true, true, 12.0, 5, 200));
        std::string trk;
        for (const atlas::Track &t : ts) trk += atlas::track_xml(t);
        trk += "  <trk><name>Empty one</name><trkseg/></trk>\n";
        (void)io.write_atomic(d->import_dir + "/walks-2026-11.gpx", head(places + trk));
        (void)io.write_atomic(d->import_dir + "/places-2026-11.gpx", head(places));
        (void)io.write_atomic(d->import_dir + "/tracks-only.gpx", head(trk));
        (void)io.write_atomic(d->import_dir + "/routes-only.gpx", head("  <rte><name>A route</name><rtept lat=\"12.3\" lon=\"65.4\"/></rte>\n"));
        (void)io.write_atomic(d->import_dir + "/damaged.gpx", "<gpx><trk><name>cut");
        (void)both;
        (void)only;
    }
    if (d->token("damaged")) {
        (void)io.write_atomic(dir + "/walk-old.gpx", "<gpx><trk><name>cut");
    }
    if (d->token("recover") || d->token("recover2")) {
        atlas::Track t = make_track("Track 2026-12-08 14:32", lat, lon, true, 3420, 2467, 86, utc_of("2026-12-08T14:32:00Z"), true, true, 10.0, 3, 70);
        (void)io.write_atomic(dir + "/track-20261208-143207.gpx.rec", rec_text_of(t));
        if (d->token("recover2")) {
            atlas::Track u = make_track("Track 2026-12-06 09:10", lat, lon, true, 1200, 900, 12, utc_of("2026-12-06T09:10:00Z"), true, true, 10.0, 5, 120);
            (void)io.write_atomic(dir + "/track-20261206-091005.gpx.rec", rec_text_of(u));
        }
    }
    if (d->fault) {
        const char *f = std::getenv("DECKATLAS_TRACKS_FAIL");
        const std::string fail = f ? f : "";
        if (fail == "diskfull") d->fault->arm(atlas::IoError::DiskFull);
        else if (fail == "readonly") d->fault->arm(atlas::IoError::ReadOnly);
        else if (fail == "nospace") d->fault->set_free(2048);
    }
    return d;
}

void demo_tracks_ready(DemoTracks &d, atlas::Recorder &rec, std::int64_t real_now_ms, std::int64_t &skew_ms)
{
    if (!d.rec) return;
    /* the walk: a path that ends at the demonstration GPS's point, walked at one fix a second on a clock of its own */
    double length = 3420, elapsed_s = 2467, step = 1.386;
    if (d.is_short) {
        length = 12;
        elapsed_s = 10;
        step = 1.2;
    }
    if (d.limit) {
        length = 99997.0 * 10.0;
        elapsed_s = 99997.0 * 5.0;
        step = 2.0;
    }
    d.v0 = 1000000;
    const atlas::Track path = make_track("walk", d.lat, d.lon, true, length, elapsed_s, 86, d.base_utc, true, true, std::max(0.5, step), 3, 70);
    std::vector<atlas::TrackPoint> pts;
    for (const atlas::TrackSegment &s : path.segs) pts.insert(pts.end(), s.pts.begin(), s.pts.end());
    const std::int64_t total = static_cast<std::int64_t>(elapsed_s);
    auto at = [&](std::int64_t sec) {   /* the walk's position after sec seconds (the points are evenly spread in time) */
        const double f = static_cast<double>(sec) / static_cast<double>(std::max<std::int64_t>(1, total)) * static_cast<double>(pts.size() - 1);
        const std::size_t i = std::min(pts.size() - 1, static_cast<std::size_t>(f));
        const std::size_t j = std::min(pts.size() - 1, i + 1);
        const double u = f - static_cast<double>(i);
        atlas::TrackPoint p = pts[i];
        p.lat = pts[i].lat + (pts[j].lat - pts[i].lat) * u;
        p.lon = pts[i].lon + (pts[j].lon - pts[i].lon) * u;
        p.ele = pts[i].ele + (pts[j].ele - pts[i].ele) * u;
        return p;
    };
    auto sample = [&](std::int64_t sec) {
        const atlas::TrackPoint p = at(sec);
        atlas::RecSample s;
        s.mono_ms = d.v0 + sec * 1000;
        s.gps_on = true;
        s.has_fix = true;
        s.fix_ms = s.mono_ms;
        s.lat = p.lat;
        s.lon = p.lon;
        s.has_alt = true;
        s.alt = p.ele;
        s.has_utc = true;
        s.utc = d.base_utc + sec;
        return s;
    };
    if (rec.start(sample(0)) != atlas::StartRefusal::None) return;
    const std::int64_t fail_at = d.late_fail ? total - 40 : -1;
    for (std::int64_t sec = 1; sec <= total; ++sec) {
        if (fail_at >= 0 && sec == fail_at && d.fault) d.fault->arm(atlas::IoError::DiskFull);
        if (d.gap && sec >= 1200 && sec < 1232) {   /* a fix gap: the recorder ends the segment after 10 s */
            atlas::RecSample s = sample(sec);
            s.has_fix = false;
            rec.feed(s);
            continue;
        }
        rec.feed(sample(sec));
    }
    d.last_fix_ms = d.v0 + total * 1000;
    d.cur_lat = d.lat;
    d.cur_lon = d.lon;
    const std::int64_t end_v = d.v0 + total * 1000;
    skew_ms = end_v - real_now_ms;
    if (d.nofix) skew_ms += 14000;
    if (d.paused) rec.pause(end_v);
}

bool demo_tracks_sample(DemoTracks &d, std::int64_t now, atlas::RecSample &out)
{
    if (!d.script_feed) return false;
    out = atlas::RecSample();
    out.mono_ms = now;
    out.gps_on = true;
    if (d.nofix) {
        out.has_fix = false;
        return true;
    }
    if (d.old_fix) {   /* a fix that is 15 s old: Start refuses ("Position is old") */
        out.has_fix = true;
        out.fix_ms = now - 15000;
        out.lat = d.lat;
        out.lon = d.lon;
        out.has_utc = true;
        out.utc = d.base_utc;
        return true;
    }
    const std::int64_t fix = (now / 1000) * 1000;
    if (d.walk_on && d.last_fix_ms > 0 && fix > d.last_fix_ms) {   /* it goes on walking east along its heading */
        const double dt = static_cast<double>(fix - d.last_fix_ms) / 1000.0;
        const double a = d.heading * kPi / 180.0, m = d.speed_mps * dt;
        d.cur_lat += std::cos(a) * m / 111320.0;
        d.cur_lon += std::sin(a) * m / (111320.0 * std::cos(d.cur_lat * kPi / 180.0));
    }
    d.last_fix_ms = fix;
    out.has_fix = true;
    out.fix_ms = fix;
    out.lat = d.cur_lat;
    out.lon = d.cur_lon;
    out.has_alt = true;
    out.alt = 148;
    out.has_utc = true;
    out.utc = d.base_utc + (fix - d.v0) / 1000;
    return true;
}

} // namespace atlasui

#endif
