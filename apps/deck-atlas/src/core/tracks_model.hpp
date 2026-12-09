/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, GPX tracks (0.6.0, P4): the track model and its numbers. A track is a name and one or more segments of points
 * (a segment break is a gap: a fix lost, a pause, a return from the back; never a straight line across it). The numbers are
 * computed from the points, in one pass (StatsAccumulator, also used by the reader without keeping the points):
 *
 *  - distance: the great-circle metres between consecutive points of a segment (places_geo.hpp), nothing across a gap;
 *  - recorded time: per segment, last time minus first time (clamped at 0), summed: the pauses and gaps are not counted, a
 *    stand-still inside a segment is (no point is written while standing still, but the clock runs);
 *  - average speed: distance over recorded time (unknown without a time);
 *  - climb: elevation up and down with a 3 m noise filter (a change counts only once it has moved 3 m from the last counted
 *    elevation; the reference carries over a gap); lowest and highest elevation of all points;
 *  - the bounding box and the first and last time.
 *
 * Pure, no LVGL, no engine, no disk.
 */
#pragma once

#include "geo.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace atlas {

constexpr int kTracksMax = 200;             /* tracks in the Tracks folder (owner 2026-12-08) */
constexpr int kTrackPointsMax = 100000;     /* points of one track (owner 2026-12-08): about 139 h at one point per 5 s */
constexpr double kClimbFilterM = 3.0;       /* the elevation noise filter (assumption D5 of the canvas) */

struct TrackPoint {
    double lat = 0, lon = 0;
    bool has_ele = false;
    double ele = 0;                         /* metres */
    bool has_time = false;
    std::int64_t time = 0;                  /* seconds since the Unix epoch (UTC) */
};

struct TrackSegment {
    std::vector<TrackPoint> pts;
};

struct TrackStats {
    int points = 0;
    int segments = 0;                       /* segments with at least one point */
    double distance_m = 0;
    bool has_time = false;                  /* some segment has a first and a last time */
    std::int64_t time_s = 0;                /* the recorded time */
    double avg_speed_mps = -1;              /* < 0 unknown */
    bool has_ele = false;
    double up_m = 0, down_m = 0;            /* with the 3 m filter */
    double min_ele = 0, max_ele = 0;
    bool has_start = false;
    std::int64_t start_time = 0, end_time = 0; /* first and last point with a time */
    bool has_box = false;
    Box box;                                /* west, south, east, north */
};

class StatsAccumulator {
public:
    void begin_segment();                   /* the next point starts a new segment (no distance from the previous one) */
    void add(const TrackPoint &p);
    TrackStats finish() const;

private:
    TrackStats s_;
    bool in_seg_ = false;
    bool seg_counted_ = false;
    double last_lat_ = 0, last_lon_ = 0;
    bool seg_has_time_ = false;
    std::int64_t seg_t0_ = 0, seg_t1_ = 0;
    std::int64_t time_sum_ = 0;
    bool any_seg_time_ = false;
    bool ref_set_ = false;
    double ref_ele_ = 0;
};

struct Track {
    std::string name;
    std::vector<TrackSegment> segs;
    TrackStats stats;                       /* kept in step by recompute() and the recorder; the reader fills it too */

    int point_count() const;
    void recompute();                       /* stats from the points */
};

TrackStats compute_stats(const std::vector<TrackSegment> &segs);

/* "Track 2026-12-08 14:32": the auto name of a new track. t is UTC; tz_offset_s is added first (the app shows UTC times today, so 0). */
std::string auto_track_name(std::int64_t t, int tz_offset_s = 0);
/* "2026-12-08 14:32" in the same clock (the list's date column) */
std::string track_stamp(std::int64_t t, int tz_offset_s = 0);

/* the text rules of a track name: the place name rules (controls out, 1 to 100 characters), "" stays "" */
std::string clean_track_name(const std::string &s);

} // namespace atlas
