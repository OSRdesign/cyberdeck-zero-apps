/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.5.0 (P3a): the real conversion engine. One scene in, one fragmented MP4 out:
 *
 *   source     libavformat (open_input) and libavcodec's decoder for the video stream (MJPEG, H.264 or anything else FFmpeg decodes
 *              in 4:2:0 or 4:2:2), one thread
 *   picture    the decoded planes to I420 in the video range (record/pixconv.hpp), then the area-average scaler (convert/scale.hpp)
 *              straight into the encoder's own frame: the whole frame, fitted into the target's box, never enlarged
 *   encoder    record/video_encoder.hpp (x264, x265, SVT-AV1 or the Pi 4B's hardware encoder), a time base of 1 / fps, the frame's slot its
 *              time in the source (strictly increasing: a frame in a slot already used is dropped, counted)
 *   sound      the AAC packets copied as they are (an MP4 takes AAC; any other sound fails the job rather than drop it silently)
 *   output     record/mkv_writer.hpp's MkvMuxer: MP4 with +frag_keyframe+empty_moov+default_base_moof, a keyframe every second, so a power
 *              cut leaves every complete fragment playable; the job's file is ".<result>.part.mp4" until the service renames it
 * Each step() reads packets up to and including one video packet, so the worker can stop between two frames. LVGL-free.
 */
#include "engine.hpp"

#include "record/av_libs.hpp"
#include "record/mkv_writer.hpp"
#include "record/pixconv.hpp"
#include "record/video_encoder.hpp"
#include "scale.hpp"
#include "scenes/fileops.hpp"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fcntl.h>
#include <vector>

namespace vhs {
namespace {

class LibavEngine : public ConvertEngine {
public:
    ~LibavEngine() override { release(); }

    bool open(const EngineJob &job, std::string *err) override
    {
        job_ = job;
        av_ = job.av;
        auto fail = [&](const std::string &why, const std::string &detail = std::string()) {
            if (err) *err = why;
            if (!detail.empty()) std::fprintf(stderr, "[vhs] convert: %s: %s\n", why.c_str(), detail.c_str());
            error_ = why;
            release();
            return false;
        };
        if (!av_) return fail("FFmpeg is missing");
        const AvLibs &av = *av_;
        int r = av.open_input(&ic_, job.src_path.c_str(), nullptr, nullptr);
        if (r < 0 || !ic_) {
            ic_ = nullptr;
            return fail("the scene could not be opened", av.error_text(r));
        }
        r = av.find_stream_info(ic_, nullptr);
        if (r < 0) return fail("the scene could not be read", av.error_text(r));
        const unsigned n = av.fmt_nb_streams(ic_);
        for (unsigned i = 0; i < n; ++i) {
            av::Stream *s = av.fmt_stream(ic_, i);
            av::CodecParameters *p = av.stream_par(s);
            const int type = av.at<int>(p, av.off.par_codec_type);
            if (type == av::kMediaVideo && vs_ < 0) {
                vs_ = static_cast<int>(i);
                vtb_ = av.stream_time_base(s);
                const av::Rational fr = av.at<av::Rational>(s, av.off.stream_avg_frame_rate);
                if (fr.num > 0 && fr.den > 0) fps_ = static_cast<int>(std::lround(static_cast<double>(fr.num) / fr.den));
                src_w_ = av.at<int>(p, av.off.par_width);
                src_h_ = av.at<int>(p, av.off.par_height);
            } else if (type == av::kMediaAudio && as_ < 0) {
                as_ = static_cast<int>(i);
                atb_ = av.stream_time_base(s);
            }
        }
        if (vs_ < 0) return fail("the scene has no picture");
        fps_ = std::max(5, std::min(60, fps_ > 0 ? fps_ : 30));
        if (as_ >= 0) {
            av::CodecParameters *ap = av.stream_par(av.fmt_stream(ic_, static_cast<unsigned>(as_)));
            if (av.at<int>(ap, av.off.par_codec_id) != av::kCodecAac) return fail("the sound is not AAC");
        }
        /* the decoder */
        av::CodecParameters *vp = av.stream_par(av.fmt_stream(ic_, static_cast<unsigned>(vs_)));
        const av::Codec *dc = av.find_decoder(av.at<int>(vp, av.off.par_codec_id));
        dec_ = dc ? av.alloc_context(dc) : nullptr;
        if (!dec_ || av.parameters_to_context(dec_, vp) < 0) return fail("FFmpeg cannot decode this video");
        av.opt_set_int(dec_, "threads", 1, 0); /* predictable CPU: the encoder takes the cores */
        r = av.open2(dec_, dc, nullptr);
        if (r < 0) return fail("FFmpeg cannot decode this video", av.error_text(r));
        frame_ = av.frame_alloc();
        pkt_ = av.packet_alloc();
        if (!frame_ || !pkt_) return fail("no memory");
        out_w_ = job.out.w;
        out_h_ = job.out.h;
        if (out_w_ <= 0 || out_h_ <= 0 || (out_w_ & 1) || (out_h_ & 1)) return fail("the picture size is not usable");
        /* the encoder */
        std::string eerr;
        if (!enc_.open(av, job.plan, FrameSrc::I420, out_w_, out_h_, fps_, &eerr)) return fail("the encoder could not start", eerr);
        /* the file */
        VideoFormat vf;
        vf.codec = job.target.codec == ConvCodec::H264 ? VideoCodec::H264 : VideoCodec::Mjpeg;
        vf.w = out_w_;
        vf.h = out_h_;
        vf.fps = fps_;
        MuxExtra extra;
        extra.mp4 = true;
        if (as_ >= 0) extra.audio_copy = av.stream_par(av.fmt_stream(ic_, static_cast<unsigned>(as_)));
        std::string merr;
        if (!mux_.open(av, job.part_path, vf, nullptr, &merr, enc_.context(), &enc_.headers(), &extra)) {
            const bool full = merr.find("space") != std::string::npos || merr.find("No space") != std::string::npos;
            disk_full_ = full;
            return fail(full ? "not enough space" : "the result could not be written", merr);
        }
        total_ = std::max<std::int64_t>(1, job.src_ms * fps_ / 1000);
        opened_ = true;
        return true;
    }

    Step step() override
    {
        if (!opened_ || done_) return done_ ? Step::Done : Step::Failed;
        const AvLibs &av = *av_;
        for (;;) {
            const int r = av.read_frame(ic_, pkt_);
            if (r == av::kErrEof) return flush();
            if (r < 0) return fail("the scene could not be read to its end");
            const int si = av.at<int>(pkt_, av.off.pkt_stream_index);
            if (si == as_) {
                const bool ok = copy_audio();
                av.packet_unref(pkt_);
                if (!ok) return Step::Failed;
                continue;
            }
            if (si != vs_) {
                av.packet_unref(pkt_);
                continue;
            }
            std::int64_t pts = av.at<std::int64_t>(pkt_, av.off.pkt_pts);
            if (pts == av::kNoPts) pts = av.at<std::int64_t>(pkt_, av.off.pkt_dts);
            fed_.push_back(pts);
            const int sr = av.send_packet(dec_, pkt_);
            av.packet_unref(pkt_);
            if (sr < 0 && sr != av::kErrEagain) {
                fed_.pop_back();
                ++bad_;
                if (bad_ > 20 && bad_ > frames_in_) return fail("the picture of the scene does not decode");
                return Step::More; /* one damaged frame: skipped (counted) */
            }
            if (!drain_decoder()) return Step::Failed;
            return Step::More;
        }
    }

    EngineProgress progress() const override
    {
        EngineProgress p;
        p.frames_done = frames_in_;
        p.frames_total = std::max(total_, frames_in_);
        p.out_bytes = mux_.bytes();
        return p;
    }
    std::string error() const override { return error_; }
    bool disk_full() const override { return disk_full_; }

    bool finish(std::string *err) override
    {
        std::string merr;
        const int r = mux_.close(&merr);
        sync_part();
        release_input();
        if (r < 0 || !merr.empty()) {
            if (err) *err = "the result could not be closed";
            std::fprintf(stderr, "[vhs] convert: close: %s\n", merr.c_str());
            return false;
        }
        return true;
    }

    void abort() override
    {
        mux_.close(nullptr);
        release();
        if (job_.ops && !job_.part_path.empty()) job_.ops->unlink(job_.part_path);
    }

private:
    Step fail(const std::string &why)
    {
        error_ = why;
        return Step::Failed;
    }

    void release_input()
    {
        if (!av_) return;
        if (frame_) av_->frame_free(&frame_);
        if (pkt_) av_->packet_free(&pkt_);
        if (dec_) av_->free_codec_context(&dec_);
        if (ic_) av_->close_input(&ic_);
    }
    void release()
    {
        release_input();
        opened_ = false;
    }

    void sync_part()
    {
        if (!job_.ops) return;
        const int fd = job_.ops->open(job_.part_path, O_RDONLY, 0);
        if (fd >= 0) {
            job_.ops->fsync(fd);
            job_.ops->close(fd);
        }
    }

    std::int64_t to_ms(std::int64_t v, av::Rational tb) const
    {
        return rescale(v, static_cast<std::int64_t>(1000) * tb.num, tb.den);
    }

    bool copy_audio()
    {
        const AvLibs &av = *av_;
        std::int64_t pts = av.at<std::int64_t>(pkt_, av.off.pkt_pts);
        if (pts == av::kNoPts) pts = av.at<std::int64_t>(pkt_, av.off.pkt_dts);
        if (pts == av::kNoPts) return true;
        const std::uint8_t *d = av.at<std::uint8_t *>(pkt_, av.off.pkt_data);
        const int n = av.at<int>(pkt_, av.off.pkt_size);
        if (!d || n <= 0) return true;
        const std::int64_t dur = std::max<std::int64_t>(1, to_ms(av.at<std::int64_t>(pkt_, av.off.pkt_duration), atb_));
        const int r = mux_.write_audio(d, static_cast<std::size_t>(n), to_ms(pts, atb_), dur);
        if (r < 0) {
            note_write_error(r);
            return false;
        }
        return true;
    }

    void note_write_error(int r)
    {
        if (r == -ENOSPC) {
            disk_full_ = true;
            error_ = "not enough space";
        } else {
            error_ = "the result could not be written";
        }
        std::fprintf(stderr, "[vhs] convert: write: %s\n", av_->error_text(r).c_str());
    }

    bool drain_decoder()
    {
        const AvLibs &av = *av_;
        for (;;) {
            const int r = av.receive_frame(dec_, frame_);
            if (r == av::kErrEagain || r == av::kErrEof) return true;
            if (r < 0) {
                ++bad_;
                return true;
            }
            std::int64_t pts = av.at<std::int64_t>(frame_, av.off.frame_pts);
            if (pts == av::kNoPts && !fed_.empty()) pts = fed_.front();
            if (!fed_.empty()) fed_.pop_front();
            if (!encode_frame(pts)) return false;
        }
    }

    bool encode_frame(std::int64_t pts)
    {
        const AvLibs &av = *av_;
        const int fmt = av.at<int>(frame_, av.off.frame_format);
        const int fw = av.at<int>(frame_, av.off.frame_width) & ~1, fh = av.at<int>(frame_, av.off.frame_height) & ~1;
        const bool known = fmt == av::kPixYuvj420p || fmt == av::kPixYuvj422p || fmt == av::kPixYuv420p || fmt == av::kPixYuv422p;
        if (!known || fw <= 0 || fh <= 0) {
            error_ = "this video's picture format is not supported";
            std::fprintf(stderr, "[vhs] convert: picture format %d, %dx%d\n", fmt, fw, fh);
            return false;
        }
        std::int64_t slot = last_slot_ + 1;
        if (pts != av::kNoPts) {
            const std::int64_t ms = to_ms(pts, vtb_);
            slot = static_cast<std::int64_t>(std::llround(static_cast<double>(ms) * fps_ / 1000.0));
        }
        if (!first_ && slot <= last_slot_) {
            ++dropped_; /* two frames in one slot: the later one is dropped */
            return true;
        }
        I420Dst dst;
        if (enc_.frame_planes(dst) < 0) {
            error_ = "the encoder stopped";
            return false;
        }
        PlanarSrc s;
        s.y = av.at<const std::uint8_t *>(frame_, av.off.frame_data);
        s.u = av.at<const std::uint8_t *>(frame_, av.off.frame_data + 8);
        s.v = av.at<const std::uint8_t *>(frame_, av.off.frame_data + 16);
        s.ys = av.at<int>(frame_, av.off.frame_linesize);
        s.us = av.at<int>(frame_, av.off.frame_linesize + 4);
        s.vs = av.at<int>(frame_, av.off.frame_linesize + 8);
        s.chroma_422 = fmt == av::kPixYuvj422p || fmt == av::kPixYuv422p;
        s.full_range = fmt == av::kPixYuvj420p || fmt == av::kPixYuvj422p;
        const bool plain420 = fmt == av::kPixYuv420p;
        const bool same = fw == out_w_ && fh == out_h_;
        if (same) {
            if (plain420) copy_planes(s, fw, fh, dst);
            else planar_to_i420(s, fw, fh, dst);
        } else {
            PlanarSrc t = s;
            if (!plain420) { /* range and chroma first, at the source size */
                scratch_.resize(static_cast<std::size_t>(fw) * fh * 3 / 2);
                I420Dst sd;
                sd.y = scratch_.data();
                sd.u = sd.y + static_cast<std::size_t>(fw) * fh;
                sd.v = sd.u + static_cast<std::size_t>(fw / 2) * (fh / 2);
                sd.ys = fw;
                sd.us = sd.vs = fw / 2;
                planar_to_i420(s, fw, fh, sd);
                t.y = sd.y;
                t.u = sd.u;
                t.v = sd.v;
                t.ys = sd.ys;
                t.us = sd.us;
                t.vs = sd.vs;
            }
            scaler_.set(fw, fh, out_w_, out_h_);
            scaler_.scale(t, dst);
        }
        const int r = enc_.submit(slot);
        if (r < 0) {
            error_ = "the encoder stopped";
            std::fprintf(stderr, "[vhs] convert: encoder submit: %d\n", r);
            return false;
        }
        first_ = false;
        last_slot_ = slot;
        ++frames_in_;
        return pump_packets();
    }

    static void copy_planes(const PlanarSrc &s, int w, int h, const I420Dst &d)
    {
        for (int y = 0; y < h; ++y) std::memcpy(d.y + static_cast<std::size_t>(y) * d.ys, s.y + static_cast<std::size_t>(y) * s.ys, static_cast<std::size_t>(w));
        for (int y = 0; y < h / 2; ++y) {
            std::memcpy(d.u + static_cast<std::size_t>(y) * d.us, s.u + static_cast<std::size_t>(y) * s.us, static_cast<std::size_t>(w / 2));
            std::memcpy(d.v + static_cast<std::size_t>(y) * d.vs, s.v + static_cast<std::size_t>(y) * s.vs, static_cast<std::size_t>(w / 2));
        }
    }

    bool pump_packets()
    {
        EncodedVideo e;
        while (enc_.pop(e)) {
            const int r = mux_.write_video(e.data.data(), e.data.size(), e.pts_ms, e.dur_ms, e.key);
            if (r < 0) {
                note_write_error(r);
                return false;
            }
        }
        return true;
    }

    Step flush()
    {
        const AvLibs &av = *av_;
        av.send_packet(dec_, nullptr);
        if (!drain_decoder()) return Step::Failed;
        const int r = enc_.finish();
        if (r < 0) {
            error_ = "the encoder stopped";
            return Step::Failed;
        }
        if (!pump_packets()) return Step::Failed;
        if (frames_in_ == 0) {
            error_ = "the scene has no picture that decodes";
            return Step::Failed;
        }
        done_ = true;
        return Step::Done;
    }

    EngineJob job_;
    const AvLibs *av_ = nullptr;
    av::FormatContext *ic_ = nullptr;
    av::CodecContext *dec_ = nullptr;
    av::Frame *frame_ = nullptr;
    av::Packet *pkt_ = nullptr;
    H264Encoder enc_;
    MkvMuxer mux_;
    I420Scaler scaler_;
    std::vector<std::uint8_t> scratch_;
    std::deque<std::int64_t> fed_;
    av::Rational vtb_{1, 1000}, atb_{1, 1000};
    int vs_ = -1, as_ = -1, fps_ = 30, src_w_ = 0, src_h_ = 0, out_w_ = 0, out_h_ = 0;
    std::int64_t frames_in_ = 0, total_ = 1, last_slot_ = -1, dropped_ = 0, bad_ = 0;
    bool first_ = true, opened_ = false, done_ = false, disk_full_ = false;
    std::string error_;
};

class LibavFactory : public EngineFactory {
public:
    std::unique_ptr<ConvertEngine> make() override { return std::make_unique<LibavEngine>(); }
};

} // namespace

std::unique_ptr<EngineFactory> make_libav_factory()
{
    return std::make_unique<LibavFactory>();
}

} // namespace vhs
