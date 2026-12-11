/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, T114 waypoints (0.5.0, phase B): the scenes' T114 (see atlas_t114_demo.hpp). Harness only.
 */
#include "atlas_t114_demo.hpp"

#ifdef CDK_APP_DIR

#include "../../tests/fake_t114.hpp"

#include "ble_demo.hpp"
#include "navlink_plan.hpp"
#include "places_demo.hpp"

#include <algorithm>
#include <chrono>
#include <sstream>

namespace atlasui {

namespace {

bool has_token(const std::string &s, const char *t)
{
    std::stringstream ss(s);
    std::string x;
    while (std::getline(ss, x, '+'))
        if (x == t) return true;
    return false;
}

std::int64_t now_ms()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

class DemoNavBle : public fake::FakeNavBle {
public:
    DemoNavBle(const std::string &scenario, const std::string &dev_name, double lat, double lon)
    {
        address = atlas::ble::kDemoAddress;
        name = dev_name.empty() ? "T114-GPS" : dev_name;
        using namespace atlas;
        const std::vector<Place> sample = demo_places("sample", lat, lon);
        auto wp = [](std::uint32_t id, const std::string &nm, double la, double lo) {
            navlink::Waypoint w;
            w.id = id;
            w.name = nm;
            w.lat = navlink::to_e7(la);
            w.lon = navlink::to_e7(lo);
            w.has_time_field = true;
            return w;
        };
        const bool old = has_token(scenario, "old");
        t114.v11 = !old;
        if (old) t114.fw = "0.10.0";
        if (has_token(scenario, "fwold")) {
            t114.fw = "0.9.2";
            t114.features_override = 0x0E;   /* no waypoint feature */
        }
        std::vector<navlink::Waypoint> &s = t114.store;
        if (has_token(scenario, "full") || has_token(scenario, "fullstore")) {
            const int n = has_token(scenario, "fullstore") ? 128 : 126;
            for (int k = 0; k < n; ++k) {
                double la = 0, lo = 0;
                offset_point(lat, lon, 11.0 * k, 9000.0 + 40.0 * k, la, lo);
                s.push_back(wp(0x1000u + static_cast<std::uint32_t>(k), "Spot " + std::to_string(k + 1), la, lo));
            }
        } else if (!has_token(scenario, "empty")) {
            s.push_back(wp(0x2001, "Cafe", sample[0].lat, sample[0].lon));
            s.push_back(wp(0x2002, "Home", sample[4].lat, sample[4].lon));
            double la = 0, lo = 0;
            offset_point(lat, lon, 30, 650, la, lo);
            const bool cjk = has_token(scenario, "cjk");   /* the two new waypoints with Japanese names (the scenes of CJK text) */
            navlink::Waypoint water = wp(0x2003, cjk ? "水飲み場" : "Water point", la, lo);
            water.symbol = 2;
            s.push_back(water);
            offset_point(lat, lon, 75, 1500, la, lo);
            navlink::Waypoint look = wp(0x2004, cjk ? "展望台" : "Lookout post", la, lo);
            look.symbol = 1;
            s.push_back(look);
            const std::uint32_t times[3] = {1796480400u, 1796481660u, 1796547720u};   /* 2026-12-05 14:20, 14:41, 2026-12-06 09:02 UTC */
            for (int k = 0; k < 3; ++k) {
                offset_point(lat, lon, 200.0 + 40.0 * k, 300.0 + 150.0 * k, la, lo);
                navlink::Waypoint m = wp(0x80000003u + static_cast<std::uint32_t>(k), "Mark " + std::to_string(3 + k), la, lo);
                m.time = times[k];
                s.push_back(m);
            }
            s.push_back(wp(0x80000002u, "Mark 2", 0, 0));
        }
        if (old)
            for (navlink::Waypoint &w : s) {
                w.time = 0;
                w.has_time_field = false;
            }
        t114.store_rev = 7;
        if (has_token(scenario, "connecting")) never_connect_ = true;
        if (has_token(scenario, "off")) connect_error = "Host is down";
        if (has_token(scenario, "inuse")) connect_error = "Connection refused";
        if (has_token(scenario, "btoff")) powered = false;
        if (has_token(scenario, "unpaired")) paired = false;
        if (has_token(scenario, "slow")) {
            slow_ms_ = 450;
            t114.deferred = true;
        }
        if (has_token(scenario, "lost")) drop_after_puts_ = 3;
        if (has_token(scenario, "readlost")) drop_after_writes_ = 2;
        if (has_token(scenario, "fullreply")) fullreply_ = true;
        if (has_token(scenario, "full") || has_token(scenario, "fullstore")) t114.free_bytes = 1300;
        /* routes (the Routes scenes, P5a): what the device already keeps and its room */
        auto stored = [&](std::uint32_t id, const std::string &nm, int n, double bearing) {
            fake::FakeT114::StoredRoute r;
            r.h.id = id;
            r.h.name = nm;
            r.h.npoints = static_cast<std::uint16_t>(n);
            for (int k = 0; k < n; ++k) {
                double la = 0, lo = 0;
                offset_point(lat, lon, bearing, 400.0 + 300.0 * k, la, lo);
                navlink::RoutePointRec p;
                p.lat = navlink::to_e7(la);
                p.lon = navlink::to_e7(lo);
                r.pts.push_back(p);
            }
            r.h.length_m = static_cast<std::uint32_t>(300 * (n - 1));
            t114.routes.push_back(r);
        };
        if (has_token(scenario, "rtsame")) {   /* a route of the same name is there already: the amber notice, a second copy */
            stored(0x3001, "Ridge walk", 7, 20);
            stored(0x3002, "Harbour loop", 12, 225);
            stored(0x3003, "Ferry pier", 4, 300);
        } else if (has_token(scenario, "rtfull")) {   /* every route slot taken: No free route */
            for (int k = 0; k < t114.max_rt; ++k) stored(0x3100u + static_cast<std::uint32_t>(k), "Walk " + std::to_string(k + 1), 3, 10.0 * k);
        } else if (!has_token(scenario, "rtnone")) {
            stored(0x3001, "Ridge walk", 7, 20);
        }
        if (has_token(scenario, "rtnone")) {   /* a firmware that keeps no routes: HELLO without the routes feature */
            t114.fw = "0.10.0";
            t114.features_override = (t114.v11 ? 0x35Fu : 0x5Fu) & ~navlink::kFeatRoutes;
            t114.routes.clear();
        }
        if (has_token(scenario, "rtspace")) t114.free_bytes = 100;   /* Not enough space */
        if (has_token(scenario, "rtlost")) rt_lost_ = true;   /* the link goes after the first points */
        if (has_token(scenario, "rtbusy")) t114.other_client_staging = true;
    }

