/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, T114 waypoints (0.5.0, phase A): the NavLink session, a state machine over an abstract Transport. It knows frames,
 * requests and answers; it does not know Bluetooth, LVGL or a clock of its own (the clock is a function in the config, so the tests
 * run on a manual one). Driven from one thread (the UI's timer): feed bytes in through the transport's callback, call tick().
 *
 * One request at a time. Three operations, each reports once through its callback (which may run inside the call that started it,
 * when the link is already down):
 *   hello()      HELLO: what the device is and can do (firmware, features, counts, limits).
 *   list_all()   the device's waypoints, page by page (WP_LIST2 when HELLO said bit 8, else WP_LIST); the result says whether the
 *                listing is complete (every waypoint the device counts), because a plan is only valid against a complete one.
 *   send()       puts waypoints on the device (WP_PUT2 or WP_PUT), a few per request, ONLY from a ConfirmedSend, which only
 *                confirm() makes after the preview. This is the single write path: issue() is private, and refuses a put while any
 *                other operation runs. There is no delete, no route, no navigation message in this file or in the codec.
 *
 * Rules (docs/NAVLINK.md section 5.2, and the owner's rulings in docs/decisions.md):
 *   - an answer must carry the request's type | 0x80 and the same seq; anything else (events, a late answer) is ignored.
 *   - a request unanswered after response_timeout_ms (2 s) is sent again, the same bytes, up to retries more times, then NoAnswer.
 *     Resending is safe: a put of the same record stores the same record (the same id), a list is read only.
 *   - status BUSY: wait busy_wait_ms and send again, busy_retries times, then Busy. FULL ends a send at once (Full). Not permitted
 *     (the link is not authenticated, not bonded) ends it at once (NotPermitted). Any other status ends it (DeviceError).
 *   - cancel() acts between requests only: the request in flight is waited for, so the count of stored waypoints stays exact.
 *   - a link that goes down (Transport::connected() false) ends the operation (LinkLost) at the next tick or write.
 *   - send() reports how many waypoints the device CONFIRMED (stored), and how many were in the request that was lost (unconfirmed):
 *     those may or may not have arrived; sending again is safe because the plan is rebuilt and the same ids are used.
 */
#pragma once

#include "navlink_codec.hpp"
#include "navlink_plan.hpp"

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

struct ClientConfig {
    std::function<std::int64_t()> now;           /* ms, monotonic; default: steady_clock */
    std::int64_t response_timeout_ms = 2000;
    int retries = 2;                             /* resends after a timeout: three tries in all */
    int busy_retries = 3;
    std::int64_t busy_wait_ms = 500;
    int send_batch = 1;                          /* waypoints per put request (1: exact progress; the frame limit allows 4 or more) */
    int list_page = 4;                           /* waypoints asked per list request (the device returns what fits) */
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

    /* Between requests: the operation ends with Cancelled when the request in flight has been answered. */
    void cancel();
    void tick();

    /* Frames written, by type, since the client was made (a test and a log of what went on the wire: never a byte of content). */
    std::size_t requests_written(std::uint8_t type) const;

    struct Impl;

private:
    std::unique_ptr<Impl> d_;
};

} // namespace navlink
} // namespace atlas
