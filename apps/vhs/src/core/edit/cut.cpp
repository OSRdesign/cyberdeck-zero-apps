/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.8.0: the cut engine of Edit (see cut.hpp).
 */
#include "cut.hpp"

#include "edit/texts.hpp"
#include "record/av_libs.hpp"
#include "record/disk_guard.hpp"
#include "record/mkv_writer.hpp"
#include "scenes/fileops.hpp"
#include "scenes/index.hpp"
#include "scenes/naming.hpp"

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include <fcntl.h>
#include <memory>
#include <utility>

namespace vhs {
namespace {

constexpr std::int64_t kOpenLo = INT64_MIN / 4; /* a piece from the scene's start */
constexpr std::int64_t kOpenHi = INT64_MAX / 4; /* a piece to the scene's end */
constexpr std::int64_t kSeekMarginMs = 2000;    /* a seek lands this far before a piece, so the sound overlapping its start is read */
constexpr std::int64_t kDrainMs = 2500;         /* a piece stays open this long after its end: the sound read late (an MP4's
                                                 * fragment holds 2 s of video, then its sound) */
constexpr std::int64_t kGapSeekMs = 5000;       /* a gap between two pieces longer than this is skipped by a seek */
constexpr std::size_t kPendingCap = 32u << 20;  /* sound held until a piece's first frame */
constexpr int kProgressMs = 200;
constexpr int kFreeEveryMs = 1000;

std::string dir_of(const std::string &p)
{
    const std::size_t s = p.find_last_of('/');
    if (s == std::string::npos) return ".";
    return s == 0 ? std::string("/") : p.substr(0, s);
}

std::string base_of(const std::string &p)
{
    const std::size_t s = p.find_last_of('/');
    return s == std::string::npos ? p : p.substr(s + 1);
}

std::int64_t to_ms(std::int64_t t, av::Rational tb)
{
    return rescale(t, static_cast<std::int64_t>(tb.num) * 1000, tb.den);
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

/* the current packet of an Input */
struct Pkt {
    int si = -1;
    std::int64_t pts = av::kNoPts, dts = av::kNoPts, dur = 0;
    bool key = false;
    const std::uint8_t *data = nullptr;
    std::size_t size = 0;
};

/* A demuxer on one file: its first video and sound streams. One packet at a time (read() drops the previous one). */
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
    /* the current packet of `in` (null: the end, the decoder drained) */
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

struct Pending {
    std::vector<std::uint8_t> data;
    std::int64_t pts = 0, dts = 0, dur = 0;
    bool key = true;
};

/* One piece being written. */
struct Out {
    int idx = 1;
    std::int64_t s = 0, e = 0; /* ms on the source's video timeline (kOpenLo / kOpenHi: open) */
    std::string name, temp;
    MkvMuxer mux;
    bool created = false, opened = false, done = false;
    std::int64_t base_v = 0, base_a = 0; /* the first frame's pts, in the video's and the sound's time base */
    std::vector<Pending> pending;
    std::size_t pending_bytes = 0;
    int frames = 0, audio = 0;
    std::int64_t first_src_ms = 0, last_src_ms = 0, last_dur_ms = 0, last_rel_ms = 0;
    bool sound = false;
    std::int64_t head_rel_ms = 0, sound_end_rel_ms = 0;
    std::uint64_t bytes = 0;
};

struct Failure {
    CutError error = CutError::None;
    std::string text, detail;
    bool failed() const { return error != CutError::None; }
};

Failure failure(CutError e, std::string text, std::string detail)
{
    Failure f;
    f.error = e;
    f.text = std::move(text);
    f.detail = std::move(detail);
    return f;
}

bool disk_full_errno(int r)
{
    return r == -ENOSPC || r == -EDQUOT;
}

Failure write_failure(int r, const AvLibs &av, const std::string &what)
{
    if (disk_full_errno(r)) return failure(CutError::DiskFull, kCutDiskFull, what + ": " + av.error_text(r));
    return failure(CutError::WriteFailed, kCutWriteFailed, what + ": " + av.error_text(r));
}

/* The read-back of a finished piece (report 065 2.2 step 5). */
bool check_piece(const AvLibs &av, const Out &o, int codec_id, int w, int h, std::string &why)
{
    const SceneMeta m = probe_movie(av, o.temp);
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
    /* MJPEG: the frame's SOF parses (its size is the camera's, which the stream's need not repeat exactly) */
    auto picture_ok = [&](const Pkt &p) {
        int jw = 0, jh = 0;
        return jpeg_size(p.data, p.size, jw, jh);
    };

    /* the first frame (and the first sound packet) */
    std::int64_t first_v = 0, first_a = 0;
    {
        Input in(av);
        if (!in.open(o.temp, why)) return false;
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
        /* the sound starts where it was written, relative to the first frame (within one sound packet: a demuxer may hide the
         * encoder's priming) */
        if (o.sound && std::llabs((first_a - first_v) - o.head_rel_ms) > 70) {
            why = "the result's sound starts at " + std::to_string(first_a - first_v) + " ms, " + std::to_string(o.head_rel_ms) + " ms planned";
            return false;
        }
    }

    /* a seek to the middle, then the last frame (a seek to two seconds before it, every frame decoded to the end) */
    {
        Input in(av);
        if (!in.open(o.temp, why)) return false;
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
        if (at > first_v && !in.seek_ms(at)) {
            why = "the result's end cannot be reached";
            return false;
        }
        if (at <= first_v && !in.seek_ms(first_v)) {
            why = "the result's start cannot be reached";
            return false;
        }
        std::int64_t last_v = kOpenLo;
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
        if (last_v == kOpenLo || std::llabs((last_v - first_v) - o.last_rel_ms) > 2) {
            why = "the result's last frame is at " + std::to_string(last_v - first_v) + " ms, " + std::to_string(o.last_rel_ms) + " ms planned";
            return false;
        }
        if (!last_ok) {
            why = "the result's last frame does not decode";
            return false;
        }
    }
    return true;
}

class CutJob {
public:
    CutJob(const CutEnv &env, const CutRequest &req, const std::function<void(const CutProgress &)> &progress, const std::atomic<bool> *cancel)
        : env_(env), req_(req), progress_(progress), cancel_(cancel), ops_(env.ops ? *env.ops : posix_file_ops()),
          clock_(env.clock ? *env.clock : system_clock())
    {
    }

    CutResult run()
    {
        CutResult res;
        const Failure f = work();
        if (f.failed()) {
            cleanup();
            res.error = f.error;
            res.text = f.text;
            res.detail = f.detail;
            return res;
        }
        res.ok = true;
        for (const auto &op : outs_) {
            CutPiece c;
            c.index = op->idx;
            c.name = op->name;
            c.temp_path = op->temp;
            c.src_start_ms = op->first_src_ms;
            c.src_end_ms = op->last_src_ms + op->last_dur_ms;
            c.frames = op->frames;
            c.audio_packets = op->audio;
            c.tl_frames = req_.facts.kind == SourceKind::TimelapseMkv ? op->frames : 0;
            c.duration_ms = op->last_rel_ms + op->last_dur_ms;
            c.last_frame_ms = op->last_rel_ms;
            c.has_sound = op->sound;
            c.sound_head_ms = op->head_rel_ms;
            c.sound_end_ms = op->sound_end_rel_ms;
            c.bytes = op->bytes;
            res.pieces.push_back(std::move(c));
        }
        return res;
    }

private:
    Failure work();
    Failure resolve_keyframes(const std::string &src);
    Failure copy(Input &in);
    Failure open_out(Out &o, Input &in, const Pkt &p);
    Failure put(Out &o, Input &in, bool video, const std::uint8_t *data, std::size_t n, std::int64_t pts, std::int64_t dts, std::int64_t dur, bool key);
    Failure finish(Out &o, Input &in);
    bool cancelled() const { return cancel_ && cancel_->load(std::memory_order_relaxed); }
    Failure tick(bool force);
    void cleanup();

    const CutEnv &env_;
    const CutRequest &req_;
    const std::function<void(const CutProgress &)> &progress_;
    const std::atomic<bool> *cancel_;
    FileOps &ops_;
    Clock &clock_;
    std::string folder_;
    std::vector<std::unique_ptr<Out>> outs_;
    std::int64_t frame_ms_ = 33;
    std::uint64_t planned_ = 0, written_ = 0;
    std::uint64_t t0_ = 0, last_tick_ = 0, last_free_ = 0;
    bool free_read_ = false;
    int current_ = 1;
    CutPhase phase_ = CutPhase::Copying;
};

Failure CutJob::tick(bool force)
{
    const std::uint64_t now = clock_.mono_ms();
    if (!free_read_ || now - last_free_ >= static_cast<std::uint64_t>(kFreeEveryMs)) {
        free_read_ = true;
        last_free_ = now;
        std::uint64_t avail = 0;
        if (ops_.free_space(folder_, avail) >= 0 && avail < req_.floor_bytes)
            return failure(CutError::DiskFull, kCutDiskFull, "the free space (" + bytes_text(avail) + ") is under the floor");
    }
    if (!progress_ || (!force && now - last_tick_ < static_cast<std::uint64_t>(kProgressMs))) return Failure();
    last_tick_ = now;
    CutProgress p;
    p.phase = phase_;
    p.piece = current_;
    p.pieces = static_cast<int>(outs_.size());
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

void CutJob::cleanup()
{
    for (auto &op : outs_) {
        if (op->mux.is_open()) op->mux.close(nullptr);
        if (op->created) ops_.unlink(op->temp);
    }
}

Failure CutJob::work()
{
    const SourceFacts &f = req_.facts;
    const EditRefusal rr = edit_refusal(f);
    if (rr != EditRefusal::None) return failure(CutError::Refused, edit_refusal_text(rr), source_kind_name(f.kind));
    if (!env_.av) return failure(CutError::ReadFailed, kCutReadFailed, "FFmpeg's libraries are missing");
    const std::size_t n = req_.pieces.size();
    if (n == 0) return failure(CutError::BadPieces, kEditNothing, "no piece");
    if (static_cast<int>(n) > kMaxPieces) return failure(CutError::BadPieces, kEditTooMany, std::to_string(n) + " pieces");
    for (std::size_t i = 0; i < n; ++i) {
        const Piece &p = req_.pieces[i];
        if (p.end_ms <= p.start_ms) return failure(CutError::BadPieces, kCutNoFrame, "piece " + std::to_string(i + 1) + " is empty");
        if (i > 0 && p.start_ms < req_.pieces[i - 1].end_ms)
            return failure(CutError::BadPieces, kCutNoFrame, "piece " + std::to_string(i + 1) + " overlaps the one before");
    }

    /* the source as the facts saw it */
    folder_ = dir_of(req_.src_path);
    StatInfo st0;
    if (ops_.stat(req_.src_path, st0) < 0) return failure(CutError::ReadFailed, kCutReadFailed, "stat " + req_.src_path);
    if ((f.size != 0 && st0.size != f.size) || (req_.src_mtime != 0 && st0.mtime != req_.src_mtime))
        return failure(CutError::SourceChanged, kCutSourceChanged, "size or mtime differs from the facts");

    /* the names */
    std::vector<std::string> names = req_.names;
    if (names.empty()) {
        names = cut_names(base_of(req_.src_path), static_cast<int>(n), [this](const std::string &name) {
            StatInfo s;
            return ops_.stat(folder_ + "/" + name, s) == 0 || ops_.stat(folder_ + "/" + edit_temp_name(name), s) == 0;
        });
    }
    if (names.size() != n) return failure(CutError::BadPieces, kCutWriteFailed, "no free name for every piece");

    /* the source's streams */
    const AvLibs &av = *env_.av;
    Input in(av);
    std::string why;
    if (!in.open(req_.src_path, why)) return failure(CutError::ReadFailed, kCutReadFailed, why);
    const bool keys = keyframe_kind(f.kind);
    const int want = keys ? av::kCodecH264 : av::kCodecMjpeg;
    if (in.videos != 1 || in.audios > 1 || in.video_codec() != want)
        return failure(CutError::Refused, kEditUnsupported,
                       std::to_string(in.videos) + " video and " + std::to_string(in.audios) + " sound streams, codec " + std::to_string(in.video_codec()));
    frame_ms_ = f.frame_ms();

    for (std::size_t i = 0; i < n; ++i) {
        auto o = std::make_unique<Out>();
        const Piece &p = req_.pieces[i];
        o->idx = static_cast<int>(i) + 1;
        o->s = i == 0 && p.start_ms <= 0 ? kOpenLo : p.start_ms;
        o->e = i + 1 == n && f.duration_ms > 0 && p.end_ms >= f.duration_ms ? kOpenHi : p.end_ms;
        o->name = names[i];
        o->temp = folder_ + "/" + edit_temp_name(names[i]);
        outs_.push_back(std::move(o));
    }
    if (keys) {
        const Failure k = resolve_keyframes(req_.src_path);
        if (k.failed()) return k;
    }

    /* the space, before the first write */
    std::int64_t kept = 0;
    for (const Piece &p : req_.pieces) kept += p.end_ms - p.start_ms;
    planned_ = edit_kept_bytes(f, kept);
    const std::uint64_t need = edit_space_need(f, kept, req_.floor_bytes);
    std::uint64_t avail = 0;
    if (ops_.free_space(folder_, avail) >= 0 && avail < need)
        return failure(CutError::NoSpace, space_short_text(static_cast<std::int64_t>(avail), need), "before the first write");

    t0_ = clock_.mono_ms();
    const Failure c = copy(in);
    if (c.failed()) return c;

    /* the source must not have changed while it was read */
    StatInfo st1;
    if (ops_.stat(req_.src_path, st1) < 0 || st1.size != st0.size || st1.mtime != st0.mtime)
        return failure(CutError::SourceChanged, kCutSourceChanged, "changed while being cut");
    phase_ = CutPhase::Checking;
    planned_ = written_;
    tick(true);
    return Failure();
}

/* Key-frame kinds: every piece start moves to the key frame at or before it, read from the file; the piece before ends there. */
Failure CutJob::resolve_keyframes(const std::string &src)
{
    Input in(*env_.av);
    std::string why;
    if (!in.open(src, why)) return failure(CutError::ReadFailed, kCutReadFailed, why);
    auto key_at_or_before = [&](std::int64_t t) -> std::int64_t {
        for (int attempt = 0; attempt < 3; ++attempt) {
            const std::int64_t seek_at = std::max<std::int64_t>(0, t - 3000 * attempt);
            if (!in.seek_ms(seek_at)) return -2;
            std::int64_t k = -1;
            bool first = true, over = false;
            Pkt p;
            while (in.read(p) == 0) {
                if (p.si != in.vs || p.pts == av::kNoPts) continue;
                const std::int64_t pm = to_ms(p.pts, in.vtb);
                if (first) {
                    first = false;
                    if (pm > t && seek_at > 0) { /* the seek landed after t: from earlier */
                        over = true;
                        break;
                    }
                }
                if (pm <= t) {
                    if (p.key) k = pm;
                } else {
                    if (k >= 0) break;
                    if (p.key) { /* no key frame at or before t: the first one after it */
                        k = pm;
                        break;
                    }
                }
            }
            if (!over) return k;
        }
        return -1;
    };
    for (std::size_t i = 0; i < outs_.size(); ++i) {
        Out &o = *outs_[i];
        if (o.s == kOpenLo) continue;
        const std::int64_t k = key_at_or_before(o.s);
        if (k == -2) return failure(CutError::ReadFailed, kCutReadFailed, "seek to " + std::to_string(o.s) + " ms");
        if (k < 0) return failure(CutError::BadPieces, kCutNoFrame, "no key frame for piece " + std::to_string(o.idx));
        const std::int64_t asked = o.s;
        o.s = k;
        if (i > 0 && outs_[i - 1]->e == asked) outs_[i - 1]->e = k;
    }
    for (std::size_t i = 0; i < outs_.size(); ++i) {
        const Out &o = *outs_[i];
        if (o.e <= o.s || (i > 0 && o.s < outs_[i - 1]->e))
            return failure(CutError::BadPieces, kEditTooCloseKey, "piece " + std::to_string(o.idx) + " has no key frame of its own");
    }
    return Failure();
}

Failure CutJob::open_out(Out &o, Input &in, const Pkt &p)
{
    const AvLibs &av = *env_.av;
    MuxExtra x;
    x.mp4 = keyframe_kind(req_.facts.kind);
    x.video_copy = in.vpar;
    x.audio_copy = in.as >= 0 ? in.apar : nullptr;
    x.video_tb = in.vtb;
    x.audio_tb = in.atb;
    VideoFormat vf;
    vf.codec = x.mp4 ? VideoCodec::H264 : VideoCodec::Mjpeg;
    vf.w = av.at<int>(in.vpar, av.off.par_width);
    vf.h = av.at<int>(in.vpar, av.off.par_height);
    vf.fps = req_.facts.fps > 0 ? req_.facts.fps : 30;
    o.created = true; /* the file may exist from here on, even when the header fails */
    std::string err;
    if (!o.mux.open(av, o.temp, vf, nullptr, &err, nullptr, nullptr, &x)) {
        if (err.find("No space") != std::string::npos) return failure(CutError::DiskFull, kCutDiskFull, err);
        return failure(CutError::WriteFailed, kCutWriteFailed, err);
    }
    o.opened = true;
    o.base_v = p.pts;
    o.base_a = convert_ts(p.pts, in.vtb, in.atb);
    o.first_src_ms = to_ms(p.pts, in.vtb);
    current_ = o.idx;
    tick(true);
    for (const Pending &a : o.pending) {
        const Failure f = put(o, in, false, a.data.data(), a.data.size(), a.pts, a.dts, a.dur, a.key);
        if (f.failed()) return f;
    }
    o.pending.clear();
    o.pending.shrink_to_fit();
    o.pending_bytes = 0;
    return Failure();
}

Failure CutJob::put(Out &o, Input &in, bool video, const std::uint8_t *data, std::size_t n, std::int64_t pts, std::int64_t dts, std::int64_t dur,
                    bool key)
{
    if (env_.write_fault) {
        const int r = env_.write_fault(o.idx - 1, o.mux.bytes());
        if (r < 0) return write_failure(r, *env_.av, "write (injected)");
    }
    const std::int64_t base = video ? o.base_v : o.base_a;
    const std::int64_t rp = pts - base, rd = dts == av::kNoPts ? av::kNoPts : dts - base;
    const int r = o.mux.write_copy(video, data, n, rp, rd, dur, key);
    if (r < 0) return write_failure(r, *env_.av, "write");
    written_ += n;
    if (video) {
        ++o.frames;
        o.last_src_ms = to_ms(pts, in.vtb);
        o.last_dur_ms = dur > 0 ? to_ms(dur, in.vtb) : frame_ms_;
        o.last_rel_ms = to_ms(rp, in.vtb);
    } else {
        const std::int64_t s = to_ms(rp, in.atb), e = to_ms(rp + dur, in.atb);
        if (!o.sound) {
            o.sound = true;
            o.head_rel_ms = s;
            o.sound_end_rel_ms = e;
        }
        o.head_rel_ms = std::min(o.head_rel_ms, s);
        o.sound_end_rel_ms = std::max(o.sound_end_rel_ms, e);
        ++o.audio;
    }
    return Failure();
}

Failure CutJob::finish(Out &o, Input &in)
{
    const AvLibs &av = *env_.av;
    o.done = true;
    std::string err;
    const int r = o.mux.close(&err);
    if (r < 0) return write_failure(r, av, "trailer");
    const int fd = ops_.open(o.temp, O_RDONLY, 0);
    if (fd < 0) return failure(CutError::WriteFailed, kCutWriteFailed, "reopen " + o.temp);
    const int s = ops_.fdatasync(fd);
    ops_.close(fd);
    if (s < 0) return write_failure(s, av, "fdatasync");
    StatInfo st;
    if (ops_.stat(o.temp, st) < 0) return failure(CutError::WriteFailed, kCutWriteFailed, "stat " + o.temp);
    o.bytes = st.size;
    const CutPhase was = phase_;
    phase_ = CutPhase::Checking;
    current_ = o.idx;
    tick(true);
    std::string why;
    const bool ok = check_piece(av, o, in.video_codec(), av.at<int>(in.vpar, av.off.par_width), av.at<int>(in.vpar, av.off.par_height), why);
    phase_ = was;
    if (!ok) return failure(CutError::CheckFailed, kCutCheckFailed, "piece " + std::to_string(o.idx) + ": " + why);
    return Failure();
}

Failure CutJob::copy(Input &in)
{
    const AvLibs &av = *env_.av;
    if (outs_.front()->s != kOpenLo && outs_.front()->s - kSeekMarginMs > 0) in.seek_ms(outs_.front()->s - kSeekMarginMs);
    std::int64_t last_v = kOpenLo;
    {
        const Failure t = tick(true);
        if (t.failed()) return t;
    }
    for (;;) {
        if (cancelled()) return failure(CutError::Cancelled, "", "cancelled");
        {
            const Failure t = tick(false);
            if (t.failed()) return t;
        }
        Pkt p;
        const int r = in.read(p);
        if (r == av::kErrEof) break;
        if (r < 0) return failure(CutError::ReadFailed, kCutReadFailed, "read: " + av.error_text(r));
        if (p.pts == av::kNoPts) continue;
        if (p.si == in.vs) {
            const std::int64_t pm = to_ms(p.pts, in.vtb);
            last_v = pm;
            for (auto &op : outs_) {
                Out &o = *op;
                if (o.done || pm < o.e) continue;
                if (!o.opened) return failure(CutError::BadPieces, kCutNoFrame, "piece " + std::to_string(o.idx) + " holds no frame");
                if (pm >= o.e + kDrainMs) {
                    const Failure f = finish(o, in);
                    if (f.failed()) return f;
                }
            }
            for (auto &op : outs_) {
                Out &o = *op;
                if (o.done || pm < o.s || pm >= o.e) continue;
                if (!o.opened) {
                    const Failure f = open_out(o, in, p);
                    if (f.failed()) return f;
                }
                const Failure f = put(o, in, true, p.data, p.size, p.pts, p.dts, p.dur, p.key);
                if (f.failed()) return f;
                break;
            }
        } else if (p.si == in.as) {
            const std::int64_t am = to_ms(p.pts, in.atb);
            std::int64_t ae = to_ms(p.pts + p.dur, in.atb);
            if (ae <= am) ae = am + 1;
            for (auto &op : outs_) {
                Out &o = *op;
                if (o.done || ae <= o.s || am >= o.e) continue;
                if (o.opened) {
                    const Failure f = put(o, in, false, p.data, p.size, p.pts, p.dts, p.dur, p.key);
                    if (f.failed()) return f;
                } else {
                    if (o.pending_bytes + p.size > kPendingCap) return failure(CutError::ReadFailed, kCutReadFailed, "too much sound before the first frame");
                    Pending a;
                    a.data.assign(p.data, p.data + p.size);
                    a.pts = p.pts;
                    a.dts = p.dts;
                    a.dur = p.dur;
                    a.key = p.key;
                    o.pending_bytes += p.size;
                    o.pending.push_back(std::move(a));
                }
            }
        }
        bool all_done = true, any_open = false;
        Out *next = nullptr;
        for (auto &op : outs_) {
            all_done = all_done && op->done;
            any_open = any_open || (op->opened && !op->done);
            if (!op->done && !op->opened && !next) next = op.get();
        }
        if (all_done) break;
        /* a long gap before the next piece: skipped by a seek */
        if (!any_open && next && next->s != kOpenLo && last_v != kOpenLo && next->s - kSeekMarginMs > last_v + kGapSeekMs) {
            in.seek_ms(next->s - kSeekMarginMs);
            last_v = kOpenLo;
        }
    }
    /* the end of the file: the pieces still open end here */
    for (auto &op : outs_) {
        Out &o = *op;
        if (o.done) continue;
        if (!o.opened) return failure(CutError::BadPieces, kCutNoFrame, "piece " + std::to_string(o.idx) + " holds no frame");
        const Failure f = finish(o, in);
        if (f.failed()) return f;
    }
    return Failure();
}

} // namespace

std::string edit_temp_name(const std::string &result_name)
{
    const std::size_t dot = result_name.find_last_of('.');
    if (dot == std::string::npos || dot == 0) return "." + result_name + ".edit";
    return "." + result_name.substr(0, dot) + ".edit" + result_name.substr(dot);
}

CutResult run_cut(const CutEnv &env, const CutRequest &req, const std::function<void(const CutProgress &)> &progress, const std::atomic<bool> *cancel)
{
    CutJob job(env, req, progress, cancel);
    return job.run();
}

} // namespace vhs
