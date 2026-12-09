/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, GPX tracks: the model and its numbers (see tracks_model.hpp).
 */
#include "tracks_model.hpp"

#include "place.hpp"
#include "places_geo.hpp"
#include "places_gpx.hpp"

#include <algorithm>
#include <cmath>

namespace atlas {

void StatsAccumulator::begin_segment()
{
    if (in_seg_ && seg_has_time_) {
        time_sum_ += std::max<std::int64_t>(0, seg_t1_ - seg_t0_);
        any_seg_time_ = true;
    }
    in_seg_ = false;
    seg_counted_ = false;
    seg_has_time_ = false;
}

void StatsAccumulator::add(const TrackPoint &p)
{
    if (!in_seg_) {
        in_seg_ = true;
        seg_has_time_ = false;
    }
    if (!seg_counted_) {
        seg_counted_ = true;
        ++s_.segments;
    } else {
        s_.distance_m += distance_m(last_lat_, last_lon_, p.lat, p.lon);
    }
    last_lat_ = p.lat;
    last_lon_ = p.lon;
    ++s_.points;
    if (!s_.has_box) {
        s_.has_box = true;
        s_.box.west = s_.box.east = p.lon;
        s_.box.south = s_.box.north = p.lat;
    } else {
        s_.box.west = std::min(s_.box.west, p.lon);
        s_.box.east = std::max(s_.box.east, p.lon);
        s_.box.south = std::min(s_.box.south, p.lat);
        s_.box.north = std::max(s_.box.north, p.lat);
    }
    if (p.has_time) {
        if (!s_.has_start) {
            s_.has_start = true;
            s_.start_time = p.time;
        }
        s_.end_time = p.time;
        if (!seg_has_time_) {
            seg_has_time_ = true;
            seg_t0_ = p.time;
        }
        seg_t1_ = p.time;
    }
    if (p.has_ele) {
        if (!s_.has_ele) {
            s_.has_ele = true;
            s_.min_ele = s_.max_ele = p.ele;
        } else {
            s_.min_ele = std::min(s_.min_ele, p.ele);
            s_.max_ele = std::max(s_.max_ele, p.ele);
        }
        if (!ref_set_) {
            ref_set_ = true;
            ref_ele_ = p.ele;
        } else {
            const double d = p.ele - ref_ele_;
            if (d >= kClimbFilterM) {
                s_.up_m += d;
                ref_ele_ = p.ele;
            } else if (d <= -kClimbFilterM) {
                s_.down_m += -d;
                ref_ele_ = p.ele;
            }
        }
    }
}

TrackStats StatsAccumulator::finish() const
{
    TrackStats r = s_;
    std::int64_t t = time_sum_;
    bool any = any_seg_time_;
    if (in_seg_ && seg_has_time_) {
        t += std::max<std::int64_t>(0, seg_t1_ - seg_t0_);
        any = true;
    }
    r.has_time = any;
    r.time_s = any ? t : 0;
    r.avg_speed_mps = (any && t > 0) ? r.distance_m / static_cast<double>(t) : -1;
    return r;
}

TrackStats compute_stats(const std::vector<TrackSegment> &segs)
{
    StatsAccumulator a;
    for (const TrackSegment &s : segs) {
        a.begin_segment();
        for (const TrackPoint &p : s.pts) a.add(p);
    }
    return a.finish();
}

int Track::point_count() const
{
    int n = 0;
    for (const TrackSegment &s : segs) n += static_cast<int>(s.pts.size());
    return n;
}

void Track::recompute() { stats = compute_stats(segs); }

std::string track_stamp(std::int64_t t, int tz_offset_s)
{
    const std::string iso = format_gpx_time(t + tz_offset_s); /* 2026-12-08T14:32:03Z */
    if (iso.size() < 16) return std::string();
    return iso.substr(0, 10) + " " + iso.substr(11, 5);
}

std::string auto_track_name(std::int64_t t, int tz_offset_s)
{
    const std::string s = track_stamp(t, tz_offset_s);
    return s.empty() ? std::string("Track") : "Track " + s;
}

std::string clean_track_name(const std::string &s) { return clean_name(s); }

} // namespace atlas
