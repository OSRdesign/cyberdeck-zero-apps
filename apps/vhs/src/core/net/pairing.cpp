/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: pairing a network camera (see pairing.hpp). Nothing here prints a token; the log lines name the address, the state
 * and the answer's kind.
 */
#include "net/pairing.hpp"

#include "live/clock.hpp"
#include "net/net_store.hpp"
#include "net/proto.hpp"
#include "scenes/json.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>

namespace vhs {
namespace net {

const char *pair_state_name(PairState s)
{
    switch (s) {
    case PairState::Idle: return "idle";
    case PairState::Waiting: return "waiting";
    case PairState::Checking: return "checking";
    case PairState::Paired: return "paired";
    case PairState::NotPressed: return "not pressed";
    case PairState::NoAnswer: return "no answer";
    case PairState::Refused: return "refused";
    case PairState::Cancelled: return "cancelled";
    }
    return "?";
}

const char *pair_why_name(PairWhy w)
{
    switch (w) {
    case PairWhy::None: return "none";
    case PairWhy::SlowDown: return "slow down";
    case PairWhy::LanOnly: return "lan only";
    case PairWhy::WrongToken: return "wrong token";
    case PairWhy::NotACamera: return "not a camera";
    }
    return "?";
}

const char *pair_answer_name(PairAnswer::Kind k)
{
    switch (k) {
    case PairAnswer::Kind::Token: return "token";
    case PairAnswer::Kind::Info: return "info";
    case PairAnswer::Kind::Closed: return "closed";
    case PairAnswer::Kind::SlowDown: return "slow down";
    case PairAnswer::Kind::LanOnly: return "lan only";
    case PairAnswer::Kind::Unauthorized: return "unauthorized";
    case PairAnswer::Kind::Other: return "other";
    case PairAnswer::Kind::NoReply: return "no reply";
    case PairAnswer::Kind::Cancelled: return "cancelled";
    }
    return "?";
}

/* ---- the machine ---------------------------------------------------------------------------------------------- */

void PairMachine::start(std::int64_t now_ms, bool typed_token, int window_ms, int no_answer_ms)
{
    st_ = typed_token ? PairState::Checking : PairState::Waiting;
    why_ = PairWhy::None;
    typed_ = typed_token;
    flight_ = false;
    expired_ = false;
    no_answer_ms_ = no_answer_ms > 0 ? no_answer_ms : kPairNoAnswerMs;
    deadline_ = now_ms + (window_ms > 0 ? window_ms : kPairWindowMs);
    next_ = now_ms;
    last_reply_ = now_ms;
    slow_ = 0;
}

bool PairMachine::poll_due(std::int64_t now_ms) const
{
    return (st_ == PairState::Waiting || st_ == PairState::Checking) && !flight_ && !expired_ && now_ms >= next_;
}

void PairMachine::sent(std::int64_t now_ms)
{
    flight_ = true;
    next_ = now_ms + kPairPollMs;
}

void PairMachine::finish(PairState s, PairWhy w)
{
    st_ = s;
    why_ = w;
}

void PairMachine::answer(std::int64_t now_ms, const PairAnswer &a)
{
    flight_ = false;
    if (st_ != PairState::Waiting && st_ != PairState::Checking) return; /* cancelled meanwhile */
    using K = PairAnswer::Kind;
    switch (a.kind) {
    case K::Token:
        if (!typed_) {
            finish(PairState::Paired);
            return;
        }
        break;
    case K::Info:
        if (typed_) {
            finish(PairState::Paired);
            return;
        }
        break;
    case K::Closed:
        last_reply_ = now_ms;
        slow_ = 0;
        if (typed_) { /* a camera that answers 403 to /info refuses the deck */
            finish(PairState::Refused, PairWhy::NotACamera);
            return;
        }
        break;
    case K::SlowDown:
        last_reply_ = now_ms;
        next_ = std::max(next_, now_ms + kPairSlowDownMs);
        if (++slow_ >= kPairSlowDownLimit) {
            finish(PairState::Refused, PairWhy::SlowDown);
            return;
        }
        break;
    case K::LanOnly: finish(PairState::Refused, PairWhy::LanOnly); return;
    case K::Unauthorized:
        if (typed_) {
            finish(PairState::Refused, PairWhy::WrongToken);
            return;
        }
        finish(PairState::Refused, PairWhy::NotACamera); /* /pair never asks for a token */
        return;
    case K::Other: finish(PairState::Refused, PairWhy::NotACamera); return;
    case K::NoReply:
        if (now_ms - last_reply_ >= no_answer_ms_) {
            finish(PairState::NoAnswer);
            return;
        }
        break;
    case K::Cancelled: return;
    }
    tick(now_ms);
}

void PairMachine::tick(std::int64_t now_ms)
{
    if (st_ != PairState::Waiting && st_ != PairState::Checking) return;
    if (st_ == PairState::Waiting && now_ms >= deadline_) {
        expired_ = true;     /* no new poll; one in flight may still bring the token */
        if (!flight_) finish(now_ms - last_reply_ >= no_answer_ms_ ? PairState::NoAnswer : PairState::NotPressed);
    }
}

void PairMachine::cancel()
{
    if (st_ == PairState::Waiting || st_ == PairState::Checking) finish(PairState::Cancelled);
    flight_ = false;
}

int PairMachine::remaining_s(std::int64_t now_ms) const
{
    if (st_ != PairState::Waiting) return 0;
    const std::int64_t left = deadline_ - now_ms;
    if (left <= 0) return 0;
    return static_cast<int>((left + 999) / 1000);
}

/* ---- the requests ----------------------------------------------------------------------------------------------- */

namespace {

HttpError fetch_on(HttpStream &st, const HttpRequest &r, HttpResponse &out, std::size_t max)
{
    out = HttpResponse();
    if (!st.open(r)) return st.error();
    out.head = st.head();
    const std::int64_t deadline = mono_us() + static_cast<std::int64_t>(std::max(1, r.io_timeout_ms)) * 1000;
    /* no close(): it would clear a cancel() that came meanwhile (the next open() drops the socket and keeps it) */
    return st.read_all(out.body, max, std::max(1, r.io_timeout_ms), deadline);
}

PairAnswer refusal(const HttpResponse &a)
{
    PairAnswer p;
    p.status = a.status();
    std::string code, msg;
    parse_error_body(a.body, code, msg);
    switch (a.status()) {
    case 401: p.kind = PairAnswer::Kind::Unauthorized; break;
    case 429: p.kind = PairAnswer::Kind::SlowDown; break;
    case 403: p.kind = code == "lan_only" ? PairAnswer::Kind::LanOnly : PairAnswer::Kind::Closed; break;
    default: p.kind = PairAnswer::Kind::Other; break;
    }
    return p;
}

HttpRequest base_request(const PairTarget &t)
{
    HttpRequest r;
    r.host = t.host;
    r.port = t.port;
    r.connect_timeout_ms = t.connect_timeout_ms;
    r.io_timeout_ms = t.io_timeout_ms;
    return r;
}

} // namespace

PairAnswer info_request(const PairTarget &t, const std::string &token, HttpStream &st)
{
    HttpRequest r = base_request(t);
    r.path = "/info";
    r.token = token;
    HttpResponse a;
    const HttpError e = fetch_on(st, r, a, 256 * 1024);
    wipe(r.token);
    PairAnswer p;
    if (e == HttpError::Cancelled || st.cancelled()) {
        p.kind = PairAnswer::Kind::Cancelled;
        return p;
    }
    if (e != HttpError::None) {
        p.kind = PairAnswer::Kind::NoReply;
        return p;
    }
    if (a.status() != 200) return refusal(a);
    p.status = 200;
    if (!parse_info(a.body, p.info)) {
        p.kind = PairAnswer::Kind::Other;
        return p;
    }
    p.kind = PairAnswer::Kind::Info;
    p.have_info = true;
    p.id = p.info.id;
    p.name = p.info.name;
    return p;
}

PairAnswer pair_request(const PairTarget &t, HttpStream &st)
{
    HttpRequest r = base_request(t);
    r.method = "POST";
    r.path = "/pair";
    HttpResponse a;
    const HttpError e = fetch_on(st, r, a, 16 * 1024);
    PairAnswer p;
    if (e == HttpError::Cancelled || st.cancelled()) {
        p.kind = PairAnswer::Kind::Cancelled;
        wipe(a.body);
        return p;
    }
    if (e != HttpError::None) {
        p.kind = PairAnswer::Kind::NoReply;
        wipe(a.body);
        return p;
    }
    if (a.status() != 200) {
        p = refusal(a);
        wipe(a.body);
        return p;
    }
    p.status = 200;
    json::Value v;
    const bool ok = json::parse(a.body, v) && v.is_obj();
    wipe(a.body);
    const json::Value *tok = ok ? v.get("token") : nullptr;
    const json::Value *id = ok ? v.get("id") : nullptr;
    const json::Value *name = ok ? v.get("name") : nullptr;
    std::string token;
    if (!tok || tok->type != json::Value::Str || !clean_net_token(tok->s, token) || !id ||
        id->type != json::Value::Str || !valid_net_id(id->s)) {
        if (tok && tok->type == json::Value::Str) wipe(v.get("token")->s);
        p.kind = PairAnswer::Kind::Other;
        return p;
    }
    p.kind = PairAnswer::Kind::Token;
    p.token = token;
    wipe(token);
    wipe(v.get("token")->s);
    p.id = id->s;
    if (name && name->type == json::Value::Str) p.name = name->s;
    /* the facts with the new token (best effort: the token is what matters) */
    if (!st.cancelled()) {
        PairAnswer i = info_request(t, p.token, st);
        if (i.kind == PairAnswer::Kind::Info && i.info.id == p.id) {
            p.have_info = true;
            p.info = i.info;
        }
    }
    return p;
}

/* ---- the session ------------------------------------------------------------------------------------------------ */

PairingSession::~PairingSession()
{
    reset();
}

void PairingSession::collect(bool wait)
{
    if (!job_.valid()) return;
    if (!wait && job_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    PairAnswer a = job_.get(); /* a session ended: its answer is dropped (a token in it too) */
    live_.reset();
    wipe(a.token);
}

void PairingSession::reset()
{
    if (live_) live_->cancel();
    collect(true);
    m_ = PairMachine();
    wipe(typed_token_);
    wipe(result_.token);
    result_ = PairResult();
    have_result_ = false;
}

void PairingSession::start(const PairTarget &t, std::int64_t now_ms)
{
    reset();
    target_ = t;
    typed_token_ = t.token;
    wipe(target_.token);
    target_.token.clear();
    typed_ = !typed_token_.empty();
    requests_ = 0;
    m_.start(now_ms, typed_, window_ms_, no_answer_ms_);
    std::fprintf(stderr, "[vhs] pairing: %s %s:%d\n", typed_ ? "checking a typed token at" : "waiting for BOOT at",
                 target_.host.c_str(), target_.port);
}

void PairingSession::cancel()
{
    if (live_) live_->cancel();
    collect(true);
    if (!pair_final(m_.state()) && m_.state() != PairState::Idle) {
        m_.cancel();
        std::fprintf(stderr, "[vhs] pairing: cancelled\n");
    }
    wipe(typed_token_);
}

void PairingSession::step(std::int64_t now_ms)
{
    const PairState before = m_.state();
    if (job_.valid() && job_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        PairAnswer a = job_.get();
        live_.reset();
        if (a.kind != PairAnswer::Kind::Cancelled) {
            m_.answer(now_ms, a);
            if (m_.state() == PairState::Paired && !have_result_) {
                result_.token = a.kind == PairAnswer::Kind::Token ? a.token : typed_token_;
                result_.id = a.id;
                result_.name = a.name;
                result_.have_info = a.have_info;
                result_.info = a.info;
                have_result_ = true;
                wipe(typed_token_);
            }
        }
        wipe(a.token);
    }
    m_.tick(now_ms);
    if (m_.poll_due(now_ms)) {
        m_.sent(now_ms);
        ++requests_;
        live_ = std::make_shared<HttpStream>();
        std::shared_ptr<HttpStream> st = live_;
        const PairTarget t = target_;
        if (ask_) { /* V8: the scenes' answers (no socket) */
            std::string tok = typed_ ? typed_token_ : std::string();
            const Requester ask = ask_;
            job_ = std::async(std::launch::async, [t, tok, ask]() mutable {
                PairAnswer a = ask(t, tok);
                wipe(tok);
                return a;
            });
            wipe(tok);
        } else if (typed_) {
            std::string tok = typed_token_;
            job_ = std::async(std::launch::async, [t, tok, st]() mutable {
                PairAnswer a = info_request(t, tok, *st);
                wipe(tok);
                return a;
            });
            wipe(tok);
        } else {
            job_ = std::async(std::launch::async, [t, st] { return pair_request(t, *st); });
        }
    }
    if (m_.state() != before && pair_final(m_.state()))
        std::fprintf(stderr, "[vhs] pairing: %s%s%s after %d request(s)\n", pair_state_name(m_.state()),
                     m_.why() != PairWhy::None ? ": " : "", m_.why() != PairWhy::None ? pair_why_name(m_.why()) : "",
                     requests_);
    if (pair_final(m_.state()) && m_.state() != PairState::Paired) wipe(typed_token_);
}

bool PairingSession::take(PairResult &out)
{
    if (!have_result_ || result_.token.empty()) return false;
    out = result_;
    wipe(result_.token);
    result_.token.clear();
    return true;
}

} // namespace net
} // namespace vhs