    void connect(const std::string &a) override
    {
        if (never_connect_) return;   /* the answer never comes: Connecting */
        FakeNavBle::connect(a);
    }

    void poll(std::vector<atlas::ble::BleEvent> &out) override
    {
        if (slow_ms_ > 0 && t114.pending_replies() && now_ms() >= next_reply_) {
            t114.pump();
            next_reply_ = now_ms() + slow_ms_;
        }
        FakeNavBle::poll(out);
    }

    void navlink_put(const atlas::ble::Bytes &frame) override
    {
        FakeNavBle::navlink_put(frame);
        ++writes_;
        if (fullreply_ && t114.puts == 1) t114.force_put_status = static_cast<int>(atlas::navlink::Status::Full);   /* the second put is answered FULL */
        if (slow_ms_ > 0) next_reply_ = std::max(next_reply_, now_ms() + slow_ms_);
        if (rt_lost_ && t114.rt_points_seen >= 1) {
            rt_lost_ = false;
            slow_ms_ = 0;
            drop_link();
            return;
        }
        if ((drop_after_puts_ > 0 && t114.puts >= drop_after_puts_) || (drop_after_writes_ > 0 && writes_ >= drop_after_writes_)) {
            drop_after_puts_ = drop_after_writes_ = 0;
            slow_ms_ = 0;
            drop_link();
        }
    }

private:
    bool never_connect_ = false, fullreply_ = false, rt_lost_ = false;
    int slow_ms_ = 0, drop_after_puts_ = 0, drop_after_writes_ = 0, writes_ = 0;
    std::int64_t next_reply_ = 0;
};

} // namespace

std::unique_ptr<atlas::ble::IBleGps> make_demo_t114(const std::string &scenario, const std::string &device_name, double lat, double lon)
{
    return std::make_unique<DemoNavBle>(scenario, device_name, lat, lon);
}

} // namespace atlasui

#endif /* CDK_APP_DIR */
