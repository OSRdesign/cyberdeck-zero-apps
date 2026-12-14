/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.8.0: the join engine of Merge (see join.hpp).
 */
#include "join.hpp"

#include "edit/texts.hpp"
#include "record/av_libs.hpp"
#include "record/disk_guard.hpp"
#include "record/mkv_writer.hpp"
#include "scenes/fileops.hpp"
#include "scenes/index.hpp"

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <fcntl.h>
#include <memory>
#include <utility>

namespace vhs {
namespace {

constexpr std::int64_t kNone = INT64_MIN / 4;
constexpr std::int64_t kDrainMs = 2500;   /* a part before a split stays open this long for the sound read late (an fMP4 fragment) */
constexpr std::int64_t kFpsScanMs = 2000; /* the nominal fps from the first 2 s (report 065 2.2) */
constexpr std::int64_t kTailMs = 3000;    /* the pre-check reads a scene's last 3 s */
constexpr int kAacFrame = 1024;           /* AAC-LC: samples a packet */
constexpr int kProgressMs = 200;
constexpr int kFreeEveryMs = 1000;

std::string dir_of(const std::string &p)
{
    const std::size_t s = p.find_last_of('/');
    if (s == std::string::npos) return ".";
    return s == 0 ? std::string("/") : p.substr(0, s);
}

std::string lower_ext(const std::string &p)
{
    const std::size_t slash = p.find_last_of('/');
    const std::size_t dot = p.find_last_of('.');
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) return "";
    std::string e = p.substr(dot + 1);
    for (char &c : e) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    return e;
}

std::int64_t to_ms(std::int64_t t, av::Rational tb)
{
    return rescale(t, static_cast<std::int64_t>(tb.num) * 1000, tb.den);
}

double to_ms_d(std::int64_t t, av::Rational tb)
{
    return static_cast<double>(t) * tb.num * 1000.0 / tb.den;
}

std::int64_t to_ticks(std::int64_t ms, av::Rational tb)
{
    return rescale(ms, tb.den, static_cast<std::int64_t>(tb.num) * 1000);
}

std::int64_t convert_ts(std::int64_t t, av::Rational a, av::Rational b)
{
    return rescale(t, static_cast<std::int64_t>(a.num) * b.den, static_cast<std::int64_t>(a.den) * b.num);
}

bool keyframe_kind(SourceKind k)
{
    return k == SourceKind::H264Mp4 || k == SourceKind::ConvertedMp4;
}

/* The sampling rate and channels of an AAC AudioSpecificConfig (ISO 14496-3 1.6.2.1); false when it does not parse or names a
 * program config element (channels 0). */
bool asc_rate_channels(const std::vector<std::uint8_t> &d, int &rate, int &channels)
{
    static const int kRates[] = {96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050, 16000, 12000, 11025, 8000, 7350};
    std::uint64_t bits = 0;
    int have = 0;
    std::size_t i = 0;
    auto get = [&](int k) -> long {
        while (have < k) {
            if (i >= d.size()) return -1;
            bits = (bits << 8) | d[i++];
            have += 8;
        }
        const long v = static_cast<long>((bits >> (have - k)) & ((1ull << k) - 1));
        have -= k;
        return v;
    };
    long aot = get(5);
    if (aot == 31) aot = 32 + get(6);
    const long sfi = get(4);
    if (aot <= 0 || sfi < 0) return false;
    long r = 0;
    if (sfi == 15) r = get(24);
    else if (sfi < 13) r = kRates[sfi];
    const long ch = get(4);
    if (r <= 0 || ch <= 0) return false;
    rate = static_cast<int>(r);
    channels = static_cast<int>(ch);
    return true;
}

std::vector<std::uint8_t> extradata_of(const AvLibs &av, const av::CodecParameters *par)
{
    auto *p = const_cast<av::CodecParameters *>(par);
    const std::uint8_t *d = av.at<std::uint8_t *>(p, av.off.par_extradata);
    const int n = av.at<int>(p, av.off.par_extradata_size);
    if (!d || n <= 0) return {};
    return std::vector<std::uint8_t>(d, d + n);
}

/* the current packet of an Input */
struct Pkt {
    int si = -1;
    std::int64_t pts = av::kNoPts, dts = av::kNoPts, dur = 0;
    bool key = false;
    const std::uint8_t *data = nullptr;
    std::size_t size = 0;
};

/* A demuxer on one file: its first video and sound streams. One packet at a time (read() drops the previous one). The cut
 * engine has its own (cut.cpp); the two are kept apart so the finished cut engine stays untouched. */
class Input {
public:
    explicit Input(const AvLibs &a) : av(a) {}
    ~Input()
    {
        if (pkt) av.packet_free(&pkt);
        if (ic) av.close_input(&ic);
    }
    Input(const Input &) = delete;
    Input &operator=(const Input &) = delete;

    bool open(const std::string &path, std::string &why)
    {
        if (av.open_input(&ic, path.c_str(), nullptr, nullptr) < 0 || !ic) {
            ic = nullptr;
            why = "open " + path;
            return false;
        }
        if (av.find_stream_info(ic, nullptr) < 0) {
            why = "stream info of " + path;
            return false;
        }
        const unsigned n = av.fmt_nb_streams(ic);
        for (unsigned i = 0; i < n; ++i) {
            av::Stream *s = av.fmt_stream(ic, i);
            av::CodecParameters *p = av.stream_par(s);
            const int type = av.at<int>(p, av.off.par_codec_type);
            if (type == av::kMediaVideo) {
                if (++videos == 1) {
                    vs = static_cast<int>(i);
                    vtb = av.stream_time_base(s);
                    vpar = p;
                }
            } else if (type == av::kMediaAudio) {
                if (++audios == 1) {
                    as = static_cast<int>(i);
                    atb = av.stream_time_base(s);
                    apar = p;
                }
            }
        }
        pkt = av.packet_alloc();
        if (!pkt) {
            why = "no packet";
            return false;
        }
        if (vs < 0) {
            why = "no video stream";
            return false;
        }
        return true;
    }

