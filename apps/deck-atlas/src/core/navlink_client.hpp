/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, T114 waypoints (0.5.0, phase A), Routes (0.7.0, P5a phase A) and Follow route (0.8.0, phase A): the NavLink session, a
 * state machine over an abstract Transport. It knows frames, requests and answers; it does not know Bluetooth, LVGL or a clock of its
 * own (the clock is a function in the config, so the tests run on a manual one). Driven from one thread (the UI's timer): feed bytes in
 * through the transport's callback, call tick().
 *
 * One request at a time. Nine operations, each reports once through its callback (which may run inside the call that started it,
 * when the link is already down or the firmware has no routes):
 *   hello()        HELLO: what the device is and can do (firmware, features, counts, limits).
 *   list_all()     the device's waypoints, page by page (WP_LIST2 when HELLO said bit 8, else WP_LIST); the result says whether the
 *                  listing is complete (every waypoint the device counts), because a plan is only valid against a complete one.
 *   send()         puts waypoints on the device (WP_PUT2 or WP_PUT), a few per request, ONLY from a ConfirmedSend, which only
 *                  confirm() makes after the preview. The single waypoint write path.
 *   list_routes()  the device's routes, page by page (RT_LIST, read only); complete() as for waypoints.
 *   get_route()    one route's points (RT_GET, read only); NotFound for an id the device does not hold.
 *   send_route()   uploads one route (RT_BEGIN, RT_POINTS chunks, RT_END) ONLY from a ConfirmedRouteSend, which only confirm() makes
 *                  after the route preview. The single route write path. On a cancel or a failure after RT_BEGIN, while the link is
 *                  up, it sends RT_ABORT: that drops this upload's staging and nothing else (lib/navlink/navlink.cpp: RT_ABORT clears
 *                  the staging flag only; stored routes are never touched), so nothing is ever left half staged.
 *   follow()       has the device follow one of its routes (NAV_ROUTE) ONLY from a ConfirmedFollow, which only confirm() makes after
 *                  the follow preview's Follow button. The single NAV_ROUTE write path.                                    (0.8.0)
 *   control()      one navigation control (NAV_CTRL: stop, pause, resume, next point, previous point, reverse) ONLY from a
 *                  ConfirmedControl, which only press_control() makes when the user presses it. The single NAV_CTRL write path.
 *   nav_state()    what the device navigates now (NAV_STATE_GET, read only).
 * write_frame() refuses a waypoint put unless send() runs, a route write (RT_BEGIN, RT_POINTS, RT_END, RT_ABORT) unless send_route()
 * runs, NAV_ROUTE unless follow() runs, NAV_CTRL unless control() runs and NAV_STATE_GET unless nav_state() runs. There is no delete,
 * no go-to, no configuration, no track and no stream message in this file or in the codec; the frames the device sends on its own
 * (navigation state 0x40, events 0x41) are not answers and are ignored.
 *
 * NAVIGATION WRITES ARE NEVER SENT TWICE BLINDLY (docs/decisions.md, "Follow route, phase A"): a NAV_ROUTE or NAV_CTRL that went out
 * and got no answer is NOT resent after the timeout (unlike every other request): it may have been done, and doing it again is not the
 * same (a second NAV_ROUTE restarts the route from its start leg, a second "next point" skips two points, a second "reverse" undoes the
 * first). The operation ends at once with NoAnswer, or LinkLost when the link drops, and the result says unknown: the user checks the
 * BLE GPS. Only an answer BUSY (the device refused it: nothing was done) lets the same request go out again after busy_wait_ms, as for
 * the other requests; cancel() then stops it before it goes out. A request in flight cannot be cancelled: its answer is waited for.
 *
 * Rules (docs/NAVLINK.md section 5.2 and 5.5, and the owner's rulings in docs/decisions.md):
 *   - an answer must carry the request's type | 0x80 and the same seq; anything else (events, a late answer) is ignored.
 *   - a request unanswered after response_timeout_ms (2 s) is sent again, the same bytes, up to retries more times, then NoAnswer
 *     (a navigation write: never sent again, NoAnswer at once; NAV_STATE_GET is read only and is sent again like the lists).
 *     Resending is safe: a put of the same record stores the same record (the same id), a list is read only, a repeated RT_BEGIN
 *     restarts this upload's staging, a repeated RT_POINTS chunk is acknowledged again; a repeated RT_END that finds nothing staged
 *     (BAD_STATE: the first one was committed and its answer lost) is checked against RT_LIST before anything is reported.
 *   - status BUSY: wait busy_wait_ms and send again, busy_retries times, then Busy. FULL ends a send at once (Full). Not permitted
 *     (the link is not authenticated, not bonded) ends it at once (NotPermitted). CRC_MISMATCH ends a route upload (CrcMismatch;
 *     sending again is safe), NOT_FOUND a get_route (NotFound). Any other status ends it (DeviceError). RT_POINTS answered with
 *     next_expected elsewhere (OK or BAD_STATE) resumes from there, a few times at most.
 *   - the route operations need HELLO's route feature (bit 1): without it they end at once with FirmwareOld, nothing written. follow()
 *     needs bits 1 and 2 (navigation), control() and nav_state() bit 2.
 *   - cancel() acts between requests only: the request in flight is waited for, so the count of stored waypoints stays exact; a route
 *     upload cancelled before RT_END is aborted (RT_ABORT), one cancelled after RT_END was sent is stored (the commit is atomic).
 *   - a link that goes down (Transport::connected() false) ends the operation (LinkLost) at the next tick or write (the device drops
 *     a staged route itself when the link closes).
 *   - send() reports how many waypoints the device CONFIRMED (stored), and how many were in the request that was lost (unconfirmed):
 *     those may or may not have arrived; sending again is safe because the plan is rebuilt and the same ids are used.
 */
#pragma once

#include "navlink_codec.hpp"
#include "navlink_follow_plan.hpp"
#include "navlink_plan.hpp"
#include "navlink_route_plan.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace atlas {
namespace navlink {

/* The wire, as the client sees it. Bytes written may be split by the implementation (the BLE one writes MTU - 3 at a time); bytes
 * received arrive in pieces of any size, through the callback. */
class Transport {
public:
    virtual ~Transport() = default;
    virtual bool connected() const = 0;
    /* ATT MTU of the link (23 when not known); the largest write or notification carries mtu - 3 bytes. */
    virtual int mtu() const = 0;
    /* Queues the bytes; false when the link is down. Never blocks. */
    virtual bool write(const std::uint8_t *d, std::size_t n) = 0;
    virtual void set_on_data(std::function<void(const std::uint8_t *, std::size_t)> fn) = 0;
};

enum class Outcome {
    Ok,
    Cancelled,
    LinkLost,        /* the link went down */
    NoAnswer,        /* the link is up but the device did not answer, after the retries */
    Busy,
    Full,            /* the device has no room (status FULL) */
    NotPermitted,    /* the link is not authenticated: pair in the launcher */
    FirmwareOld,     /* HELLO: no waypoints, or firmware older than 0.10.0 */
    Unsupported,     /* another protocol version, or a message the device does not know (UNKNOWN_TYPE) */
    DeviceError,     /* any other status, see status */
    Malformed,       /* an answer that does not parse, or a list that makes no progress */
    Changed,         /* the device's list changed while it was read (twice): read again */
    Short,           /* the device stored fewer than were in the request */
    NotFound,        /* get_route: the device holds no route with that id */
    CrcMismatch,     /* send_route: the device got other bytes than were sent (RT_END CRC_MISMATCH); sending again is safe */
};
const char *outcome_name(Outcome o);

struct Progress {
    std::size_t done = 0, total = 0;   /* answered so far, of all */
    std::string current;               /* the name of the last waypoint answered */
};
using ProgressFn = std::function<void(const Progress &)>;

struct HelloResult {
    Outcome outcome = Outcome::Ok;
    std::uint8_t status = 0;           /* DeviceError: the device's status byte */
    Hello hello;
    DeviceInfo info;                   /* for the plans */
    bool wp2 = false;                  /* bit 8: records with time; false: v1, no time (firmware 0.10) */
};

struct ListResult {
    Outcome outcome = Outcome::Ok;
    std::uint8_t status = 0;
    std::vector<Waypoint> items;
    std::uint16_t total = 0;           /* what the device says it holds */
    bool complete() const { return outcome == Outcome::Ok && items.size() == total; }
};

struct SendResult {
    Outcome outcome = Outcome::Ok;
    std::uint8_t status = 0;
    std::size_t stored = 0;            /* confirmed by the device */
    std::size_t unconfirmed = 0;       /* in the request that was lost or refused: unknown */
    std::size_t total = 0;             /* in the confirmed plan */
};

struct RouteSendResult {
    Outcome outcome = Outcome::Ok;
    std::uint8_t status = 0;
    std::uint32_t id = 0;
    std::size_t acked = 0;             /* points the device confirmed (next_expected) */
    std::size_t total = 0;             /* in the confirmed plan */
    bool committed = false;            /* stored: RT_END answered OK, or the listing shows it after a lost answer */
    bool verified_by_list = false;     /* committed known from RT_LIST (RT_END's answer was lost) */
    std::uint32_t length_m = 0;        /* as the device computed it */
    std::uint32_t store_rev = 0;       /* 0 when verified by the listing */
    int chunks = 0;                    /* RT_POINTS requests answered OK */
    int resyncs = 0;                   /* times next_expected sent the upload elsewhere */
    bool abort_sent = false;           /* RT_ABORT went out (a cancel or a failure after RT_BEGIN) */
    bool abort_ok = false;             /* and was answered OK */
};

struct RouteListResult {
    Outcome outcome = Outcome::Ok;
    std::uint8_t status = 0;
    std::vector<RouteEntry> items;
    std::uint16_t total = 0;
    bool complete() const { return outcome == Outcome::Ok && items.size() == total; }
};

struct RouteGetResult {
    Outcome outcome = Outcome::Ok;
    std::uint8_t status = 0;
    std::uint32_t id = 0;
    std::uint16_t npoints = 0;
    std::vector<RoutePointRec> points;
    bool complete() const { return outcome == Outcome::Ok && points.size() == npoints; }
};

/* follow() and control(). Exactly one of done and unknown is true when the request went out and nothing refused it before: done when
 * the device answered OK, unknown when no answer came (NoAnswer, or LinkLost after the request went out). Neither when the device
 * answered something else (NotFound, Busy after the waits, DeviceError with status BAD_STATE 9, BAD_PARAM 3 or INTERNAL 11, ...),
 * when the request could not go out (LinkLost with sent false) or was cancelled during a BUSY wait. */
struct NavWriteResult {
    Outcome outcome = Outcome::Ok;
    std::uint8_t status = 0;           /* the device's status byte when it answered other than OK */
    bool done = false;                 /* answered OK: the device did it */
    bool unknown = false;              /* went out, no answer: it may or may not have been done; never resent: check the BLE GPS */
    bool sent = false;                 /* the request went out at least once (the transport took it) */
    int busy_waits = 0;                /* answers BUSY before the last try */
    bool follow = false;               /* follow(): true; control(): false */
    std::uint32_t route_id = 0;        /* follow: the device route */
    NavOp op = NavOp::Stop;            /* control: which */
    std::uint16_t leg = 0;             /* follow, done: the leg the device starts with (0 based; a nearest-leg start picks it at the next fix) */
    bool leg_known = false;
};

struct NavStateResult {
    Outcome outcome = Outcome::Ok;
    std::uint8_t status = 0;
    NavState state;                    /* Ok only */
};

struct ClientConfig {
    std::function<std::int64_t()> now;           /* ms, monotonic; default: steady_clock */
    std::int64_t response_timeout_ms = 2000;
    int retries = 2;                             /* resends after a timeout: three tries in all */
    int busy_retries = 3;
    std::int64_t busy_wait_ms = 500;
    int send_batch = 1;                          /* waypoints per put request (1: exact progress; the frame limit allows 4 or more) */
    int list_page = 4;                           /* waypoints asked per list request (the device returns what fits) */
    int route_chunk = static_cast<int>(kRtChunkMax);   /* points per RT_POINTS at most (the frame limit usually decides first) */
    int route_list_page = 8;                     /* routes asked per RT_LIST */
    int route_get_page = 24;                     /* points asked per RT_GET */
    std::string client = "deckatlas";
};

class Client {
public:
    explicit Client(Transport &t, ClientConfig cfg = ClientConfig());
    ~Client();
    Client(const Client &) = delete;
    Client &operator=(const Client &) = delete;

    bool busy() const;                             /* an operation is running */
    bool has_hello() const;
    const HelloResult &hello_info() const;         /* the last successful HELLO */

    /* Start an operation; false (and nothing happens) when one is running, or, for list_all and send, when no HELLO has succeeded. */
    bool hello(std::function<void(const HelloResult &)> done);
    bool list_all(ProgressFn progress, std::function<void(const ListResult &)> done);
    bool send(const ConfirmedSend &plan, ProgressFn progress, std::function<void(const SendResult &)> done);
    /* Routes: false when an operation runs or no HELLO has succeeded; FirmwareOld (through done) without HELLO's route feature. */
    bool list_routes(ProgressFn progress, std::function<void(const RouteListResult &)> done);
    bool get_route(std::uint32_t id, ProgressFn progress, std::function<void(const RouteGetResult &)> done);
    bool send_route(const ConfirmedRouteSend &plan, ProgressFn progress, std::function<void(const RouteSendResult &)> done);
    /* Navigation (0.8.0): false when an operation runs or no HELLO has succeeded; FirmwareOld (through done) without HELLO's route and
     * navigation features (follow) or navigation feature (control, nav_state). One request each; see NAVIGATION WRITES above. */
    bool follow(const ConfirmedFollow &plan, std::function<void(const NavWriteResult &)> done);
    bool control(const ConfirmedControl &ctl, std::function<void(const NavWriteResult &)> done);
    bool nav_state(std::function<void(const NavStateResult &)> done);

    /* Between requests: the operation ends with Cancelled when the request in flight has been answered. A navigation write: only during
     * a BUSY wait, before the same request goes out again; the request in flight is never cancelled (its answer tells what happened). */
    void cancel();
    /* A navigation write went out and its answer has not come: cancel() cannot stop it now. */
    bool write_unanswered() const;
    void tick();

    /* Frames written, by type, since the client was made (a test and a log of what went on the wire: never a byte of content). */
    std::size_t requests_written(std::uint8_t type) const;

    struct Impl;

private:
    std::unique_ptr<Impl> d_;
};

} // namespace navlink
} // namespace atlas
