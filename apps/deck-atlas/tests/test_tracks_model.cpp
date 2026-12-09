/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas tests, GPX tracks: the model's numbers, worked out by hand (distance on the 6371 km sphere, the recorded time, the 3 m climb
 * filter, the box) and the auto name.
 */
#include "check.hpp"
#include "tracks_model.hpp"
#include "tracks_gpx.hpp"

#include <cmath>

using namespace atlas;

namespace {

/* 0.001 degree of latitude on the sphere of 6371 km: 6371000 * pi / 180 / 1000 */
const double kStep = 6371000.0 * 3.14159265358979323846 / 180.0 / 1000.0; /* 111.19492664... m */

std::int64_t T(const char *iso)
{
    std::int64_t t = 0;
    CHECK(parse_gpx_time(iso, t));
    return t;
}

TrackPoint P(double lat, double lon, bool has_ele = false, double ele = 0, bool has_time = false, std::int64_t time = 0)
{
    TrackPoint p;
    p.lat = lat;
    p.lon = lon;
    p.has_ele = has_ele;
    p.ele = ele;
    p.has_time = has_time;
    p.time = time;
    return p;
}

TrackStats stats_of(std::vector<std::vector<TrackPoint>> segs)
{
    std::vector<TrackSegment> v;
    for (auto &s : segs) {
        TrackSegment g;
        g.pts = s;
        v.push_back(g);
    }
    return compute_stats(v);
}

void basic()
{
    const std::int64_t t0 = T("2026-12-08T10:00:00Z");
    /* the walk-basic fixture: 4 points on a meridian, 10 s apart, elevation 100, 101, 104, 100.5 */
    TrackStats s = stats_of({{P(12.300, 65.4, true, 100, true, t0), P(12.301, 65.4, true, 101, true, t0 + 10), P(12.302, 65.4, true, 104, true, t0 + 20),
                              P(12.303, 65.4, true, 100.5, true, t0 + 30)}});
    CHECK_EQ(s.points, 4);
    CHECK_EQ(s.segments, 1);
    CHECK_NEAR(s.distance_m, 3 * kStep, 0.01);
    CHECK_NEAR(3 * kStep, 333.5848, 0.001);
    CHECK(s.has_time);
    CHECK_EQ(s.time_s, 30);
    CHECK_NEAR(s.avg_speed_mps, 3 * kStep / 30.0, 1e-3);
    CHECK_NEAR(s.avg_speed_mps, 11.1195, 0.001);
    CHECK(s.has_ele);
    CHECK_NEAR(s.up_m, 4.0, 1e-9);     /* 101 is under the filter; 104 is 4 above 100; */
    CHECK_NEAR(s.down_m, 3.5, 1e-9);   /* 100.5 is 3.5 under 104 */
    CHECK_NEAR(s.min_ele, 100.0, 1e-9);
    CHECK_NEAR(s.max_ele, 104.0, 1e-9);
    CHECK(s.has_start);
    CHECK_EQ(s.start_time, t0);
    CHECK_EQ(s.end_time, t0 + 30);
    CHECK(s.has_box);
    CHECK_NEAR(s.box.south, 12.300, 1e-12);
    CHECK_NEAR(s.box.north, 12.303, 1e-12);
    CHECK_NEAR(s.box.west, 65.4, 1e-12);
    CHECK_NEAR(s.box.east, 65.4, 1e-12);
}

void segments_and_gaps()
{
    const std::int64_t t0 = T("2026-12-08T10:00:00Z");
    /* three pieces with 9 minutes between them: distance and time of the pieces only */
    TrackStats s = stats_of({{P(12.300, 65.4, false, 0, true, t0), P(12.301, 65.4, false, 0, true, t0 + 60)},
                             {P(12.310, 65.4, false, 0, true, t0 + 600), P(12.311, 65.4, false, 0, true, t0 + 630), P(12.312, 65.4, false, 0, true, t0 + 660)},
                             {},
                             {P(12.320, 65.4, false, 0, true, t0 + 900)}});
    CHECK_EQ(s.points, 6);
    CHECK_EQ(s.segments, 3);
    CHECK_NEAR(s.distance_m, 3 * kStep, 0.01);
    CHECK_EQ(s.time_s, 120);
    CHECK_NEAR(s.avg_speed_mps, 3 * kStep / 120.0, 1e-4);
    CHECK(!s.has_ele);
    CHECK_EQ(s.start_time, t0);
    CHECK_EQ(s.end_time, t0 + 900);
    /* a time that goes backwards inside a piece is a piece of 0 s, not a negative time */
    TrackStats b = stats_of({{P(12.3, 65.4, false, 0, true, t0 + 50), P(12.301, 65.4, false, 0, true, t0)}});
    CHECK(b.has_time);
    CHECK_EQ(b.time_s, 0);
    CHECK_NEAR(b.avg_speed_mps, -1, 1e-9);
}

void no_time_no_ele()
{
    TrackStats s = stats_of({{P(12.3, 65.41), P(12.3, 65.411), P(12.3, 65.412)}});
    CHECK(!s.has_time);
    CHECK_EQ(s.time_s, 0);
    CHECK(s.avg_speed_mps < 0);
    CHECK(!s.has_ele);
    CHECK(!s.has_start);
    CHECK_EQ(s.points, 3);
    CHECK(s.distance_m > 100 && s.distance_m < 250);
    /* a single timed point is no time (first = last) but it is a start */
    TrackStats one = stats_of({{P(12.3, 65.4, false, 0, true, 1000)}});
    CHECK(one.has_time);
    CHECK_EQ(one.time_s, 0);
    CHECK(one.avg_speed_mps < 0);
    CHECK(one.has_start);
    TrackStats none = stats_of({});
    CHECK_EQ(none.points, 0);
    CHECK(!none.has_box);
    CHECK_NEAR(none.distance_m, 0, 0);
}

double up_of(std::vector<double> e, double *down = nullptr)
{
    std::vector<TrackPoint> pts;
    for (double v : e) pts.push_back(P(12.3, 65.4, true, v));
    TrackStats s = stats_of({pts});
    if (down) *down = s.down_m;
    return s.up_m;
}

void climb_filter()
{
    double d = 0;
    CHECK_NEAR(up_of({0, 2, 0, 2, 0}, &d), 0, 1e-9);                  /* noise of 2 m: nothing */
    CHECK_NEAR(d, 0, 1e-9);
    CHECK_NEAR(up_of({0, 3}, &d), 3, 1e-9);                           /* exactly 3 m counts */
    CHECK_NEAR(up_of({0, 2.9}, &d), 0, 1e-9);
    CHECK_NEAR(up_of({0, 1, 2, 3, 4, 5}, &d), 3, 1e-9);               /* the reference moves when a change counts: 3 at the third point, then 2 m more is under it */
    CHECK_NEAR(up_of({0, 5, 0, 5, 0}, &d), 10, 1e-9);
    CHECK_NEAR(d, 10, 1e-9);
    CHECK_NEAR(up_of({10, 7}, &d), 0, 1e-9);
    CHECK_NEAR(d, 3, 1e-9);
    /* points without an elevation are skipped, the reference carries over them */
    std::vector<TrackPoint> pts = {P(12.3, 65.4, true, 0), P(12.3, 65.4), P(12.3, 65.4, true, 6)};
    CHECK_NEAR(stats_of({pts}).up_m, 6, 1e-9);
    /* and over a gap between segments */
    TrackStats g = stats_of({{P(12.3, 65.4, true, 0)}, {P(12.4, 65.4, true, 8)}});
    CHECK_NEAR(g.up_m, 8, 1e-9);
    CHECK_NEAR(g.min_ele, 0, 1e-9);
    CHECK_NEAR(g.max_ele, 8, 1e-9);
}

void names()
{
    const std::int64_t t = T("2026-12-08T14:32:07Z");
    CHECK_EQ(auto_track_name(t), "Track 2026-12-08 14:32");
    CHECK_EQ(auto_track_name(t, 3600), "Track 2026-12-08 15:32");
    CHECK_EQ(auto_track_name(t, 10 * 3600), "Track 2026-12-09 00:32");
    CHECK_EQ(track_stamp(t), "2026-12-08 14:32");
    CHECK_EQ(auto_track_name(-5), "Track");
    CHECK_EQ(clean_track_name("  a\tb\n "), "a b");
    CHECK_EQ(clean_track_name(" \t "), "");
    CHECK_EQ(clean_track_name(std::string(300, 'x')).size(), static_cast<std::size_t>(100));
    CHECK_EQ(clean_track_name("朝の散歩 公園"), "朝の散歩 公園");
    Track tr;
    tr.segs.resize(2);
    tr.segs[0].pts = {P(12.3, 65.4), P(12.301, 65.4)};
    tr.segs[1].pts = {P(12.4, 65.4)};
    CHECK_EQ(tr.point_count(), 3);
    tr.recompute();
    CHECK_EQ(tr.stats.points, 3);
    CHECK_EQ(tr.stats.segments, 2);
}

} // namespace

void test_tracks_model()
{
    basic();
    segments_and_gaps();
    no_time_no_ele();
    climb_filter();
    names();
}