    /* 0, kErrEof at the end, or another negative error */
    int read(Pkt &p)
    {
        if (held) {
            av.packet_unref(pkt);
            held = false;
        }
        const int r = av.read_frame(ic, pkt);
        if (r < 0) return r;
        held = true;
        p.si = av.at<int>(pkt, av.off.pkt_stream_index);
        p.pts = av.at<std::int64_t>(pkt, av.off.pkt_pts);
        p.dts = av.at<std::int64_t>(pkt, av.off.pkt_dts);
        if (p.pts == av::kNoPts) p.pts = p.dts;
        p.dur = std::max<std::int64_t>(0, av.at<std::int64_t>(pkt, av.off.pkt_duration));
        p.key = (av.at<int>(pkt, av.off.pkt_flags) & av::kPktKey) != 0;
        p.data = av.at<std::uint8_t *>(pkt, av.off.pkt_data);
        p.size = static_cast<std::size_t>(std::max(0, av.at<int>(pkt, av.off.pkt_size)));
        return 0;
    }

    /* the video's packet at or before ms (the cluster or key frame) comes next */
    bool seek_ms(std::int64_t ms)
    {
        if (held) {
            av.packet_unref(pkt);
            held = false;
        }
        return av.seek_frame(ic, vs, to_ticks(std::max<std::int64_t>(0, ms), vtb), av::kSeekBackward) >= 0;
    }

    int video_codec() const { return vpar ? av.at<int>(vpar, av.off.par_codec_id) : -1; }
    int audio_codec() const { return apar ? av.at<int>(apar, av.off.par_codec_id) : -1; }
    std::int64_t duration_ms() const
    {
        const std::int64_t us = av.at<std::int64_t>(ic, av.off.fmt_duration);
        return us == av::kNoPts || us <= 0 ? -1 : us / 1000;
    }

    const AvLibs &av;
    av::FormatContext *ic = nullptr;
    av::Packet *pkt = nullptr;
    bool held = false;
    int vs = -1, as = -1, videos = 0, audios = 0;
    av::Rational vtb{1, 1000}, atb{1, 1000};
    av::CodecParameters *vpar = nullptr, *apar = nullptr;
};

/* FFmpeg's decoder for the read-back of codecs other than MJPEG: counts the pictures that come out. */
class Decoder {
public:
    explicit Decoder(const AvLibs &a) : av(a) {}
    ~Decoder()
    {
        if (frame) av.frame_free(&frame);
        if (ctx) av.free_codec_context(&ctx);
    }
    Decoder(const Decoder &) = delete;
    Decoder &operator=(const Decoder &) = delete;

    bool open(const av::CodecParameters *par)
    {
        const av::Codec *c = av.find_decoder(av.at<int>(const_cast<av::CodecParameters *>(par), av.off.par_codec_id));
        ctx = c ? av.alloc_context(c) : nullptr;
        if (!ctx || av.parameters_to_context(ctx, par) < 0 || av.open2(ctx, c, nullptr) < 0) return false;
        frame = av.frame_alloc();
        return frame != nullptr;
    }
    void send(av::Packet *pkt)
    {
        if (av.send_packet(ctx, pkt) < 0) ++errors;
        while (av.receive_frame(ctx, frame) >= 0) ++pictures;
    }

