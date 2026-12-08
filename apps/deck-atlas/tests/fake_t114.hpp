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
 * a test can prove that nothing but the five messages of navlink_codec.hpp ever arrives.
 */
#pragma once

#include "ble_types.hpp"
#include "navlink_client.hpp"

#include <atomic>
#include <deque>
#include <functional>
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
    std::uint32_t put_time_now = 0;    /* unused by the device: the host's time is stored */

    /* spy */
    std::vector<std::uint8_t> types;   /* the type of every valid request, in order */
    std::vector<Bytes> payloads;
    int puts = 0;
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

private:
    static void u16(Bytes &o, std::uint32_t v) { o.push_back(static_cast<std::uint8_t>(v)); o.push_back(static_cast<std::uint8_t>(v >> 8)); }
    static void u32(Bytes &o, std::uint32_t v) { for (int i = 0; i < 4; ++i) o.push_back(static_cast<std::uint8_t>(v >> (8 * i))); }

    void reply(std::uint8_t type, std::uint8_t seq, std::uint8_t status, const Bytes &body = Bytes())
    {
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
        types.push_back(f.type);
        payloads.push_back(f.payload);
        switch (f.type) {
        case kHello: hello(f); break;
        case kWpPut: put(f, false); break;
        case kWpPut2: put(f, true); break;
        case kWpList: list(f, false); break;
        case kWpList2: list(f, true); break;
        default: reply(f.type, f.seq, static_cast<std::uint8_t>(Status::UnknownType)); break;
        }
    }

    void hello(const Frame &f)
    {
        Bytes b;
        b.push_back(static_cast<std::uint8_t>(proto_ver));
        u16(b, static_cast<std::uint32_t>(max_frame));
        u32(b, features_override ? features_override : (v11 ? 0x35Fu : 0x5Fu));
        u16(b, static_cast<std::uint32_t>(max_wp));
        u16(b, 16);
        u16(b, 1000);
        u16(b, static_cast<std::uint32_t>(store.size()));
        u16(b, 0);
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
        t114.link = false;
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
