/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas tests, GPX tracks: the reader and the writer. The fixtures of tests/fixtures/tracks with their hand-worked numbers, the
 * file-level answers (cannot read, too big, no tracks), the limits (16 MB, 100,000 points, the tracks one file may hold), every
 * truncation of a file (strict: an error; salvage: the points completed so far), hostile text, 3000 mutations, the writer's golden text
 * and its round trip, and that the Places reader still ignores tracks exactly as before.
 */
#include "check.hpp"
#include "place.hpp"
#include "places_gpx.hpp"
#include "tracks_gpx.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

using namespace atlas;

namespace {

const double kStep = 6371000.0 * 3.14159265358979323846 / 180.0 / 1000.0;

std::string fixture(const char *name) { return test_read_file(test_app_dir() + "/tests/fixtures/tracks/" + name); }

std::int64_t T(const char *iso)
{
    std::int64_t t = 0;
    CHECK(parse_gpx_time(iso, t));
    return t;
}

void basic_fixture()
{
    const std::string text = fixture("walk-basic.gpx");
    CHECK(!text.empty());
    TracksGpxResult r = parse_tracks_gpx(text);
    CHECK(r.ok());
    CHECK_EQ(r.trk_total, 1);
    CHECK_EQ(static_cast<int>(r.tracks.size()), 1);
    const ParsedTrack &p = r.tracks[0];
    CHECK_EQ(p.track.name, "Harbour loop");
    CHECK_EQ(p.points_total, 4);
    CHECK_EQ(p.bad_points, 0);
    CHECK(!p.too_long);
    CHECK_EQ(static_cast<int>(p.track.segs.size()), 1);
    CHECK_EQ(static_cast<int>(p.track.segs[0].pts.size()), 4);
    CHECK_NEAR(p.track.segs[0].pts[2].ele, 104.0, 1e-9);
    CHECK(p.track.segs[0].pts[2].has_time);
    CHECK_EQ(p.track.segs[0].pts[2].time, T("2026-12-08T10:00:20Z"));
    const TrackStats &s = p.track.stats;
    CHECK_NEAR(s.distance_m, 3 * kStep, 0.01);
    CHECK_EQ(s.time_s, 30);
    CHECK_NEAR(s.up_m, 4.0, 1e-9);
    CHECK_NEAR(s.down_m, 3.5, 1e-9);
    CHECK_NEAR(s.min_ele, 100.0, 1e-9);
    CHECK_NEAR(s.max_ele, 104.0, 1e-9);
    CHECK_EQ(s.start_time, T("2026-12-08T10:00:00Z"));
    /* the numbers without keeping the points are the same */
    TracksParseOptions o;
    o.keep_points = false;
    TracksGpxResult n = parse_tracks_gpx(text, o);
    CHECK(n.ok());
    CHECK_EQ(static_cast<int>(n.tracks[0].track.segs.size()), 0);
    CHECK_EQ(n.tracks[0].points_total, 4);
    CHECK_NEAR(n.tracks[0].track.stats.distance_m, s.distance_m, 1e-9);
    CHECK_EQ(n.tracks[0].track.stats.time_s, s.time_s);
    CHECK_NEAR(n.tracks[0].track.stats.up_m, s.up_m, 1e-9);
}

void segments_fixture()
{
    TracksGpxResult r = parse_tracks_gpx(fixture("three-segments.gpx"));
    CHECK(r.ok());
    CHECK_EQ(static_cast<int>(r.tracks.size()), 1);
    const ParsedTrack &p = r.tracks[0];
    CHECK_EQ(p.track.name, "Three pieces");
    CHECK_EQ(p.points_total, 6);
    CHECK_EQ(static_cast<int>(p.track.segs.size()), 3);   /* the empty <trkseg/> makes none */
    CHECK_EQ(static_cast<int>(p.track.segs[0].pts.size()), 2);
    CHECK_EQ(static_cast<int>(p.track.segs[1].pts.size()), 3);
    CHECK_EQ(static_cast<int>(p.track.segs[2].pts.size()), 1);
    CHECK_EQ(p.track.stats.segments, 3);
    CHECK_NEAR(p.track.stats.distance_m, 3 * kStep, 0.01);
    CHECK_EQ(p.track.stats.time_s, 120);
    CHECK_NEAR(p.track.stats.up_m, 20.0, 1e-9);    /* 10 -> 20 -> 30 across the gaps */
}

void bare_and_cjk_fixtures()
{
    TracksGpxResult r = parse_tracks_gpx(fixture("no-ele-no-time.gpx"));
    CHECK(r.ok());
    CHECK_EQ(r.tracks[0].track.name, "Bare points");
    CHECK_EQ(r.tracks[0].points_total, 3);
    CHECK(!r.tracks[0].track.stats.has_ele);
    CHECK(!r.tracks[0].track.stats.has_time);
    CHECK(!r.tracks[0].track.stats.has_start);
    CHECK(!r.tracks[0].track.segs[0].pts[2].has_ele);     /* "not a number" */
    CHECK(!r.tracks[0].track.segs[0].pts[2].has_time);    /* "yesterday" */
    CHECK(r.tracks[0].track.stats.avg_speed_mps < 0);

    TracksGpxResult c = parse_tracks_gpx(fixture("cjk-names.gpx"));
    CHECK(c.ok());
    CHECK_EQ(c.trk_total, 2);
    CHECK_EQ(c.tracks[0].track.name, "朝の散歩 公園");
    CHECK_EQ(c.tracks[1].track.name, "咖啡馆环线 & 老城区");
    CHECK_EQ(c.tracks[0].track.stats.time_s, 40);
    CHECK_EQ(c.tracks[1].track.stats.time_s, 60);
    /* written and read again, the CJK names stay */
    std::vector<Track> v = {c.tracks[0].track, c.tracks[1].track};
    TracksGpxResult back = parse_tracks_gpx(write_tracks_gpx(v));
    CHECK(back.ok());
    CHECK_EQ(back.tracks[1].track.name, "咖啡馆环线 & 老城区");
}

void preview_and_errors()
{
    TracksGpxResult r = parse_tracks_gpx(fixture("preview.gpx"));
    CHECK(r.ok());
    CHECK_EQ(r.trk_total, 4);
    CHECK_EQ(r.wpt_count, 1);
    CHECK_EQ(r.rte_count, 1);
    CHECK_EQ(static_cast<int>(r.tracks.size()), 4);
    CHECK_EQ(r.tracks[1].points_total, 2);
    CHECK_EQ(r.tracks[1].bad_points, 1);                  /* latitude 95 */
    CHECK(r.tracks[2].no_points());
    CHECK(!r.tracks[3].track.stats.has_start);
    CHECK_EQ(r.tracks[3].track.name, "No time");

    TracksGpxResult none = parse_tracks_gpx(fixture("routes-only.gpx"));
    CHECK(none.error == TracksFileError::NoTracks);
    CHECK_EQ(none.rte_count, 1);
    CHECK(!none.ok());
    CHECK(parse_tracks_gpx(fixture("damaged.gpx")).error == TracksFileError::CannotRead);
    CHECK(parse_tracks_gpx(fixture("damaged.gpx")).detail == GpxError::Damaged);
    CHECK(parse_tracks_gpx("").error == TracksFileError::CannotRead);
    CHECK(parse_tracks_gpx("hello, not xml").error == TracksFileError::CannotRead);
    CHECK(parse_tracks_gpx("<html><body/></html>").error == TracksFileError::CannotRead);
    CHECK(parse_tracks_gpx("<?xml version=\"1.0\"?><gpx/>").error == TracksFileError::NoTracks);
    CHECK(parse_tracks_gpx("<gpx></gpx>").error == TracksFileError::NoTracks);
    CHECK(parse_tracks_gpx("<gpx><trk/></gpx>").ok());
    CHECK(parse_tracks_gpx("<gpx><trk/></gpx>").tracks[0].no_points());
    /* a file over the limit is too big, whatever is in it */
    TracksParseOptions small;
    small.max_bytes = 100;
    CHECK(parse_tracks_gpx(fixture("walk-basic.gpx"), small).error == TracksFileError::TooBig);
    CHECK(parse_tracks_gpx(std::string(kGpxMaxBytes + 1, ' ')).error == TracksFileError::TooBig);
    /* a mismatched or an unclosed tag */
    CHECK(parse_tracks_gpx("<gpx><trk><name>x</trk></gpx>").error == TracksFileError::CannotRead);
    CHECK(parse_tracks_gpx("<gpx><trk>").error == TracksFileError::CannotRead);
    CHECK(parse_tracks_gpx("<gpx></gpx><gpx/>").error == TracksFileError::CannotRead);
}

void dialects()
{
    /* a namespace prefix, a BOM, single quotes, CDATA in a name, comments, an unknown extension, a name that comes twice */
    const std::string t = std::string("\xEF\xBB\xBF") +
                          "<g:gpx xmlns:g='http://www.topografix.com/GPX/1/1'><!-- c --><g:trk><g:name><![CDATA[A <b> name]]></g:name><g:name>second</g:name>"
                          "<g:extensions><g:trk><g:trkseg><g:trkpt lat='1' lon='2'/></g:trkseg></g:trk></g:extensions>"
                          "<g:trkseg><g:trkpt lat='12.5' lon=\"65.5\"><g:ele> 7.25 </g:ele><g:time>2026-12-08T10:00:00+02:00</g:time>"
                          "<g:extensions><x:foo xmlns:x='u'>ignored</x:foo></g:extensions></g:trkpt></g:trkseg></g:trk></g:gpx>";
    TracksGpxResult r = parse_tracks_gpx(t);
    CHECK(r.ok());
    CHECK_EQ(r.trk_total, 1);                               /* the <trk> inside <extensions> is no track */
    CHECK_EQ(r.tracks[0].track.name, "A <b> name");
    CHECK_EQ(r.tracks[0].points_total, 1);
    CHECK_NEAR(r.tracks[0].track.segs[0].pts[0].ele, 7.25, 1e-9);
    CHECK_EQ(r.tracks[0].track.segs[0].pts[0].time, T("2026-12-08T08:00:00Z"));
    /* positions out of range, not numbers, missing: bad points */
    const std::string b = "<gpx><trk><trkseg><trkpt lat='91' lon='0'/><trkpt lat='0' lon='181'/><trkpt lat='x' lon='1'/><trkpt lon='1'/><trkpt lat='nan' lon='1'/>"
                          "<trkpt lat='1e999' lon='1'/><trkpt lat='-90' lon='-180'/><trkpt lat='90' lon='180'/></trkseg></trk></gpx>";
    TracksGpxResult rb = parse_tracks_gpx(b);
    CHECK(rb.ok());
    CHECK_EQ(rb.tracks[0].bad_points, 6);
    CHECK_EQ(rb.tracks[0].points_total, 2);
    /* points directly in a trk, outside any segment, are not read */
    CHECK(parse_tracks_gpx("<gpx><trk><trkpt lat='1' lon='2'/></trk></gpx>").tracks[0].no_points());
    /* a name with controls and a 300 character name */
    TracksGpxResult nm = parse_tracks_gpx("<gpx><trk><name>  a&#9;b&#10;c </name></trk></gpx>");
    CHECK_EQ(nm.tracks[0].track.name, "a b c");
    CHECK_EQ(parse_tracks_gpx("<gpx><trk><name>" + std::string(300, 'n') + "</name></trk></gpx>").tracks[0].track.name.size(), static_cast<std::size_t>(100));
    /* an elevation that is absurd is not one */
    TracksGpxResult el = parse_tracks_gpx("<gpx><trk><trkseg><trkpt lat='1' lon='1'><ele>1e9</ele></trkpt></trkseg></trk></gpx>");
    CHECK(!el.tracks[0].track.segs[0].pts[0].has_ele);
}

void limits()
{
    auto make = [](int n, bool two_segs) {
        std::string s = "<gpx><trk><name>Long</name><trkseg>";
        s.reserve(static_cast<std::size_t>(n) * 40 + 100);
        char buf[96];
        for (int i = 0; i < n; ++i) {
            if (two_segs && i == n / 2) s += "</trkseg><trkseg>";
            std::snprintf(buf, sizeof buf, "<trkpt lat=\"%.6f\" lon=\"65.4\"/>", 10.0 + i * 0.00001);
            s += buf;
        }
        s += "</trkseg></trk></gpx>";
        return s;
    };
    /* exactly 100,000 points is fine, 100,001 is too long and its points are dropped */
    TracksGpxResult a = parse_tracks_gpx(make(kTrackPointsMax, true));
    CHECK(a.ok());
    CHECK(!a.tracks[0].too_long);
    CHECK_EQ(a.tracks[0].points_total, kTrackPointsMax);
    CHECK_EQ(a.tracks[0].track.point_count(), kTrackPointsMax);
    CHECK_EQ(a.tracks[0].track.stats.segments, 2);
    TracksGpxResult b = parse_tracks_gpx(make(kTrackPointsMax + 1, false));
    CHECK(b.ok());
    CHECK(b.tracks[0].too_long);
    CHECK_EQ(b.tracks[0].points_total, kTrackPointsMax + 1);
    CHECK_EQ(b.tracks[0].track.point_count(), 0);
    /* the progress counter */
    std::atomic<int> progress(-1);
    TracksParseOptions o;
    o.progress = &progress;
    parse_tracks_gpx(make(1234, false), o);
    CHECK_EQ(progress.load(), 1234);
    /* more tracks than one read keeps */
    std::string many = "<gpx>";
    for (int i = 0; i < kTracksParseKeep + 500; ++i) many += "<trk><trkseg><trkpt lat='1' lon='2'/></trkseg></trk>";
    many += "</gpx>";
    TracksGpxResult m = parse_tracks_gpx(many);
    CHECK(m.ok());
    CHECK_EQ(m.trk_total, kTracksParseKeep + 500);
    CHECK_EQ(static_cast<int>(m.tracks.size()), kTracksParseKeep);
    CHECK_EQ(m.not_kept, 500);
}

void truncations()
{
    const std::string text = fixture("walk-basic.gpx");
    const std::size_t end = text.rfind("</gpx>") + 6;
    const TracksGpxResult full = parse_tracks_gpx(text);
    int last_points = 0;
    for (std::size_t cut = 0; cut < text.size(); ++cut) {
        const std::string part = text.substr(0, cut);
        TracksGpxResult strict = parse_tracks_gpx(part);
        if (cut < end) CHECK(!strict.ok());
        else CHECK(strict.ok());
        TracksParseOptions o;
        o.salvage = true;
        TracksGpxResult s = parse_tracks_gpx(part, o);
        int pts = 0;
        if (s.ok()) {
            CHECK_EQ(static_cast<int>(s.tracks.size()), 1);
            pts = s.tracks[0].points_total;
            CHECK_EQ(s.tracks[0].track.point_count(), pts);
            CHECK(pts <= 4);
            /* every salvaged point is the file's own */
            for (int i = 0; i < pts; ++i) {
                const TrackPoint &a = s.tracks[0].track.segs[0].pts[static_cast<std::size_t>(i)], &b = full.tracks[0].track.segs[0].pts[static_cast<std::size_t>(i)];
                CHECK(a.lat == b.lat && a.lon == b.lon && a.has_ele == b.has_ele && a.ele == b.ele && a.time == b.time);
            }
        } else {
            CHECK(s.error == TracksFileError::NoTracks);
        }
        CHECK(pts >= last_points);                         /* a longer cut never loses a point */
        last_points = pts;
    }
    CHECK_EQ(last_points, 4);                              /* the longest cut (all but the last byte) has all four points */
}

void hostile()
{
    /* depth, entities, doctype, huge fields, many attributes, binary: an error or a plain result, never a crash */
    std::string deep = "<gpx>";
    for (int i = 0; i < 200; ++i) deep += "<a>";
    CHECK(parse_tracks_gpx(deep).error == TracksFileError::CannotRead);
    std::string bomb = "<?xml version='1.0'?><!DOCTYPE g [<!ENTITY a \"aaaaaaaaaa\"><!ENTITY b \"&a;&a;&a;&a;&a;&a;&a;&a;&a;&a;\">]><gpx><trk><name>&b;&b;&b;&a;&unknown;</name></trk></gpx>";
    TracksGpxResult r = parse_tracks_gpx(bomb);
    CHECK(r.ok());
    CHECK_EQ(r.tracks[0].track.name, "&b;&b;&b;&a;&unknown;");      /* nothing is expanded */
    TracksGpxResult big = parse_tracks_gpx("<gpx><trk><name>" + std::string(200000, 'x') + "</name></trk></gpx>");
    CHECK(big.ok());
    CHECK_EQ(big.tracks[0].track.name.size(), static_cast<std::size_t>(100));
    std::string attrs = "<gpx><trk><trkseg><trkpt";
    for (int i = 0; i < 500; ++i) attrs += " a" + std::to_string(i) + "='v'";
    attrs += " lat='1' lon='2'/></trkseg></trk></gpx>";
    CHECK(parse_tracks_gpx(attrs).ok());
    std::string bin = "<gpx>";
    for (int i = 0; i < 2000; ++i) bin += static_cast<char>(i * 7 + 3);
    CHECK(parse_tracks_gpx(bin).error == TracksFileError::CannotRead);
    CHECK(parse_tracks_gpx("<gpx><trk><name>&#0;&#xD800;&#x110000;&#65;</name></trk></gpx>").tracks[0].track.name == "A");
    /* a name that is not UTF-8 is cleaned */
    CHECK_EQ(parse_tracks_gpx(std::string("<gpx><trk><name>ab\xC3(cd</name></trk></gpx>")).tracks[0].track.name, "ab(cd");
    /* the same text read in strict mode and in salvage mode when it is whole gives the same tracks */
    const std::string text = fixture("preview.gpx");
    TracksParseOptions o;
    o.salvage = true;
    TracksGpxResult s = parse_tracks_gpx(text, o), n = parse_tracks_gpx(text);
    CHECK_EQ(static_cast<int>(s.tracks.size()), static_cast<int>(n.tracks.size()));
    CHECK(!s.salvaged);
}

void mutations()
{
    const std::string base = fixture("preview.gpx") + fixture("cjk-names.gpx");
    std::uint32_t seed = 12345;
    auto rnd = [&]() {
        seed = seed * 1664525u + 1013904223u;
        return seed >> 8;
    };
    int ok = 0, bad = 0;
    for (int i = 0; i < 3000; ++i) {
        std::string m = base;
        const int edits = 1 + static_cast<int>(rnd() % 4);
        for (int k = 0; k < edits; ++k) {
            const std::size_t at = rnd() % m.size();
            switch (rnd() % 4) {
            case 0: m[at] = static_cast<char>(rnd()); break;
            case 1: m.erase(at, 1 + rnd() % 8); break;
            case 2: m.insert(at, 1, "<>&\"'/="[rnd() % 7]); break;
            default: m.resize(at); break;
            }
            if (m.empty()) m = "x";
        }
        for (int salvage = 0; salvage < 2; ++salvage) {
            TracksParseOptions o;
            o.salvage = salvage != 0;
            TracksGpxResult r = parse_tracks_gpx(m, o);
            if (r.ok()) {
                ++ok;
                for (const ParsedTrack &p : r.tracks) {
                    CHECK(p.track.point_count() <= p.points_total);
                    CHECK(p.track.stats.points == p.track.point_count());
                    CHECK(std::isfinite(p.track.stats.distance_m));
                    for (const TrackSegment &s : p.track.segs)
                        for (const TrackPoint &q : s.pts) CHECK(valid_lat(q.lat) && valid_lon(q.lon));
                }
            } else {
                ++bad;
                CHECK(r.tracks.empty());
            }
        }
    }
    CHECK(ok > 100 && bad > 100);
}

void writer()
{
    Track t;
    t.name = "Golden <walk> & \"co\"";
    t.segs.resize(2);
    TrackPoint p;
    p.lat = 12.3;
    p.lon = 65.4;
    p.has_ele = true;
    p.ele = 5.04;
    p.has_time = true;
    p.time = T("2026-12-08T10:00:00Z");
    t.segs[0].pts.push_back(p);
    p.lat = 12.30011;
    p.has_ele = false;
    p.time += 5;
    t.segs[0].pts.push_back(p);
    p.lat = 12.31;
    p.has_time = false;
    t.segs[1].pts.push_back(p);
    t.segs.resize(3);                                     /* an empty segment is not written */
    const std::string golden =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<gpx version=\"1.1\" creator=\"Deck Atlas\" xmlns=\"http://www.topografix.com/GPX/1/1\">\n"
        "  <trk>\n"
        "    <name>Golden &lt;walk&gt; &amp; &quot;co&quot;</name>\n"
        "    <trkseg>\n"
        "      <trkpt lat=\"12.300000\" lon=\"65.400000\"><ele>5.0</ele><time>2026-12-08T10:00:00Z</time></trkpt>\n"
        "      <trkpt lat=\"12.300110\" lon=\"65.400000\"><time>2026-12-08T10:00:05Z</time></trkpt>\n"
        "    </trkseg>\n"
        "    <trkseg>\n"
        "      <trkpt lat=\"12.310000\" lon=\"65.400000\"></trkpt>\n"
        "    </trkseg>\n"
        "  </trk>\n"
        "</gpx>\n";
    CHECK_EQ(write_track_gpx(t), golden);
    TracksGpxResult r = parse_tracks_gpx(golden);
    CHECK(r.ok());
    CHECK_EQ(r.tracks[0].track.name, t.name);
    CHECK_EQ(r.tracks[0].track.stats.segments, 2);
    CHECK_EQ(r.tracks[0].points_total, 3);
    /* the pieces the autosave file is made of */
    CHECK_EQ(track_open_xml("A&B"), "  <trk>\n    <name>A&amp;B</name>\n");
    CHECK_EQ(trkpt_xml(p), "      <trkpt lat=\"12.310000\" lon=\"65.400000\"></trkpt>\n");
    /* a fixture goes through the writer and back without changing a number */
    TracksGpxResult f = parse_tracks_gpx(fixture("three-segments.gpx"));
    TracksGpxResult g = parse_tracks_gpx(write_track_gpx(f.tracks[0].track));
    CHECK(g.ok());
    CHECK_NEAR(g.tracks[0].track.stats.distance_m, f.tracks[0].track.stats.distance_m, 1e-6);
    CHECK_EQ(g.tracks[0].track.stats.time_s, f.tracks[0].track.stats.time_s);
    CHECK_EQ(g.tracks[0].track.stats.segments, 3);
    /* the name's characters XML cannot hold are dropped on the way out */
    Track c;
    c.name = std::string("a") + '\x01' + "b";
    c.segs.resize(1);
    c.segs[0].pts.push_back(p);
    CHECK_EQ(parse_tracks_gpx(write_track_gpx(c)).tracks[0].track.name, "ab");
}

void places_still_ignore_tracks()
{
    /* the Places reader: tracks are noted and never read, exactly as before */
    for (const char *f : {"walk-basic.gpx", "three-segments.gpx", "preview.gpx", "cjk-names.gpx"}) {
        GpxResult g = parse_gpx(fixture(f));
        CHECK(g.ok());
        CHECK(g.has_tracks);
        CHECK(g.places.empty() || std::string(f) == "preview.gpx");
    }
    GpxResult p = parse_gpx(fixture("preview.gpx"));
    CHECK_EQ(p.wpt_total, 1);
    CHECK_EQ(static_cast<int>(p.places.size()), 1);
    CHECK_EQ(p.places[0].name, "A waypoint, not a track");
    GpxResult only = parse_gpx(test_read_file(test_app_dir() + "/tests/fixtures/places/tracks-only.gpx"));
    CHECK(only.ok());
    CHECK(only.has_tracks);
    CHECK_EQ(only.wpt_total, 0);
    /* and the track reader skips the waypoints of the places fixture */
    TracksGpxResult s = parse_tracks_gpx(test_read_file(test_app_dir() + "/tests/fixtures/places/sample.gpx"));
    CHECK(s.ok());
    CHECK_EQ(s.wpt_count, 14);
    /* the places writer never writes a track */
    Place a;
    a.name = "x";
    a.lat = 1;
    a.lon = 2;
    CHECK(write_gpx({a}).find("<trk") == std::string::npos);
    /* a file of tracks written by this module reads in Places as no place, with the "tracks" note */
    Track t;
    t.name = "T";
    t.segs.resize(1);
    t.segs[0].pts.resize(2);
    GpxResult w = parse_gpx(write_track_gpx(t));
    CHECK(w.ok());
    CHECK(w.has_tracks);
    CHECK_EQ(w.places.size(), static_cast<std::size_t>(0));
}

} // namespace

void test_tracks_gpx()
{
    basic_fixture();
    segments_fixture();
    bare_and_cjk_fixtures();
    preview_and_errors();
    dialects();
    limits();
    truncations();
    hostile();
    mutations();
    writer();
    places_still_ignore_tracks();
}
