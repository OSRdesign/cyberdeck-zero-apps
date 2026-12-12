/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, T114 waypoints (0.5.0, phase A), Routes (0.7.0, P5a phase A) and Follow route (0.8.0, phase A): the NavLink session. See
 * navlink_client.hpp for the rules.
 */
#include "navlink_client.hpp"

#include <algorithm>
#include <array>
#include <chrono>

namespace atlas {
namespace navlink {

const char *outcome_name(Outcome o)
{
    switch (o) {
    case Outcome::Ok: return "ok";
    case Outcome::Cancelled: return "cancelled";
    case Outcome::LinkLost: return "link lost";
    case Outcome::NoAnswer: return "no answer";
    case Outcome::Busy: return "busy";
    case Outcome::Full: return "full";
    case Outcome::NotPermitted: return "not permitted";
    case Outcome::FirmwareOld: return "firmware too old";
    case Outcome::Unsupported: return "unsupported";
    case Outcome::DeviceError: return "device error";
    case Outcome::Malformed: return "malformed answer";
    case Outcome::Changed: return "list changed";
    case Outcome::Short: return "stored fewer";
    case Outcome::NotFound: return "not found";
    case Outcome::CrcMismatch: return "crc mismatch";
    }
    return "?";
}

namespace {

Outcome outcome_for_status(std::uint8_t s)
{
    switch (static_cast<Status>(s)) {
    case Status::Full: return Outcome::Full;
    case Status::Busy: return Outcome::Busy;
    case Status::NotPermitted: return Outcome::NotPermitted;
    case Status::UnknownType: return Outcome::Unsupported;
    case Status::NotFound: return Outcome::NotFound;
    case Status::CrcMismatch: return Outcome::CrcMismatch;
    default: return Outcome::DeviceError;
    }
}

constexpr int kMaxListed = 4096;   /* a list longer than any device holds: the answers make no sense */
constexpr int kMaxResync = 4;      /* times an upload may be sent elsewhere by next_expected before it is given up */

} // namespace

struct Client::Impl {
    enum class Op { None, Hello, List, Send, ListRoutes, GetRoute, SendRoute, Follow, Control, NavState };
    enum class RtStep { Begin, Points, End, Verify, Abort };

    Transport &t;
    ClientConfig cfg;
    StreamParser parser;
    Op op = Op::None;

    /* the request in flight */
    bool pending = false;
    std::uint8_t ptype = 0, pseq = 0, seq = 0;
    Bytes pframe;
    int tries = 0;
    std::int64_t sent_at = 0;
    bool busy_wait = false;
    std::int64_t busy_until = 0;
    int busy_n = 0;
    bool cancel_flag = false;
    std::array<std::size_t, 256> written{};

    HelloResult hello_ok;
    bool have_hello = false;
    HelloResult hello_tmp;
    std::function<void(const HelloResult &)> hello_done;

    ListResult list;
    std::size_t list_start = 0;
    int list_restarts = 0;
    bool list_first = true;
    ProgressFn list_progress;
    std::function<void(const ListResult &)> list_done;

    std::vector<Waypoint> wps;
    bool v2 = false;
    std::size_t max_payload = kMaxPayload;
    std::size_t next = 0, stored = 0, inflight = 0;
    ProgressFn send_progress;
    std::function<void(const SendResult &)> send_done;

    /* list_routes */
    RouteListResult rlist;
    std::size_t rlist_start = 0;
    int rlist_restarts = 0;
    bool rlist_first = true;
    ProgressFn rlist_progress;
    std::function<void(const RouteListResult &)> rlist_done;

    /* get_route */
    RouteGetResult rget;
    bool rget_first = true;
    ProgressFn rget_progress;
    std::function<void(const RouteGetResult &)> rget_done;

    /* send_route */
    RouteHeader rt_header;
    std::vector<RoutePointRec> rt_pts;
    std::uint32_t rt_crc = 0;
    RtStep rt_step = RtStep::Begin;
    std::size_t rt_next = 0, rt_chunk = 0;
    bool rt_staged = false;            /* an RT_BEGIN of this upload went out and nothing since says the staging is gone */
    Outcome rt_final = Outcome::Ok;    /* what the upload ends with once its RT_ABORT is answered */
    std::uint8_t rt_final_status = 0;
    RouteSendResult rt_res;
    std::vector<RouteEntry> rt_seen;   /* Verify: the listing read so far */
    std::uint16_t rt_seen_total = 0;
    ProgressFn rt_progress;
    std::function<void(const RouteSendResult &)> rt_done;