    const AvLibs &av;
    av::CodecContext *ctx = nullptr;
    av::Frame *frame = nullptr;
    int pictures = 0, errors = 0;
};

/* What the pre-check read from one source. Times in the file's own time bases. */
struct Probe {
    int videos = 0, audios = 0, vcodec = -1, acodec = -1, w = 0, h = 0;
    av::Rational vtb{1, 1000}, atb{1, 1000};
    std::vector<std::uint8_t> vextra, aextra;
    std::int64_t first_v = kNone;   /* the first video packet's pts */
    std::int64_t video_end = kNone; /* the last video packet's pts + its duration */
    int fps = 0;
    SoundFacts sound;
};

/* Opens `path` and reads its streams, the first 2 s (the nominal fps) and, with `ends`, its last 3 s (the video's end): a
 * scene that does not open or does not read at either end fails here, before anything is written. */
bool probe_file(const AvLibs &av, const std::string &path, bool ends, Probe &pr, std::string &why)
{
    Input in(av);
    if (!in.open(path, why)) return false;
    pr.videos = in.videos;
    pr.audios = in.audios;
    pr.vcodec = in.video_codec();
    pr.acodec = in.audio_codec();
    pr.w = av.at<int>(in.vpar, av.off.par_width);
    pr.h = av.at<int>(in.vpar, av.off.par_height);
    pr.vtb = in.vtb;
    pr.atb = in.atb;
    pr.vextra = extradata_of(av, in.vpar);
    if (in.apar) pr.aextra = extradata_of(av, in.apar);
    if (in.as >= 0) {
        pr.sound.codec = pr.acodec == av::kCodecAac ? "AAC" : "other";
        int rate = 0, ch = 0;
        if (pr.acodec == av::kCodecAac && asc_rate_channels(pr.aextra, rate, ch)) {
            pr.sound.rate = rate;
            pr.sound.channels = ch;
        }
    }
    std::vector<std::int64_t> v_ms;
    std::int64_t first_dur = 0;
    bool eof = false;
    auto see_video = [&](const Pkt &p) {
        if (pr.first_v == kNone) {
            pr.first_v = p.pts;
            first_dur = p.dur;
        }
        const std::int64_t d = p.dur > 0 ? p.dur : 0;
        pr.video_end = std::max(pr.video_end, p.pts + d);
    };
    Pkt p;
    for (int n = 0;; ++n) {
        const int r = in.read(p);
        if (r == av::kErrEof) {
            eof = true;
            break;
        }
        if (r < 0) {
            why = "reads with an error near its start: " + av.error_text(r);
            return false;
        }
        if (p.si != in.vs || p.pts == av::kNoPts) {
            if (n > 20000) break;
            continue;
        }
        see_video(p);
        v_ms.push_back(to_ms(p.pts, in.vtb));
        if (to_ms(p.pts - pr.first_v, in.vtb) > kFpsScanMs) break;
    }
    if (pr.first_v == kNone) {
        why = "no video frame";
        return false;
    }
    std::sort(v_ms.begin(), v_ms.end());
    std::vector<std::int64_t> iv;
    for (std::size_t i = 1; i < v_ms.size(); ++i) iv.push_back(v_ms[i] - v_ms[i - 1]);
    if (iv.empty() && first_dur > 0) iv.push_back(to_ms(first_dur, in.vtb)); /* one frame: its own duration */
    if (iv.empty()) { /* else the stream's average rate, when the container gives one */
        const av::Rational fr = av.at<av::Rational>(av.fmt_stream(in.ic, static_cast<unsigned>(in.vs)), av.off.stream_avg_frame_rate);
        if (fr.num > 0 && fr.den > 0) iv.push_back(rescale(1000, fr.den, fr.num));
    }
    pr.fps = nominal_fps(iv);
    if (ends && !eof) {
        const std::int64_t d = in.duration_ms();
        if (d > kTailMs && !in.seek_ms(to_ms(pr.first_v, in.vtb) + d - kTailMs)) {
            why = "its end cannot be reached";
            return false;
        }
        for (;;) {
            const int r = in.read(p);
            if (r == av::kErrEof) break;
            if (r < 0) {
                why = "reads with an error near its end: " + av.error_text(r);
                return false;
            }
            if (p.si == in.vs && p.pts != av::kNoPts) see_video(p);
        }
    }
    return true;
}

/* The facts read from the file, over the row's: the kind's marks (a time-lapse, a converted copy) and the list's (damaged,
 * in the queue, locked) stay the row's. A one-frame scene has no interval: its own duration, else the row's fps. */
SourceFacts real_facts(const AvLibs &av, const SourceFacts &row, const std::string &path, const Probe &pr)
{
    SourceFacts f = row;
    f.codec = codec_label(pr.vcodec, av.lavf_major);
    f.ext = lower_ext(path);
    f.w = pr.w;
    f.h = pr.h;
    if (pr.fps > 0) f.fps = pr.fps;
    f.sound = pr.sound;
    f.extradata_hash = extradata_hash(pr.vextra.data(), pr.vextra.size());
    f.joinable_known = true;
    f.kind = classify_source(f.codec, f.ext, row.kind == SourceKind::ConvertedMp4,
                             row.kind == SourceKind::TimelapseMkv ? std::max(1, row.tl_frames) : 0);
    return f;
}

/* One part of the result being written. Times in the output's time bases (the first scene's), absolute on the merge's
 * timeline; base_v / base_a: the part's own zero. */
struct Part {
    int idx = 1;
    std::string name, temp;
    MkvMuxer mux;
    bool created = false, done = false;
    std::int64_t base_v = 0, base_a = 0;
    std::int64_t split_v = kNone, split_a = kNone; /* superseded at a split: its sound ends there; closed after the drain */
    int frames = 0, audio = 0, silent = 0;
    std::int64_t last_rel_v = 0, last_dur_v = 0; /* the last frame, from base_v */
    bool sound = false;
    std::int64_t head_rel_a = 0, end_rel_a = 0; /* the sound's first start and last end, from base_a */
    std::int64_t last_a = kNone;                /* the last sound packet's pts */
    std::int64_t a_end = kNone;                 /* the end of the sound written (pts + duration) */
    std::int64_t origin_a = 0, samples = 0;     /* the back-to-back clock: the first sound packet's pts and the samples since */
    std::uint64_t packet_bytes = 0;             /* the split rule's count */
    std::uint64_t bytes = 0;                    /* the file's size */
};

struct Failure {
    JoinError error = JoinError::None;
    std::string text, detail;
    JoinReason reason = JoinReason::None;
    int scene = 0;
    bool failed() const { return error != JoinError::None; }
};

Failure failure(JoinError e, std::string text, std::string detail, int scene = 0, JoinReason reason = JoinReason::None)
{
    Failure f;
    f.error = e;
    f.text = std::move(text);
    f.detail = std::move(detail);
    f.scene = scene;
    f.reason = reason;
    return f;
}

Failure write_failure(int r, const AvLibs &av, const std::string &what)
{
    if (r == -ENOSPC || r == -EDQUOT) return failure(JoinError::DiskFull, kCutDiskFull, what + ": " + av.error_text(r));
    return failure(JoinError::WriteFailed, kCutWriteFailed, what + ": " + av.error_text(r));
}

/* The read-back of a finished part (report 065 2.5 "After"; the cut engine's check): ms from its first frame. */
struct PartPlan {
    std::int64_t last_rel_ms = 0, last_dur_ms = 0;
    bool sound = false;
    std::int64_t head_rel_ms = 0, sound_end_rel_ms = 0;
};

bool check_part(const AvLibs &av, const std::string &path, const PartPlan &o, int codec_id, int w, int h, std::string &why)
{
    const SceneMeta m = probe_movie(av, path);
    if (!m.ok) {
        why = "the result does not open";
        return false;
    }
    if (m.w != w || m.h != h || m.codec != codec_label(codec_id, av.lavf_major)) {
        why = "the result is " + m.codec + " " + std::to_string(m.w) + "x" + std::to_string(m.h);
        return false;
    }
    const std::int64_t video_end = o.last_rel_ms + o.last_dur_ms;
    const std::int64_t span = std::max(video_end, o.sound ? o.sound_end_rel_ms : video_end) - std::min<std::int64_t>(0, o.sound ? o.head_rel_ms : 0);
    if (m.duration_ms >= 0 && std::llabs(m.duration_ms - span) > 250) {
        why = "the result is " + std::to_string(m.duration_ms) + " ms long, " + std::to_string(span) + " ms planned";
        return false;
    }
    const bool mjpeg = codec_id == av::kCodecMjpeg;
    auto picture_ok = [&](const Pkt &p) {
        int jw = 0, jh = 0;
        return jpeg_size(p.data, p.size, jw, jh);
    };
    std::int64_t first_v = 0, first_a = 0;
    {
        Input in(av);
        if (!in.open(path, why)) return false;
        Decoder dec(av);
        if (!mjpeg && !dec.open(in.vpar)) {
            why = "the result's picture has no decoder";
            return false;
        }
        bool have_v = false, have_a = !o.sound || in.as < 0;
        Pkt p;
        for (int n = 0; n < 20000 && !(have_v && have_a); ++n) {
            if (in.read(p) < 0) break;
            if (p.pts == av::kNoPts) continue;
            if (p.si == in.vs && !have_v) {
                have_v = true;
                first_v = to_ms(p.pts, in.vtb);
                if (!p.key) {
                    why = "the result's first frame is not a key frame";
                    return false;
                }
                bool decodes = false;
                if (mjpeg) {
                    decodes = picture_ok(p);
                } else {
                    dec.send(in.pkt);
                    dec.send(nullptr);
                    decodes = dec.pictures >= 1;
                }
                if (!decodes) {
                    why = "the result's first frame does not decode";
                    return false;
                }
            } else if (p.si == in.as && !have_a) {
                have_a = true;
                first_a = to_ms(p.pts, in.atb);
            }
        }
        if (!have_v) {
            why = "the result has no frame";
            return false;
        }
        if (o.sound && in.as < 0) {
            why = "the result has no sound";
            return false;
        }
        if (o.sound && std::llabs((first_a - first_v) - o.head_rel_ms) > 70) {
            why = "the result's sound starts at " + std::to_string(first_a - first_v) + " ms, " + std::to_string(o.head_rel_ms) + " ms planned";
            return false;
        }
    }
    {
        Input in(av);
        if (!in.open(path, why)) return false;
        Pkt p;
        if (o.last_rel_ms > 4000) {
            if (!in.seek_ms(first_v + o.last_rel_ms / 2)) {
                why = "the result's middle cannot be reached";
                return false;
            }
            bool got = false;
            for (int n = 0; n < 2000 && !got; ++n) {
                if (in.read(p) < 0) break;
                got = p.si == in.vs;
            }
            if (!got) {
                why = "the result's middle cannot be read";
                return false;
            }
        }
        Decoder dec(av);
        if (!mjpeg && !dec.open(in.vpar)) {
            why = "the result's picture has no decoder";
            return false;
        }
        const std::int64_t at = first_v + o.last_rel_ms - 2000;
        if (!in.seek_ms(at > first_v ? at : first_v)) {
            why = "the result's end cannot be reached";
            return false;
        }
        std::int64_t last_v = kNone;
        int sent = 0;
        bool last_ok = false;
        for (;;) {
            const int r = in.read(p);
            if (r == av::kErrEof) break;
            if (r < 0) {
                why = "the result does not read to its end: " + av.error_text(r);
                return false;
            }
            if (p.si != in.vs || p.pts == av::kNoPts) continue;
            last_v = to_ms(p.pts, in.vtb);
            if (mjpeg) {
                last_ok = picture_ok(p);
            } else {
                dec.send(in.pkt);
                ++sent;
            }
        }
        if (!mjpeg) {
            dec.send(nullptr);
            last_ok = sent > 0 && dec.pictures == sent; /* no B-frames: every packet a picture, the last one too */
        }
        if (last_v == kNone || std::llabs((last_v - first_v) - o.last_rel_ms) > 2) {
            why = "the result's last frame is at " + std::to_string(last_v == kNone ? -1 : last_v - first_v) + " ms, " +
                  std::to_string(o.last_rel_ms) + " ms planned";
            return false;
        }
        if (!last_ok) {
            why = "the result's last frame does not decode";
            return false;
        }
    }
    return true;
}

class JoinJob {
public:
    JoinJob(const JoinEnv &env, const JoinRequest &req, const std::function<void(const JoinProgress &)> &progress, const std::atomic<bool> *cancel)
        : env_(env), req_(req), progress_(progress), cancel_(cancel), ops_(env.ops ? *env.ops : posix_file_ops()),
          clock_(env.clock ? *env.clock : system_clock())
    {
    }
    ~JoinJob()
    {
        if (vpar_) env_.av->parameters_free(&vpar_);
        if (apar_) env_.av->parameters_free(&apar_);
    }
    JoinJob(const JoinJob &) = delete;
    JoinJob &operator=(const JoinJob &) = delete;

