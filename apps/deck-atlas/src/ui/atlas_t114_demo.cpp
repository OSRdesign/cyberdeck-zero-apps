/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, T114 waypoints (0.5.0, phase B): the scenes' T114 (see atlas_t114_demo.hpp). Harness only.
 */
#include "atlas_t114_demo.hpp"

#ifdef CDK_APP_DIR

#include "../../tests/fake_t114.hpp"

#include "atlas_routes_demo.hpp"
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
        /* Follow on BLE GPS (0.8.0): copies of the Atlas routes it keeps (as Send makes them), what it navigates now, its faults. The device's fix is the
         * deck's invented point (its nearest leg); "nofix": none yet */
        t114.fix_lat = navlink::to_e7(lat);
        t114.fix_lon = navlink::to_e7(lon);
        if (has_token(scenario, "nofix")) t114.has_fix = false;
        std::uint32_t harbour = 0, cjk_id = 0, long_id = 0;
        if (has_token(scenario, "flhere") || has_token(scenario, "fltwo")) harbour = t114.store_copy(demo_route("harbour", lat, lon));
        if (has_token(scenario, "fltwo")) t114.store_copy(demo_route("harbour", lat, lon), 0x3005);   /* a second copy, sent by another host */
        if (has_token(scenario, "flcjk")) cjk_id = t114.store_copy(demo_route("cjk", lat, lon));
        if (has_token(scenario, "fllong")) long_id = t114.store_copy(demo_route("longname", lat, lon));   /* its name cut to the device's 24 bytes */
        t114.nav_remaining_m = 2700;
        auto navigate = [&](std::uint32_t id, std::uint16_t leg, std::uint16_t legs, bool paused) {
            t114.nav = fake::FakeT114::Nav();
            t114.nav.active = true;
            t114.nav.paused = paused;
            t114.nav.mode = navlink::kNavModeRoute;
            t114.nav.route_id = id;
            t114.nav.leg = leg;
            t114.nav.legs = legs;
        };
        if (has_token(scenario, "navother")) navigate(0x3001, 2, 7, false);                          /* Ridge walk, point 3 of 7 */
        if (has_token(scenario, "navhere") && harbour) navigate(harbour, 3, 12, false);               /* Harbour loop, point 4 of 12 */
        if (has_token(scenario, "navpaused") && harbour) navigate(harbour, 3, 12, true);
        if (has_token(scenario, "navlast") && harbour) navigate(harbour, 11, 12, false);             /* the last point: no Next */
        if (has_token(scenario, "navcjk") && cjk_id) navigate(cjk_id, 1, 3, false);
        if (has_token(scenario, "navlong") && long_id) navigate(long_id, 3, 9, false);               /* the long name, point 4 of 9 */
        if (has_token(scenario, "navlongp") && long_id) navigate(long_id, 3, 9, true);              /* the same, paused */
        if (has_token(scenario, "navgoto")) {
            double la = 0, lo = 0;
            offset_point(lat, lon, 45, 350, la, lo);
            t114.start_goto(navlink::to_e7(la), navlink::to_e7(lo));
        }
        if (has_token(scenario, "navold")) {   /* a firmware with routes but no navigation */
            t114.fw = "0.10.4";
            t114.features_override = (t114.v11 ? 0x35Fu : 0x5Fu) & ~navlink::kFeatNav;
        }
        if (has_token(scenario, "rtlbusy")) t114.busy_route_lists(99);                    /* another app holds it: BUSY to the end */
        if (has_token(scenario, "rtlfail")) t114.fail_route_lists(navlink::Status::Internal);   /* the listing breaks off */
        if (has_token(scenario, "flunknown")) t114.lose_follow_answers(1);                 /* it starts, its answer is lost */
        if (has_token(scenario, "stunknown")) t114.lose_state_answers(99);                 /* its state never answers */
        if (has_token(scenario, "ctlrefuse")) t114.refuse_controls(navlink::Status::BadState);   /* the next control: its navigation changed */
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
