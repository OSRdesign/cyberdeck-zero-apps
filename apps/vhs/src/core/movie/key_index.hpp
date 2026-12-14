/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.8.0 (Edit, report 065 task E6): the key frames of a movie as far as they were read, built lazily from the packets'
 * key flags on the decoder's own thread (VideoDecoder feeds every video packet it reads, in reading order). No scan of
 * the file: it holds what playback, seeks and steps happened to read.
 *   spans   the stretches read without a seek ([lo, hi] in ms, packet times): every key frame inside a span is known.
 *           A span that began at the file's first video packet reaches back to the start (bof); one that reached the end
 *           of the file reaches to the end (eof). Overlapping spans merge.
 *   keys    the key frames' times (ms, rising, unique).
 * A query answers Found, None (the index knows there is no such key frame) or Unknown (not read there yet: the caller
 * reads the file). Bounded: at most kMaxKeys key frames (a key frame a second is 18 hours) and kMaxSpans spans; past either
 * it starts again empty (it is a cache). Packets whose times go back within a run (reordered frames) switch it off:
 * every query is then Unknown. Pure (no FFmpeg, no threads): unit-tested in tests/test_decoder_step.cpp.
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace vhs {

class KeyIndex {
public:
    static constexpr std::size_t kMaxKeys = 1u << 16, kMaxSpans = 1024;
    enum class Answer { Unknown, Found, None };

    void clear();
    /* A seek: the next packet starts a new span. */
    void start_run();
    /* The current run began at the file's first video packet. */
    void mark_bof();
    /* A video packet read (in reading order) at ms. */
    void add(std::int64_t ms, bool key);
    /* The reader reached the end of the file: the current span reaches to the end. */
    void mark_eof();

    /* The largest key frame at or before t / the smallest at or after t. */
    Answer at_or_before(std::int64_t t, std::int64_t &k) const;
    Answer at_or_after(std::int64_t t, std::int64_t &k) const;

    const std::vector<std::int64_t> &keys() const { return keys_; }
    /* One span from the file's first packet to its end: keys() lists every key frame of the file. */
    bool complete() const;
    bool disabled() const { return reordered_; }
    std::size_t spans() const { return spans_.size(); }
    /* Changes whenever keys() or the spans change (for a snapshot on another thread). */
    std::uint64_t version() const { return version_; }

private:
    struct Span {
        std::int64_t lo = 0, hi = 0;
        bool bof = false, eof = false;
    };
    /* the span holding t (bof / eof reach out), -1 when none */
    int span_of(std::int64_t t) const;
    void merge_from(std::size_t i);
    std::vector<std::int64_t> keys_;
    std::vector<Span> spans_; /* sorted by lo, disjoint */
    int cur_ = -1;            /* the current run's span (-1: none yet since the seek) */
    std::int64_t run_last_ = 0;
    bool reordered_ = false;
    std::uint64_t version_ = 0;
};

} // namespace vhs
