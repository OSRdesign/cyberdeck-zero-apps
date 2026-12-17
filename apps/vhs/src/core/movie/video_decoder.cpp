/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: a movie's video stream (see video_decoder.hpp).
 */
#include "video_decoder.hpp"

#include "edit/plan.hpp"
#include "live/convert.hpp"
#include "record/mkv_writer.hpp"
#include "scenes/index.hpp"

#include <algorithm>
#include <cstring>
#include <limits>
#include <vector>

namespace vhs {

VideoDecoder::~VideoDecoder()
{
    close();
}

void VideoDecoder::close()
{
    if (!av_) return;
    if (frame_) av_->frame_free(&frame_);
    if (pkt_) av_->packet_free(&pkt_);
    if (pend_) av_->packet_free(&pend_);
    if (cand_) av_->packet_free(&cand_);
    has_pend_ = false;
    if (dec_) av_->free_codec_context(&dec_);
    if (ic_) av_->close_input(&ic_);
    vs_ = -1;
}

std::string VideoDecoder::codec_name() const
{
    return av_ ? codec_label(codec_, av_->lavf_major) : std::string("video");
}

bool VideoDecoder::open(const AvLibs &av, const std::string &path, int box_w, int box_h, PixFmt fmt, std::string *why)
{
    close();
    av_ = &av;
    set_box(box_w, box_h);
    fmt_ = fmt;
    frame_ms_ = 1000.0 / 30; /* 0.9.0: not the file before's (a reused decoder) */
    rate_declared_ = rate_measured_ = false;
    if (av.open_input(&ic_, path.c_str(), nullptr, nullptr) < 0 || !ic_) {
        if (why) *why = "cannot open";
        ic_ = nullptr;
        return false;
    }
    if (av.find_stream_info(ic_, nullptr) < 0) {
        if (why) *why = "cannot read";
        close();
        return false;
    }
    const std::int64_t dur = av.at<std::int64_t>(ic_, av.off.fmt_duration);
    duration_ms_ = (dur != av::kNoPts && dur > 0) ? dur / 1000 : -1;
    const unsigned n = av.fmt_nb_streams(ic_);
    for (unsigned i = 0; i < n && vs_ < 0; ++i) {
        av::Stream *s = av.fmt_stream(ic_, i);
        av::CodecParameters *p = av.stream_par(s);
        if (av.at<int>(p, av.off.par_codec_type) != av::kMediaVideo) continue;
        vs_ = static_cast<int>(i);
        codec_ = av.at<int>(p, av.off.par_codec_id);
        w_ = av.at<int>(p, av.off.par_width);
        h_ = av.at<int>(p, av.off.par_height);
        tb_ = av.stream_time_base(s);
        const av::Rational fr = av.at<av::Rational>(s, av.off.stream_avg_frame_rate);
        if (fr.num > 0 && fr.den > 0) {
            frame_ms_ = 1000.0 * fr.den / fr.num;
            rate_declared_ = true;
        }
        mjpeg_ = codec_ == av::kCodecMjpeg;
        if (!mjpeg_) {
            const av::Codec *c = av.find_decoder(codec_);
            dec_ = c ? av.alloc_context(c) : nullptr;
            if (!dec_ || av.parameters_to_context(dec_, p) < 0) {
                if (why) *why = "This video cannot be played";
                close();
                return false;
            }
            av.opt_set_int(dec_, "threads", 2, 0); /* brief 4.4: frame threads 2-3 */
            if (av.open2(dec_, c, nullptr) < 0) {
                if (why) *why = "This video cannot be played";
                close();
                return false;
            }
        }
    }
    if (vs_ < 0) {
        if (why) *why = "no video stream";
        close();
        return false;
    }
    pkt_ = av.packet_alloc();
    pend_ = av.packet_alloc();
    cand_ = av.packet_alloc();
    frame_ = av.frame_alloc();
    eof_sent_ = false;
    if (!pkt_ || !pend_ || !cand_ || !frame_) return false;
    /* E6: the steps' state; the first video packet is read now and put back (next() reads it first, as before), so the file's
     * first frame is known before any seek */
    has_pend_ = reader_eof_ = seeked_ = cont_ = false;
    run_fresh_ = true;
    run_index_ = run_last_ms_ = first_ms_ = last_ms_ = out_ms_ = -1;
    keys_.clear();
    ring_n_ = ring_head_ = 0;
    if (read_video() == 1) put_back();
    return true;
}

bool VideoDecoder::measure_rate(const std::string &path)
{
    if (!av_ || !ic_ || vs_ < 0 || rate_declared_) return false;
    const AvLibs &av = *av_;
    /* a second demuxer: the decoder's own reader stays where open() left it (its first packet put back) */
    av::FormatContext *ic = nullptr;
    if (av.open_input(&ic, path.c_str(), nullptr, nullptr) < 0 || !ic) return false;
    std::vector<std::int64_t> ms;
    av::Packet *p = static_cast<unsigned>(vs_) < av.fmt_nb_streams(ic) ? av.packet_alloc() : nullptr;
    if (p) {
        const av::Rational tb = av.stream_time_base(av.fmt_stream(ic, static_cast<unsigned>(vs_)));
        std::int64_t lo = std::numeric_limits<std::int64_t>::max(), hi = std::numeric_limits<std::int64_t>::min();
        for (int n = 0; n < kRatePackets * 8 && static_cast<int>(ms.size()) < kRatePackets && tb.num > 0 && tb.den > 0; ++n) {
            if (av.read_frame(ic, p) < 0) break;
            const std::int64_t pts = av.at<std::int64_t>(p, av.off.pkt_pts);
            if (av.at<int>(p, av.off.pkt_stream_index) == vs_ && pts != av::kNoPts) {
                const std::int64_t t = rescale(pts, static_cast<std::int64_t>(tb.num) * 1000, tb.den);
                ms.push_back(t);
                lo = std::min(lo, t);
                hi = std::max(hi, t);
            }
            av.packet_unref(p);
            if (ms.size() >= 2 && hi - lo > kRateScanMs) break;
        }
        av.packet_free(&p);
    }
    av.close_input(&ic);
    std::sort(ms.begin(), ms.end());
    std::vector<std::int64_t> iv;
    for (std::size_t i = 1; i < ms.size(); ++i) iv.push_back(ms[i] - ms[i - 1]);
    const double rate = nominal_rate(iv);
    if (!(rate > 0)) return false;
    frame_ms_ = 1000.0 / rate;
    rate_measured_ = true;
    return true;
}

/* ------------------------------------------------------------------------------------------------ E6: packets */

std::int64_t VideoDecoder::to_ms(std::int64_t ts) const
{
    return ts == av::kNoPts ? 0 : rescale(ts, static_cast<std::int64_t>(tb_.num) * 1000, tb_.den);
}

std::int64_t VideoDecoder::floor_ts(std::int64_t ms) const
{
    std::int64_t t = rescale(ms, tb_.den, static_cast<std::int64_t>(tb_.num) * 1000);
    for (int i = 0; i < 100000 && to_ms(t) > ms; ++i) --t;
    for (int i = 0; i < 100000 && to_ms(t + 1) <= ms; ++i) ++t;
    return t;
}

void VideoDecoder::note_packet()
{
    const AvLibs &av = *av_;
    PacketInfo pi;
    pi.ms = to_ms(av.at<std::int64_t>(pkt_, av.off.pkt_pts));
    pi.key = mjpeg_ || (av.at<int>(pkt_, av.off.pkt_flags) & av::kPktKey) != 0;
    bool bof = false;
    if (run_fresh_) {
        run_fresh_ = false;
        ring_n_ = ring_head_ = 0;
        run_last_ms_ = -1;
        keys_.start_run();
        if (!seeked_ && first_ms_ < 0) first_ms_ = pi.ms; /* read from the open: the file's first video packet */
        run_index_ = first_ms_ >= 0 && pi.ms == first_ms_ ? 0 : -1;
        bof = run_index_ == 0;
    }
    pi.index = run_index_ >= 0 ? run_index_++ : -1;
    if (!mjpeg_) {
        keys_.add(pi.ms, pi.key);
        if (bof) keys_.mark_bof();
    }
    ring_[ring_head_] = pi;
    ring_head_ = (ring_head_ + 1) % ring_.size();
    if (ring_n_ < ring_.size()) ++ring_n_;
    run_last_ms_ = std::max(run_last_ms_, pi.ms);
    cur_ = pi;
}

int VideoDecoder::read_video()
{
    if (has_pend_) {
        std::swap(pkt_, pend_);
        has_pend_ = false;
        cur_ = pend_info_;
        return 1;
    }
    if (reader_eof_) return 0;
    const AvLibs &av = *av_;
    for (;;) {
        if (av.read_frame(ic_, pkt_) < 0) {
            reader_eof_ = true;
            if (!run_fresh_) { /* this run read on to the end: its last packet is the file's last */
                last_ms_ = run_last_ms_;
                if (!mjpeg_) keys_.mark_eof();
            }
            return 0;
        }
        if (av.at<int>(pkt_, av.off.pkt_stream_index) != vs_) {
            av.packet_unref(pkt_);
            continue;
        }
        ++packets_read_;
        note_packet();
        return 1;
    }
}

void VideoDecoder::put_back()
{
    std::swap(pkt_, pend_);
    pend_info_ = cur_;
    has_pend_ = true;
}

void VideoDecoder::drop_pending()
{
    if (has_pend_) av_->packet_unref(pend_);
    has_pend_ = false;
}

bool VideoDecoder::ring_find(std::int64_t ms, PacketInfo &pi) const
{
    for (std::size_t i = 0; i < ring_n_; ++i) {
        const PacketInfo &e = ring_[(ring_head_ + ring_.size() - 1 - i) % ring_.size()];
        if (e.ms == ms) {
            pi = e;
            return true;
        }
    }
    return false;
}

/* the packet read just before the one at ms in this run (no seek between): the frame before it */
bool VideoDecoder::ring_prev(std::int64_t ms, std::int64_t &prev) const
{
    for (std::size_t i = 0; i + 1 < ring_n_; ++i) {
        const PacketInfo &e = ring_[(ring_head_ + ring_.size() - 1 - i) % ring_.size()];
        if (e.ms == ms) {
            prev = ring_[(ring_head_ + ring_.size() - 2 - i) % ring_.size()].ms;
            return prev < ms;
        }
    }
    return false;
}

void VideoDecoder::nonref(bool on)
{
    if (mjpeg_ || on == skipping_nonref_) return;
    av_->opt_set(dec_, "skip_frame", on ? "nonref" : "default", 0);
    skipping_nonref_ = on;
}

void VideoDecoder::reset_after_seek()
{
    drop_pending();
    if (dec_) av_->flush_buffers(dec_);
    eof_sent_ = false;
    reader_eof_ = false;
    run_fresh_ = true;
    seeked_ = true;
    cont_ = false;
}

bool VideoDecoder::reposition(std::int64_t ms)
{
    const AvLibs &av = *av_;
    const std::int64_t ts = floor_ts(std::max<std::int64_t>(0, ms));
    /* before the first cue a backward seek can fail: then the first one after (the file's first frame) */
    if (av.seek_frame(ic_, vs_, ts, av::kSeekBackward) < 0 && av.seek_frame(ic_, vs_, ts, 0) < 0) return false;
    reset_after_seek();
    skip_before_ms_ = -1;
    end_retry_ = false;
    return true;
}

int VideoDecoder::convert(av::Frame *f, Picture &out, int box_w, int box_h, std::string *why)
{
    const AvLibs &av = *av_;
    const int pf = av.at<int>(f, av.off.frame_format);
    const int fw = av.at<int>(f, av.off.frame_width), fh = av.at<int>(f, av.off.frame_height);
    YuvPlanes p;
    std::uint8_t **data = &av.at<std::uint8_t *>(f, av.off.frame_data);
    int *ls = &av.at<int>(f, av.off.frame_linesize);
    p.y = data[0];
    p.u = data[1];
    p.v = data[2];
    p.ys = ls[0];
    p.us = ls[1];
    p.vs = ls[2];
    if (pf == av::kPixYuv420p || pf == av::kPixYuvj420p) p.vshift = 1;
    else if (pf == av::kPixYuv422p || pf == av::kPixYuvj422p) p.vshift = 0;
    else if (pf == av::kPixNv12) p.nv12 = true;
    else {
        if (why) *why = "This video cannot be played";
        return Error;
    }
    p.full_range = pf == av::kPixYuvj420p || pf == av::kPixYuvj422p;
    int ow = 0, oh = 0;
    fit_size(fw, fh, box_w, box_h, ow, oh);
    out.fmt = fmt_;
    out.w = std::max(1, ow);
    out.h = std::max(1, oh);
    out.stride = out.w * pix_bytes(fmt_);
    out.box_w = box_w;
    out.box_h = box_h;
    out.dec_w = fw;
    out.dec_h = fh;
    out.px.resize(static_cast<std::size_t>(out.stride) * static_cast<std::size_t>(out.h));
    yuv_fit(fmt_, p, fw, fh, out.px.data(), out.w, out.h, out.stride);
    return Picture_;
}

int VideoDecoder::next(Picture &out, std::int64_t &pts_ms, bool late, std::string *why)
{
    if (!ic_) return Error;
    const AvLibs &av = *av_;
    const int box_w = this->box_w(), box_h = this->box_h(); /* one reading for the picture: the box can change under it */
    nonref(late); /* the decoder skips non-reference frames while playback is late */
    if (late) cont_ = false; /* E6: frames may be passed over: a step goes from a seek */
    for (int guard = 0; guard < 512; ++guard) {
        if (!mjpeg_) {
            const int r = av.receive_frame(dec_, frame_);
            if (r >= 0) {
                std::int64_t pts = av.at<std::int64_t>(frame_, av.off.frame_pts);
                pts_ms = pts == av::kNoPts ? 0 : rescale(pts, static_cast<std::int64_t>(tb_.num) * 1000, tb_.den);
                ++decoded_;
                last_seen_pts_ = pts_ms;
                if (skip_before_ms_ >= 0 && pts_ms + static_cast<std::int64_t>(frame_ms_ / 2) < skip_before_ms_) {
                    av.packet_unref(pkt_);
                    continue; /* decoded forward to the seek's target */
                }
                skip_before_ms_ = -1;
                const int c = convert(frame_, out, box_w, box_h, why);
                if (c == Picture_) {
                    out_ms_ = pts_ms;
                    cont_ = !late;
                }
                return c;
            }
            if (r == av::kErrEof) {
                if (retry_at_last_frame()) continue;
                return End;
            }
            if (r != av::kErrEagain) {
                if (why) *why = av.error_text(r);
                return Error;
            }
        }
        /* a video packet (E6: through read_video, which feeds the key-frame index and gives a put-back packet first) */
        const int rr = read_video();
        if (rr <= 0) {
            if (mjpeg_) {
                if (retry_at_last_frame()) continue;
                return End;
            }
            if (!eof_sent_) {
                eof_sent_ = true;
                av.send_packet(dec_, nullptr); /* drain */
            }
            continue;
        }
        if (mjpeg_) {
            pts_ms = cur_.ms;
            last_seen_pts_ = pts_ms;
            if (skip_before_ms_ >= 0 && pts_ms + static_cast<std::int64_t>(frame_ms_ / 2) < skip_before_ms_) {
                av.packet_unref(pkt_);
                continue; /* the exact frame after a seek */
            }
            skip_before_ms_ = -1;
            if (late) { /* the drop rule: an MJPEG frame is skipped before decoding */
                av.packet_unref(pkt_);
                ++dropped_;
                cont_ = false;
                return Skipped;
            }
            const std::uint8_t *d = av.at<std::uint8_t *>(pkt_, av.off.pkt_data);
            const int n = av.at<int>(pkt_, av.off.pkt_size);
            std::string err;
            const bool ok = decode_jpeg_fit(d, static_cast<std::size_t>(n), box_w, box_h, fmt_, out, &err);
            av.packet_unref(pkt_);
            if (!ok) { /* a damaged frame: skip it */
                ++dropped_;
                cont_ = false;
                return Skipped;
            }
            ++decoded_;
            out.box_w = box_w;
            out.box_h = box_h;
            out_ms_ = pts_ms;
            cont_ = true;
            return Picture_;
        }
        const int s = av.send_packet(dec_, pkt_);
        av.packet_unref(pkt_);
        if (s < 0 && s != av::kErrEagain) {
            if (why) *why = av.error_text(s);
            return Error;
        }
    }
    return Skipped;
}

bool VideoDecoder::seek(std::int64_t ms)
{
    end_retry_ = true;
    last_seen_pts_ = -1;
    return seek_impl(ms);
}

/* A seek past the last frame (the end of a movie, a key seek past it, the position of a pause at the end: the container's duration is
 * longer than the last picture, the sound runs on) skipped every frame: the movie shows its last frame, as the windowed player always
 * showed it at the end. Once per seek. */
bool VideoDecoder::retry_at_last_frame()
{
    if (!end_retry_ || skip_before_ms_ < 0 || last_seen_pts_ < 0) return false;
    end_retry_ = false;
    return seek_impl(last_seen_pts_);
}

bool VideoDecoder::seek_impl(std::int64_t ms)
{
    if (!ic_) return false;
    const AvLibs &av = *av_;
    const std::int64_t ts = rescale(std::max<std::int64_t>(0, ms), tb_.den, static_cast<std::int64_t>(tb_.num) * 1000);
    if (av.seek_frame(ic_, vs_, ts, av::kSeekBackward) < 0) return false;
    reset_after_seek(); /* the decoder flushed, as before; E6: the put-back packet dropped, a new run */
    skip_before_ms_ = ms;
    return true;
}

/* ------------------------------------------------------------------------------------------------ E6: the steps */

/* The first frame at or after min_ms from where the reader and the decoder are (a damaged MJPEG frame is passed over).
 * Moved; Stayed at the end of the file (nothing at or after it); Failed. */
int VideoDecoder::decode_from(std::int64_t min_ms, Picture &out, PacketInfo &got, std::string *why)
{
    const AvLibs &av = *av_;
    const int box_w = this->box_w(), box_h = this->box_h();
    nonref(false);
    skip_before_ms_ = -1;
    int damaged = 0;
    for (int guard = 0; guard < kStepGuard; ++guard) {
        if (mjpeg_) {
            if (read_video() <= 0) return Stayed;
            const PacketInfo pi = cur_;
            if (pi.ms < min_ms) {
                av.packet_unref(pkt_);
                continue;
            }
            const std::uint8_t *d = av.at<std::uint8_t *>(pkt_, av.off.pkt_data);
            const int n = av.at<int>(pkt_, av.off.pkt_size);
            const bool ok = decode_jpeg_fit(d, static_cast<std::size_t>(n), box_w, box_h, fmt_, out, nullptr);
            av.packet_unref(pkt_);
            if (!ok) { /* a damaged frame: the next one */
                ++dropped_;
                if (++damaged >= kDamagedTries) {
                    if (why) *why = "damaged frames";
                    cont_ = false;
                    return Failed;
                }
                continue;
            }
            ++decoded_;
            out.box_w = box_w;
            out.box_h = box_h;
            got = pi;
            out_ms_ = pi.ms;
            cont_ = true;
            return Moved;
        }
        const int r = av.receive_frame(dec_, frame_);
        if (r >= 0) {
            ++decoded_;
            const std::int64_t ms = to_ms(av.at<std::int64_t>(frame_, av.off.frame_pts));
            if (ms < min_ms) continue; /* decoded on toward the target */
            PacketInfo pi;
            if (!ring_find(ms, pi)) {
                pi.ms = ms;
                std::int64_t k = -1;
                pi.key = keys_.at_or_before(ms, k) == KeyIndex::Answer::Found && k == ms;
            }
            if (convert(frame_, out, box_w, box_h, why) != Picture_) {
                cont_ = false;
                return Failed;
            }
            got = pi;
            out_ms_ = ms;
            cont_ = true;
            return Moved;
        }
        if (r == av::kErrEof) return Stayed;
        if (r != av::kErrEagain) {
            if (why) *why = av.error_text(r);
            cont_ = false;
            return Failed;
        }
        if (read_video() <= 0) {
            if (eof_sent_) return Stayed; /* drained: nothing more comes */
            eof_sent_ = true;
            av.send_packet(dec_, nullptr); /* drain */
            continue;
        }
        const int s = av.send_packet(dec_, pkt_);
        av.packet_unref(pkt_);
        if (s < 0 && s != av::kErrEagain && ++damaged >= kDamagedTries) { /* a damaged packet is passed over, but not forever */
            if (why) *why = av.error_text(s);
            cont_ = false;
            return Failed;
        }
    }
    if (why) *why = "no picture";
    cont_ = false;
    return Failed;
}

/* MJPEG: the frame at or before t, decoded straight from its packet (every frame is a key frame). The packet after it is
 * put back, so the reader goes on right after the frame shown. A damaged frame: the one before (Stayed when none);
 * first_if_none: nothing at or before t (t before the first frame) shows the first frame (damaged: the next good one). */
int VideoDecoder::show_mjpeg(std::int64_t t, bool first_if_none, Picture &out, PacketInfo &got, std::string *why)
{
    const AvLibs &av = *av_;
    const int box_w = this->box_w(), box_h = this->box_h();
    for (int tries = 0; tries < kDamagedTries; ++tries) {
        if (!reposition(t)) {
            if (why) *why = "cannot seek";
            return Failed;
        }
        bool have = false;
        PacketInfo ci;
        for (int guard = 0; guard < kStepGuard; ++guard) {
            if (read_video() <= 0) break;
            if (cur_.ms > t) {
                put_back();
                break;
            }
            av.packet_unref(cand_);
            std::swap(cand_, pkt_);
            ci = cur_;
            have = true;
        }
        bool first = false;
        if (!have) {
            if (!first_if_none || !has_pend_) return Stayed; /* nothing at or before t */
            std::swap(cand_, pend_);                           /* the file's first frame, after t */
            ci = pend_info_;
            has_pend_ = false;
            first = true;
            if (first_ms_ < 0) first_ms_ = ci.ms;
        }
        const std::uint8_t *d = av.at<std::uint8_t *>(cand_, av.off.pkt_data);
        const int n = av.at<int>(cand_, av.off.pkt_size);
        const bool ok = decode_jpeg_fit(d, static_cast<std::size_t>(n), box_w, box_h, fmt_, out, nullptr);
        av.packet_unref(cand_);
        if (ok) {
            ++decoded_;
            out.box_w = box_w;
            out.box_h = box_h;
            got = ci;
            out_ms_ = ci.ms;
            cont_ = true;
            return Moved;
        }
        ++dropped_;
        if (first) return decode_from(ci.ms + 1, out, got, why); /* the first frame damaged: the next good one */
        t = ci.ms - 1;                                           /* a damaged frame: the one before */
    }
    if (why) *why = "damaged frames";
    cont_ = false;
    return Failed;
}

/* The time of the frame (key_only: the key frame) at or before t, by reading packets from a seek (nothing decoded). 1 found,
 * 0 none (t before the first; first_if_none: the first one after t instead), -1 failed. */
int VideoDecoder::scan_at_or_before(std::int64_t t, bool key_only, bool first_if_none, std::int64_t &found)
{
    if (!reposition(t)) return -1;
    bool have = false;
    for (int guard = 0; guard < kStepGuard; ++guard) {
        if (read_video() <= 0) break;
        const PacketInfo pi = cur_;
        av_->packet_unref(pkt_);
        const bool fits = !key_only || pi.key;
        if (pi.ms <= t) {
            if (fits) {
                found = pi.ms;
                have = true;
            }
            continue;
        }
        if (have || !first_if_none) break;
        if (fits) {
            found = pi.ms;
            have = true;
            break;
        }
    }
    cont_ = false; /* read without decoding: a landing follows */
    return have ? 1 : 0;
}

/* The first key frame at or after t: 1 found, 0 none (last_key: the file's last key frame when known, else -1), -1 failed.
 * The index first; else packets are read (from_reader: on from where the reader is, which is at or before t; else from a
 * seek to t). */
int VideoDecoder::key_at_or_after(std::int64_t t, bool from_reader, std::int64_t &found, std::int64_t &last_key)
{
    last_key = -1;
    const KeyIndex::Answer a = keys_.at_or_after(t, found);
    if (a == KeyIndex::Answer::Found) return 1;
    if (a == KeyIndex::Answer::None) {
        std::int64_t k = -1;
        if (keys_.at_or_before(std::numeric_limits<std::int64_t>::max() / 4, k) == KeyIndex::Answer::Found) last_key = k;
        return 0;
    }
    if (!(from_reader && !keys_.disabled()) && !reposition(t)) return -1;
    int r = 0;
    for (int guard = 0; guard < kStepGuard; ++guard) {
        if (read_video() <= 0) break;
        const PacketInfo pi = cur_;
        av_->packet_unref(pkt_);
        if (!pi.key) continue;
        last_key = pi.ms;
        if (pi.ms >= t) {
            found = pi.ms;
            r = 1;
            break;
        }
    }
    cont_ = false;
    return r;
}

/* others: the frame at t, decoded forward from the key frame at or before it */
int VideoDecoder::land(std::int64_t t, Picture &out, PacketInfo &got, std::string *why)
{
    if (!reposition(t)) {
        if (why) *why = "cannot seek";
        return Failed;
    }
    const int r = decode_from(t, out, got, why);
    if (r == Stayed && why) *why = "no picture";
    return r == Stayed ? Failed : r;
}

int VideoDecoder::step_impl(Step kind, std::int64_t from, std::int64_t arg, Picture &out, PacketInfo &got, std::string *why)
{
    if (mjpeg_) { /* every frame is a key frame */
        if (kind == Step::NextKey) kind = Step::NextFrame;
        else if (kind == Step::PrevKey) kind = Step::PrevFrame;
        else if (kind == Step::AtKey) kind = Step::At;
    }
    std::int64_t k = -1, last = -1;
    int r = 0;
    switch (kind) {
    case Step::At:
    case Step::AtKey: {
        if (mjpeg_) return show_mjpeg(arg, true, out, got, why);
        const bool key = kind == Step::AtKey;
        if (!key || keys_.at_or_before(arg, k) != KeyIndex::Answer::Found) {
            r = scan_at_or_before(arg, key, true, k);
            if (r <= 0) {
                if (why) *why = r < 0 ? "cannot seek" : "no picture";
                return Failed;
            }
        }
        return land(k, out, got, why);
    }
    case Step::NextFrame:
        if (!(cont_ && out_ms_ == from) && !reposition(from)) {
            if (why) *why = "cannot seek";
            return Failed;
        }
        return decode_from(from + 1, out, got, why); /* Stayed: from is the last frame */
    case Step::PrevFrame:
        if (mjpeg_) return show_mjpeg(from - 1, false, out, got, why);
        if (!ring_prev(from, k)) { /* the frame read just before it in this run, else a short read from a seek */
            r = scan_at_or_before(from - 1, false, false, k);
            if (r <= 0) return r < 0 ? Failed : Stayed; /* none: from is the first frame */
        }
        return land(k, out, got, why);
    case Step::NextKey:
        r = key_at_or_after(from + 1, cont_ && out_ms_ == from, k, last);
        if (r <= 0) return r < 0 ? Failed : Stayed; /* no key frame after it */
        return land(k, out, got, why);
    case Step::PrevKey: {
        const KeyIndex::Answer a = keys_.at_or_before(from - 1, k);
        if (a == KeyIndex::Answer::None) return Stayed;
        if (a == KeyIndex::Answer::Unknown) {
            r = scan_at_or_before(from - 1, true, false, k);
            if (r <= 0) return r < 0 ? Failed : Stayed; /* no key frame before it */
        }
        return land(k, out, got, why);
    }
    case Step::Forward: {
        const std::int64_t t = from + std::max<std::int64_t>(1, arg);
        if (mjpeg_) {
            /* the frame at or before the target, at least the next frame (a gap longer than the step: the next) */
            r = scan_at_or_before(t, false, false, k);
            if (r < 0) return Failed;
            if (r == 1 && k > from) {
                r = show_mjpeg(k, false, out, got, why);
                if (r != Moved || got.ms > from) return r;
                /* the target and every frame after the one on show damaged: the next good frame */
            }
            if (!reposition(from)) return Failed;
            return decode_from(from + 1, out, got, why);
        }
        r = key_at_or_after(t, false, k, last);
        if (r < 0) return Failed;
        if (r == 0) { /* past the last key frame: the last one, when it is after the frame on show */
            if (last <= from) return Stayed;
            k = last;
        }
        return land(k, out, got, why);
    }
    case Step::Back: {
        const std::int64_t t = from - std::max<std::int64_t>(1, arg);
        if (first_ms_ >= 0 && from <= first_ms_) return Stayed;
        if (mjpeg_) {
            r = show_mjpeg(t, true, out, got, why);
            return r == Moved && got.ms >= from ? Stayed : r;
        }
        if (keys_.at_or_before(t, k) != KeyIndex::Answer::Found) {
            r = scan_at_or_before(t, true, true, k); /* before the first key frame: the first one */
            if (r <= 0) return r < 0 ? Failed : Stayed;
        }
        if (k >= from) return Stayed;
        return land(k, out, got, why);
    }
    }
    return Failed;
}

int VideoDecoder::step(Step kind, std::int64_t from_ms, std::int64_t arg_ms, Picture &out, Shown &shown, std::string *why)
{
    shown = Shown();
    if (!ic_) {
        if (why) *why = "not open";
        return Failed;
    }
    end_retry_ = false;
    skip_before_ms_ = -1;
    if (from_ms < 0) from_ms = out_ms_;
    if (from_ms < 0 && kind != Step::At && kind != Step::AtKey) { /* nothing shown yet: the first frame */
        kind = Step::At;
        arg_ms = 0;
    }
    Picture pic;
    PacketInfo got;
    std::string err;
    const int r = step_impl(kind, from_ms, arg_ms, pic, got, &err);
    if (r == Moved) {
        out = std::move(pic);
        shown.pts_ms = got.ms;
        shown.index = got.index;
        shown.key = got.key;
        peek_end();
    } else {
        if (out_ms_ != from_ms) cont_ = false;
        out_ms_ = from_ms;
        shown.pts_ms = from_ms;
        PacketInfo pi;
        if (ring_find(from_ms, pi)) {
            shown.index = pi.index;
            shown.key = pi.key;
        }
        if (r == Failed && why) *why = err.empty() ? "step failed" : err;
        /* a frame step that stayed: nothing that way */
        if (r == Stayed && (kind == Step::PrevFrame || (mjpeg_ && kind == Step::PrevKey) || kind == Step::Back)) {
            shown.first = kind != Step::Back || mjpeg_;
            if (shown.first && first_ms_ < 0) first_ms_ = from_ms;
        }
        if (r == Stayed && (kind == Step::NextFrame || (mjpeg_ && kind == Step::NextKey))) {
            shown.last = true;
            if (last_ms_ < 0) last_ms_ = from_ms;
        }
    }
    if (first_ms_ >= 0 && shown.pts_ms <= first_ms_) shown.first = true;
    if (last_ms_ >= 0 && shown.pts_ms >= last_ms_) shown.last = true;
    if (mjpeg_) shown.key = true;
    return r;
}

void VideoDecoder::peek_end()
{
    if (has_pend_ || reader_eof_) return;
    if (read_video() == 1) put_back();
}

bool first_picture(const AvLibs &av, const std::string &path, int box_w, int box_h, PixFmt fmt, Picture &out, std::string *why)
{
    VideoDecoder d;
    if (!d.open(av, path, box_w, box_h, fmt, why)) return false;
    std::int64_t pts = 0;
    for (int i = 0; i < 64; ++i) {
        const int r = d.next(out, pts, false, why);
        if (r == VideoDecoder::Picture_) return true;
        if (r < 0) return false;
    }
    if (why) *why = "no picture";
    return false;
}

} // namespace vhs
