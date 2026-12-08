/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, T114 waypoints (0.5.0, phase A): the NavLink session. See navlink_client.hpp for the rules.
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
    default: return Outcome::DeviceError;
    }
}

constexpr int kMaxListed = 4096;   /* a list longer than any device holds: the answers make no sense */

} // namespace

struct Client::Impl {
    enum class Op { None, Hello, List, Send };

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
        if (cfg.retries < 0) cfg.retries = 0;
        t.set_on_data([this](const std::uint8_t *d, std::size_t n) { on_data(d, n); });
    }
    ~Impl() { t.set_on_data(nullptr); }

    /* ---------------------------------------------------------------- the wire */

    /* The only place a byte is written. A put is refused unless a send runs. */
    bool write_frame()
    {
        const bool put = ptype == kWpPut || ptype == kWpPut2;
        if (put && op != Op::Send) return false;
        if (!request_allowed(ptype)) return false;
        ++written[ptype];
        sent_at = cfg.now();
        return t.write(pframe.data(), pframe.size());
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
        op = Op::None;
    }

    void finish(Outcome o, std::uint8_t status)
    {
        const Op which = op;
        const std::size_t lost = (o == Outcome::LinkLost || o == Outcome::NoAnswer) ? inflight : 0;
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
        case Op::None: break;
        }
    }

    /* ---------------------------------------------------------------- answers */

    void handle(const Frame &f)
    {
        if (!pending || !is_reply_to(f, ptype, pseq)) return;   /* an event, a late answer to an older request: ignored */
        const std::uint8_t status = f.payload[0];
        const std::uint8_t *body = f.payload.data() + 1;
        const std::size_t n = f.payload.size() - 1;
        if (status == static_cast<std::uint8_t>(Status::Busy)) {
            if (busy_n < cfg.busy_retries) {
                ++busy_n;
                busy_wait = true;
                busy_until = cfg.now() + cfg.busy_wait_ms;
                return;
            }
            finish(Outcome::Busy, status);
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
        if (busy_wait) {
            if (now >= busy_until) {
                busy_wait = false;
                const std::uint8_t mine = pseq;
                if (!write_frame() && pending && pseq == mine) finish(Outcome::LinkLost, 0);
            }
            return;
        }
        if (now - sent_at < cfg.response_timeout_ms) return;
        if (tries > cfg.retries) {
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
