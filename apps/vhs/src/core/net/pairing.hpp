/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: pairing a network camera (report 066 5.2 and 7.3, task V7; the firmware's README "POST /pair"). Holding the
 * camera's BOOT button for 3 s opens a 60 s window in which POST /pair answers {"token","id","name"} once; outside it the
 * camera answers 403 pairing_closed, and a failure within 1 s of another one 429 slow_down (the camera's rate limit, shared
 * with wrong tokens). A deck outside the LAN gets 403 lan_only.
 *
 *   PairMachine     pure: the states, the 60 s countdown, the polls (every 1.5 s, past the camera's 1 s limit, so VHS's own
 *                   polls never meet 429), and the outcome of each answer; times are the caller's (a fake clock in tests).
 *   PairingSession  the machine against a camera: each poll is a request on a short-lived thread (never on the LVGL
 *                   thread), taken by step(); cancel() ends the one in flight at once. After a token, GET /info with it
 *                   fills the camera's facts (best effort). A typed token (Enter an address) is checked by GET /info
 *                   instead of pairing.
 *
 * States: Waiting (the countdown runs) -> Paired | NotPressed (the window passed with no token) | NoAnswer (no answer for
 * 10 s: the camera is off or elsewhere) | Refused (lan_only; 429 three times in a row; a typed token the camera refuses;
 * something that is not a VHS camera) | Cancelled. Checking (a typed token) -> Paired | NoAnswer | Refused | Cancelled.
 * The token is in memory only and never printed; take() hands it over once and the session wipes its copy. LVGL-free.
 */
#pragma once

#include "net/cam_api.hpp"
#include "net/http_client.hpp"

#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <string>

namespace vhs {
namespace net {

constexpr int kPairWindowMs = 60000;   /* the firmware's window, and VHS's countdown */
constexpr int kPairPollMs = 1500;      /* > the camera's 1 s rate limit */
constexpr int kPairSlowDownMs = 2500;  /* the wait after a 429 */
constexpr int kPairNoAnswerMs = 10000; /* no answer at all this long: NoAnswer */
constexpr int kPairSlowDownLimit = 3;  /* 429s in a row: Refused */

enum class PairState { Idle, Waiting, Checking, Paired, NotPressed, NoAnswer, Refused, Cancelled };
enum class PairWhy { None, SlowDown, LanOnly, WrongToken, NotACamera };
const char *pair_state_name(PairState s);
const char *pair_why_name(PairWhy w);
inline bool pair_final(PairState s)
{
    return s == PairState::Paired || s == PairState::NotPressed || s == PairState::NoAnswer || s == PairState::Refused ||
           s == PairState::Cancelled;
}

/* One answer to a poll (POST /pair) or a check (GET /info with a typed token). */
struct PairAnswer {
    enum class Kind {
        Token,        /* /pair: 200 with a token (info: GET /info with it, when have_info) */
        Info,         /* /info with the typed token: 200 */
        Closed,       /* 403 pairing_closed: BOOT not held yet */
        SlowDown,     /* 429 */
        LanOnly,      /* 403 lan_only */
        Unauthorized, /* 401: the typed token is not the camera's */
        Other,        /* another status or a body that is not the camera's */
        NoReply,      /* no connection, a timeout, a cut answer */
        Cancelled,
    };
    Kind kind = Kind::NoReply;
    int status = 0;
    std::string token, id, name; /* Token */
    bool have_info = false;
    NetInfo info;
};
const char *pair_answer_name(PairAnswer::Kind k);

class PairMachine {
public:
    /* Pairing (typed_token false: Waiting) or checking a typed token (Checking). V8: the window and the silence that ends it
     * as NoAnswer (the scenes shorten them; kPairWindowMs and kPairNoAnswerMs otherwise). */
    void start(std::int64_t now_ms, bool typed_token, int window_ms = kPairWindowMs, int no_answer_ms = kPairNoAnswerMs);
    /* A request is due now (none in flight, the state wants one). */
    bool poll_due(std::int64_t now_ms) const;
    void sent(std::int64_t now_ms);
    void answer(std::int64_t now_ms, const PairAnswer &a);
    /* The deadlines (the window, the silence). */
    void tick(std::int64_t now_ms);
    void cancel();
    PairState state() const { return st_; }
    PairWhy why() const { return why_; }
    bool in_flight() const { return flight_; }
    /* The countdown's seconds (60 .. 0), rounded up; 0 once the state is final. */
    int remaining_s(std::int64_t now_ms) const;

private:
    void finish(PairState s, PairWhy w = PairWhy::None);
    PairState st_ = PairState::Idle;
    PairWhy why_ = PairWhy::None;
    bool flight_ = false, typed_ = false, expired_ = false;
    std::int64_t deadline_ = 0, next_ = 0, last_reply_ = 0;
    int slow_ = 0;
    int no_answer_ms_ = kPairNoAnswerMs;
};

struct PairTarget {
    std::string host;  /* an address or a name */
    int port = 80;
    std::string name;  /* what the camera is called meanwhile (the found row's name, else the address) */
    std::string token; /* a typed token: checked with GET /info instead of pairing (memory only) */
    int connect_timeout_ms = 2000;
    int io_timeout_ms = 3000;
};

/* What a pairing gave (take()). */
struct PairResult {
    std::string token, id, name;
    bool have_info = false;
    NetInfo info;
};

/* The requests themselves (blocking; cancel through the stream). */
PairAnswer pair_request(const PairTarget &t, HttpStream &st);
PairAnswer info_request(const PairTarget &t, const std::string &token, HttpStream &st);

class PairingSession {
public:
    PairingSession() = default;
    ~PairingSession();
    PairingSession(const PairingSession &) = delete;
    PairingSession &operator=(const PairingSession &) = delete;

    /* V8 (the headless scenes): the requests answered by `ask` instead of the network (token "": POST /pair, else GET /info
     * with it), on the same short-lived threads; and the window and silence of the machine. Before start(). */
    using Requester = std::function<PairAnswer(const PairTarget &t, const std::string &token)>;
    void set_requester(Requester ask) { ask_ = std::move(ask); }
    void set_timing(int window_ms, int no_answer_ms)
    {
        window_ms_ = window_ms;
        no_answer_ms_ = no_answer_ms;
    }

    /* A new session (an old one is cancelled first). */
    void start(const PairTarget &t, std::int64_t now_ms);
    /* Takes a finished request, sends a due one, applies the deadlines. The caller's thread (the LVGL one). */
    void step(std::int64_t now_ms);
    /* Ends the session (Cancelled unless already final) and the request in flight. */
    void cancel();
    /* Back to Idle (the page left); a request in flight is cancelled. */
    void reset();
    PairState state() const { return m_.state(); }
    PairWhy why() const { return m_.why(); }
    int remaining_s(std::int64_t now_ms) const { return m_.remaining_s(now_ms); }
    const PairTarget &target() const { return target_; } /* the token field is wiped after start */
    bool typed() const { return typed_; }
    /* Once Paired: the token and the facts, handed over once (false afterwards or before). */
    bool take(PairResult &out);
    /* After Paired, before take(): the id and name (no token). */
    std::string paired_id() const { return result_.id; }
    std::string paired_name() const { return result_.name; }
    int requests() const { return requests_; }
    bool busy() const { return job_.valid(); }

private:
    void collect(bool wait);
    PairMachine m_;
    PairTarget target_;
    std::string typed_token_; /* memory only */
    bool typed_ = false;
    std::shared_ptr<HttpStream> live_;
    std::future<PairAnswer> job_;
    PairResult result_;
    bool have_result_ = false;
    int requests_ = 0;
    Requester ask_;
    int window_ms_ = kPairWindowMs, no_answer_ms_ = kPairNoAnswerMs;
};

} // namespace net
} // namespace vhs
