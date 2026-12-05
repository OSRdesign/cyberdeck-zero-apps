/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the H.264 encoder of a recording (see video_encoder.hpp).
 */
#include "video_encoder.hpp"

#include "pixconv.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>

namespace vhs {

H264Encoder::~H264Encoder()
{
    if (!av_) return;
    if (pkt_) av_->packet_free(&pkt_);
    if (dpkt_) av_->packet_free(&dpkt_);
    if (eframe_) av_->frame_free(&eframe_);
    if (dframe_) av_->frame_free(&dframe_);
    if (enc_) av_->free_codec_context(&enc_);
    if (dec_) av_->free_codec_context(&dec_);
}

namespace {

/* One opened encoder context: the settings of a recording (the size, I420, a time base of 1 / fps, a keyframe every
 * gop_seconds, no B-frames, the video range, the global header, the hardware's bit rate; x264's preset and CRF go in the
 * open call's private options). Null with `err` when FFmpeg lacks the encoder or the device cannot be opened. */
av::CodecContext *open_context(const AvLibs &av, const EncoderPlan &plan, int w, int h, int fps, std::string *err)
{
    auto fail = [err](const std::string &why) -> av::CodecContext * {
        if (err) *err = why;
        return nullptr;
    };
    const av::Codec *codec = av.find_encoder_by_name(plan.ffname.c_str());
    if (!codec) return fail("FFmpeg has no " + plan.ffname + " encoder");
    av::CodecContext *ctx = av.alloc_context(codec);
    if (!ctx) return fail("no codec context");
    const std::string size = std::to_string(w) + "x" + std::to_string(h);
    const std::string tb = "1/" + std::to_string(fps);
    const char *step = "video_size";
    int r = av.opt_set(ctx, "video_size", size.c_str(), 0);
    if (r >= 0) r = av.opt_set(ctx, step = "pixel_format", "yuv420p", 0);
    if (r >= 0) r = av.opt_set(ctx, step = "time_base", tb.c_str(), 0);
    if (r >= 0) r = av.opt_set_int(ctx, step = "g", static_cast<std::int64_t>(fps) * std::max(1, plan.gop_seconds), 0);
    if (r >= 0) r = av.opt_set_int(ctx, step = "bf", 0, 0);
    if (r >= 0) r = av.opt_set_int(ctx, step = "color_range", 1, 0); /* MPEG: the video range the conversion writes */
    if (r >= 0 && plan.global_header) r = av.opt_set(ctx, step = "flags", "+global_header", 0); /* the extradata the MP4 header needs */
    if (r >= 0 && plan.kbps > 0) r = av.opt_set_int(ctx, step = "b", static_cast<std::int64_t>(plan.kbps) * 1000, 0);
    if (r >= 0 && plan.threads > 0) r = av.opt_set_int(ctx, step = "threads", plan.threads, 0);
    if (r < 0) {
        av.free_codec_context(&ctx);
        return fail(plan.ffname + ": " + step + ": " + av.error_text(r));
    }
    av::Dictionary *opts = nullptr;
    if (!plan.preset.empty()) av.dict_set(&opts, "preset", plan.preset.c_str(), 0);
    if (plan.crf > 0) av.dict_set(&opts, "crf", std::to_string(plan.crf).c_str(), 0);
    /* 0.5.0 (conversion): the other software encoders keep their own logs and thread pools small (x265's pools, SVT-AV1's parallelism) */
    if (plan.ffname == "libx265") {
        std::string xp = "log-level=error";
        if (plan.threads > 0) xp += ":pools=" + std::to_string(plan.threads);
        av.dict_set(&opts, "x265-params", xp.c_str(), 0);
    } else if (plan.ffname == "libsvtav1" && plan.threads > 0) {
        av.dict_set(&opts, "svtav1-params", ("lp=" + std::to_string(plan.threads)).c_str(), 0);
    }
    r = av.open2(ctx, codec, &opts);
    av.dict_free(&opts);
    if (r < 0) {
        av.free_codec_context(&ctx);
        return fail(plan.ffname + ": open: " + av.error_text(r));
    }
    return ctx;
}

} // namespace

/* The SPS and PPS of an Annex B stream (the NAL units before the first slice), each with a 4-byte start code. */
std::vector<std::uint8_t> h264_annexb_headers(const std::uint8_t *d, std::size_t n)
{
    std::vector<std::uint8_t> out;
    std::size_t i = 0;
    auto start_code = [&](std::size_t at, std::size_t &len) {
        if (at + 4 <= n && d[at] == 0 && d[at + 1] == 0 && d[at + 2] == 0 && d[at + 3] == 1) return len = 4, true;
        if (at + 3 <= n && d[at] == 0 && d[at + 1] == 0 && d[at + 2] == 1) return len = 3, true;
        return false;
    };
    std::size_t sc = 0;
    while (i < n && !start_code(i, sc)) ++i;
    while (i < n) {
        if (!start_code(i, sc)) break;
        const std::size_t nal = i + sc;
        if (nal >= n) break;
        std::size_t j = nal + 1;
        std::size_t next_len = 0;
        while (j < n && !start_code(j, next_len)) ++j;
        const int type = d[nal] & 0x1F;
        if (type >= 1 && type <= 5) break; /* the first slice: the headers are done */
        if (type == 7 || type == 8) {
            const std::uint8_t sc4[4] = {0, 0, 0, 1};
            out.insert(out.end(), sc4, sc4 + 4);
            out.insert(out.end(), d + nal, d + j);
        }
        i = j;
    }
    return out;
}

/* An encoder with no extradata of its own (the V4L2 one) puts the SPS and PPS into its first keyframe: a second encoder of
 * the same settings is fed grey frames until a packet comes, and the headers are read from it. They are the MP4 header's
 * avcC (an MP4 cannot be written without it, and the first fragment would be too late). Empty when none came. */
std::vector<std::uint8_t> H264Encoder::probe_headers(const AvLibs &av, const EncoderPlan &plan, int w, int h, int fps, bool gh,
                                                     std::string *open_err)
{
    std::vector<std::uint8_t> headers;
    std::string err;
    EncoderPlan p = plan;
    p.global_header = gh;
    av::CodecContext *ctx = open_context(av, p, w, h, fps, &err);
    if (!ctx) {
        if (open_err) *open_err = err;
        return headers;
    }
    av::Frame *fr = av.frame_alloc();
    av::Packet *pk = av.packet_alloc();
    bool ok = fr && pk;
    if (ok) {
        av.at<int>(fr, av.off.frame_width) = w;
        av.at<int>(fr, av.off.frame_height) = h;
        av.at<int>(fr, av.off.frame_format) = av::kPixYuv420p;
        ok = av.frame_get_buffer(fr, 0) >= 0;
    }
    /* Where the headers are depends on the encoder (seen on a Pi 4B, FFmpeg's h264_v4l2m2m: with the global-header flag its
     * packets carry none, the context gets them lazily, after the first packet, so an MP4 header written before it has an empty
     * avcC): the context's extradata first, read through a scratch AVCodecParameters, then the NAL units before the first slice
     * of a packet (Annex B, 3- or 4-byte start codes), which is where an encoder without the flag puts them. */
    auto from_context = [&]() {
        av::CodecParameters *par = av.parameters_alloc();
        if (!par) return;
        if (av.parameters_from_context(par, ctx) >= 0) {
            const int n = av.at<int>(par, av.off.par_extradata_size);
            const std::uint8_t *d = av.at<std::uint8_t *>(par, av.off.par_extradata);
            if (n > 0 && d) headers.assign(d, d + n);
        }
        av.parameters_free(&par);
    };
    for (int i = 0; ok && i < 40 && headers.empty(); ++i) {
        if (av.frame_make_writable(fr) < 0) break;
        for (int plane = 0; plane < 3; ++plane) {
            std::uint8_t *q = av.at<std::uint8_t *>(fr, av.off.frame_data + 8 * static_cast<std::size_t>(plane));
            const int stride = av.at<int>(fr, av.off.frame_linesize + 4 * plane);
            const int rows = plane == 0 ? h : h / 2;
            for (int y = 0; y < rows; ++y) std::memset(q + static_cast<std::size_t>(y) * static_cast<std::size_t>(stride), plane == 0 ? 90 : 128, static_cast<std::size_t>(stride));
        }
        av.at<std::int64_t>(fr, av.off.frame_pts) = i;
        const int sr = av.send_frame(ctx, fr);
        if (sr < 0 && sr != av::kErrEagain) break;
        for (;;) {
            const int rr = av.receive_packet(ctx, pk);
            if (rr < 0) break;
            const std::uint8_t *d = av.at<std::uint8_t *>(pk, av.off.pkt_data);
            const int n = av.at<int>(pk, av.off.pkt_size);
            if (headers.empty() && n > 0) headers = h264_annexb_headers(d, static_cast<std::size_t>(n));
            av.packet_unref(pk);
            if (headers.empty() && gh) from_context(); /* the context fills its extradata with the first packet */
        }
        if (headers.empty() && gh) from_context();
        if (i >= 8 && headers.empty()) std::this_thread::sleep_for(std::chrono::milliseconds(20)); /* the codec is slow to answer */
    }
    if (pk) av.packet_free(&pk);
    if (fr) av.frame_free(&fr);
    av.free_codec_context(&ctx);
    return headers;
}

bool H264Encoder::open(const AvLibs &av, const EncoderPlan &plan, FrameSrc src, int w, int h, int fps, std::string *err)
{
    av_ = &av;
    src_ = src;
    w_ = w;
    h_ = h;
    fps_ = fps > 0 ? fps : 30;
    name_ = plan.ffname;
    auto fail = [err](const std::string &why) {
        if (err) *err = why;
        return false;
    };
    if (plan.ffname.empty()) return fail("no H.264 encoder planned");
    if (w <= 0 || h <= 0 || (w & 1) || (h & 1)) return fail("the encoder needs an even size");
    bool gh = plan.global_header;
    if (plan.enc == EncKind::Hardware) {
        /* first, and the device closed again: two contexts at once are not asked of it. The MP4 header needs the SPS and PPS
         * (its avcC): with the global-header flag they come from the context, without it from the first packet; an encoder
         * that gives neither is no encoder here (an MP4 without them does not play and nothing would say so) */
        std::string open_err;
        const char *how = "";
        if (gh) {
            headers_ = probe_headers(av, plan, w, h, fps_, true, &open_err);
            how = "from the encoder's extradata";
        }
        if (headers_.empty() && open_err.empty()) {
            headers_ = probe_headers(av, plan, w, h, fps_, false, &open_err);
            if (!headers_.empty()) {
                gh = false; /* the real encoder runs the same way: the headers are in its first keyframe */
                how = "from the first keyframe (no global-header flag)";
            }
        }
        if (headers_.empty()) {
            return fail(open_err.empty() ? plan.ffname + " gave no SPS and PPS (neither in its extradata nor in its first keyframe)" : open_err);
        }
        std::fprintf(stderr, "[vhs] encoder: %s: SPS and PPS %s, %zu bytes\n", plan.ffname.c_str(), how, headers_.size());
    }
    EncoderPlan real = plan;
    real.global_header = gh;
    std::string cerr;
    enc_ = open_context(av, real, w, h, fps_, &cerr);
    if (!enc_) return fail(cerr);
    int r = 0;
    eframe_ = av.frame_alloc();
    pkt_ = av.packet_alloc();
    if (!eframe_ || !pkt_) return fail("no frame or packet");
    av.at<int>(eframe_, av.off.frame_width) = w;
    av.at<int>(eframe_, av.off.frame_height) = h;
    av.at<int>(eframe_, av.off.frame_format) = av::kPixYuv420p;
    r = av.frame_get_buffer(eframe_, 0);
    if (r < 0) return fail("encoder frame: " + av.error_text(r));
    if (src == FrameSrc::Mjpeg) {
        const av::Codec *dc = av.find_decoder(av::kCodecMjpeg);
        if (!dc) return fail("FFmpeg has no MJPEG decoder");
        dec_ = av.alloc_context(dc);
        if (!dec_) return fail("no decoder context");
        av.opt_set_int(dec_, "threads", 1, 0); /* predictable CPU, no delayed frames */
        av.opt_set(dec_, "flags", "+low_delay", 0);
        r = av.open2(dec_, dc, nullptr);
        if (r < 0) return fail("mjpeg decoder: " + av.error_text(r));
        dframe_ = av.frame_alloc();
        dpkt_ = av.packet_alloc();
        if (!dframe_ || !dpkt_) return fail("no decoder frame or packet");
    }
    return true;
}

bool H264Encoder::decode(const std::uint8_t *data, std::size_t n)
{
    const AvLibs &av = *av_;
    av.at<std::uint8_t *>(dpkt_, av.off.pkt_data) = const_cast<std::uint8_t *>(data); /* not refcounted: FFmpeg copies it */
    av.at<int>(dpkt_, av.off.pkt_size) = static_cast<int>(n);
    int r = av.send_packet(dec_, dpkt_);
    av.at<std::uint8_t *>(dpkt_, av.off.pkt_data) = nullptr;
    av.at<int>(dpkt_, av.off.pkt_size) = 0;
    if (r < 0) return false;
    r = av.receive_frame(dec_, dframe_);
    return r >= 0;
}

int H264Encoder::push_i420(const PlanarSrc &s, std::int64_t slot)
{
    if (!enc_ || finished_) return -1;
    const AvLibs &av = *av_;
    int r = av.frame_make_writable(eframe_);
    if (r < 0) return r;
    I420Dst dst;
    dst.y = av.at<std::uint8_t *>(eframe_, av.off.frame_data);
    dst.u = av.at<std::uint8_t *>(eframe_, av.off.frame_data + 8);
    dst.v = av.at<std::uint8_t *>(eframe_, av.off.frame_data + 16);
    dst.ys = av.at<int>(eframe_, av.off.frame_linesize);
    dst.us = av.at<int>(eframe_, av.off.frame_linesize + 4);
    dst.vs = av.at<int>(eframe_, av.off.frame_linesize + 8);
    planar_to_i420(s, w_, h_, dst);
    return submit(slot);
}

int H264Encoder::frame_planes(I420Dst &dst)
{
    if (!enc_ || finished_) return -1;
    const AvLibs &av = *av_;
    const int r = av.frame_make_writable(eframe_);
    if (r < 0) return r;
    dst.y = av.at<std::uint8_t *>(eframe_, av.off.frame_data);
    dst.u = av.at<std::uint8_t *>(eframe_, av.off.frame_data + 8);
    dst.v = av.at<std::uint8_t *>(eframe_, av.off.frame_data + 16);
    dst.ys = av.at<int>(eframe_, av.off.frame_linesize);
    dst.us = av.at<int>(eframe_, av.off.frame_linesize + 4);
    dst.vs = av.at<int>(eframe_, av.off.frame_linesize + 8);
    return 0;
}

int H264Encoder::push(const std::uint8_t *data, std::size_t n, std::int64_t slot)
{
    if (!enc_ || finished_) return -1;
    const AvLibs &av = *av_;
    int r = av.frame_make_writable(eframe_);
    if (r < 0) return r;
    I420Dst dst;
    dst.y = av.at<std::uint8_t *>(eframe_, av.off.frame_data);
    dst.u = av.at<std::uint8_t *>(eframe_, av.off.frame_data + 8);
    dst.v = av.at<std::uint8_t *>(eframe_, av.off.frame_data + 16);
    dst.ys = av.at<int>(eframe_, av.off.frame_linesize);
    dst.us = av.at<int>(eframe_, av.off.frame_linesize + 4);
    dst.vs = av.at<int>(eframe_, av.off.frame_linesize + 8);
    if (src_ == FrameSrc::Yuyv) {
        const std::size_t need = static_cast<std::size_t>(w_) * static_cast<std::size_t>(h_) * 2;
        if (n < need) {
            ++skipped_;
            return 1;
        }
        const int stride = n % static_cast<std::size_t>(h_) == 0 ? static_cast<int>(n / static_cast<std::size_t>(h_)) : w_ * 2;
        yuyv_to_i420(data, stride, w_, h_, dst);
    } else {
        if (!decode(data, n)) {
            ++skipped_;
            return 1;
        }
        const int fw = av.at<int>(dframe_, av.off.frame_width), fh = av.at<int>(dframe_, av.off.frame_height);
        const int fmt = av.at<int>(dframe_, av.off.frame_format);
        PlanarSrc s;
        s.y = av.at<const std::uint8_t *>(dframe_, av.off.frame_data);
        s.u = av.at<const std::uint8_t *>(dframe_, av.off.frame_data + 8);
        s.v = av.at<const std::uint8_t *>(dframe_, av.off.frame_data + 16);
        s.ys = av.at<int>(dframe_, av.off.frame_linesize);
        s.us = av.at<int>(dframe_, av.off.frame_linesize + 4);
        s.vs = av.at<int>(dframe_, av.off.frame_linesize + 8);
        const bool known = fmt == av::kPixYuvj420p || fmt == av::kPixYuvj422p || fmt == av::kPixYuv420p || fmt == av::kPixYuv422p;
        if (fw != w_ || fh != h_ || !known) {
            if (!warned_format_) {
                warned_format_ = true;
                std::fprintf(stderr, "[vhs] encoder: a decoded frame is %dx%d, pixel format %d (wanted %dx%d, 4:2:0 or 4:2:2): skipped\n",
                             fw, fh, fmt, w_, h_);
            }
            ++skipped_;
            return 1;
        }
        s.chroma_422 = fmt == av::kPixYuvj422p || fmt == av::kPixYuv422p;
        s.full_range = fmt == av::kPixYuvj420p || fmt == av::kPixYuvj422p;
        planar_to_i420(s, w_, h_, dst);
    }
    return submit(slot);
}

int H264Encoder::submit(std::int64_t slot)
{
    const AvLibs &av = *av_;
    int r = 0;
    av.at<std::int64_t>(eframe_, av.off.frame_pts) = slot;
    r = av.send_frame(enc_, eframe_);
    if (r == av::kErrEagain) { /* the hardware encoder's buffers are full: take what it has, once more */
        const int d = drain();
        if (d < 0) return d;
        r = av.send_frame(enc_, eframe_);
        if (r == av::kErrEagain) {
            ++skipped_;
            return 1;
        }
    }
    if (r < 0) return r;
    ++frames_in_;
    return drain();
}

int H264Encoder::drain(bool flushing)
{
    const AvLibs &av = *av_;
    int waited = 0;
    for (;;) {
        const int r = av.receive_packet(enc_, pkt_);
        if (r == av::kErrEof) return 0;
        if (r == av::kErrEagain) {
            /* flushing: the hardware encoder answers a while after the end of the stream (x264 says end of file at once) */
            if (!flushing || ++waited > 60) return 0;
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            continue;
        }
        if (r < 0) return r;
        EncodedVideo e;
        const std::uint8_t *d = av.at<std::uint8_t *>(pkt_, av.off.pkt_data);
        const int n = av.at<int>(pkt_, av.off.pkt_size);
        e.data.assign(d, d + n);
        e.pts_ms = rescale(av.at<std::int64_t>(pkt_, av.off.pkt_pts), 1000, fps_);
        const std::int64_t dur = av.at<std::int64_t>(pkt_, av.off.pkt_duration);
        e.dur_ms = std::max<std::int64_t>(1, rescale(dur > 0 ? dur : 1, 1000, fps_));
        e.key = (av.at<int>(pkt_, av.off.pkt_flags) & av::kPktKey) != 0;
        out_.push_back(std::move(e));
        av.packet_unref(pkt_);
    }
}

int H264Encoder::finish()
{
    if (!enc_ || finished_) return 0;
    finished_ = true;
    const int r = av_->send_frame(enc_, nullptr);
    if (r < 0 && r != av::kErrEof) return r;
    return drain(true);
}

bool H264Encoder::pop(EncodedVideo &out)
{
    if (out_.empty()) return false;
    out = std::move(out_.front());
    out_.pop_front();
    return true;
}

} // namespace vhs