    /* follow and control: one navigation write; nav_state: one read */
    bool nav_unanswered = false;       /* a navigation write went out and no answer to it has come */
    NavWriteResult nav_res;
    std::function<void(const NavWriteResult &)> nav_done;
    NavStateResult nst_res;
    std::function<void(const NavStateResult &)> nst_done;

    static bool nav_write_type(std::uint8_t type) { return type == kNavRoute || type == kNavCtrl; }

    Impl(Transport &tr, ClientConfig c) : t(tr), cfg(std::move(c))
    {
        if (!cfg.now)
            cfg.now = [] {
                return static_cast<std::int64_t>(
                    std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
            };
        if (cfg.send_batch < 1) cfg.send_batch = 1;
        if (cfg.send_batch > 255) cfg.send_batch = 255;
        if (cfg.list_page < 1) cfg.list_page = 1;
        if (cfg.list_page > 255) cfg.list_page = 255;
        cfg.route_chunk = std::max(1, std::min(cfg.route_chunk, static_cast<int>(kRtChunkMax)));
        cfg.route_list_page = std::max(1, std::min(cfg.route_list_page, 255));
        cfg.route_get_page = std::max(1, std::min(cfg.route_get_page, 255));
        if (cfg.retries < 0) cfg.retries = 0;
        t.set_on_data([this](const std::uint8_t *d, std::size_t n) { on_data(d, n); });
    }
    ~Impl() { t.set_on_data(nullptr); }

    /* ---------------------------------------------------------------- the wire */

    /* The only place a byte is written. A put is refused unless a send runs, a route write unless a send_route runs, each navigation
     * message unless its own operation runs, and a navigation write while the last one is unanswered (it is never sent twice blindly). */
    bool write_frame()
    {
        const bool put = ptype == kWpPut || ptype == kWpPut2;
        if (put && op != Op::Send) return false;
        const bool route_write = ptype == kRtBegin || ptype == kRtPoints || ptype == kRtEnd || ptype == kRtAbort;
        if (route_write && op != Op::SendRoute) return false;
        if (ptype == kNavRoute && op != Op::Follow) return false;
        if (ptype == kNavCtrl && op != Op::Control) return false;
        if (ptype == kNavStateGet && op != Op::NavState) return false;
        const bool nav_write = nav_write_type(ptype);
        if (nav_write && nav_unanswered) return false;
        if (!request_allowed(ptype)) return false;
        ++written[ptype];
        sent_at = cfg.now();
        /* marked before the write: the answer may arrive inside it (and end the operation) */
        const bool was_sent = nav_res.sent;
        if (nav_write) {
            nav_unanswered = true;
            nav_res.sent = true;
        }
        const bool ok = t.write(pframe.data(), pframe.size());
        if (!ok && nav_write) {   /* the transport took nothing: nothing went out */
            nav_unanswered = false;
            nav_res.sent = was_sent;
        }
        return ok;
    }

    void begin_request(std::uint8_t type, const Bytes &payload)
    {
        seq = static_cast<std::uint8_t>(seq + 1);
        pframe = encode_request(type, seq, payload);
        if (pframe.empty()) {
            finish(Outcome::Malformed, 0);
            return;
        }
        ptype = type;
        pseq = seq;
        pending = true;
        tries = 1;
        busy_wait = false;
        busy_n = 0;
        const std::uint8_t mine = pseq;
        if (!write_frame() && pending && pseq == mine) {
            inflight = 0;   /* the first write failed: nothing went out, so nothing can have been stored */
            finish(Outcome::LinkLost, 0);
        }
    }

    void on_data(const std::uint8_t *d, std::size_t n)
    {
        std::vector<Frame> frames;
        parser.feed(d, n, frames);
        for (const Frame &f : frames) handle(f);
    }

    /* ---------------------------------------------------------------- finishing */

    void reset_op()
    {
        pending = false;
        busy_wait = false;
        cancel_flag = false;
        nav_unanswered = false;
        op = Op::None;
    }

    /* A route upload that ends other than Ok while its staging may exist and the link is up sends RT_ABORT first, then ends. */
    bool route_abort_first(Outcome o, std::uint8_t status)
    {
        if (op != Op::SendRoute || rt_step == RtStep::Abort) return false;
        if (o == Outcome::Ok || !rt_staged || !t.connected()) return false;
        rt_final = o;
        rt_final_status = status;
        rt_step = RtStep::Abort;
        rt_res.abort_sent = true;
        pending = false;
        busy_wait = false;
        begin_request(kRtAbort, Bytes());
        return true;
    }

    void finish(Outcome o, std::uint8_t status)
    {
        if (route_abort_first(o, status)) return;
        if (op == Op::SendRoute && rt_step == RtStep::Abort) {   /* the abort ended: report why the upload stopped */
            rt_res.abort_ok = o == Outcome::Ok;
            if (rt_res.abort_ok) rt_staged = false;
            o = rt_final;
            status = rt_final_status;
        }
        const Op which = op;
        const std::size_t lost = (o == Outcome::LinkLost || o == Outcome::NoAnswer) ? inflight : 0;
        const bool nav_unknown = nav_unanswered;   /* a navigation write went out and nothing answered it */
        reset_op();
        switch (which) {
        case Op::Hello: {
            HelloResult r = hello_tmp;
            r.outcome = o;
            r.status = status;
            if (o == Outcome::Ok) {
                hello_ok = r;
                have_hello = true;
            }
            auto cb = std::move(hello_done);
            hello_done = nullptr;
            if (cb) cb(r);
            break;
        }
        case Op::List: {
            ListResult r = std::move(list);
            r.outcome = o;
            r.status = status;
            list = ListResult();
            auto cb = std::move(list_done);
            list_done = nullptr;
            list_progress = nullptr;
            if (cb) cb(r);
            break;
        }
        case Op::Send: {
            SendResult r;
            r.outcome = o;
            r.status = status;
            r.stored = stored;
            r.unconfirmed = lost;
            r.total = wps.size();
            inflight = 0;
            auto cb = std::move(send_done);
            send_done = nullptr;
            send_progress = nullptr;
            wps.clear();
            if (cb) cb(r);
            break;
        }
        case Op::ListRoutes: {
            RouteListResult r = std::move(rlist);
            r.outcome = o;
            r.status = status;
            rlist = RouteListResult();
            auto cb = std::move(rlist_done);
            rlist_done = nullptr;
            rlist_progress = nullptr;
            if (cb) cb(r);
            break;
        }
        case Op::GetRoute: {
            RouteGetResult r = std::move(rget);
            r.outcome = o;
            r.status = status;
            rget = RouteGetResult();
            auto cb = std::move(rget_done);
            rget_done = nullptr;
            rget_progress = nullptr;
            if (cb) cb(r);
            break;
        }
        case Op::SendRoute: {
            RouteSendResult r = rt_res;
            r.outcome = o;
            r.status = status;
            r.total = rt_pts.size();
            r.id = rt_header.id;
            rt_res = RouteSendResult();
            rt_pts.clear();
            rt_seen.clear();
            rt_staged = false;
            auto cb = std::move(rt_done);
            rt_done = nullptr;
            rt_progress = nullptr;
            if (cb) cb(r);
            break;
        }
        case Op::Follow:
        case Op::Control: {
            NavWriteResult r = nav_res;
            r.outcome = o;
            r.status = status;
            r.done = o == Outcome::Ok;
            r.unknown = !r.done && nav_unknown;
            nav_res = NavWriteResult();
            auto cb = std::move(nav_done);
            nav_done = nullptr;
            if (cb) cb(r);
            break;
        }
        case Op::NavState: {
            NavStateResult r = nst_res;
            r.outcome = o;
            r.status = status;
            nst_res = NavStateResult();
            auto cb = std::move(nst_done);
            nst_done = nullptr;
            if (cb) cb(r);
            break;
        }
        case Op::None: break;
        }
    }

    /* ---------------------------------------------------------------- answers */

    void handle(const Frame &f)
    {
        if (!pending || !is_reply_to(f, ptype, pseq)) return;   /* an event, a late answer to an older request: ignored */
        nav_unanswered = false;   /* answered: whatever it says, the device has told what it did */
        const std::uint8_t status = f.payload[0];
        const std::uint8_t *body = f.payload.data() + 1;
        const std::size_t n = f.payload.size() - 1;
        const bool aborting = op == Op::SendRoute && rt_step == RtStep::Abort;   /* BUSY to RT_ABORT: another client stages, ours is gone */
        if (status == static_cast<std::uint8_t>(Status::Busy) && !aborting) {
            if (busy_n < cfg.busy_retries) {
                ++busy_n;
                nav_res.busy_waits = busy_n;
                busy_wait = true;
                busy_until = cfg.now() + cfg.busy_wait_ms;
                return;
            }
            if (op == Op::SendRoute && rt_step == RtStep::Begin) rt_staged = false;   /* refused: nothing of ours is staged */
            finish(Outcome::Busy, status);
            return;
        }
        if (op == Op::SendRoute) {
            pending = false;
            on_route(status, body, n);
            return;
        }
        if (status != static_cast<std::uint8_t>(Status::Ok)) {
            finish(outcome_for_status(status), status);
            return;
        }
        pending = false;
        switch (op) {
        case Op::Hello: on_hello(body, n); break;
        case Op::List: on_list(body, n); break;
        case Op::Send: on_put(body, n); break;
        case Op::ListRoutes: on_rlist(body, n); break;
        case Op::GetRoute: on_rget(body, n); break;
        case Op::Follow:
            nav_res.leg_known = parse_nav_route(body, n, nav_res.leg);   /* done all the same when the leg is missing */
            finish(Outcome::Ok, 0);
            break;
        case Op::Control: finish(Outcome::Ok, 0); break;
        case Op::NavState:
            if (!parse_nav_state(body, n, nst_res.state)) {
                finish(Outcome::Malformed, 0);
                break;
            }
            finish(Outcome::Ok, 0);
            break;
        case Op::SendRoute:
        case Op::None: break;
        }
    }

    void on_hello(const std::uint8_t *b, std::size_t n)
    {
        Hello h;
        if (!parse_hello(b, n, h)) {
            finish(Outcome::Malformed, 0);
            return;
        }
        hello_tmp.hello = h;
        hello_tmp.info = device_info(h);
        hello_tmp.wp2 = h.has_wp2();
        if (h.ver != kProtoVersion) {
            finish(Outcome::Unsupported, 0);
            return;
        }
        if (firmware_too_old(h)) {
            finish(Outcome::FirmwareOld, 0);
            return;
        }
        finish(Outcome::Ok, 0);
    }

    void list_request()
    {
        begin_request(hello_ok.wp2 ? kWpList2 : kWpList, list_payload(static_cast<std::uint16_t>(list_start), static_cast<std::uint8_t>(cfg.list_page)));
    }

    void on_list(const std::uint8_t *b, std::size_t n)
    {
        std::vector<Waypoint> page;
        std::uint16_t total = 0;
        if (!parse_list(b, n, hello_ok.wp2, total, page)) {
            finish(Outcome::Malformed, 0);
            return;
        }
        if (!list_first && total != list.total) {   /* the device's list changed under us: read it again, once */
            if (++list_restarts > 1) {
                finish(Outcome::Changed, 0);
                return;
            }
            list.items.clear();
            list_start = 0;
            list_first = true;
            list.total = total;
            list_request();
            return;
        }
        list_first = false;
        list.total = total;
        for (Waypoint &w : page) list.items.push_back(std::move(w));
        list_start = list.items.size();
        if (list.items.size() > static_cast<std::size_t>(kMaxListed)) {
            finish(Outcome::Malformed, 0);
            return;
        }
        if (list_progress) {
            Progress p;
            p.done = list.items.size();
            p.total = total;
            p.current = list.items.empty() ? std::string() : list.items.back().name;
            list_progress(p);
            if (op != Op::List) return;   /* the callback may have started something else */
        }
        if (list.items.size() >= total) {
            finish(Outcome::Ok, 0);
            return;
        }
        if (page.empty()) {   /* the device says there are more and sends none: no progress */
            finish(Outcome::Malformed, 0);
            return;
        }
        if (cancel_flag) {
            finish(Outcome::Cancelled, 0);
            return;
        }
        list_request();
    }

    void send_request()
    {
        const std::size_t limit = static_cast<std::size_t>(cfg.send_batch);
        const std::size_t n = fit_count(wps, next, v2, max_payload, limit);
        Bytes payload;
        if (n == 0 || !put_payload(wps, next, n, v2, payload)) {
            finish(Outcome::Malformed, 0);
            return;
        }
        inflight = n;
        begin_request(v2 ? kWpPut2 : kWpPut, payload);
    }

    void on_put(const std::uint8_t *b, std::size_t n)
    {
        std::uint8_t got = 0;
        if (!parse_put(b, n, got)) {
            finish(Outcome::Malformed, 0);
            return;
        }
        if (got != inflight) {
            stored += std::min<std::size_t>(got, inflight);
            inflight = 0;
            finish(Outcome::Short, 0);
            return;
        }
        stored += inflight;
        next += inflight;
        inflight = 0;
        if (send_progress) {
            Progress p;
            p.done = stored;
            p.total = wps.size();
            p.current = wps[next - 1].name;
            send_progress(p);
            if (op != Op::Send) return;
        }
        if (next >= wps.size()) {
            finish(Outcome::Ok, 0);
            return;
        }
        if (cancel_flag) {
            finish(Outcome::Cancelled, 0);
            return;
        }
        send_request();
    }

    /* ---------------------------------------------------------------- routes: list and get (read only) */

    void rlist_request()
    {
        begin_request(kRtList, rt_list_payload(static_cast<std::uint16_t>(rlist_start), static_cast<std::uint8_t>(cfg.route_list_page)));
    }

    void on_rlist(const std::uint8_t *b, std::size_t n)
    {
        std::vector<RouteEntry> page;
        std::uint16_t total = 0;
        if (!parse_rt_list(b, n, total, page)) {
            finish(Outcome::Malformed, 0);
            return;
        }
        if (!rlist_first && total != rlist.total) {   /* the device's list changed under us: read it again, once */
            if (++rlist_restarts > 1) {
                finish(Outcome::Changed, 0);
                return;
            }
            rlist.items.clear();
            rlist_start = 0;
            rlist_first = true;
            rlist.total = total;
            rlist_request();
            return;
        }
        rlist_first = false;
        rlist.total = total;
        for (RouteEntry &e : page) rlist.items.push_back(std::move(e));
        rlist_start = rlist.items.size();
        if (rlist.items.size() > static_cast<std::size_t>(kMaxListed)) {
            finish(Outcome::Malformed, 0);
            return;
        }
        if (rlist_progress) {
            Progress p;
            p.done = rlist.items.size();
            p.total = total;
            p.current = rlist.items.empty() ? std::string() : rlist.items.back().name;
            rlist_progress(p);
            if (op != Op::ListRoutes) return;
        }
        if (rlist.items.size() >= total) {
            finish(Outcome::Ok, 0);
            return;
        }
        if (page.empty()) {
            finish(Outcome::Malformed, 0);
            return;
        }
        if (cancel_flag) {
            finish(Outcome::Cancelled, 0);
            return;
        }
        rlist_request();
    }

    void rget_request()
    {
        begin_request(kRtGet, rt_get_payload(rget.id, static_cast<std::uint16_t>(rget.points.size()), static_cast<std::uint8_t>(cfg.route_get_page)));
    }

    void on_rget(const std::uint8_t *b, std::size_t n)
    {
        std::vector<RoutePointRec> page;
        std::uint16_t npoints = 0, start = 0;
        if (!parse_rt_get(b, n, npoints, start, page) || start != rget.points.size()) {
            finish(Outcome::Malformed, 0);
            return;
        }
        if (!rget_first && npoints != rget.npoints) {   /* the route was replaced while it was read */
            finish(Outcome::Changed, 0);
            return;
        }
        rget_first = false;
        rget.npoints = npoints;
        for (RoutePointRec &p : page) rget.points.push_back(std::move(p));
        if (rget_progress) {
            Progress p;
            p.done = rget.points.size();
            p.total = npoints;
            p.current = rget.points.empty() ? std::string() : rget.points.back().label;
            rget_progress(p);
            if (op != Op::GetRoute) return;
        }
        if (rget.points.size() >= npoints) {
            if (rget.points.size() > npoints) rget.points.resize(npoints);
            finish(Outcome::Ok, 0);
            return;
        }
        if (page.empty()) {
            finish(Outcome::Malformed, 0);
            return;
        }
        if (cancel_flag) {
            finish(Outcome::Cancelled, 0);
            return;
        }
        rget_request();
    }

    /* ---------------------------------------------------------------- routes: the upload */

    void rt_points_request()
    {
        const std::size_t n = rt_points_fit(rt_pts, rt_next, max_payload, static_cast<std::size_t>(cfg.route_chunk));
        Bytes payload;
        if (n == 0 || !rt_points_payload(rt_pts, rt_next, n, payload)) {
            finish(Outcome::Malformed, 0);
            return;
        }
        rt_chunk = n;
        begin_request(kRtPoints, payload);
    }

    void rt_verify_request()
    {
        begin_request(kRtList, rt_list_payload(static_cast<std::uint16_t>(rt_seen.size()), static_cast<std::uint8_t>(cfg.route_list_page)));
    }

    /* next_expected sends the upload elsewhere: resume there (a few times at most) */
    bool rt_resync(std::uint16_t next)
    {
        if (next > rt_pts.size() || ++rt_res.resyncs > kMaxResync) return false;
        rt_next = next;
        rt_res.acked = next;
        return true;
    }

    void rt_after_points()
    {
        if (rt_progress) {
            Progress p;
            p.done = rt_res.acked;
            p.total = rt_pts.size();
            p.current = rt_res.acked > 0 ? rt_pts[rt_res.acked - 1].label : std::string();
            rt_progress(p);
            if (op != Op::SendRoute) return;
        }
        if (cancel_flag) {
            finish(Outcome::Cancelled, 0);
            return;
        }
        if (rt_next >= rt_pts.size()) {
            rt_step = RtStep::End;
            begin_request(kRtEnd, rt_end_payload(rt_crc));
            return;
        }
        rt_points_request();
    }

    void on_route(std::uint8_t status, const std::uint8_t *b, std::size_t n)
    {
        const bool ok = status == static_cast<std::uint8_t>(Status::Ok);
        switch (rt_step) {
        case RtStep::Begin:
            if (!ok) {
                rt_staged = false;   /* refused: nothing was staged */
                finish(outcome_for_status(status), status);
                return;
            }
            if (cancel_flag) {
                finish(Outcome::Cancelled, 0);
                return;
            }
            rt_step = RtStep::Points;
            rt_next = 0;
            rt_points_request();
            return;
        case RtStep::Points: {
            std::uint16_t next = 0;
            const bool has_next = parse_rt_points(b, n, next);
            if (ok) {
                if (!has_next) {
                    finish(Outcome::Malformed, 0);
                    return;
                }
                if (next == rt_next + rt_chunk) {
                    rt_next = next;
                    rt_res.acked = next;
                    ++rt_res.chunks;
                } else if (!rt_resync(next)) {
                    finish(Outcome::Malformed, 0);
                    return;
                }
            } else if (status == static_cast<std::uint8_t>(Status::BadState) && has_next) {
                if (!rt_resync(next)) {   /* a chunk beyond next_expected: the answer says where to resume */
                    finish(Outcome::Malformed, 0);
                    return;
                }
            } else {
                finish(outcome_for_status(status), status);
                return;
            }
            rt_after_points();
            return;
        }
        case RtStep::End:
            if (ok) {
                rt_staged = false;
                rt_res.committed = true;
                rt_res.acked = rt_pts.size();
                if (!parse_rt_end(b, n, rt_res.length_m, rt_res.store_rev)) rt_res.length_m = rt_res.store_rev = 0;   /* stored all the same */
                finish(Outcome::Ok, 0);
                return;
            }
            if (status == static_cast<std::uint8_t>(Status::BadState) && tries > 1) {
                /* a resent RT_END found nothing staged: the first one may have been committed and its answer lost. The listing tells. */
                rt_staged = false;
                rt_step = RtStep::Verify;
                rt_seen.clear();
                rt_seen_total = 0;
                rt_verify_request();
                return;
            }
            finish(outcome_for_status(status), status);   /* the staging may still be there: RT_ABORT follows */
            return;
        case RtStep::Verify: {
            if (!ok) {
                finish(outcome_for_status(status), status);
                return;
            }
            std::vector<RouteEntry> page;
            std::uint16_t total = 0;
            if (!parse_rt_list(b, n, total, page)) {
                finish(Outcome::Malformed, 0);
                return;
            }
            rt_seen_total = total;
            for (RouteEntry &e : page) {
                if (e.id == rt_header.id) {
                    if (e.npoints == rt_header.npoints && e.name == rt_header.name) {
                        rt_res.committed = true;
                        rt_res.verified_by_list = true;
                        rt_res.acked = rt_pts.size();
                        rt_res.length_m = e.length_m;
                        finish(Outcome::Ok, 0);
                    } else {
                        finish(Outcome::DeviceError, static_cast<std::uint8_t>(Status::BadState));
                    }
                    return;
                }
                rt_seen.push_back(std::move(e));
            }
            if (rt_seen.size() >= total || page.empty() || rt_seen.size() > static_cast<std::size_t>(kMaxListed)) {
                finish(Outcome::DeviceError, static_cast<std::uint8_t>(Status::BadState));   /* not stored */
                return;
            }
            rt_verify_request();
            return;
        }
        case RtStep::Abort:
            finish(ok ? Outcome::Ok : outcome_for_status(status), status);
            return;
        }
    }

    /* ---------------------------------------------------------------- time */

    void tick()
    {
        if (op == Op::None) return;
        if (!t.connected()) {
            finish(Outcome::LinkLost, 0);
            return;
        }
        if (!pending) return;
        const std::int64_t now = cfg.now();
        const bool nav_op = op == Op::Follow || op == Op::Control || op == Op::NavState;
        if (busy_wait) {
            if (nav_op && cancel_flag) {   /* refused BUSY, not sent again yet: nothing was done */
                finish(Outcome::Cancelled, 0);
                return;
            }
            if (now >= busy_until) {
                busy_wait = false;
                const std::uint8_t mine = pseq;
                if (!write_frame() && pending && pseq == mine) finish(Outcome::LinkLost, 0);
            }
            return;
        }
        if (now - sent_at < cfg.response_timeout_ms) return;
        const bool nav_write = nav_write_type(ptype);   /* never resent after a timeout: it may have been done */
        if (nav_write || tries > cfg.retries) {
            finish(Outcome::NoAnswer, 0);
            return;
        }
        ++tries;
        const std::uint8_t mine = pseq;
        if (!write_frame() && pending && pseq == mine) finish(Outcome::LinkLost, 0);
    }
};

/* ================================================================== */

Client::Client(Transport &t, ClientConfig cfg) : d_(std::make_unique<Impl>(t, std::move(cfg))) {}
Client::~Client() = default;

bool Client::busy() const { return d_->op != Impl::Op::None; }
bool Client::has_hello() const { return d_->have_hello; }
const HelloResult &Client::hello_info() const { return d_->hello_ok; }
std::size_t Client::requests_written(std::uint8_t type) const { return d_->written[type]; }
void Client::cancel()
{
    if (d_->op != Impl::Op::None) d_->cancel_flag = true;
}
bool Client::write_unanswered() const { return d_->nav_unanswered; }
void Client::tick() { d_->tick(); }

bool Client::hello(std::function<void(const HelloResult &)> done)
{
    Impl &d = *d_;
    if (d.op != Impl::Op::None) return false;
    d.op = Impl::Op::Hello;
    d.hello_tmp = HelloResult();
    d.hello_done = std::move(done);
    d.cancel_flag = false;
    d.begin_request(kHello, hello_payload(d.cfg.client));
    return true;
}

bool Client::list_all(ProgressFn progress, std::function<void(const ListResult &)> done)
{
    Impl &d = *d_;
    if (d.op != Impl::Op::None || !d.have_hello) return false;
    d.op = Impl::Op::List;
    d.list = ListResult();
    d.list_start = 0;
    d.list_restarts = 0;
    d.list_first = true;
    d.list_progress = std::move(progress);
    d.list_done = std::move(done);
    d.cancel_flag = false;
    d.list_request();
    return true;
}

bool Client::list_routes(ProgressFn progress, std::function<void(const RouteListResult &)> done)
{
    Impl &d = *d_;
    if (d.op != Impl::Op::None || !d.have_hello) return false;
    d.op = Impl::Op::ListRoutes;
    d.rlist = RouteListResult();
    d.rlist_start = 0;
    d.rlist_restarts = 0;
    d.rlist_first = true;
    d.rlist_progress = std::move(progress);
    d.rlist_done = std::move(done);
    d.cancel_flag = false;
    if (!firmware_has_routes(d.hello_ok.hello)) {
        d.finish(Outcome::FirmwareOld, 0);
        return true;
    }
    d.rlist_request();
    return true;
}

bool Client::get_route(std::uint32_t id, ProgressFn progress, std::function<void(const RouteGetResult &)> done)
{
    Impl &d = *d_;
    if (d.op != Impl::Op::None || !d.have_hello) return false;
    d.op = Impl::Op::GetRoute;
    d.rget = RouteGetResult();
    d.rget.id = id;
    d.rget_first = true;
    d.rget_progress = std::move(progress);
    d.rget_done = std::move(done);
    d.cancel_flag = false;
    if (!firmware_has_routes(d.hello_ok.hello)) {
        d.finish(Outcome::FirmwareOld, 0);
        return true;
    }
    d.rget_request();
    return true;
}

bool Client::send_route(const ConfirmedRouteSend &plan, ProgressFn progress, std::function<void(const RouteSendResult &)> done)
{
    Impl &d = *d_;
    if (d.op != Impl::Op::None || !d.have_hello || plan.points().size() < 2 || plan.points().size() != plan.header().npoints) return false;
    d.op = Impl::Op::SendRoute;
    d.rt_header = plan.header();
    d.rt_pts = plan.points();
    d.rt_crc = plan.crc();
    d.rt_step = Impl::RtStep::Begin;
    d.rt_next = d.rt_chunk = 0;
    d.rt_staged = false;
    d.rt_final = Outcome::Ok;
    d.rt_final_status = 0;
    d.rt_res = RouteSendResult();
    d.rt_seen.clear();
    d.rt_progress = std::move(progress);
    d.rt_done = std::move(done);
    d.cancel_flag = false;
    const std::size_t frame = std::min<std::size_t>(plan.max_frame(), d.hello_ok.info.max_frame);
    d.max_payload = frame >= 4 ? std::min<std::size_t>(frame - 4, kMaxPayload) : 0;
    if (!firmware_has_routes(d.hello_ok.hello)) {
        d.finish(Outcome::FirmwareOld, 0);
        return true;
    }
    Bytes payload;
    if (!rt_begin_payload(d.rt_header, payload)) {
        d.finish(Outcome::Malformed, 0);
        return true;
    }
    d.rt_staged = true;   /* from here on the device may hold a staging of this upload until RT_END or RT_ABORT */
    d.begin_request(kRtBegin, payload);
    return true;
}

bool Client::follow(const ConfirmedFollow &plan, std::function<void(const NavWriteResult &)> done)
{
    Impl &d = *d_;
    if (d.op != Impl::Op::None || !d.have_hello) return false;
    d.op = Impl::Op::Follow;
    d.nav_res = NavWriteResult();
    d.nav_res.follow = true;
    d.nav_res.route_id = plan.request().id;
    d.nav_done = std::move(done);
    d.cancel_flag = false;
    d.nav_unanswered = false;
    if (!firmware_has_routes(d.hello_ok.hello) || !firmware_has_nav(d.hello_ok.hello)) {
        d.finish(Outcome::FirmwareOld, 0);
        return true;
    }
    const Bytes payload = nav_route_payload(plan.request());
    if (payload.size() != kNavRoutePayload || payload != plan.payload()) {
        d.finish(Outcome::Malformed, 0);
        return true;
    }
    d.begin_request(kNavRoute, payload);
    return true;
}

bool Client::control(const ConfirmedControl &ctl, std::function<void(const NavWriteResult &)> done)
{
    Impl &d = *d_;
    if (d.op != Impl::Op::None || !d.have_hello) return false;
    d.op = Impl::Op::Control;
    d.nav_res = NavWriteResult();
    d.nav_res.op = ctl.op();
    d.nav_done = std::move(done);
    d.cancel_flag = false;
    d.nav_unanswered = false;
    if (!firmware_has_nav(d.hello_ok.hello)) {
        d.finish(Outcome::FirmwareOld, 0);
        return true;
    }
    Bytes payload;
    if (!nav_ctrl_payload(ctl.op(), payload)) {
        d.finish(Outcome::Malformed, 0);
        return true;
    }
    d.begin_request(kNavCtrl, payload);
    return true;
}

bool Client::nav_state(std::function<void(const NavStateResult &)> done)
{
    Impl &d = *d_;
    if (d.op != Impl::Op::None || !d.have_hello) return false;
    d.op = Impl::Op::NavState;
    d.nst_res = NavStateResult();
    d.nst_done = std::move(done);
    d.cancel_flag = false;
    if (!firmware_has_nav(d.hello_ok.hello)) {
        d.finish(Outcome::FirmwareOld, 0);
        return true;
    }
    d.begin_request(kNavStateGet, Bytes());
    return true;
}

bool Client::send(const ConfirmedSend &plan, ProgressFn progress, std::function<void(const SendResult &)> done)
{
    Impl &d = *d_;
    if (d.op != Impl::Op::None || !d.have_hello || plan.waypoints().empty()) return false;
    d.op = Impl::Op::Send;
    d.wps = plan.waypoints();
    d.v2 = plan.wp2() && d.hello_ok.wp2;   /* never a wp2 record to a device that did not say bit 8 */
    if (!d.v2) {
        for (Waypoint &w : d.wps) {
            w.time = 0;
            w.has_time_field = false;
        }
    }
    const std::size_t frame = std::min<std::size_t>(plan.max_frame(), d.hello_ok.info.max_frame);
    d.max_payload = frame >= 4 ? std::min<std::size_t>(frame - 4, kMaxPayload) : 0;
    d.next = d.stored = d.inflight = 0;
    d.send_progress = std::move(progress);
    d.send_done = std::move(done);
    d.cancel_flag = false;
    d.send_request();
    return true;
}

} // namespace navlink
} // namespace atlas
