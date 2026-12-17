/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the network camera's /av stream (report 066 4.2, task V1; the format is the firmware's PROTOCOL.md, version 1).
 * Pure and LVGL-free: no socket here (http_client.* carries the bytes).
 *
 * A record is a 24-byte little-endian header and a payload:
 *   0 char[4] "VHS1" | 4 u8 type | 5 u8 flags | 6 u16 header length (24; longer headers are skipped) |
 *   8 u32 payload length (at most 4 MiB) | 12 u32 sequence, per type from 0 | 16 u64 camera time in us
 * Types: 1 HELLO (JSON, always first), 2 JPEG, 3 PCM (u64 sample position, then S16LE mono), 4 CLOCK (no payload, 1 Hz),
 * 5 STATS (JSON, 1 Hz), 6 EVENT (JSON), 7 END (JSON {"reason"}, the last record when the camera ends the stream).
 * A reader ignores the types it does not know.
 *
 * RecordParser takes the body in pieces of any size (a record split at every byte, a 1 MB frame over many reads) and
 * gives whole records. Bytes that are not a record (a bad magic, a header length under 24, a payload over 4 MiB) are
 * skipped up to the next "VHS1": the parser counts them (resyncs, skipped bytes) and the caller decides whether that
 * stream is still worth reading. StreamCheck follows what a reader relies on (HELLO first, sequence numbers without
 * gaps, rising camera times, sound positions) and turns PCM positions into gaps.
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vhs {
namespace net {

constexpr std::size_t kRecHeaderLen = 24;
constexpr std::uint32_t kRecMaxPayload = 4u * 1024u * 1024u;
constexpr int kAvProtoVersion = 1;
/* the /av answer's Content-Type (its parameters may follow) */
constexpr const char *kAvContentType = "application/x-vhs-av";

enum class RecType : std::uint8_t { Hello = 1, Jpeg = 2, Pcm = 3, Clock = 4, Stats = 5, Event = 6, End = 7 };
constexpr std::uint8_t kRecTypeMax = 7;
constexpr std::uint8_t kFlagSizeChanged = 0x01; /* JPEG: the first frame after a size change (or the start) */
constexpr std::uint8_t kFlagLost = 0x01;        /* PCM: samples were lost before this chunk */

const char *rec_type_name(std::uint8_t type); /* "HELLO" ... "END", "?" */

struct RecHeader {
    std::uint8_t type = 0, flags = 0;
    std::uint16_t hdr_len = kRecHeaderLen;
    std::uint32_t len = 0, seq = 0;
    std::uint64_t t_us = 0;
};

/* 1: a header (h filled); 0: more bytes needed (the n bytes so far may begin one); -1: not a record header. */
int decode_rec_header(const std::uint8_t *in, std::size_t n, RecHeader &h);
/* One record as bytes (the fake camera and the tests). extra_header > 0 writes a longer header (a later version). */
std::string encode_record(std::uint8_t type, std::uint8_t flags, std::uint32_t seq, std::uint64_t t_us,
                          const std::string &payload, std::size_t extra_header = 0);
std::string encode_record(std::uint8_t type, std::uint8_t flags, std::uint32_t seq, std::uint64_t t_us,
                          const std::uint8_t *payload, std::size_t len, std::size_t extra_header = 0);
/* A PCM payload: the position, then the samples (S16LE). */
std::string pcm_payload(std::uint64_t pos, const std::int16_t *samples, std::size_t n);

struct Record {
    RecHeader h;
    std::string payload;
    RecType type() const { return static_cast<RecType>(h.type); }
    bool is(RecType t) const { return h.type == static_cast<std::uint8_t>(t); }
};

class RecordParser {
public:
    /* Appends body bytes. */
    void feed(const void *data, std::size_t n);
    /* The next whole record, in stream order; false when more bytes are needed. */
    bool next(Record &out);
    /* Forgets the buffered bytes and the counters (a new connection). */
    void reset();

    std::size_t buffered() const { return buf_.size() - off_; }
    std::uint64_t records() const { return records_; }
    std::uint64_t resyncs() const { return resyncs_; }       /* times bytes had to be skipped */
    std::uint64_t skipped_bytes() const { return skipped_; } /* bytes that were not records */
    std::uint64_t bytes() const { return bytes_; }           /* fed so far */

private:
    void compact();
    std::string buf_;
    std::size_t off_ = 0;
    bool skipping_ = false;
    std::uint64_t records_ = 0, resyncs_ = 0, skipped_ = 0, bytes_ = 0;
};

/* ---- payloads --------------------------------------------------------------------------------------------------- */

struct PcmChunk {
    std::uint64_t pos = 0;  /* the first sample's position (counted from the stream's first chunk in firmware 0.1.0) */
    std::uint64_t t_us = 0; /* the first sample's camera time */
    bool lost = false;      /* samples were lost before this chunk */
    std::vector<std::int16_t> samples;
};
/* False when the payload is shorter than 8 bytes or the samples have an odd byte count. */
bool parse_pcm(const Record &r, PcmChunk &out);

struct Hello {
    int proto = 0;
    std::string id, name, fw, sensor, boot_id;
    bool video_on = false;
    std::string size; /* "XGA" */
    int w = 0, h = 0, quality = 0, fps_cap = 0, video_bias_us = 0;
    double fps_max = 0;
    bool audio_on = false;
    int rate = 0, channels = 0, block = 0;
    std::string format; /* "S16LE" */
    std::uint64_t clock_now = 0;
};
/* False when the text is not a JSON object or lacks proto or boot_id; proto above kAvProtoVersion is still read. */
bool parse_hello(const std::string &json, Hello &out);

struct AvStats { /* -1 / "" when absent */
    long long up = -1, rssi = -1, frames = -1, skipped = -1, cam_dropped = -1, audio_chunks = -1, audio_dropped = -1,
              audio_lost_samples = -1, queue = -1, heap_int = -1, heap_int_low = -1, psram = -1;
    double fps = -1, mbps = -1, cam_fps = -1, temp = -1000;
    std::string camera, thermal;
    bool recording = false;
};
bool parse_stats(const std::string &json, AvStats &out);

struct AvEvent {
    std::string event; /* "size", "control", "thermal", "camera", "recording" (others kept as they come) */
    std::string size, id, state, reason, name;
    int w = 0, h = 0, quality = -1;
    long long value = 0;
    double temp = -1000;
};
bool parse_event(const std::string &json, AvEvent &out);
/* END's reason ("stop", "token_changed", "reboot"); "" when the payload has none. */
std::string parse_end_reason(const std::string &json);

/* The camera's error answer {"error":"<code>","message":"<text>"}: false when the body is not one. */
bool parse_error_body(const std::string &json, std::string &code, std::string &message);

/* ---- the request ------------------------------------------------------------------------------------------------ */

struct AvRequest {
    std::string size; /* "" = the camera's stored size */
    int quality = -1; /* 4..63, -1 = stored */
    int fps = -1;     /* 0..30, -1 = not sent (0 = the camera's cap) */
    bool video = true, audio = true;
};
/* "/av?size=XGA&q=12&fps=0&video=1&audio=1" (only the options given). Never a token: it goes in a header. */
std::string av_path(const AvRequest &r);

/* The sizes the firmware knows (PROTOCOL.md): false for any other name. */
bool av_size_dims(const std::string &name, int &w, int &h);

/* ---- what a reader relies on ------------------------------------------------------------------------------------ */

class StreamCheck {
public:
    struct Result {
        bool seq_gap = false;       /* this type's sequence number skipped (or went back) */
        bool time_back = false;     /* JPEG, PCM or CLOCK time below the previous of the type */
        std::int64_t pcm_gap = 0;   /* PCM: samples missing before this chunk (> 0), -1 = position went back */
    };
    Result add(const Record &r);
    void reset() { *this = StreamCheck(); }

    bool hello_first() const { return hello_first_; } /* false once a record came before HELLO */
    std::uint64_t seq_gaps() const { return seq_gaps_; }
    std::uint64_t time_backs() const { return time_backs_; }
    std::uint64_t pcm_gaps() const { return pcm_gaps_; }
    std::uint64_t pcm_missing() const { return pcm_missing_; } /* samples, summed over the gaps */
    std::uint64_t unflagged_gaps() const { return unflagged_; } /* gaps without the lost flag */
    std::uint64_t count(RecType t) const { return count_[static_cast<std::uint8_t>(t)]; }

private:
    std::uint64_t count_[kRecTypeMax + 1] = {};
    std::uint32_t next_seq_[kRecTypeMax + 1] = {};
    std::uint64_t last_t_[kRecTypeMax + 1] = {};
    bool have_t_[kRecTypeMax + 1] = {};
    bool any_ = false, hello_first_ = true, have_pcm_ = false;
    std::uint64_t pcm_next_ = 0;
    std::uint64_t seq_gaps_ = 0, time_backs_ = 0, pcm_gaps_ = 0, pcm_missing_ = 0, unflagged_ = 0;
};

/* Little-endian helpers. */
std::uint64_t get_le64(const std::uint8_t *p);
void put_le64(std::uint8_t *p, std::uint64_t v);

} // namespace net
} // namespace vhs
