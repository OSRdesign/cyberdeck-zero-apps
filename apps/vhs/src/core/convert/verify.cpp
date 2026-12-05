/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.5.0 (P3a): the check that comes before "Replace original" deletes a scene (plan 5.3, ruling 4): the result's duration is within
 * 0.5 s of the original's, its first frame decodes and its last frame decodes (a seek to the last two seconds, then every picture to
 * the end: the last one must lie within half a second of the scene's end). The original is never deleted on a result that fails this. LVGL-free.
 */
#include "engine.hpp"

#include "record/av_libs.hpp"
#include "record/mkv_writer.hpp"
#include "scenes/index.hpp"

#include <algorithm>
#include <cstdlib>

namespace vhs {
namespace {

struct Reader {
    const AvLibs &av;
    av::FormatContext *ic = nullptr;
    av::CodecContext *dec = nullptr;
    av::Frame *frame = nullptr;
    av::Packet *pkt = nullptr;
    int vs = -1;
    av::Rational tb{1, 1000};
    std::int64_t duration_ms = -1;

    explicit Reader(const AvLibs &a) : av(a) {}
    ~Reader()
    {
        if (frame) av.frame_free(&frame);
        if (pkt) av.packet_free(&pkt);
        if (dec) av.free_codec_context(&dec);
        if (ic) av.close_input(&ic);
    }

    bool open(const std::string &path, std::string *why)
    {
        if (av.open_input(&ic, path.c_str(), nullptr, nullptr) < 0 || !ic) {
            ic = nullptr;
            if (why) *why = "the file does not open";
            return false;
        }
        if (av.find_stream_info(ic, nullptr) < 0) {
            if (why) *why = "the file does not read";
            return false;
        }
        const std::int64_t d = av.at<std::int64_t>(ic, av.off.fmt_duration);
        if (d != av::kNoPts && d > 0) duration_ms = d / 1000;
        for (unsigned i = 0; i < av.fmt_nb_streams(ic) && vs < 0; ++i) {
            av::Stream *s = av.fmt_stream(ic, i);
            av::CodecParameters *p = av.stream_par(s);
            if (av.at<int>(p, av.off.par_codec_type) != av::kMediaVideo) continue;
            vs = static_cast<int>(i);
            tb = av.stream_time_base(s);
            const av::Codec *c = av.find_decoder(av.at<int>(p, av.off.par_codec_id));
            dec = c ? av.alloc_context(c) : nullptr;
            if (!dec || av.parameters_to_context(dec, p) < 0 || av.open2(dec, c, nullptr) < 0) {
                if (why) *why = "the picture does not decode";
                return false;
            }
        }
        if (vs < 0) {
            if (why) *why = "the file has no picture";
            return false;
        }
        frame = av.frame_alloc();
        pkt = av.packet_alloc();
        return frame && pkt;
    }

    /* Decodes from the current position to the end (or until `limit` pictures): the number of pictures and the last one's end (ms). */
    int decode(int limit, std::int64_t &last_end_ms)
    {
        int n = 0;
        last_end_ms = -1;
        for (;;) {
            if (av.read_frame(ic, pkt) < 0) break;
            const bool mine = av.at<int>(pkt, av.off.pkt_stream_index) == vs;
            if (mine && av.send_packet(dec, pkt) >= 0) {
                while (av.receive_frame(dec, frame) >= 0) {
                    ++n;
                    const std::int64_t pts = av.at<std::int64_t>(frame, av.off.frame_pts);
                    if (pts != av::kNoPts) last_end_ms = rescale(pts, static_cast<std::int64_t>(1000) * tb.num, tb.den);
                }
            }
            av.packet_unref(pkt);
            if (limit > 0 && n >= limit) return n;
        }
        av.send_packet(dec, nullptr);
        while (av.receive_frame(dec, frame) >= 0) {
            ++n;
            const std::int64_t pts = av.at<std::int64_t>(frame, av.off.frame_pts);
            if (pts != av::kNoPts) last_end_ms = rescale(pts, static_cast<std::int64_t>(1000) * tb.num, tb.den);
        }
        return n;
    }
};

} // namespace

VerifyResult verify_result(const AvLibs &av, const std::string &src_path, const std::string &out_path)
{
    VerifyResult v;
    const SceneMeta sm = probe_movie(av, src_path);
    const SceneMeta om = probe_movie(av, out_path);
    v.src_ms = sm.duration_ms;
    v.out_ms = om.duration_ms;
    if (!sm.ok || !om.ok || sm.duration_ms < 0 || om.duration_ms < 0) {
        v.why = "the duration of the result cannot be read";
        return v;
    }
    if (std::llabs(sm.duration_ms - om.duration_ms) > 500) {
        const std::int64_t d = om.duration_ms - sm.duration_ms;
        v.why = std::string("the result is ") + std::to_string(std::llabs(d) / 1000) + " s " + (d < 0 ? "shorter" : "longer") + " than the scene";
        return v;
    }
    /* the first frame */
    {
        Reader r(av);
        std::string why;
        if (!r.open(out_path, &why)) {
            v.why = why;
            return v;
        }
        std::int64_t end = 0;
        if (r.decode(1, end) < 1) {
            v.why = "the first frame does not decode";
            return v;
        }
    }
    /* the last frame: a seek to two seconds before the end, then every picture to it */
    {
        Reader r(av);
        std::string why;
        if (!r.open(out_path, &why)) {
            v.why = why;
            return v;
        }
        const std::int64_t at_ms = std::max<std::int64_t>(0, om.duration_ms - 2000);
        const std::int64_t ts = rescale(at_ms, r.tb.den, static_cast<std::int64_t>(1000) * r.tb.num);
        if (at_ms > 0 && av.seek_frame(r.ic, r.vs, ts, av::kSeekBackward) < 0) {
            v.why = "the end of the result cannot be reached";
            return v;
        }
        std::int64_t last = -1;
        const int n = r.decode(0, last);
        if (n < 1) {
            v.why = "the last frame does not decode";
            return v;
        }
        /* the last picture must lie at the end of the scene, whatever the result's header claims (a cut file can keep a long duration) */
        const std::int64_t end = std::min(om.duration_ms, sm.duration_ms);
        if (last < 0 || last < end - 500) {
            v.why = "the last frame is not at the end of the result";
            return v;
        }
    }
    v.ok = true;
    return v;
}

} // namespace vhs
