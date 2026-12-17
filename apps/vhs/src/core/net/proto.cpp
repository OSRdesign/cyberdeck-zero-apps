/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the network camera's /av stream (see proto.hpp).
 */
#include "net/proto.hpp"

#include "scenes/json.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace vhs {
namespace net {

namespace {

constexpr char kMagic[4] = {'V', 'H', 'S', '1'};
/* A header longer than this is taken for garbage (PROTOCOL.md lets it grow; 4 KB is far past any later version). */
constexpr std::uint16_t kMaxHeaderLen = 4096;

std::uint16_t get_le16(const std::uint8_t *p) { return static_cast<std::uint16_t>(p[0] | (p[1] << 8)); }

std::uint32_t get_le32(const std::uint8_t *p)
{
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

void put_le16(std::uint8_t *p, std::uint16_t v)
{
    p[0] = static_cast<std::uint8_t>(v);
    p[1] = static_cast<std::uint8_t>(v >> 8);
}

void put_le32(std::uint8_t *p, std::uint32_t v)
{
    for (int i = 0; i < 4; ++i) p[i] = static_cast<std::uint8_t>(v >> (8 * i));
}

const json::Value *member(const json::Value &v, const char *key) { return v.is_obj() ? v.get(key) : nullptr; }

std::string str_of(const json::Value &v, const char *key)
{
    const json::Value *m = member(v, key);
    return m && m->type == json::Value::Str ? m->s : std::string();
}

bool num_of(const json::Value &v, const char *key, double &out)
{
    const json::Value *m = member(v, key);
    if (!m || m->type != json::Value::Num || !std::isfinite(m->n)) return false;
    out = m->n;
    return true;
}

template <typename T> void int_of(const json::Value &v, const char *key, T &out)
{
    double d = 0;
    if (num_of(v, key, d) && std::fabs(d) < 9.0e15) out = static_cast<T>(std::llround(d));
}

void dbl_of(const json::Value &v, const char *key, double &out)
{
    double d = 0;
    if (num_of(v, key, d)) out = d;
}

bool bool_of(const json::Value &v, const char *key, bool def)
{
    const json::Value *m = member(v, key);
    if (!m) return def;
    if (m->type == json::Value::Bool) return m->b;
    if (m->type == json::Value::Num) return m->n != 0;
    return def;
}

bool parse_obj(const std::string &text, json::Value &out) { return json::parse(text, out) && out.is_obj(); }

} // namespace

std::uint64_t get_le64(const std::uint8_t *p)
{
    std::uint64_t v = 0;
    for (int i = 7; i >= 0; --i) v = (v << 8) | p[i];
    return v;
}

void put_le64(std::uint8_t *p, std::uint64_t v)
{
    for (int i = 0; i < 8; ++i) p[i] = static_cast<std::uint8_t>(v >> (8 * i));
}

const char *rec_type_name(std::uint8_t type)
{
    static const char *const names[] = {"?", "HELLO", "JPEG", "PCM", "CLOCK", "STATS", "EVENT", "END"};
    return type <= kRecTypeMax ? names[type] : "?";
}

int decode_rec_header(const std::uint8_t *in, std::size_t n, RecHeader &h)
{
    /* the magic is checked on a partial header too, so garbage fails early (as the firmware's av_hdr_decode) */
    const std::size_t m = n < 4 ? n : 4;
    if (std::memcmp(in, kMagic, m) != 0) return -1;
    if (n < kRecHeaderLen) return 0;
    h.type = in[4];
    h.flags = in[5];
    h.hdr_len = get_le16(in + 6);
    h.len = get_le32(in + 8);
    h.seq = get_le32(in + 12);
    h.t_us = get_le64(in + 16);
    if (h.hdr_len < kRecHeaderLen || h.hdr_len > kMaxHeaderLen || h.len > kRecMaxPayload) return -1;
    return 1;
}

std::string encode_record(std::uint8_t type, std::uint8_t flags, std::uint32_t seq, std::uint64_t t_us,
                          const std::uint8_t *payload, std::size_t len, std::size_t extra_header)
{
    const std::size_t hl = kRecHeaderLen + extra_header;
    std::string out(hl + len, '\0');
    auto *p = reinterpret_cast<std::uint8_t *>(&out[0]);
    std::memcpy(p, kMagic, 4);
    p[4] = type;
    p[5] = flags;
    put_le16(p + 6, static_cast<std::uint16_t>(hl));
    put_le32(p + 8, static_cast<std::uint32_t>(len));
    put_le32(p + 12, seq);
    put_le64(p + 16, t_us);
    for (std::size_t i = kRecHeaderLen; i < hl; ++i) p[i] = static_cast<std::uint8_t>(0xA0 + i); /* later fields */
    if (len) std::memcpy(p + hl, payload, len);
    return out;
}

std::string encode_record(std::uint8_t type, std::uint8_t flags, std::uint32_t seq, std::uint64_t t_us,
                          const std::string &payload, std::size_t extra_header)
{
    return encode_record(type, flags, seq, t_us, reinterpret_cast<const std::uint8_t *>(payload.data()),
                         payload.size(), extra_header);
}

std::string pcm_payload(std::uint64_t pos, const std::int16_t *samples, std::size_t n)
{
    std::string out(8 + 2 * n, '\0');
    auto *p = reinterpret_cast<std::uint8_t *>(&out[0]);
    put_le64(p, pos);
    for (std::size_t i = 0; i < n; ++i) {
        const auto u = static_cast<std::uint16_t>(samples[i]);
        p[8 + 2 * i] = static_cast<std::uint8_t>(u);
        p[9 + 2 * i] = static_cast<std::uint8_t>(u >> 8);
    }
    return out;
}

/* ---- RecordParser ----------------------------------------------------------------------------------------------- */

void RecordParser::compact()
{
    if (off_ == 0) return;
    if (off_ >= buf_.size()) {
        buf_.clear();
        off_ = 0;
    } else if (off_ >= 65536 || off_ * 2 >= buf_.size()) {
        buf_.erase(0, off_);
        off_ = 0;
    }
}

void RecordParser::feed(const void *data, std::size_t n)
{
    if (!n) return;
    compact();
    buf_.append(static_cast<const char *>(data), n);
    bytes_ += n;
}

bool RecordParser::next(Record &out)
{
    for (;;) {
        const std::size_t avail = buf_.size() - off_;
        if (avail == 0) return false;
        const auto *p = reinterpret_cast<const std::uint8_t *>(buf_.data()) + off_;
        RecHeader h;
        const int r = decode_rec_header(p, avail, h);
        if (r == 0) return false;
        if (r < 0) {
            /* not a record here: skip to the next "VHS1", or keep the last 3 bytes (a magic's beginning) */
            if (!skipping_) {
                skipping_ = true;
                ++resyncs_;
            }
            std::size_t to = buf_.find(kMagic, off_ + 1, 4);
            if (to == std::string::npos) to = std::max(off_ + 1, buf_.size() >= 3 ? buf_.size() - 3 : 0);
            skipped_ += to - off_;
            off_ = to;
            continue;
        }
        const std::size_t total = static_cast<std::size_t>(h.hdr_len) + h.len;
        if (avail < total) return false;
        skipping_ = false;
        out.h = h;
        out.payload.assign(buf_, off_ + h.hdr_len, h.len);
        off_ += total;
        ++records_;
        if (off_ >= buf_.size()) {
            buf_.clear();
            off_ = 0;
        }
        return true;
    }
}

void RecordParser::reset() { *this = RecordParser(); }

/* ---- payloads --------------------------------------------------------------------------------------------------- */

bool parse_pcm(const Record &r, PcmChunk &out)
{
    const std::size_t n = r.payload.size();
    if (n < 8 || (n - 8) % 2) return false;
    const auto *p = reinterpret_cast<const std::uint8_t *>(r.payload.data());
    out.pos = get_le64(p);
    out.t_us = r.h.t_us;
    out.lost = (r.h.flags & kFlagLost) != 0;
    out.samples.resize((n - 8) / 2);
    for (std::size_t i = 0; i < out.samples.size(); ++i) {
        const auto u = static_cast<std::uint16_t>(p[8 + 2 * i] | (p[9 + 2 * i] << 8));
        out.samples[i] = static_cast<std::int16_t>(u);
    }
    return true;
}

bool parse_hello(const std::string &text, Hello &out)
{
    out = Hello();
    json::Value v;
    if (!parse_obj(text, v)) return false;
    double proto = 0;
    if (!num_of(v, "proto", proto)) return false;
    out.proto = static_cast<int>(proto);
    out.id = str_of(v, "id");
    out.name = str_of(v, "name");
    out.fw = str_of(v, "fw");
    out.sensor = str_of(v, "sensor");
    out.boot_id = str_of(v, "boot_id");
    if (out.boot_id.empty()) return false;
    if (const json::Value *vid = member(v, "video")) {
        out.video_on = bool_of(*vid, "on", false);
        out.size = str_of(*vid, "size");
        int_of(*vid, "w", out.w);
        int_of(*vid, "h", out.h);
        int_of(*vid, "quality", out.quality);
        int_of(*vid, "fps_cap", out.fps_cap);
        int_of(*vid, "video_bias_us", out.video_bias_us);
        dbl_of(*vid, "fps_max", out.fps_max);
    }
    if (const json::Value *aud = member(v, "audio")) {
        out.audio_on = bool_of(*aud, "on", false);
        int_of(*aud, "rate", out.rate);
        int_of(*aud, "channels", out.channels);
        int_of(*aud, "block", out.block);
        out.format = str_of(*aud, "format");
    }
    if (const json::Value *clk = member(v, "clock")) {
        double now = 0;
        if (num_of(*clk, "now", now) && now >= 0) out.clock_now = static_cast<std::uint64_t>(now);
    }
    return true;
}

bool parse_stats(const std::string &text, AvStats &out)
{
    out = AvStats();
    json::Value v;
    if (!parse_obj(text, v)) return false;
    int_of(v, "up", out.up);
    int_of(v, "rssi", out.rssi);
    int_of(v, "frames", out.frames);
    int_of(v, "skipped", out.skipped);
    int_of(v, "cam_dropped", out.cam_dropped);
    int_of(v, "audio_chunks", out.audio_chunks);
    int_of(v, "audio_dropped", out.audio_dropped);
    int_of(v, "audio_lost_samples", out.audio_lost_samples);
    int_of(v, "queue", out.queue);
    int_of(v, "heap_int", out.heap_int);
    int_of(v, "heap_int_low", out.heap_int_low);
    int_of(v, "psram", out.psram);
    dbl_of(v, "fps", out.fps);
    dbl_of(v, "mbps", out.mbps);
    dbl_of(v, "cam_fps", out.cam_fps);
    dbl_of(v, "temp", out.temp);
    out.camera = str_of(v, "camera");
    out.thermal = str_of(v, "thermal");
    out.recording = bool_of(v, "recording", false);
    return true;
}

bool parse_event(const std::string &text, AvEvent &out)
{
    out = AvEvent();
    json::Value v;
    if (!parse_obj(text, v)) return false;
    out.event = str_of(v, "event");
    if (out.event.empty()) return false;
    out.size = str_of(v, "size");
    out.state = str_of(v, "state");
    out.reason = str_of(v, "reason");
    out.name = str_of(v, "name");
    if (const json::Value *id = member(v, "id")) {
        if (id->type == json::Value::Str) out.id = id->s;
    }
    int_of(v, "w", out.w);
    int_of(v, "h", out.h);
    int_of(v, "quality", out.quality);
    int_of(v, "value", out.value);
    dbl_of(v, "temp", out.temp);
    return true;
}

std::string parse_end_reason(const std::string &text)
{
    json::Value v;
    return parse_obj(text, v) ? str_of(v, "reason") : std::string();
}

bool parse_error_body(const std::string &text, std::string &code, std::string &message)
{
    json::Value v;
    if (!parse_obj(text, v)) return false;
    code = str_of(v, "error");
    message = str_of(v, "message");
    return !code.empty();
}

/* ---- the request ------------------------------------------------------------------------------------------------ */

std::string av_path(const AvRequest &r)
{
    std::string q;
    auto add = [&q](const std::string &kv) { q += (q.empty() ? "?" : "&") + kv; };
    if (!r.size.empty()) {
        std::string s;
        for (char c : r.size)
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) s += c; /* no injection */
        if (!s.empty()) add("size=" + s);
    }
    if (r.quality >= 0) add("q=" + std::to_string(r.quality));
    if (r.fps >= 0) add("fps=" + std::to_string(r.fps));
    add(std::string("video=") + (r.video ? "1" : "0"));
    add(std::string("audio=") + (r.audio ? "1" : "0"));
    return "/av" + q;
}

bool av_size_dims(const std::string &name, int &w, int &h)
{
    static const struct {
        const char *name;
        int w, h;
    } sizes[] = {{"QVGA", 320, 240},   {"VGA", 640, 480},    {"SVGA", 800, 600},
                 {"XGA", 1024, 768},   {"HD", 1280, 720},    {"SXGA", 1280, 1024},
                 {"UXGA", 1600, 1200}, {"FHD", 1920, 1080},  {"QXGA", 2048, 1536}};
    for (const auto &s : sizes) {
        if (name == s.name) {
            w = s.w;
            h = s.h;
            return true;
        }
    }
    return false;
}

/* ---- StreamCheck ------------------------------------------------------------------------------------------------ */

StreamCheck::Result StreamCheck::add(const Record &r)
{
    Result res;
    const std::uint8_t t = r.h.type;
    if (!any_) {
        any_ = true;
        if (t != static_cast<std::uint8_t>(RecType::Hello)) hello_first_ = false;
    }
    if (t == 0 || t > kRecTypeMax) return res; /* a type this reader does not know */
    ++count_[t];
    if (r.h.seq != next_seq_[t]) {
        res.seq_gap = true;
        ++seq_gaps_;
    }
    next_seq_[t] = r.h.seq + 1;
    if (t == static_cast<std::uint8_t>(RecType::Jpeg) || t == static_cast<std::uint8_t>(RecType::Pcm) ||
        t == static_cast<std::uint8_t>(RecType::Clock)) {
        if (have_t_[t] && r.h.t_us < last_t_[t]) {
            res.time_back = true;
            ++time_backs_;
        }
        have_t_[t] = true;
        last_t_[t] = r.h.t_us;
    }
    if (t == static_cast<std::uint8_t>(RecType::Pcm) && r.payload.size() >= 8 && (r.payload.size() - 8) % 2 == 0) {
        const std::uint64_t pos = get_le64(reinterpret_cast<const std::uint8_t *>(r.payload.data()));
        const std::uint64_t n = (r.payload.size() - 8) / 2;
        if (have_pcm_) {
            if (pos > pcm_next_) {
                res.pcm_gap = static_cast<std::int64_t>(pos - pcm_next_);
                ++pcm_gaps_;
                pcm_missing_ += pos - pcm_next_;
                if (!(r.h.flags & kFlagLost)) ++unflagged_;
            } else if (pos < pcm_next_) {
                res.pcm_gap = -1;
            }
        }
        have_pcm_ = true;
        pcm_next_ = pos + n;
    }
    return res;
}

} // namespace net
} // namespace vhs
