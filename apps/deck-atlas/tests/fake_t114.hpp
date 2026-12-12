/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas tests: a scripted T114 (FakeT114, a navlink::Transport) and a scripted BlueZ with that T114 behind it (FakeNavBle, an
 * IBleGps). Header only, tests only.
 *
 * FakeT114 behaves like the 0.11 firmware (HELLO features 0x35F, WP_PUT2 and WP_LIST2, puts overwrite by id, a v1 put on an existing
 * id keeps its time, a new id by v1 gets time 0, every record of a put is checked before any is stored, FULL past max_wp) or like a
 * 0.10 device (features 0x5F: WP_PUT2 and WP_LIST2 answer UNKNOWN_TYPE). Faults are knobs: replies dropped, delayed (deferred),
 * corrupted, duplicated, split into pieces, preceded by noise or replaced by raw bytes; BUSY answers; a link that goes down before
 * a request is stored, or after it is stored but before its answer goes out. It records the type of every request it received, so
 * a test can prove that nothing but the messages of navlink_codec.hpp ever arrives.
 *
 * Routes (0.7.0): the firmware's route store and its one staging (lib/navlink/navlink.cpp rtBegin .. rtGet): RT_BEGIN checks the header
 * and the room (max_rt, max_pts, and when route_capacity is set the bytes, 21 per point and 40 per route) and opens the staging (a new
 * RT_BEGIN restarts it); RT_POINTS appends from next_expected (a chunk it holds is acknowledged again, its CRC counted once), answers
 * BAD_STATE with next_expected for a chunk beyond it; RT_END checks the count, the zlib CRC-32 and the 200 km legs, then commits (a
 * route with the same id is replaced) and answers length and store_rev; RT_ABORT drops the staging only; RT_LIST and RT_GET page what
 * fits 235 bytes. Faults: BUSY (another client staging), a wrong CRC, a forced status, a lost request or a lost answer by type, a
 * next_expected that lies once, a link that goes down after the N-th RT_POINTS (which drops the staging, as a disconnect does).
 *
 * Navigation (0.8.0): the firmware's NAV_ROUTE, NAV_CTRL and NAV_STATE_GET (lib/navlink/navlink.cpp navRoute, navCtrl, navState and
 * lib/navcore/nav.cpp): NAV_ROUTE checks the length (MALFORMED), the id (NOT_FOUND), reverse, start_mode and start_index (BAD_PARAM),
 * starts the route (replacing what it navigated) and answers the leg; NAV_CTRL answers BAD_STATE to a control that does not apply now
 * (pause or resume when idle, next at the last point, previous at the first, next / previous / reverse without a route), BAD_PARAM to
 * an op above 6, and stop always OK; NAV_STATE_GET answers the 40 byte record (nav_state_extra bytes appended: a later firmware). The
 * fix is a knob (has_fix, fix_lat, fix_lon): a nearest-leg start picks the point nearest the fix, without a fix the first leg until
 * one comes. Faults: BUSY for the next N of a type (busy_for), done but the link goes down before the answer (done_then_down), and the
 * shared knobs (force_status, lose_request, lose_answer). It counts the navigation requests it carried out (nav_routes_done,
 * nav_ctrls_done), so a test proves none was done twice.
 *
 * Phase B (the scenes' BLE GPS, src/ui/atlas_t114_demo.cpp, which may not name a navigation message): store_copy() keeps the copy Atlas's
 * Send would make of a route (as if it had been sent), nav_remaining_m is the state's distance to the end, and the faults have names
 * (lose_follow_answers, lose_state_answers, refuse_controls, busy_route_lists, fail_route_lists).
 */
#pragma once

#include "ble_types.hpp"
#include "navlink_client.hpp"
#include "navlink_route_plan.hpp"

#include <atomic>
#include <cmath>
#include <deque>
#include <functional>
#include <map>
#include <mutex>

namespace fake {

using namespace atlas::navlink;

struct ManualClock {
    std::int64_t t = 1000;
    std::function<std::int64_t()> fn()
    {
        return [this] { return t; };
    }
};

class FakeT114 : public Transport {
public:
    /* the device */
    bool v11 = true;
    std::string fw = "0.11.0", model = "T114";
    int max_wp = 128;
    std::uint32_t free_bytes = 159000;
    int max_frame = 240;
    std::uint32_t store_rev = 0;
    std::vector<Waypoint> store;
    int proto_ver = 1;
    std::uint32_t features_override = 0;   /* nonzero: HELLO says this */

    /* routes */
    struct StoredRoute {
        RouteHeader h;                 /* length_m: the device's own */
        std::vector<RoutePointRec> pts;
    };
    std::vector<StoredRoute> routes;
    int max_rt = 16, max_pts = 1000;
    std::uint32_t route_capacity = 0;  /* 0: no byte check; else stored points x 21 + 40 per route must stay within it */
    bool staging = false;
    RouteHeader staged;
    std::vector<RoutePointRec> staged_pts;
    std::uint32_t staged_crc = 0;

    /* navigation (lib/navcore/nav.cpp, the parts NavLink shows) */
    struct Nav {
        bool active = false, paused = false, reversed = false, arrived = false;
        std::uint8_t mode = kNavModeNone;
        std::uint32_t route_id = 0;
        std::uint16_t leg = 0, legs = 0;
        std::int32_t goto_lat = 0, goto_lon = 0;
    } nav;
    bool has_fix = true;
    std::int32_t fix_lat = 0, fix_lon = 0;   /* degrees x 1e7 */
    int nav_state_extra = 0;           /* bytes appended to the nav state record (fields of a later firmware); negative: cut short */
    int nav_routes_done = 0, nav_ctrls_done = 0;   /* NAV_ROUTE and NAV_CTRL carried out (answered OK or not) */
    std::vector<std::uint8_t> ctrl_ops_done;       /* the ops of the NAV_CTRL that changed something or were answered OK */
    std::map<std::uint8_t, int> busy_for;          /* type -> N: the next N requests of that type are answered BUSY, nothing done */
    std::map<std::uint8_t, int> done_then_down;    /* type -> N: the next N are carried out, then the link goes down before the answer */
    std::uint32_t nav_remaining_m = 0;             /* the state's distance to the end of the route it follows */
    /* the scenes' navigation faults by name */
    void lose_follow_answers(int n) { lose_answer[kNavRoute] = n; }
    void lose_state_answers(int n) { lose_answer[kNavStateGet] = n; }
    void refuse_controls(Status st) { force_status[kNavCtrl] = static_cast<int>(st); }
    void busy_route_lists(int n) { busy_for[kRtList] = n; }
    void fail_route_lists(Status st) { force_status[kRtList] = static_cast<int>(st); }
    /* the copy Atlas's Send makes of a route (its name cut, its merge and fit), stored as if it had been sent: under id, or (0) the id Atlas's rule
     * gives it; the device's own length. Returns the id. */
    std::uint32_t store_copy(const atlas::Route &r, std::uint32_t id = 0)
    {
        Hello h;
        h.features = kFeatWaypoints | kFeatRoutes | kFeatNav;
        h.max_rt = static_cast<std::uint16_t>(max_rt);
        h.max_pts = static_cast<std::uint16_t>(max_pts);
        h.max_frame = static_cast<std::uint16_t>(max_frame);
        const RoutePlan p = plan_route_send(r, {}, route_device_info(h), true);
        StoredRoute s{p.header, p.points};
        if (id) s.h.id = id;
        double total = 0;
        for (std::size_t k = 1; k < s.pts.size(); ++k) total += leg_m(s.pts[k - 1], s.pts[k]);
        if ((s.h.flags & 1) && s.pts.size() > 1) total += leg_m(s.pts.back(), s.pts.front());
        s.h.length_m = static_cast<std::uint32_t>(total + 0.5);
        routes.push_back(s);
        return s.h.id;
    }
    /* the device's own UI started a go-to (Atlas never does) */
    void start_goto(std::int32_t lat, std::int32_t lon)
    {
        nav = Nav();
        nav.active = true;
        nav.mode = kNavModeGoto;
        nav.legs = 1;
        nav.goto_lat = lat;
        nav.goto_lon = lon;
    }

    /* faults */
    std::atomic<bool> link{true};
    int fragment = 0;                  /* >0: replies arrive in pieces of this many bytes */
    bool deferred = false;             /* replies wait for pump() */
    int drop_replies = 0;              /* the next N replies are lost */
    int busy_puts = 0;                 /* the next N put requests are answered BUSY, nothing stored */
    int corrupt_replies = 0;           /* a byte of the next N replies is flipped */
    bool duplicate_replies = false;
    int noise_before_reply = 0;        /* bytes of junk (no 0xC0) before each reply */
    int lose_request_at = -1;          /* on the N-th put (1 based): the link goes down before it is stored */
    int store_then_drop_at = -1;       /* on the N-th put: stored, but no answer and the link goes down */
    int down_after_puts = -1;          /* after the N-th put was answered the link goes down */
    int force_put_status = -1;         /* answer the next put with this status, nothing stored */
    int force_list_status = -1;
    int list_total_lie = 0;            /* added to the total in list answers (a list that changes) */
    int list_lie_times = 0;            /* how many list answers lie */
    int list_lie_after = 0;            /* the first N list answers are honest */
    bool list_drift = false;           /* every list answer's total is different (a list that never settles) */
    bool list_empty_pages = false;     /* answer pages with no records but a total (no progress) */
    Bytes raw_next_reply;              /* replaces the next reply with these bytes */
    bool other_client_staging = false; /* another client holds the staging: route writes are answered BUSY */
    int busy_rt_begins = 0;            /* the next N RT_BEGIN are answered BUSY */
    int bad_crc_ends = 0;              /* the next N RT_END compare against a wrong CRC (CRC_MISMATCH, the staging is dropped) */
    std::map<std::uint8_t, int> force_status;   /* type -> status: the next request of that type gets it, nothing done */
    std::map<std::uint8_t, int> lose_request;   /* type -> N: the next N requests of that type never arrive */
    std::map<std::uint8_t, int> lose_answer;    /* type -> N: the next N of that type are done but their answer is lost */
    int lie_next_by = 0;               /* the next RT_POINTS answer says next_expected this much lower (once) */
    int down_after_rt_points = -1;     /* after the N-th RT_POINTS was answered the link goes down (and the staging with it) */
    std::uint32_t put_time_now = 0;    /* unused by the device: the host's time is stored */

    /* spy */
    std::vector<std::uint8_t> types;   /* the type of every valid request, in order */
    std::vector<Bytes> payloads;
    int puts = 0;
    int rt_points_seen = 0, rt_aborts = 0;
    std::size_t bytes_in = 0;
    std::size_t max_write = 0;         /* the longest single write received */

    bool connected() const override { return link.load(); }
    int mtu() const override { return 247; }
    void set_on_data(std::function<void(const std::uint8_t *, std::size_t)> fn) override { on_data_ = std::move(fn); }

    bool write(const std::uint8_t *d, std::size_t n) override
    {
        if (!link.load()) return false;
        bytes_in += n;
        max_write = std::max(max_write, n);
        std::vector<Frame> frames;
        parser_.feed(d, n, frames);
        for (const Frame &f : frames) request(f);
        return true;
    }

    /* delivers what deferred replies wait */
    void pump()
    {
        if (pumping_) return;
        pumping_ = true;
        while (!queue_.empty()) {
            Bytes b = std::move(queue_.front());
            queue_.pop_front();
            if (!on_data_) continue;
            const std::size_t piece = fragment > 0 ? static_cast<std::size_t>(fragment) : b.size();
            for (std::size_t at = 0; at < b.size(); at += piece) on_data_(b.data() + at, std::min(piece, b.size() - at));
        }
        pumping_ = false;
    }
    bool pending_replies() const { return !queue_.empty(); }
    /* bytes arriving from the device on their own (an event frame, noise) */
    void inject(const Bytes &b)
    {
        if (on_data_) on_data_(b.data(), b.size());
    }

    int count_type(std::uint8_t t) const
    {
        int n = 0;
        for (const std::uint8_t x : types)
            if (x == t) ++n;
        return n;
    }

    Waypoint *find(std::uint32_t id)
    {
        for (Waypoint &w : store)
            if (w.id == id) return &w;
        return nullptr;
    }
    StoredRoute *find_route(std::uint32_t id)
    {
        for (StoredRoute &r : routes)
            if (r.h.id == id) return &r;
        return nullptr;
    }
    /* the link closes: the device drops a staged route (lib/navlink/navlink.cpp channelClosed) */
    void link_down()
    {
        link = false;
        staging = false;
    }
    /* the firmware's haversine (lib/navcore/nav.cpp distanceM) */
    static double leg_m(const RoutePointRec &a, const RoutePointRec &b)
    {
        const double kRad = 3.14159265358979323846 / 180.0;
        const double p1 = a.lat / 1e7 * kRad, p2 = b.lat / 1e7 * kRad, dp = p2 - p1, dl = (b.lon / 1e7 - a.lon / 1e7) * kRad;
        const double h = std::sin(dp / 2) * std::sin(dp / 2) + std::cos(p1) * std::cos(p2) * std::sin(dl / 2) * std::sin(dl / 2);
        return 2.0 * 6371008.8 * std::atan2(std::sqrt(h), std::sqrt(std::fmax(0.0, 1.0 - h)));
    }

private:
    static void u16(Bytes &o, std::uint32_t v) { o.push_back(static_cast<std::uint8_t>(v)); o.push_back(static_cast<std::uint8_t>(v >> 8)); }
    static void u32(Bytes &o, std::uint32_t v) { for (int i = 0; i < 4; ++i) o.push_back(static_cast<std::uint8_t>(v >> (8 * i))); }

    void reply(std::uint8_t type, std::uint8_t seq, std::uint8_t status, const Bytes &body = Bytes())
    {
        if (silent_) return;
        auto lost = lose_answer.find(type);
        if (lost != lose_answer.end() && lost->second > 0) {
            --lost->second;
            return;
        }
        Bytes payload;
        payload.push_back(status);
        payload.insert(payload.end(), body.begin(), body.end());
        Bytes frame = encode_frame(static_cast<std::uint8_t>(type | kReplyBit), seq, payload);
        if (!raw_next_reply.empty()) {
            frame = raw_next_reply;
            raw_next_reply.clear();
        }
        if (drop_replies > 0) {
            --drop_replies;
            return;
        }
        if (corrupt_replies > 0) {
            --corrupt_replies;
            if (frame.size() > 4) frame[frame.size() / 2] = static_cast<std::uint8_t>(frame[frame.size() / 2] ^ 0x55);
            if (frame.size() > 4 && frame[frame.size() / 2] == 0) frame[frame.size() / 2] = 0x01;
        }
        if (noise_before_reply > 0) {
            Bytes noise(static_cast<std::size_t>(noise_before_reply), 0x41);
            frame.insert(frame.begin(), noise.begin(), noise.end());
        }
        queue_.push_back(frame);
        if (duplicate_replies) queue_.push_back(frame);
        if (!deferred) pump();
    }

    void request(const Frame &f)
    {
        auto lost = lose_request.find(f.type);
        if (lost != lose_request.end() && lost->second > 0) {
            --lost->second;
            return;
        }
        types.push_back(f.type);
        payloads.push_back(f.payload);
        auto forced = force_status.find(f.type);
        if (forced != force_status.end() && forced->second >= 0) {
            const int st = forced->second;
            force_status.erase(forced);
            reply(f.type, f.seq, static_cast<std::uint8_t>(st));
            return;
        }
        auto busy = busy_for.find(f.type);
        if (busy != busy_for.end() && busy->second > 0) {
            --busy->second;
            reply(f.type, f.seq, static_cast<std::uint8_t>(Status::Busy));
            return;
        }
        auto down = done_then_down.find(f.type);
        if (down != done_then_down.end() && down->second > 0) {
            --down->second;
            silent_ = true;   /* carried out; the answer never leaves: the link drops first */
            dispatch(f);
            silent_ = false;
            link_down();
            return;
        }
        dispatch(f);
    }

    void dispatch(const Frame &f)
    {
        switch (f.type) {
        case kHello: hello(f); break;
        case kWpPut: put(f, false); break;
        case kWpPut2: put(f, true); break;
        case kWpList: list(f, false); break;
        case kWpList2: list(f, true); break;
        case kRtBegin: rt_begin(f); break;
        case kRtPoints: rt_points(f); break;
        case kRtEnd: rt_end(f); break;
        case kRtAbort: rt_abort(f); break;
        case kRtList: rt_list(f); break;
        case kRtGet: rt_get(f); break;
        case kNavRoute: nav_route(f); break;
        case kNavCtrl: nav_ctrl(f); break;
        case kNavStateGet: nav_state_get(f); break;
        default: reply(f.type, f.seq, static_cast<std::uint8_t>(Status::UnknownType)); break;
        }
    }

    /* ---- navigation, as lib/navlink/navlink.cpp and lib/navcore/nav.cpp ---- */

    std::uint16_t nearest_leg(const StoredRoute &r, bool reversed) const
    {
        if (!has_fix || r.pts.empty()) return 0;   /* the engine waits for a fix; the first leg until then */
        RoutePointRec here;
        here.lat = fix_lat;
        here.lon = fix_lon;
        std::uint16_t best = 0;
        double bd = 1e18;
        const std::size_t n = r.pts.size();
        for (std::size_t j = 0; j < n; ++j) {
            const RoutePointRec &p = r.pts[reversed ? n - 1 - j : j];
            const double d = leg_m(here, p);
            if (d < bd) {
                bd = d;
                best = static_cast<std::uint16_t>(j);
            }
        }
        return best;
    }

    void nav_route(const Frame &f)
    {
        ++nav_routes_done;
        Rd r{f.payload};
        const std::uint32_t id = r.u(4), rev = r.u(1), mode = r.u(1), idx = r.u(2);
        if (!r.ok) {
            reply(f.type, f.seq, static_cast<std::uint8_t>(Status::Malformed));
            return;
        }
        const StoredRoute *rt = find_route(id);
        if (!rt) {
            reply(f.type, f.seq, static_cast<std::uint8_t>(Status::NotFound));
            return;
        }
        const std::uint16_t legs = static_cast<std::uint16_t>(rt->pts.size() + ((rt->h.flags & 1) ? 1 : 0));
        if (rev > 1 || mode > 2 || (mode == 2 && idx >= legs)) {
            reply(f.type, f.seq, static_cast<std::uint8_t>(Status::BadParam));
            return;
        }
        nav = Nav();
        nav.active = true;
        nav.mode = kNavModeRoute;
        nav.route_id = id;
        nav.reversed = rev != 0;
        nav.legs = legs;
        nav.leg = mode == 0 ? 0 : mode == 2 ? static_cast<std::uint16_t>(idx) : nearest_leg(*rt, nav.reversed);
        Bytes b;
        u16(b, nav.leg);
        reply(f.type, f.seq, 0, b);
    }

    void nav_ctrl(const Frame &f)
    {
        ++nav_ctrls_done;
        if (f.payload.size() < 1) {
            reply(f.type, f.seq, static_cast<std::uint8_t>(Status::Malformed));
            return;
        }
        const std::uint8_t op = f.payload[0];
        const bool route = nav.active && nav.mode == kNavModeRoute;
        bool ok = true;
        switch (op) {
        case 0: nav = Nav(); break;                                    /* stop: always OK */
        case 1: ok = nav.active; if (ok) nav.paused = true; break;    /* pause */
        case 2: ok = nav.active; if (ok) nav.paused = false; break;   /* resume */
        case 3: ok = route && nav.leg + 1 < nav.legs; if (ok) ++nav.leg; break;
        case 4: ok = route && nav.leg > 0; if (ok) --nav.leg; break;
        case 5: ok = route; if (ok) nav.leg = 0; break;               /* restart a lap: Atlas never sends it */
        case 6:
            ok = route;
            if (ok) {
                nav.reversed = !nav.reversed;
                nav.leg = static_cast<std::uint16_t>(nav.legs - 1 - nav.leg);
            }
            break;
        default:
            reply(f.type, f.seq, static_cast<std::uint8_t>(Status::BadParam));
            return;
        }
        if (!ok) {
            reply(f.type, f.seq, static_cast<std::uint8_t>(Status::BadState));
            return;
        }
        ctrl_ops_done.push_back(op);
        reply(f.type, f.seq, 0);
    }

    void nav_state_get(const Frame &f)
    {
        Bytes b;
        std::uint8_t flags = 0;
        if (nav.active) flags |= 0x01;
        if (nav.paused) flags |= 0x02;
        if (nav.active && has_fix) flags |= 0x04;
        if (nav.arrived) flags |= 0x08;
        b.push_back(flags);
        b.push_back(nav.active ? nav.mode : 0);
        u32(b, nav.active ? nav.route_id : 0);
        u16(b, nav.active ? nav.leg : 0);
        u16(b, nav.active ? nav.legs : 0);
        std::int32_t lat = 0, lon = 0;
        if (nav.active && nav.mode == kNavModeGoto) {
            lat = nav.goto_lat;
            lon = nav.goto_lon;
        } else if (nav.active) {
            if (const StoredRoute *rt = find_route(nav.route_id)) {
                const std::size_t n = rt->pts.size(), at = std::min<std::size_t>(nav.leg, n ? n - 1 : 0);
                if (n) {
                    const RoutePointRec &p = rt->pts[nav.reversed ? n - 1 - at : at];
                    lat = p.lat;
                    lon = p.lon;
                }
            }
        }
        u32(b, static_cast<std::uint32_t>(lat));
        u32(b, static_cast<std::uint32_t>(lon));
        u16(b, 0);                                       /* bearing */
        u16(b, kNavHeadingUnknown);                      /* heading */
        u32(b, 0);                                       /* distance */
        u32(b, 0);                                       /* xte */
        u32(b, nav.active && nav.mode == kNavModeRoute ? nav_remaining_m : 0);   /* remaining */
        u32(b, kNavEtaUnknown);                          /* eta */
        u16(b, 0);                                       /* speed */
        for (int i = 0; i < nav_state_extra; ++i) b.push_back(0xEE);
        if (nav_state_extra < 0) b.resize(b.size() - std::min<std::size_t>(b.size(), static_cast<std::size_t>(-nav_state_extra)));
        reply(f.type, f.seq, 0, b);
    }

    /* ---- routes, as lib/navlink/navlink.cpp ---- */

    struct Rd {   /* a bounded reader */
        const Bytes &b;
        std::size_t i = 0;
        bool ok = true;
        std::uint32_t u(int n)
        {
            if (i + static_cast<std::size_t>(n) > b.size()) {
                ok = false;
                return 0;
            }
            std::uint32_t v = 0;
            for (int k = 0; k < n; ++k) v |= static_cast<std::uint32_t>(b[i + static_cast<std::size_t>(k)]) << (8 * k);
            i += static_cast<std::size_t>(n);
            return v;
        }
        /* false: too long or past the end (MALFORMED) */
        bool str(std::string &out, std::size_t max)
        {
            const std::size_t n = u(1);
            if (!ok || n > max || i + n > b.size()) {
                ok = false;
                return false;
            }
            out.assign(reinterpret_cast<const char *>(b.data() + i), n);
            i += n;
            return true;
        }
    };

    std::uint64_t route_bytes() const
    {
        std::uint64_t n = 0;
        for (const StoredRoute &r : routes) n += r.pts.size() * 21u + 40u;
        return n;
    }

    void rt_begin(const Frame &f)
    {
        if (other_client_staging || busy_rt_begins > 0) {
            if (busy_rt_begins > 0) --busy_rt_begins;
            reply(f.type, f.seq, static_cast<std::uint8_t>(Status::Busy));
            return;
        }
        Rd r{f.payload};
        RouteHeader h;
        h.id = r.u(4);
        h.flags = static_cast<std::uint8_t>(r.u(1));
        h.corridor = static_cast<std::uint16_t>(r.u(2));
        h.npoints = static_cast<std::uint16_t>(r.u(2));
        r.u(4);   /* the host's length: ignored */
        r.str(h.name, kRtNameMax);
        if (!r.ok) {
            reply(f.type, f.seq, static_cast<std::uint8_t>(Status::Malformed));
            return;
        }
        if (!route_header_valid(h)) {
            reply(f.type, f.seq, static_cast<std::uint8_t>(Status::BadParam));
            return;
        }
        const StoredRoute *old = find_route(h.id);
        if (h.npoints > max_pts || (!old && static_cast<int>(routes.size()) >= max_rt)) {
            reply(f.type, f.seq, static_cast<std::uint8_t>(Status::Full));
            return;
        }
        if (route_capacity) {
            const std::uint64_t gain = h.npoints * 21u + 40u, loss = old ? old->pts.size() * 21u + 40u : 0;
            if (route_bytes() + gain - loss > route_capacity) {
                reply(f.type, f.seq, static_cast<std::uint8_t>(Status::Full));
                return;
            }
        }
        staging = true;   /* a new RT_BEGIN of the same client restarts the staging */
        staged = h;
        staged_pts.clear();
        staged_crc = 0;
        reply(f.type, f.seq, 0);
    }

    void rt_points(const Frame &f)
    {
        if (!staging) {
            reply(f.type, f.seq, static_cast<std::uint8_t>(Status::BadState));
            return;
        }
        if (other_client_staging) {
            reply(f.type, f.seq, static_cast<std::uint8_t>(Status::Busy));
            return;
        }
        ++rt_points_seen;
        Rd r{f.payload};
        const std::uint32_t start = r.u(2), count = r.u(1);
        if (!r.ok || count == 0 || count > kRtChunkMax) {
            reply(f.type, f.seq, static_cast<std::uint8_t>(Status::Malformed));
            return;
        }
        std::vector<RoutePointRec> in;
        std::vector<std::size_t> off;
        for (std::uint32_t k = 0; k < count; ++k) {
            off.push_back(r.i);
            RoutePointRec p;
            p.lat = static_cast<std::int32_t>(r.u(4));
            p.lon = static_cast<std::int32_t>(r.u(4));
            p.flags = static_cast<std::uint8_t>(r.u(1));
            r.str(p.label, kRtLabelMax);
            if (!r.ok) {
                reply(f.type, f.seq, static_cast<std::uint8_t>(Status::Malformed));
                return;
            }
            if (!route_point_rec_valid(p)) {
                reply(f.type, f.seq, static_cast<std::uint8_t>(Status::BadParam));
                return;
            }
            in.push_back(p);
        }
        off.push_back(r.i);
        std::uint32_t next = static_cast<std::uint32_t>(staged_pts.size());
        auto body_of = [](std::uint32_t n) { return Bytes{static_cast<std::uint8_t>(n & 0xFF), static_cast<std::uint8_t>(n >> 8)}; };
        if (start + count > staged.npoints) {
            reply(f.type, f.seq, static_cast<std::uint8_t>(Status::BadParam), body_of(next));
            return;
        }
        if (start > next) {
            reply(f.type, f.seq, static_cast<std::uint8_t>(Status::BadState), body_of(next));
            return;
        }
        const std::uint32_t skip = next - start;   /* points of this chunk already held */
        if (skip < count) {
            staged_crc = crc32(f.payload.data() + off[skip], off[count] - off[skip], staged_crc);
            for (std::uint32_t k = skip; k < count; ++k) staged_pts.push_back(in[k]);
            next = static_cast<std::uint32_t>(staged_pts.size());
        }
        std::uint32_t told = next;
        if (lie_next_by > 0) {
            told = next > static_cast<std::uint32_t>(lie_next_by) ? next - static_cast<std::uint32_t>(lie_next_by) : 0;
            lie_next_by = 0;
        }
        reply(f.type, f.seq, 0, body_of(told));
        if (down_after_rt_points == rt_points_seen) link_down();
    }

    void rt_end(const Frame &f)
    {
        if (!staging) {
            reply(f.type, f.seq, static_cast<std::uint8_t>(Status::BadState));
            return;
        }
        if (other_client_staging) {
            reply(f.type, f.seq, static_cast<std::uint8_t>(Status::Busy));
            return;
        }
        Rd r{f.payload};
        std::uint32_t crc = r.u(4);
        if (!r.ok) {
            reply(f.type, f.seq, static_cast<std::uint8_t>(Status::Malformed));
            return;
        }
        if (staged_pts.size() != staged.npoints) {
            reply(f.type, f.seq, static_cast<std::uint8_t>(Status::BadState));
            return;
        }
        if (bad_crc_ends > 0) {
            --bad_crc_ends;
            crc ^= 0x1u;
        }
        if (crc != staged_crc) {
            staging = false;
            reply(f.type, f.seq, static_cast<std::uint8_t>(Status::CrcMismatch));
            return;
        }
        double total = 0;
        for (std::size_t k = 1; k < staged_pts.size(); ++k) {
            const double d = leg_m(staged_pts[k - 1], staged_pts[k]);
            if (d > 200000.0) {
                staging = false;
                reply(f.type, f.seq, static_cast<std::uint8_t>(Status::BadParam));
                return;
            }
            total += d;
        }
        if ((staged.flags & 1) && staged_pts.size() > 1) total += leg_m(staged_pts.back(), staged_pts.front());
        staged.length_m = static_cast<std::uint32_t>(total + 0.5);
        staging = false;
        if (StoredRoute *old = find_route(staged.id)) *old = StoredRoute{staged, staged_pts};   /* "adds or replaces" */
        else routes.push_back(StoredRoute{staged, staged_pts});
        ++store_rev;
        Bytes b;
        u32(b, staged.length_m);
        u32(b, store_rev);
        reply(f.type, f.seq, 0, b);
    }

    void rt_abort(const Frame &f)
    {
        if (other_client_staging) {
            reply(f.type, f.seq, static_cast<std::uint8_t>(Status::Busy));
            return;
        }
        ++rt_aborts;
        staging = false;   /* the staging only: the stored routes are not touched */
        reply(f.type, f.seq, 0);
    }

    static void route_entry(Bytes &o, const RouteHeader &h)
    {
        u32(o, h.id);
        o.push_back(h.flags);
        u16(o, h.corridor);
        u16(o, h.npoints);
        u32(o, h.length_m);
        o.push_back(static_cast<std::uint8_t>(h.name.size()));
        o.insert(o.end(), h.name.begin(), h.name.end());
    }

    void rt_list(const Frame &f)
    {
        Rd r{f.payload};
        const std::uint32_t start = r.u(2);
        std::uint32_t limit = r.u(1);
        if (!r.ok) {
            reply(f.type, f.seq, static_cast<std::uint8_t>(Status::Malformed));
            return;
        }
        if (!limit) limit = 255;
        Bytes b;
        u16(b, static_cast<std::uint32_t>(routes.size()));
        b.push_back(0);
        std::uint8_t n = 0;
        for (std::size_t i = start; i < routes.size() && n < limit; ++i) {
            Bytes e;
            route_entry(e, routes[i].h);
            if (b.size() + e.size() > kMaxPayload - 1) break;
            b.insert(b.end(), e.begin(), e.end());
            ++n;
        }
        b[2] = n;
        reply(f.type, f.seq, 0, b);
    }

    void rt_get(const Frame &f)
    {
        Rd r{f.payload};
        const std::uint32_t id = r.u(4), start = r.u(2);
        std::uint32_t limit = r.u(1);
        if (!r.ok) {
            reply(f.type, f.seq, static_cast<std::uint8_t>(Status::Malformed));
            return;
        }
        const StoredRoute *rt = find_route(id);
        if (!rt) {
            reply(f.type, f.seq, static_cast<std::uint8_t>(Status::NotFound));
            return;
        }
        if (!limit) limit = 255;
        Bytes b;
        u16(b, rt->h.npoints);
        u16(b, start);
        b.push_back(0);
        std::uint8_t n = 0;
        for (std::size_t i = start; i < rt->pts.size() && n < limit; ++i) {
            Bytes e;
            encode_route_point(rt->pts[i], e);
            if (b.size() + e.size() > kMaxPayload - 1) break;
            b.insert(b.end(), e.begin(), e.end());
            ++n;
        }
        b[4] = n;
        reply(f.type, f.seq, 0, b);
    }

    void hello(const Frame &f)
    {
        Bytes b;
        b.push_back(static_cast<std::uint8_t>(proto_ver));
        u16(b, static_cast<std::uint32_t>(max_frame));
        u32(b, features_override ? features_override : (v11 ? 0x35Fu : 0x5Fu));
        u16(b, static_cast<std::uint32_t>(max_wp));
        u16(b, static_cast<std::uint32_t>(max_rt));
        u16(b, static_cast<std::uint32_t>(max_pts));
        u16(b, static_cast<std::uint32_t>(store.size()));
        u16(b, static_cast<std::uint32_t>(routes.size()));
        u32(b, store_rev);
        u32(b, free_bytes);
        for (int i = 0; i < 8; ++i) b.push_back(static_cast<std::uint8_t>(0xA0 + i));   /* a made-up identity */
        b.push_back(static_cast<std::uint8_t>(model.size()));
        b.insert(b.end(), model.begin(), model.end());
        b.push_back(static_cast<std::uint8_t>(fw.size()));
        b.insert(b.end(), fw.begin(), fw.end());
        reply(f.type, f.seq, 0, b);
    }

    void put(const Frame &f, bool v2)
    {
        ++puts;
        const std::uint8_t st = static_cast<std::uint8_t>(Status::Ok);
        if (v2 && !v11) {
            reply(f.type, f.seq, static_cast<std::uint8_t>(Status::UnknownType));
            return;
        }
        if (lose_request_at == puts) {
            link = false;
            return;
        }
        if (busy_puts > 0) {
            --busy_puts;
            reply(f.type, f.seq, static_cast<std::uint8_t>(Status::Busy));
            return;
        }
        if (force_put_status >= 0) {
            const int s = force_put_status;
            force_put_status = -1;
            reply(f.type, f.seq, static_cast<std::uint8_t>(s));
            return;
        }
        Bytes body = {0, 0};
        body.insert(body.end(), f.payload.begin(), f.payload.end());
        std::vector<Waypoint> in;
        std::uint16_t total = 0;
        if (f.payload.empty() || f.payload[0] == 0 || !parse_list(body.data(), body.size(), v2, total, in)) {
            reply(f.type, f.seq, static_cast<std::uint8_t>(Status::Malformed));
            return;
        }
        for (const Waypoint &w : in)
            if (!waypoint_valid(w)) {
                reply(f.type, f.seq, static_cast<std::uint8_t>(Status::BadParam));
                return;
            }
        int fresh = 0;
        for (const Waypoint &w : in)
            if (!find(w.id)) ++fresh;
        if (static_cast<int>(store.size()) + fresh > max_wp) {
            reply(f.type, f.seq, static_cast<std::uint8_t>(Status::Full));
            return;
        }
        for (Waypoint w : in) {
            if (Waypoint *old = find(w.id)) {
                const std::uint32_t keep = old->time;
                *old = w;
                old->time = v2 ? w.time : keep;
            } else {
                if (!v2) w.time = 0;
                w.has_time_field = true;
                store.push_back(w);
            }
        }
        ++store_rev;
        if (store_then_drop_at == puts) {
            link = false;
            return;
        }
        Bytes r = {static_cast<std::uint8_t>(in.size())};
        reply(f.type, f.seq, st, r);
        if (down_after_puts == puts) link = false;
    }

    void list(const Frame &f, bool v2)
    {
        if (v2 && !v11) {
            reply(f.type, f.seq, static_cast<std::uint8_t>(Status::UnknownType));
            return;
        }
        if (force_list_status >= 0) {
            reply(f.type, f.seq, static_cast<std::uint8_t>(force_list_status));
            return;
        }
        if (f.payload.size() < 3) {
            reply(f.type, f.seq, static_cast<std::uint8_t>(Status::Malformed));
            return;
        }
        const std::size_t start = static_cast<std::size_t>(f.payload[0] | (f.payload[1] << 8));
        const std::size_t limit = f.payload[2] == 0 ? 255 : f.payload[2];
        Bytes recs;
        std::size_t n = 0;
        const std::size_t room = static_cast<std::size_t>(max_frame) - 4 - 1 - 3;
        for (std::size_t i = start; i < store.size() && n < limit && !list_empty_pages; ++i) {
            Bytes r;
            if (!encode_waypoint(store[i], v2, r)) break;
            if (recs.size() + r.size() > room) break;
            recs.insert(recs.end(), r.begin(), r.end());
            ++n;
        }
        Bytes b;
        std::size_t total = store.size();
        ++list_answers_;
        if (list_drift) total += static_cast<std::size_t>(list_answers_);
        else if (list_lie_times > 0 && list_answers_ > list_lie_after) {
            --list_lie_times;
            total += static_cast<std::size_t>(list_total_lie);
        }
        u16(b, static_cast<std::uint32_t>(total));
        b.push_back(static_cast<std::uint8_t>(n));
        b.insert(b.end(), recs.begin(), recs.end());
        reply(f.type, f.seq, 0, b);
    }

    StreamParser parser_;
    std::function<void(const std::uint8_t *, std::size_t)> on_data_;
    std::deque<Bytes> queue_;
    bool pumping_ = false;
    bool silent_ = false;
    int list_answers_ = 0;
};

/* A scripted BlueZ with a T114 behind it, for NavlinkBt and the stack above it. Safe to call from two threads (the worker's and the
 * test's). The device is paired and not yet connected; connect() works unless connect_error says otherwise. */
class FakeNavBle : public atlas::ble::IBleGps {
public:
    FakeT114 t114;
    std::string address = "AA:BB:CC:00:00:01";   /* made up */
    std::string name = "T114-GPS";

    /* knobs (set before use, or through the helpers) */
    bool start_ok = true;
    std::string start_why = "no system D-Bus";
    bool ready_ok = true;
    bool powered = true;
    bool paired = true;
    bool known = true;                  /* BlueZ lists the device at all */
    bool connected = false;
    std::string connect_error;
    bool service_present = true;
    bool deny_open = false;             /* StartNotify is refused: not authenticated */
    bool deny_write = false;
    int mtu_value = 247;
    int open_error_times = 0;           /* the next N opens fail with a plain error */

    FakeNavBle()
    {
        t114.set_on_data([this](const std::uint8_t *d, std::size_t n) {
            const std::size_t piece = static_cast<std::size_t>(mtu_value > 23 ? mtu_value - 3 : 20);
            for (std::size_t at = 0; at < n; at += piece) {
                atlas::ble::BleEvent e;
                e.kind = atlas::ble::BleEvent::Kind::NavlinkData;
                e.address = address;
                const std::size_t m = std::min(piece, n - at);
                e.data.assign(d + at, d + at + m);
                push_(std::move(e));
            }
        });
    }

    bool start(std::string &why) override
    {
        std::lock_guard<std::mutex> l(mu_);
        calls_.push_back("start");
        if (!start_ok) {
            why = start_why;
            return false;
        }
        started_ = true;
        atlas::ble::BleEvent e;
        e.kind = atlas::ble::BleEvent::Kind::Ready;
        e.ok = ready_ok;
        push_(std::move(e));
        return true;
    }
    void stop() override
    {
        std::lock_guard<std::mutex> l(mu_);
        calls_.push_back("stop");
        started_ = false;
    }
    atlas::ble::BleSnapshot snapshot() const override
    {
        std::lock_guard<std::mutex> l(mu_);
        atlas::ble::BleSnapshot s;
        s.started = started_;
        s.ready = started_ && ready_ok;
        s.powered = powered;
        if (started_ && !ready_ok) s.error = "no Bluetooth adapter";
        if (known) {
            atlas::ble::BleDevice d;
            d.address = address;
            d.name = name;
            d.paired = paired;
            d.bonded = paired;
            d.connected = connected;
            d.services_resolved = connected;
            s.devices.push_back(d);
        }
        return s;
    }
    void poll(std::vector<atlas::ble::BleEvent> &out) override
    {
        std::lock_guard<std::mutex> l(mu_);
        for (auto &e : events_) out.push_back(std::move(e));
        events_.clear();
    }
    void connect(const std::string &a) override
    {
        std::lock_guard<std::mutex> l(mu_);
        calls_.push_back("connect");
        atlas::ble::BleEvent e;
        e.kind = atlas::ble::BleEvent::Kind::ConnectResult;
        e.address = a;
        if (!connect_error.empty()) {
            e.ok = false;
            e.error = connect_error;
            push_(std::move(e));
            return;
        }
        connected = true;
        t114.link = true;
        e.ok = true;
        push_(std::move(e));
    }
    void disconnect(const std::string &a) override
    {
        std::lock_guard<std::mutex> l(mu_);
        calls_.push_back("disconnect");
        connected = false;
        nav_open_ = false;
        atlas::ble::BleEvent e;
        e.kind = atlas::ble::BleEvent::Kind::ConnectionChanged;
        e.address = a;
        e.ok = false;
        push_(std::move(e));
    }
    void open_gatt(const std::string &) override {}
    void close_gatt() override {}

    void open_navlink(const std::string &a) override
    {
        std::lock_guard<std::mutex> l(mu_);
        calls_.push_back("open_navlink");
        atlas::ble::BleEvent e;
        e.kind = atlas::ble::BleEvent::Kind::NavlinkOpen;
        e.address = a;
        if (!connected) {
            e.error = "not connected";
        } else if (!service_present) {
            e.missing = true;
            e.error = "no NavLink service on the device";
        } else if (deny_open) {
            e.denied = true;
            e.error = "not authenticated";
        } else if (open_error_times > 0) {
            --open_error_times;
            e.error = "StartNotify: failed";
        } else {
            e.ok = true;
            e.mtu = mtu_value;
            nav_open_ = true;
        }
        push_(std::move(e));
    }
    void navlink_put(const atlas::ble::Bytes &frame) override
    {
        std::lock_guard<std::mutex> l(mu_);
        calls_.push_back("put");
        atlas::ble::BleEvent e;
        e.kind = atlas::ble::BleEvent::Kind::NavlinkWritten;
        e.address = address;
        if (!nav_open_ || deny_write) {
            e.ok = false;
            e.denied = deny_write;
            e.error = "write refused";
            push_(std::move(e));
            return;
        }
        t114.write(frame.data(), frame.size());
        e.ok = true;
        push_(std::move(e));
    }
    void close_navlink() override
    {
        std::lock_guard<std::mutex> l(mu_);
        calls_.push_back("close_navlink");
        nav_open_ = false;
    }

    /* a test's helpers */
    void drop_link()
    {
        std::lock_guard<std::mutex> l(mu_);
        connected = false;
        nav_open_ = false;
        t114.link_down();
        atlas::ble::BleEvent e;
        e.kind = atlas::ble::BleEvent::Kind::ConnectionChanged;
        e.address = address;
        e.ok = false;
        push_(std::move(e));
    }
    void set_connected(bool c)
    {
        std::lock_guard<std::mutex> l(mu_);
        connected = c;
    }
    void set_powered(bool p)
    {
        std::lock_guard<std::mutex> l(mu_);
        powered = p;
    }
    std::vector<std::string> calls() const
    {
        std::lock_guard<std::mutex> l(mu_);
        return calls_;
    }
    int count(const std::string &c) const
    {
        std::lock_guard<std::mutex> l(mu_);
        int n = 0;
        for (const std::string &x : calls_)
            if (x == c) ++n;
        return n;
    }
    bool nav_open() const
    {
        std::lock_guard<std::mutex> l(mu_);
        return nav_open_;
    }

private:
    void push_(atlas::ble::BleEvent e) { events_.push_back(std::move(e)); }

    mutable std::mutex mu_;
    std::vector<atlas::ble::BleEvent> events_;
    std::vector<std::string> calls_;
    bool started_ = false, nav_open_ = false;
};

} // namespace fake