    JoinResult run()
    {
        JoinResult res;
        const Failure f = work();
        if (f.failed()) {
            cleanup();
            res.error = f.error;
            res.text = f.text;
            res.detail = f.detail;
            res.reason = f.reason;
            res.scene = f.scene;
            return res;
        }
        res.ok = true;
        bool all_tl = true;
        for (const JoinSource &s : req_.scenes) all_tl = all_tl && s.facts.kind == SourceKind::TimelapseMkv;
        for (const auto &pp : parts_) {
            const Part &p = *pp;
            JoinPart j;
            j.index = p.idx;
            j.name = p.name;
            j.temp_path = p.temp;
            j.frames = p.frames;
            j.audio_packets = p.audio;
            j.silent_packets = p.silent;
            j.tl_frames = all_tl ? p.frames : 0;
            j.duration_ms = to_ms(p.last_rel_v + p.last_dur_v, vtb_);
            j.last_frame_ms = to_ms(p.last_rel_v, vtb_);
            j.has_sound = p.sound;
            j.sound_head_ms = p.sound ? to_ms(p.head_rel_a, atb_) : 0;
            j.sound_end_ms = p.sound ? to_ms(p.end_rel_a, atb_) : 0;
            j.bytes = p.bytes;
            res.frames += p.frames;
            res.parts.push_back(std::move(j));
        }
        res.scenes = placed_;
        return res;
    }

private:
    Failure work();
    Failure precheck();
    Failure prepare_fill();
    Failure copy_scene(int k);
    Failure open_part(std::int64_t base_v);
    Failure put_video(Part &o, const Pkt &p, std::int64_t pts, std::int64_t dts, std::int64_t dur);
    Failure put_audio(Part &o, const std::uint8_t *data, std::size_t n, std::int64_t pts, std::int64_t dur, bool silent);
    Failure finish(Part &o);
    bool cancelled() const { return cancel_ && cancel_->load(std::memory_order_relaxed); }
    Failure tick(bool force);
    void cleanup();
    /* the back-to-back clock of a part: where its next sound packet would play */
    std::int64_t b2b(const Part &o) const { return o.origin_a + rescale(o.samples, atb_.den, static_cast<std::int64_t>(rate_) * atb_.num); }

    const JoinEnv &env_;
    const JoinRequest &req_;
    const std::function<void(const JoinProgress &)> &progress_;
    const std::atomic<bool> *cancel_;
    FileOps &ops_;
    Clock &clock_;
    std::string folder_;
    std::vector<Probe> probes_;
    std::vector<StatInfo> stats_;
    std::vector<std::unique_ptr<Part>> parts_;
    std::vector<JoinPlaced> placed_;
    av::CodecParameters *vpar_ = nullptr, *apar_ = nullptr; /* the first scene's, owned (the parts open later) */
    av::Rational vtb_{1, 1000}, atb_{1, 1000};
    bool mp4_ = false, sound_ = false;
    int rate_ = 0, fps_ = 30;
    std::vector<std::uint8_t> silent_;    /* one silent AAC frame */
    std::int64_t next_v_ = 0;             /* the end of the video written so far (vtb_) */
    std::int64_t frame_v_ = 33;           /* one frame at the nominal rate (vtb_), for a packet without duration */
    int frames_read_ = 0;
    std::uint64_t planned_ = 0, written_ = 0;
    std::uint64_t t0_ = 0, last_tick_ = 0, last_free_ = 0;
    bool free_read_ = false;
    int scene_ = 0; /* 0-based, the scene being read */
    JoinPhase phase_ = JoinPhase::Copying;
};

Failure JoinJob::tick(bool force)
{
    const std::uint64_t now = clock_.mono_ms();
    if (!free_read_ || now - last_free_ >= static_cast<std::uint64_t>(kFreeEveryMs)) {
        free_read_ = true;
        last_free_ = now;
        std::uint64_t avail = 0;
        if (ops_.free_space(folder_, avail) >= 0 && avail < req_.floor_bytes)
            return failure(JoinError::DiskFull, kCutDiskFull, "the free space (" + bytes_text(avail) + ") is under the floor");
    }
    if (!progress_ || (!force && now - last_tick_ < static_cast<std::uint64_t>(kProgressMs))) return Failure();
    last_tick_ = now;
    JoinProgress p;
    p.phase = phase_;
    p.scene = scene_ + 1;
    p.scenes = static_cast<int>(req_.scenes.size());
    p.part = parts_.empty() ? 1 : parts_.back()->idx;
    p.bytes_done = written_;
    p.bytes_total = std::max(planned_, written_);
    const std::uint64_t elapsed = now - t0_;
    if (elapsed >= 1000 && written_ > 0) {
        const double rate = static_cast<double>(written_) * 1000.0 / static_cast<double>(elapsed);
        p.eta_s = static_cast<std::int64_t>(static_cast<double>(p.bytes_total - written_) / rate + 0.5);
    }
    progress_(p);
    return Failure();
}

void JoinJob::cleanup()
{
    for (auto &p : parts_) {
        if (p->mux.is_open()) p->mux.close(nullptr);
        if (p->created) ops_.unlink(p->temp);
    }
}

Failure JoinJob::precheck()
{
    const AvLibs &av = *env_.av;
    const std::size_t n = req_.scenes.size();
    /* the join rule on the row's facts (what the list showed); "not checked yet" is left to the files */
    for (std::size_t k = 0; k < n; ++k) {
        const JoinCheck c = join_reason(req_.scenes.front().facts, req_.scenes[k].facts);
        if (!c.ok() && c.reason != JoinReason::Unknown)
            return failure(JoinError::Refused, c.text, "the row's facts: " + c.text, static_cast<int>(k) + 1, c.reason);
    }
    /* each source as the facts saw it, and readable at both ends */
    std::vector<SourceFacts> real;
    for (std::size_t k = 0; k < n; ++k) {
        const JoinSource &s = req_.scenes[k];
        const int sc = static_cast<int>(k) + 1;
        StatInfo st;
        if (ops_.stat(s.path, st) < 0) return failure(JoinError::Refused, kMergeDamaged, "stat " + s.path, sc, JoinReason::Damaged);
        if ((s.facts.size != 0 && st.size != s.facts.size) || (s.mtime != 0 && st.mtime != s.mtime))
            return failure(JoinError::SourceChanged, kCutSourceChanged, s.path + ": size or mtime differs from the facts", sc);
        stats_.push_back(st);
        Probe pr;
        std::string why;
        if (!probe_file(av, s.path, true, pr, why)) return failure(JoinError::Refused, kMergeDamaged, s.path + ": " + why, sc, JoinReason::Damaged);
        if (pr.videos != 1 || pr.audios > 1)
            return failure(JoinError::Refused, kJoinUnsupported,
                           s.path + ": " + std::to_string(pr.videos) + " video and " + std::to_string(pr.audios) + " sound streams", sc);
        if (pr.audios == 1 && (pr.acodec != av::kCodecAac || pr.sound.rate <= 0))
            return failure(JoinError::Refused, kJoinUnsupported, s.path + ": the sound is not AAC with a readable AudioSpecificConfig", sc);
        real.push_back(real_facts(av, s.facts, s.path, pr));
        probes_.push_back(std::move(pr));
    }
    /* the join rule again, on the files */
    for (std::size_t k = 0; k < n; ++k) {
        const JoinCheck c = join_reason(real.front(), real[k]);
        if (!c.ok()) return failure(JoinError::Refused, c.text, "the files: " + c.text, static_cast<int>(k) + 1, c.reason);
        if (real[k].kind == SourceKind::Unsupported)
            return failure(JoinError::Refused, kMergeFormat + format_chip(real[k]), "unsupported kind", static_cast<int>(k) + 1, JoinReason::Format);
    }
    /* identical sound parameters, byte for byte (the AudioSpecificConfig, report 065 1.3) */
    for (std::size_t k = 1; k < n; ++k)
        if (probes_[k].aextra != probes_.front().aextra)
            return failure(JoinError::Refused, kMergeSound + sound_text(real[k].sound), "the AudioSpecificConfig differs", static_cast<int>(k) + 1,
                           JoinReason::Sound);
    /* and identical video extradata on the key-frame kinds (join_reason compares the hashes; this, the bytes) */
    if (keyframe_kind(real.front().kind))
        for (std::size_t k = 1; k < n; ++k)
            if (probes_[k].vextra != probes_.front().vextra)
                return failure(JoinError::Refused, kMergeSettings, "the video extradata differs", static_cast<int>(k) + 1, JoinReason::Settings);
    mp4_ = keyframe_kind(real.front().kind);
    sound_ = real.front().sound.present();
    rate_ = real.front().sound.rate;
    fps_ = real.front().fps > 0 ? real.front().fps : 30;
    /* the space, from the real sizes */
    std::vector<SourceFacts> sized;
    for (std::size_t k = 0; k < n; ++k) {
        SourceFacts f = real[k];
        f.size = stats_[k].size;
        planned_ += stats_[k].size;
        sized.push_back(f);
    }
    const std::uint64_t need = merge_space_need(sized, req_.floor_bytes);
    std::uint64_t avail = 0;
    if (ops_.free_space(folder_, avail) >= 0 && avail < need)
        return failure(JoinError::NoSpace, space_short_text(static_cast<std::int64_t>(avail), need), "before the first write");
    return Failure();
}

/* The silent frame of the fill: FFmpeg's AAC encoder at the scenes' rate and channels, fed zeros; its AudioSpecificConfig must be
 * the scenes' own, so the frame is one the stream's decoder takes (report 065 2.5). */
Failure JoinJob::prepare_fill()
{
    const AvLibs &av = *env_.av;
    const SoundFacts &s = probes_.front().sound;
    AacEncoder enc;
    std::string err;
    if (!enc.open(av, s.rate, s.channels, &err)) return failure(JoinError::Refused, kJoinUnsupported, "the silent fill's encoder: " + err, 1);
    if (enc.frame_size() != kAacFrame) return failure(JoinError::Refused, kJoinUnsupported, "the AAC encoder's frame is not 1024 samples", 1);
    std::vector<std::uint8_t> asc;
    av::CodecParameters *par = av.parameters_alloc();
    if (par && av.parameters_from_context(par, enc.context()) >= 0) asc = extradata_of(av, par);
    if (par) av.parameters_free(&par);
    if (asc != probes_.front().aextra)
        return failure(JoinError::Refused, kJoinUnsupported, "the silent fill's AudioSpecificConfig differs from the scenes'", 1);
    const int frames = 8;
    std::vector<std::int16_t> zeros(static_cast<std::size_t>(kAacFrame) * frames * static_cast<std::size_t>(s.channels), 0);
    if (enc.push(zeros.data(), static_cast<std::size_t>(kAacFrame) * frames) < 0)
        return failure(JoinError::Refused, kJoinUnsupported, "the silent fill does not encode", 1);
    EncodedAudio ea;
    while (enc.pop(ea)) silent_ = ea.data; /* a frame from the middle of the silence: no priming in it */
    if (silent_.empty()) return failure(JoinError::Refused, kJoinUnsupported, "the silent fill gave no frame", 1);
    return Failure();
}

Failure JoinJob::work()
{
    const std::size_t n = req_.scenes.size();
    if (n < 2) return failure(JoinError::Refused, kMergeNeedsTwo, std::to_string(n) + " scene(s)", 0, JoinReason::TooFew);
    if (req_.name.empty()) return failure(JoinError::BadRequest, kCutWriteFailed, "no result name");
    if (!env_.av) return failure(JoinError::ReadFailed, kCutReadFailed, "FFmpeg's libraries are missing");
    folder_ = dir_of(req_.scenes.front().path);
    {
        const Failure f = precheck();
        if (f.failed()) return f;
    }
    if (sound_) {
        const Failure f = prepare_fill();
        if (f.failed()) return f;
    }

    /* the first scene's parameters, owned: every part's streams take them */
    const AvLibs &av = *env_.av;
    {
        Input in(av);
        std::string why;
        if (!in.open(req_.scenes.front().path, why)) return failure(JoinError::ReadFailed, kCutReadFailed, why, 1);
        vpar_ = av.parameters_alloc();
        if (!vpar_ || av.parameters_copy(vpar_, in.vpar) < 0) return failure(JoinError::ReadFailed, kCutReadFailed, "video parameters", 1);
        if (sound_) {
            apar_ = av.parameters_alloc();
            if (!apar_ || av.parameters_copy(apar_, in.apar) < 0) return failure(JoinError::ReadFailed, kCutReadFailed, "sound parameters", 1);
        }
        vtb_ = in.vtb;
        atb_ = in.atb;
    }
    frame_v_ = std::max<std::int64_t>(1, to_ticks(1000 / fps_, vtb_));
    placed_.assign(n, JoinPlaced());

    t0_ = clock_.mono_ms();
    {
        const Failure t = tick(true);
        if (t.failed()) return t;
    }
    {
        const Failure f = open_part(0);
        if (f.failed()) return f;
    }
    for (std::size_t k = 0; k < n; ++k) {
        scene_ = static_cast<int>(k);
        const Failure f = copy_scene(static_cast<int>(k));
        if (f.failed()) return f;
        /* the source must not have changed while it was read */
        StatInfo st;
        if (ops_.stat(req_.scenes[k].path, st) < 0 || st.size != stats_[k].size || st.mtime != stats_[k].mtime)
            return failure(JoinError::SourceChanged, kCutSourceChanged, req_.scenes[k].path + " changed while being merged", static_cast<int>(k) + 1);
    }
    for (auto &p : parts_) {
        if (p->done) continue;
        const Failure f = finish(*p);
        if (f.failed()) return f;
    }
    /* the frames written are the frames read */
    int written = 0;
    for (const auto &p : parts_) written += static_cast<int>(p->mux.video_packets()); /* the writer's own count */
    if (written != frames_read_)
        return failure(JoinError::CheckFailed, kCutCheckFailed, std::to_string(written) + " frames written of " + std::to_string(frames_read_) + " read");
    /* every source as it was at the start */
    for (std::size_t k = 0; k < n; ++k) {
        StatInfo st;
        if (ops_.stat(req_.scenes[k].path, st) < 0 || st.size != stats_[k].size || st.mtime != stats_[k].mtime)
            return failure(JoinError::SourceChanged, kCutSourceChanged, req_.scenes[k].path + " changed while being merged", static_cast<int>(k) + 1);
    }
    phase_ = JoinPhase::Checking;
    planned_ = written_;
    tick(true);
    return Failure();
}

Failure JoinJob::open_part(std::int64_t base_v)
{
    const AvLibs &av = *env_.av;
    auto o = std::make_unique<Part>();
    o->idx = static_cast<int>(parts_.size()) + 1;
    o->name = merge_part_name(req_.name, o->idx);
    o->temp = folder_ + "/" + merge_temp_name(o->name);
    o->base_v = base_v;
    o->base_a = convert_ts(base_v, vtb_, atb_);
    MuxExtra x;
    x.mp4 = mp4_;
    x.video_copy = vpar_;
    x.audio_copy = sound_ ? apar_ : nullptr;
    x.video_tb = vtb_;
    x.audio_tb = atb_;
    VideoFormat vf;
    vf.codec = mp4_ ? VideoCodec::H264 : VideoCodec::Mjpeg;
    vf.w = av.at<int>(vpar_, av.off.par_width);
    vf.h = av.at<int>(vpar_, av.off.par_height);
    vf.fps = fps_;
    Part &p = *o;
    parts_.push_back(std::move(o));
    p.created = true; /* the file may exist from here on, even when the header fails */
    std::string err;
    if (!p.mux.open(av, p.temp, vf, nullptr, &err, nullptr, nullptr, &x)) {
        if (err.find("No space") != std::string::npos) return failure(JoinError::DiskFull, kCutDiskFull, err);
        return failure(JoinError::WriteFailed, kCutWriteFailed, err);
    }
    return tick(true);
}

Failure JoinJob::put_video(Part &o, const Pkt &p, std::int64_t pts, std::int64_t dts, std::int64_t dur)
{
    if (env_.write_fault) {
        const int r = env_.write_fault(scene_, o.idx - 1, o.packet_bytes);
        if (r < 0) return write_failure(r, *env_.av, "write (injected)");
    }
    const std::int64_t rp = pts - o.base_v, rd = dts == av::kNoPts ? av::kNoPts : dts - o.base_v;
    const int r = o.mux.write_copy(true, p.data, p.size, rp, rd, dur, p.key);
    if (r < 0) return write_failure(r, *env_.av, "write");
    written_ += p.size;
    o.packet_bytes += p.size;
    ++o.frames;
    o.last_rel_v = rp;
    o.last_dur_v = dur;
    return Failure();
}

Failure JoinJob::put_audio(Part &o, const std::uint8_t *data, std::size_t n, std::int64_t pts, std::int64_t dur, bool silent)
{
    if (env_.write_fault) {
        const int r = env_.write_fault(scene_, o.idx - 1, o.packet_bytes);
        if (r < 0) return write_failure(r, *env_.av, "write (injected)");
    }
    const std::int64_t rp = pts - o.base_a;
    const int r = o.mux.write_copy(false, data, n, rp, av::kNoPts, dur, true);
    if (r < 0) return write_failure(r, *env_.av, "write");
    written_ += n;
    o.packet_bytes += n;
    if (!o.sound) {
        o.sound = true;
        o.head_rel_a = rp;
        o.end_rel_a = rp + dur;
        o.origin_a = pts;
        o.samples = 0;
    }
    o.head_rel_a = std::min(o.head_rel_a, rp);
    o.end_rel_a = std::max(o.end_rel_a, rp + dur);
    o.last_a = pts;
    o.a_end = std::max(o.a_end, pts + dur);
    o.samples += kAacFrame;
    ++(silent ? o.silent : o.audio);
    return Failure();
}

Failure JoinJob::finish(Part &o)
{
    const AvLibs &av = *env_.av;
    o.done = true;
    std::string err;
    const int r = o.mux.close(&err);
    if (r < 0) return write_failure(r, av, "trailer");
    const int fd = ops_.open(o.temp, O_RDONLY, 0);
    if (fd < 0) return failure(JoinError::WriteFailed, kCutWriteFailed, "reopen " + o.temp);
    const int s = ops_.fdatasync(fd);
    ops_.close(fd);
    if (s < 0) return write_failure(s, av, "fdatasync");
    StatInfo st;
    if (ops_.stat(o.temp, st) < 0) return failure(JoinError::WriteFailed, kCutWriteFailed, "stat " + o.temp);
    o.bytes = st.size;
    if (o.frames == 0) return failure(JoinError::CheckFailed, kCutCheckFailed, "part " + std::to_string(o.idx) + " holds no frame");
    const JoinPhase was = phase_;
    phase_ = JoinPhase::Checking;
    tick(true);
    PartPlan plan;
    plan.last_rel_ms = to_ms(o.last_rel_v, vtb_);
    plan.last_dur_ms = to_ms(o.last_dur_v, vtb_);
    plan.sound = o.sound;
    plan.head_rel_ms = to_ms(o.head_rel_a, atb_);
    plan.sound_end_rel_ms = to_ms(o.end_rel_a, atb_);
    std::string why;
    const bool ok = check_part(av, o.temp, plan, av.at<int>(vpar_, av.off.par_codec_id), av.at<int>(vpar_, av.off.par_width),
                               av.at<int>(vpar_, av.off.par_height), why);
    phase_ = was;
    if (!ok) return failure(JoinError::CheckFailed, kCutCheckFailed, "part " + std::to_string(o.idx) + ": " + why);
    return Failure();
}

Failure JoinJob::copy_scene(int k)
{
    const AvLibs &av = *env_.av;
    const JoinSource &src = req_.scenes[static_cast<std::size_t>(k)];
    const Probe &pr = probes_[static_cast<std::size_t>(k)];
    const bool last = static_cast<std::size_t>(k) + 1 == req_.scenes.size();
    Input in(av);
    std::string why;
    if (!in.open(src.path, why)) return failure(JoinError::ReadFailed, kCutReadFailed, why, k + 1);
    /* the rebase: this scene's first frame goes where the video so far ends */
    const std::int64_t T = next_v_;
    const std::int64_t off_v = T - convert_ts(pr.first_v, in.vtb, vtb_);
    const std::int64_t off_a = convert_ts(T, vtb_, atb_) - convert_ts(pr.first_v, in.vtb, atb_);
    const std::int64_t end_a = convert_ts(convert_ts(pr.video_end, in.vtb, vtb_) + off_v, vtb_, atb_); /* its video's end, in the sound's time */
    /* one AAC frame (atb_) */
    const double frame_a = sound_ && rate_ > 0 ? static_cast<double>(kAacFrame) * atb_.den / (static_cast<double>(rate_) * atb_.num) : 1.0;
    JoinPlaced &pl = placed_[static_cast<std::size_t>(k)];
    bool join_zone = k > 0 && sound_;
    bool first_frame = true;
    {
        const Failure t = tick(true);
        if (t.failed()) return t;
    }
    for (;;) {
        if (cancelled()) return failure(JoinError::Cancelled, "", "cancelled");
        {
            const Failure t = tick(false);
            if (t.failed()) return t;
        }
        Pkt p;
        const int r = in.read(p);
        if (r == av::kErrEof) break;
        if (r < 0) return failure(JoinError::ReadFailed, kCutReadFailed, src.path + ": read: " + av.error_text(r), k + 1);
        if (p.pts == av::kNoPts) continue;
        if (p.si == in.vs) {
            const std::int64_t pv = convert_ts(p.pts, in.vtb, vtb_) + off_v;
            const std::int64_t dv = p.dts == av::kNoPts ? av::kNoPts : convert_ts(p.dts, in.vtb, vtb_) + off_v;
            const std::int64_t dur = p.dur > 0 ? std::max<std::int64_t>(1, convert_ts(p.dur, in.vtb, vtb_)) : frame_v_;
            Part *cur = parts_.back().get();
            /* the split rule (the recorder's): a new part at a key frame */
            if (p.key && split_due(cur->packet_bytes, p.size, req_.split_bytes, env_.split_margin) && cur->frames > 0) {
                cur->split_v = pv;
                cur->split_a = convert_ts(pv, vtb_, atb_);
                const Failure f = open_part(pv);
                if (f.failed()) return f;
                cur = parts_.back().get();
            }
            /* a part before a split closes once its late sound has had time to come */
            for (auto &op : parts_) {
                Part &o = *op;
                if (o.done || o.split_v == kNone || to_ms(pv - o.split_v, vtb_) < kDrainMs) continue;
                const Failure f = finish(o);
                if (f.failed()) return f;
            }
            const Failure f = put_video(*cur, p, pv, dv, dur);
            if (f.failed()) return f;
            ++frames_read_;
            ++pl.frames;
            if (first_frame) {
                first_frame = false;
                pl.part = cur->idx;
                pl.start_ms = to_ms(pv - cur->base_v, vtb_);
            }
            next_v_ = std::max(next_v_, pv + dur);
        } else if (p.si == in.as && sound_) {
            const std::int64_t P = convert_ts(p.pts, in.atb, atb_) + off_a;
            const std::int64_t dur = p.dur > 0 ? std::max<std::int64_t>(1, convert_ts(p.dur, in.atb, atb_)) : static_cast<std::int64_t>(std::llround(frame_a));
            /* the sound after this scene's last frame: under the next scene's start (the last scene keeps it) */
            if (!last && P >= end_a) {
                ++pl.audio_dropped;
                continue;
            }
            /* the part whose time it belongs to: the newest one that starts at or before it (the first takes the priming) */
            Part *target = nullptr;
            for (auto it = parts_.rbegin(); it != parts_.rend(); ++it)
                if (P >= (*it)->base_a || (*it)->idx == 1) {
                    target = it->get();
                    break;
                }
            if (!target || target->done) { /* sound read after its part was closed (later than the drain): left out */
                ++pl.audio_dropped;
                continue;
            }
            if (join_zone) {
                if (target->sound) {
                    if (P < target->a_end) { /* before the end of the sound written: the priming, an overlap */
                        ++pl.audio_dropped;
                        continue;
                    }
                    /* the silent fill: the back-to-back clock catches up with this packet to within half a frame */
                    const std::int64_t B = b2b(*target);
                    const double gap = static_cast<double>(P - B);
                    if (gap * 2 > frame_a) {
                        const long fill = std::lround(gap / frame_a);
                        for (long i = 0; i < fill; ++i) {
                            const std::int64_t s = b2b(*target);
                            const std::int64_t e = target->origin_a + rescale(target->samples + kAacFrame, atb_.den, static_cast<std::int64_t>(rate_) * atb_.num);
                            if (s <= target->last_a || s >= P) break;
                            const Failure f = put_audio(*target, silent_.data(), silent_.size(), s, std::max<std::int64_t>(1, e - s), true);
                            if (f.failed()) return f;
                            ++pl.silent_added;
                        }
                    }
                    pl.sync_ms = to_ms_d(b2b(*target) - P, atb_);
                }
                join_zone = false;
            }
            const Failure f = put_audio(*target, p.data, p.size, P, dur, false);
            if (f.failed()) return f;
        }
    }
    if (first_frame) return failure(JoinError::ReadFailed, kCutReadFailed, src.path + ": no frame read", k + 1);
    return Failure();
}

} // namespace

std::string merge_temp_name(const std::string &result_name)
{
    const std::size_t dot = result_name.find_last_of('.');
    if (dot == std::string::npos || dot == 0) return "." + result_name + ".merge";
    return "." + result_name.substr(0, dot) + ".merge" + result_name.substr(dot);
}

std::string merge_part_name(const std::string &result_name, int part)
{
    if (part <= 1) return result_name;
    const std::size_t dot = result_name.find_last_of('.');
    const std::string suffix = "_p" + std::to_string(part);
    if (dot == std::string::npos || dot == 0) return result_name + suffix;
    return result_name.substr(0, dot) + suffix + result_name.substr(dot);
}

bool probe_join_facts(const AvLibs &av, const std::string &path, SourceFacts &f, std::string *why)
{
    Probe pr;
    std::string w;
    if (!probe_file(av, path, false, pr, w)) {
        if (why) *why = w;
        return false;
    }
    f = real_facts(av, f, path, pr);
    return true;
}

JoinResult run_join(const JoinEnv &env, const JoinRequest &req, const std::function<void(const JoinProgress &)> &progress, const std::atomic<bool> *cancel)
{
    JoinJob job(env, req, progress, cancel);
    return job.run();
}

} // namespace vhs
