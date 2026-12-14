/*
 * SPDX-License-Identifier: MIT
 *
 * VHS tests, 0.8.0 (Edit, report 065 task E3), group `editcut`: the cut engine (core/edit/cut.hpp) on real files made with
 * the build box's FFmpeg (6.1 in WSL): MJPEG MKV with AAC (16 kHz mono and 48 kHz stereo) carrying a "clap" (a white frame
 * and a tone burst at one instant), one with dropped frames, a time-lapse MKV (30 fps, no sound) and H.264 fragmented MP4
 * with AAC from libx264. Cuts at several points: frame counts, first and last frames (by their bytes), the sound's edges, the
 * clap in sync, key-frame snapping, multi-piece, a one-frame and a zero-length piece; cancel, ENOSPC and EIO injected, the
 * floor reached, too little space, the source changed (before and during), refusals, progress, a worker thread. Every
 * failure must leave no temporary and the source unchanged.
 */
#include "check.hpp"

#include "edit/cut.hpp"
#include "edit/plan.hpp"
#include "edit/texts.hpp"
#include "modes/formats.hpp"
#include "record/av_libs.hpp"
#include "record/mkv_writer.hpp"
#include "record/pixconv.hpp"
#include "record/video_encoder.hpp"
#include "scenes/fileops.hpp"
#include "scenes/index.hpp"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>
#include <thread>

using namespace vhs;

namespace {

/* ------------------------------------------------------------------------------------------------ fixtures */

/* A tiny JPEG the engine's read-back accepts (SOI, a COM with the frame's number, a SOF0, EOI): nothing decodes it, the
 * frame is found again by its bytes. The clap frame says WHITE. */
std::vector<std::uint8_t> jpeg_frame(int i, bool white, int w = 64, int h = 48)
{
    char com[32];
    std::snprintf(com, sizeof com, "F=%06d%s", i, white ? " WHITE" : "");
    const std::size_t cl = std::strlen(com);
    std::vector<std::uint8_t> d = {0xFF, 0xD8, 0xFF, 0xFE, static_cast<std::uint8_t>((cl + 2) >> 8), static_cast<std::uint8_t>(cl + 2)};
    d.insert(d.end(), com, com + cl);
    const std::uint8_t sof[] = {0xFF, 0xC0, 0x00, 0x11, 0x08, static_cast<std::uint8_t>(h >> 8), static_cast<std::uint8_t>(h), static_cast<std::uint8_t>(w >> 8),
                                static_cast<std::uint8_t>(w), 0x03, 0x01, 0x22, 0x00, 0x02, 0x11, 0x01, 0x03, 0x11, 0x01};
    d.insert(d.end(), sof, sof + sizeof sof);
    d.push_back(0xFF);
    d.push_back(0xD9);
    return d;
}

int frame_id(const std::vector<std::uint8_t> &d)
{
    for (std::size_t i = 0; i + 8 < d.size(); ++i)
        if (d[i] == 'F' && d[i + 1] == '=') return std::atoi(reinterpret_cast<const char *>(&d[i + 2]));
    return -1;
}

/* The AAC packets of `total_ms` of silence with a 1 kHz burst (100 ms) at clap_ms (< 0: none). */
std::vector<EncodedAudio> tone(const AvLibs &av, int rate, int ch, std::int64_t total_ms, std::int64_t clap_ms)
{
    AacEncoder enc;
    std::string err;
    std::vector<EncodedAudio> out;
    if (!enc.open(av, rate, ch, &err)) return out;
    const std::size_t n = static_cast<std::size_t>(rate * total_ms / 1000);
    std::vector<std::int16_t> pcm(n * static_cast<std::size_t>(ch), 0);
    if (clap_ms >= 0) {
        const std::size_t a = static_cast<std::size_t>(rate * clap_ms / 1000), b = std::min(n, a + static_cast<std::size_t>(rate / 10));
        for (std::size_t i = a; i < b; ++i)
            for (int c = 0; c < ch; ++c)
                pcm[i * static_cast<std::size_t>(ch) + static_cast<std::size_t>(c)] = static_cast<std::int16_t>(12000 * std::sin(2 * 3.14159265358979 * 1000 * static_cast<double>(i - a) / rate));
    }
    enc.push(pcm.data(), n);
    enc.finish();
    EncodedAudio ea;
    while (enc.pop(ea)) out.push_back(ea);
    return out;
}

/* An MJPEG MKV as a recording writes it: frame i at i x 1000 / fps ms (the `drop` frames left out), AAC at rate / ch (0: none). */
bool make_mjpeg(const AvLibs &av, const std::string &path, int frames, int fps, int rate, int ch, int clap, const std::vector<int> &drop = {})
{
    std::vector<EncodedAudio> audio;
    const std::int64_t total = static_cast<std::int64_t>(frames) * 1000 / fps + 100;
    if (rate > 0) audio = tone(av, rate, ch, total, clap >= 0 ? static_cast<std::int64_t>(clap) * 1000 / fps : -1);
    AacEncoder enc;
    std::string err;
    if (rate > 0 && !enc.open(av, rate, ch, &err)) return false;
    MkvMuxer m;
    VideoFormat vf;
    vf.w = 64;
    vf.h = 48;
    vf.fps = fps;
    if (!m.open(av, path, vf, rate > 0 ? &enc : nullptr, &err)) return false;
    std::size_t ai = 0;
    auto audio_ms = [&](std::size_t k) { return rescale(audio[k].pts, 1000, rate); };
    for (int i = 0; i < frames; ++i) {
        const std::int64_t pts = static_cast<std::int64_t>(i) * 1000 / fps;
        while (ai < audio.size() && audio_ms(ai) <= pts) {
            m.write_audio(audio[ai].data.data(), audio[ai].data.size(), audio_ms(ai), rescale(audio[ai].duration, 1000, rate));
            ++ai;
        }
        if (std::find(drop.begin(), drop.end(), i) != drop.end()) continue;
        const std::vector<std::uint8_t> f = jpeg_frame(i, i == clap);
        if (m.write_video(f.data(), f.size(), pts, 1000 / fps, true) < 0) return false;
    }
    for (; ai < audio.size(); ++ai) m.write_audio(audio[ai].data.data(), audio[ai].data.size(), audio_ms(ai), rescale(audio[ai].duration, 1000, rate));
    return m.close(&err) == 0;
}

/* H.264 (libx264, a key frame a second, no B-frames) in a fragmented MP4 with 16 kHz mono AAC; the clap frame is white. */
bool make_h264(const AvLibs &av, const std::string &path, int frames, int clap)
{
    const int fps = 30;
    H264Encoder enc;
    EncoderPlan plan;
    plan.enc = EncKind::Software;
    plan.ffname = "libx264";
    plan.preset = "ultrafast";
    plan.crf = 30;
    std::string err;
    if (!enc.open(av, plan, FrameSrc::I420, 160, 96, fps, &err)) return false;
    AacEncoder aenc;
    if (!aenc.open(av, 16000, 1, &err)) return false;
    const std::vector<EncodedAudio> audio = tone(av, 16000, 1, static_cast<std::int64_t>(frames) * 1000 / fps + 100, static_cast<std::int64_t>(clap) * 1000 / fps);
    MkvMuxer m;
    VideoFormat vf;
    vf.codec = VideoCodec::H264;
    vf.w = 160;
    vf.h = 96;
    vf.fps = fps;
    if (!m.open(av, path, vf, &aenc, &err, enc.context(), &enc.headers())) return false;
    std::size_t ai = 0;
    auto audio_ms = [&](std::size_t k) { return rescale(audio[k].pts, 1000, 16000); };
    auto put_video = [&](const EncodedVideo &ev) {
        while (ai < audio.size() && audio_ms(ai) <= ev.pts_ms) {
            m.write_audio(audio[ai].data.data(), audio[ai].data.size(), audio_ms(ai), rescale(audio[ai].duration, 1000, 16000));
            ++ai;
        }
        m.write_video(ev.data.data(), ev.data.size(), ev.pts_ms, ev.dur_ms, ev.key);
    };
    EncodedVideo ev;
    for (int i = 0; i < frames; ++i) {
        I420Dst dst;
        if (enc.frame_planes(dst) != 0) return false;
        const int luma = i == clap ? 235 : 40 + (i % 8) * 4;
        for (int y = 0; y < 96; ++y) std::memset(dst.y + y * dst.ys, luma, 160);
        for (int y = 0; y < 48; ++y) {
            std::memset(dst.u + y * dst.us, 128, 80);
            std::memset(dst.v + y * dst.vs, 128, 80);
        }
        if (enc.submit(i) < 0) return false;
        while (enc.pop(ev)) put_video(ev);
    }
    enc.finish();
    while (enc.pop(ev)) put_video(ev);
    for (; ai < audio.size(); ++ai) m.write_audio(audio[ai].data.data(), audio[ai].data.size(), audio_ms(ai), rescale(audio[ai].duration, 1000, 16000));
    return m.close(&err) >= 0;
}

/* ------------------------------------------------------------------------------------------------ reading a file */

struct Pk {
    bool video = false;
    std::int64_t ms = 0, end_ms = 0;
    bool key = false;
    std::vector<std::uint8_t> data;
};

struct Rd {
    bool ok = false;
    std::vector<Pk> v, a; /* video, sound, in file order */
};

Rd read_all(const AvLibs &av, const std::string &path)
{
    Rd rd;
    av::FormatContext *ic = nullptr;
    if (av.open_input(&ic, path.c_str(), nullptr, nullptr) < 0 || !ic) return rd;
    av.find_stream_info(ic, nullptr);
    const unsigned n = av.fmt_nb_streams(ic);
    std::vector<int> kind(n);
    std::vector<av::Rational> tb(n);
    for (unsigned i = 0; i < n; ++i) {
        kind[i] = av.at<int>(av.stream_par(av.fmt_stream(ic, i)), av.off.par_codec_type);
        tb[i] = av.stream_time_base(av.fmt_stream(ic, i));
    }
    av::Packet *pkt = av.packet_alloc();
    while (av.read_frame(ic, pkt) >= 0) {
        const int si = av.at<int>(pkt, av.off.pkt_stream_index);
        if (si >= 0 && static_cast<unsigned>(si) < n && (kind[si] == av::kMediaVideo || kind[si] == av::kMediaAudio)) {
            Pk p;
            p.video = kind[si] == av::kMediaVideo;
            const std::int64_t pts = av.at<std::int64_t>(pkt, av.off.pkt_pts);
            const std::int64_t dur = av.at<std::int64_t>(pkt, av.off.pkt_duration);
            const av::Rational t = tb[static_cast<std::size_t>(si)];
            p.ms = rescale(pts, static_cast<std::int64_t>(t.num) * 1000, t.den);
            p.end_ms = rescale(pts + dur, static_cast<std::int64_t>(t.num) * 1000, t.den);
            p.key = (av.at<int>(pkt, av.off.pkt_flags) & av::kPktKey) != 0;
            const std::uint8_t *d = av.at<std::uint8_t *>(pkt, av.off.pkt_data);
            p.data.assign(d, d + av.at<int>(pkt, av.off.pkt_size));
            (p.video ? rd.v : rd.a).push_back(std::move(p));
        }
        av.packet_unref(pkt);
    }
    av.packet_free(&pkt);
    av.close_input(&ic);
    std::sort(rd.v.begin(), rd.v.end(), [](const Pk &x, const Pk &y) { return x.ms < y.ms; });
    std::sort(rd.a.begin(), rd.a.end(), [](const Pk &x, const Pk &y) { return x.ms < y.ms; });
    rd.ok = true;
    return rd;
}

/* The first decoded sample of the tone burst (ms on the file's timeline), -1 when none: the clap's sound. */
std::int64_t tone_onset_ms(const AvLibs &av, const std::string &path)
{
    av::FormatContext *ic = nullptr;
    if (av.open_input(&ic, path.c_str(), nullptr, nullptr) < 0 || !ic) return -1;
    av.find_stream_info(ic, nullptr);
    int as = -1;
    av::Rational tb{1, 1000};
    av::CodecParameters *par = nullptr;
    for (unsigned i = 0; i < av.fmt_nb_streams(ic) && as < 0; ++i) {
        par = av.stream_par(av.fmt_stream(ic, i));
        if (av.at<int>(par, av.off.par_codec_type) == av::kMediaAudio) {
            as = static_cast<int>(i);
            tb = av.stream_time_base(av.fmt_stream(ic, i));
        }
    }
    std::int64_t onset = -1;
    if (as >= 0) {
        const av::Codec *c = av.find_decoder(av.at<int>(par, av.off.par_codec_id));
        av::CodecContext *dec = c ? av.alloc_context(c) : nullptr;
        if (dec && av.parameters_to_context(dec, par) >= 0 && av.open2(dec, c, nullptr) >= 0) {
            av::Packet *pkt = av.packet_alloc();
            av::Frame *fr = av.frame_alloc();
            while (onset < 0 && av.read_frame(ic, pkt) >= 0) {
                if (av.at<int>(pkt, av.off.pkt_stream_index) == as && av.send_packet(dec, pkt) >= 0) {
                    while (onset < 0 && av.receive_frame(dec, fr) >= 0) {
                        const int ns = av.at<int>(fr, av.off.frame_nb_samples);
                        const int rate = av.at<int>(fr, av.off.frame_sample_rate);
                        const std::int64_t pts = av.at<std::int64_t>(fr, av.off.frame_pts);
                        const float *x = reinterpret_cast<const float *>(av.at<std::uint8_t *>(fr, av.off.frame_data));
                        for (int i = 0; i < ns && onset < 0 && x && rate > 0; ++i)
                            if (std::fabs(x[i]) > 0.15f) onset = rescale(pts, static_cast<std::int64_t>(tb.num) * 1000, tb.den) + static_cast<std::int64_t>(i) * 1000 / rate;
                    }
                }
                av.packet_unref(pkt);
            }
            av.frame_free(&fr);
            av.packet_free(&pkt);
        }
        if (dec) av.free_codec_context(&dec);
    }
    av.close_input(&ic);
    return onset;
}

/* the clap's sound minus its picture (ms), in a file; picture found by its bytes */
bool clap_offset(const AvLibs &av, const std::string &path, const std::vector<std::uint8_t> &clap_bytes, std::int64_t &off)
{
    const Rd rd = read_all(av, path);
    std::int64_t v = -1;
    for (const Pk &p : rd.v)
        if (p.data == clap_bytes) v = p.ms;
    const std::int64_t a = tone_onset_ms(av, path);
    if (v < 0 || a < 0) return false;
    off = a - v;
    return true;
}

/* ------------------------------------------------------------------------------------------------ the seams */

/* posix_file_ops() with the free space and the source's stat under the test's control */
class TestOps : public FileOps {
public:
    FileOps &real = posix_file_ops();
    std::atomic<std::int64_t> free_bytes{-1}; /* -1: the real one */
    std::string watch;                        /* stat of this path ... */
    int stat_calls = 0, change_from = -1;     /* ... from this call on reports another mtime */

    int open(const std::string &p, int f, int m) override { return real.open(p, f, m); }
    int close(int fd) override { return real.close(fd); }
    ssize_t write(int fd, const void *b, size_t n) override { return real.write(fd, b, n); }
    ssize_t pwrite(int fd, const void *b, size_t n, uint64_t o) override { return real.pwrite(fd, b, n, o); }
    ssize_t pread(int fd, void *b, size_t n, uint64_t o) override { return real.pread(fd, b, n, o); }
    int fdatasync(int fd) override { return real.fdatasync(fd); }
    int fsync(int fd) override { return real.fsync(fd); }
    int ftruncate(int fd, uint64_t l) override { return real.ftruncate(fd, l); }
    int fstat(int fd, StatInfo &s) override { return real.fstat(fd, s); }
    int stat(const std::string &p, StatInfo &s) override
    {
        const int r = real.stat(p, s);
        if (p == watch && change_from >= 0 && stat_calls++ >= change_from) s.mtime += 7;
        return r;
    }
    int rename(const std::string &a, const std::string &b) override { return real.rename(a, b); }
    int unlink(const std::string &p) override { return real.unlink(p); }
    int mkdir(const std::string &p) override { return real.mkdir(p); }
    int fsync_dir(const std::string &p) override { return real.fsync_dir(p); }
    int list_dir(const std::string &p, std::vector<std::string> &n) override { return real.list_dir(p, n); }
    int free_space(const std::string &p, uint64_t &avail) override
    {
        const std::int64_t f = free_bytes.load();
        if (f < 0) return real.free_space(p, avail);
        avail = static_cast<uint64_t>(f);
        return 0;
    }
};

/* a clock that moves 50 ms at every reading */
class StepClock : public Clock {
public:
    uint64_t t = 1000;
    uint64_t mono_ms() override { return t += 50; }
    int64_t wall_s() override { return 1800000000; }
    void sleep_ms(uint32_t) override {}
};

std::string slurp(const std::string &path)
{
    std::ifstream f(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

/* the folder's dot files that are temporaries of an edit */
int temporaries(const std::string &dir)
{
    std::vector<std::string> names;
    posix_file_ops().list_dir(dir, names);
    int n = 0;
    for (const std::string &s : names)
        if (!s.empty() && s[0] == '.' && s.find(".edit.") != std::string::npos) ++n;
    return n;
}

SourceFacts facts_of(const AvLibs &av, const std::string &path, SourceKind kind, const std::string &codec, const std::string &ext, int fps)
{
    SourceFacts f;
    f.name = path.substr(path.find_last_of('/') + 1);
    f.kind = kind;
    f.codec = codec;
    f.ext = ext;
    f.fps = fps;
    const SceneMeta m = probe_movie(av, path);
    f.w = m.w;
    f.h = m.h;
    f.duration_ms = m.duration_ms;
    StatInfo st;
    posix_file_ops().stat(path, st);
    f.size = st.size;
    f.keyframe_ms = kind == SourceKind::H264Mp4 || kind == SourceKind::ConvertedMp4 ? 1000 : 0;
    return f;
}

CutRequest request(const std::string &src, const SourceFacts &f, std::vector<Piece> pieces)
{
    CutRequest r;
    r.src_path = src;
    r.facts = f;
    StatInfo st;
    posix_file_ops().stat(src, st);
    r.src_mtime = st.mtime;
    r.pieces = std::move(pieces);
    r.floor_bytes = 0;
    for (std::size_t i = 0; i < r.pieces.size(); ++i) r.pieces[i].index = static_cast<int>(i) + 1;
    return r;
}

Piece piece(std::int64_t a, std::int64_t b)
{
    Piece p;
    p.start_ms = a;
    p.end_ms = b;
    return p;
}

/* the result file's frames: their ids (MJPEG) */
std::vector<int> ids_of(const Rd &rd)
{
    std::vector<int> ids;
    for (const Pk &p : rd.v) ids.push_back(frame_id(p.data));
    return ids;
}

bool consecutive(const std::vector<int> &ids, int first, int last)
{
    if (ids.empty() || ids.front() != first || ids.back() != last) return false;
    for (std::size_t i = 1; i < ids.size(); ++i)
        if (ids[i] != ids[i - 1] + 1) return false;
    return true;
}

/* ------------------------------------------------------------------------------------------------ MJPEG */

void mjpeg_cuts(const AvLibs &av)
{
    const std::string d = make_temp_dir("editcut");
    const std::string src = d + "/scene_014_20261114-185200.mkv";
    /* 90 frames at 30 fps (3 s), 16 kHz mono, the clap at frame 45 */
    CHECK(make_mjpeg(av, src, 90, 30, 16000, 1, 45));
    const Rd in = read_all(av, src);
    CHECK(in.ok && in.v.size() == 90u);
    if (in.v.size() != 90u) {
        rm_tree(d);
        return;
    }
    std::vector<std::int64_t> V;
    for (const Pk &p : in.v) V.push_back(p.ms);
    const std::string before = slurp(src);
    const SourceFacts f = facts_of(av, src, SourceKind::MjpegMkv, "MJPEG", "mkv", 30);
    CHECK(f.duration_ms > 2900);
    std::int64_t src_clap = 0;
    CHECK(clap_offset(av, src, jpeg_frame(45, true), src_clap));
    std::fprintf(stderr, "editcut: the source's clap: sound - picture = %lld ms\n", static_cast<long long>(src_clap));

    /* 1. a trim [V15, V75): 60 frames, frame-exact, the sound within one AAC frame (64 ms) of the edges, the clap in sync */
    {
        int calls = 0;
        CutProgress last;
        const CutResult r = run_cut(CutEnv{&av, nullptr, nullptr, nullptr}, request(src, f, {piece(V[15], V[75])}), [&](const CutProgress &p) {
            ++calls;
            last = p;
        });
        CHECK(r.ok);
        CHECK_EQ(r.detail, std::string());
        CHECK_EQ(r.pieces.size(), 1u);
        if (r.ok && r.pieces.size() == 1) {
            const CutPiece &c = r.pieces[0];
            CHECK_EQ(c.name, std::string("scene_014_20261114-185200-cut1.mkv"));
            CHECK_EQ(c.temp_path, d + "/.scene_014_20261114-185200-cut1.edit.mkv");
            CHECK_EQ(c.frames, 60);
            CHECK_EQ(c.src_start_ms, V[15]);
            CHECK_EQ(c.last_frame_ms, V[74] - V[15]);
            CHECK(c.has_sound && c.sound_head_ms <= 0 && c.sound_head_ms > -64);
            CHECK(c.sound_end_ms >= c.duration_ms - 34 && c.sound_end_ms < c.duration_ms + 64);
            CHECK_EQ(c.tl_frames, 0);
            const Rd out = read_all(av, c.temp_path);
            CHECK(consecutive(ids_of(out), 15, 74));
            CHECK(!out.v.empty() && out.v.front().key);
            if (!out.v.empty()) CHECK_EQ(out.v.back().ms - out.v.front().ms, V[74] - V[15]);
            if (!out.v.empty() && !out.a.empty()) CHECK(out.a.front().ms - out.v.front().ms > -64 && out.a.front().ms <= out.v.front().ms);
            std::int64_t off = 0;
            CHECK(clap_offset(av, c.temp_path, jpeg_frame(45, true), off));
            std::fprintf(stderr, "editcut: MJPEG 16 kHz trim: the clap's sound - picture = %lld ms (source %lld)\n", static_cast<long long>(off),
                         static_cast<long long>(src_clap));
            CHECK(std::llabs(off - src_clap) <= 64); /* report 065 6.2: in sync within one AAC frame */
            CHECK(std::llabs(off - src_clap) <= 2);  /* in fact: the same packets, the same offsets */
            const SceneMeta pm = probe_movie(av, c.temp_path);
            CHECK(pm.ok && pm.codec == "MJPEG" && pm.w == 64 && pm.h == 48);
            /* the file's duration: from the first sound (one AAC frame before the first frame at most) to the last end */
            const std::int64_t span = std::max(c.duration_ms, c.sound_end_ms) - std::min<std::int64_t>(0, c.sound_head_ms);
            CHECK_NEAR(pm.duration_ms, span, 64); /* the muxer's own rounding of the sound's priming: 2124 for 2112 on FFmpeg 6.1 */
            CHECK(pm.duration_ms >= 2000 && pm.duration_ms <= 2000 + 3 * 64);
            StatInfo st;
            CHECK(posix_file_ops().stat(c.temp_path, st) == 0 && st.size == c.bytes);
        }
        CHECK(calls >= 2);
        CHECK_EQ(last.bytes_done, last.bytes_total);
        CHECK_EQ(last.pieces, 1);
        CHECK(last.phase == CutPhase::Checking);
        if (r.ok) posix_file_ops().unlink(r.pieces[0].temp_path);
    }

    /* 2. three pieces through the EditModel (Start, two Splits, End): contiguous frames, one reader */
    {
        EditModel m(f);
        CHECK(m.set_start(V[9]) == EditRefusal::None);
        CHECK(m.split(V[30]) == EditRefusal::None);
        CHECK(m.split(V[60]) == EditRefusal::None);
        CHECK(m.set_end(V[84]) == EditRefusal::None);
        const std::vector<Piece> ps = m.pieces();
        CHECK_EQ(ps.size(), 3u);
        std::vector<CutProgress> seen;
        const CutResult r = run_cut(CutEnv{&av, nullptr, nullptr, nullptr}, request(src, f, ps), [&](const CutProgress &p) { seen.push_back(p); });
        CHECK(r.ok);
        CHECK_EQ(r.pieces.size(), 3u);
        if (r.ok && r.pieces.size() == 3) {
            CHECK_EQ(r.pieces[0].frames, 21);
            CHECK_EQ(r.pieces[1].frames, 30);
            CHECK_EQ(r.pieces[2].frames, 25);
            CHECK(consecutive(ids_of(read_all(av, r.pieces[0].temp_path)), 9, 29));
            CHECK(consecutive(ids_of(read_all(av, r.pieces[1].temp_path)), 30, 59));
            CHECK(consecutive(ids_of(read_all(av, r.pieces[2].temp_path)), 60, 84));
            CHECK_EQ(r.pieces[2].name, std::string("scene_014_20261114-185200-cut3.mkv"));
            /* the sound around a split goes to both sides: each piece's sound covers its frames */
            for (const CutPiece &c : r.pieces) CHECK(c.sound_head_ms <= 0 && c.sound_head_ms > -64 && c.sound_end_ms >= c.duration_ms - 34);
            /* the clap (frame 45) is in piece 2 */
            std::int64_t off = 0;
            CHECK(clap_offset(av, r.pieces[1].temp_path, jpeg_frame(45, true), off));
            CHECK(std::llabs(off - src_clap) <= 2);
            for (const CutPiece &c : r.pieces) posix_file_ops().unlink(c.temp_path);
        }
        int max_piece = 0;
        for (const CutProgress &p : seen) {
            max_piece = std::max(max_piece, p.piece);
            CHECK(p.pieces == 3 && p.bytes_done <= p.bytes_total);
        }
        CHECK_EQ(max_piece, 3);
    }

    /* 3. a one-frame piece (Start and End on one frame) */
    {
        EditModel m(f);
        CHECK(m.set_start(V[45]) == EditRefusal::None);
        CHECK(m.set_end(V[45]) == EditRefusal::None);
        const CutResult r = run_cut(CutEnv{&av, nullptr, nullptr, nullptr}, request(src, f, m.pieces()));
        CHECK(r.ok);
        if (r.ok) {
            CHECK_EQ(r.pieces[0].frames, 1);
            CHECK_EQ(r.pieces[0].last_frame_ms, 0);
            CHECK(consecutive(ids_of(read_all(av, r.pieces[0].temp_path)), 45, 45));
            posix_file_ops().unlink(r.pieces[0].temp_path);
        }
    }

    /* 4. a zero-length piece and a piece between two frames: refused, nothing written */
    {
        CutResult r = run_cut(CutEnv{&av, nullptr, nullptr, nullptr}, request(src, f, {piece(V[20], V[20])}));
        CHECK(!r.ok && r.error == CutError::BadPieces);
        CHECK_EQ(r.text, std::string(kCutNoFrame));
        r = run_cut(CutEnv{&av, nullptr, nullptr, nullptr}, request(src, f, {piece(V[20] + 5, V[20] + 20)}));
        CHECK(!r.ok && r.error == CutError::BadPieces);
        r = run_cut(CutEnv{&av, nullptr, nullptr, nullptr}, request(src, f, {piece(V[20], V[40]), piece(V[30], V[50])}));
        CHECK(!r.ok && r.error == CutError::BadPieces);
        r = run_cut(CutEnv{&av, nullptr, nullptr, nullptr}, request(src, f, {}));
        CHECK(!r.ok && r.error == CutError::BadPieces);
        CHECK_EQ(temporaries(d), 0);
    }

    /* 5. from the scene's start and to its end: the sound before the first frame and after the last stays */
    {
        const CutResult r = run_cut(CutEnv{&av, nullptr, nullptr, nullptr}, request(src, f, {piece(0, V[30]), piece(V[30], f.duration_ms)}));
        CHECK(r.ok);
        if (r.ok) {
            CHECK_EQ(r.pieces[0].frames, 30);
            CHECK_EQ(r.pieces[1].frames, 60);
            CHECK(consecutive(ids_of(read_all(av, r.pieces[1].temp_path)), 30, 89));
            /* the source's own head: its first sound packet relative to its first frame */
            const std::int64_t src_head = in.a.empty() ? 0 : in.a.front().ms - in.v.front().ms;
            CHECK_EQ(r.pieces[0].sound_head_ms, src_head);
            const std::int64_t src_tail = in.a.empty() ? 0 : in.a.back().end_ms - in.v.front().ms;
            CHECK_EQ(r.pieces[1].sound_end_ms + (V[30] - V[0]), src_tail);
            for (const CutPiece &c : r.pieces) posix_file_ops().unlink(c.temp_path);
        }
    }

    /* 6. given names; a worker thread */
    {
        CutRequest q = request(src, f, {piece(V[10], V[20])});
        q.names = {"scene_014_20261114-185200-cut7.mkv"};
        CutResult r;
        std::thread t([&] { r = run_cut(CutEnv{&av, nullptr, nullptr, nullptr}, q); });
        t.join();
        CHECK(r.ok);
        if (r.ok) {
            CHECK_EQ(r.pieces[0].temp_path, d + "/.scene_014_20261114-185200-cut7.edit.mkv");
            CHECK_EQ(r.pieces[0].frames, 10);
            posix_file_ops().unlink(r.pieces[0].temp_path);
        }
    }

    /* 7. the names skip taken ones (a final name, or a temporary left by a kill) */
    {
        write_file(d + "/scene_014_20261114-185200-cut1.mkv", "x");
        write_file(d + "/.scene_014_20261114-185200-cut2.edit.mkv", "x");
        const CutResult r = run_cut(CutEnv{&av, nullptr, nullptr, nullptr}, request(src, f, {piece(V[10], V[20])}));
        CHECK(r.ok);
        if (r.ok) {
            CHECK_EQ(r.pieces[0].name, std::string("scene_014_20261114-185200-cut3.mkv"));
            posix_file_ops().unlink(r.pieces[0].temp_path);
        }
        posix_file_ops().unlink(d + "/scene_014_20261114-185200-cut1.mkv");
        posix_file_ops().unlink(d + "/.scene_014_20261114-185200-cut2.edit.mkv");
    }

    /* ---- failures: every one leaves no temporary and the source as it was */

    /* 8. cancel in the middle of piece 2 of 2 (piece 1 finished and checked: removed as well) */
    {
        std::atomic<bool> cancel{false};
        CutEnv env{&av, nullptr, nullptr, nullptr};
        env.write_fault = [&](int pc, std::uint64_t bytes) {
            if (pc == 1 && bytes > 200) cancel = true;
            return 0;
        };
        const CutResult r = run_cut(env, request(src, f, {piece(V[5], V[40]), piece(V[40], V[80])}), nullptr, &cancel);
        CHECK(!r.ok && r.error == CutError::Cancelled);
        CHECK(r.text.empty() && r.pieces.empty());
        CHECK_EQ(temporaries(d), 0);
        /* cancelled from another thread while it runs */
        std::atomic<bool> c2{false};
        std::atomic<bool> started{false};
        CutEnv slow{&av, nullptr, nullptr, nullptr};
        slow.write_fault = [&](int, std::uint64_t) {
            started = true;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            return 0;
        };
        CutResult r2;
        std::thread t([&] { r2 = run_cut(slow, request(src, f, {piece(0, f.duration_ms)}), nullptr, &c2); });
        CHECK(wait_for(5000, [&] { return started.load(); }));
        c2 = true;
        t.join();
        CHECK(!r2.ok && r2.error == CutError::Cancelled);
        CHECK_EQ(temporaries(d), 0);
    }

    /* 9. ENOSPC in piece 2 (piece 1 removed too), EIO in piece 1 */
    {
        CutEnv env{&av, nullptr, nullptr, nullptr};
        env.write_fault = [](int pc, std::uint64_t bytes) { return pc == 1 && bytes > 300 ? -ENOSPC : 0; };
        CutResult r = run_cut(env, request(src, f, {piece(V[5], V[40]), piece(V[40], V[80])}));
        CHECK(!r.ok && r.error == CutError::DiskFull);
        CHECK_EQ(r.text, std::string(kCutDiskFull));
        CHECK_EQ(temporaries(d), 0);
        env.write_fault = [](int, std::uint64_t bytes) { return bytes > 100 ? -EIO : 0; };
        r = run_cut(env, request(src, f, {piece(V[5], V[40])}));
        CHECK(!r.ok && r.error == CutError::WriteFailed);
        CHECK_EQ(r.text, std::string(kCutWriteFailed));
        CHECK_EQ(temporaries(d), 0);
    }

    /* 10. the floor reached while writing (read every second), and too little space before the first write */
    {
        TestOps ops;
        StepClock clock;
        CutEnv env{&av, &ops, &clock, nullptr};
        ops.free_bytes = 10ll << 30;
        env.write_fault = [&](int, std::uint64_t bytes) {
            if (bytes > 400) ops.free_bytes = 100ll << 20;
            return 0;
        };
        CutRequest q = request(src, f, {piece(V[5], V[80])});
        q.floor_bytes = 500ull << 20;
        CutResult r = run_cut(env, q);
        CHECK(!r.ok && r.error == CutError::DiskFull);
        CHECK_EQ(r.text, std::string(kCutDiskFull));
        CHECK_EQ(temporaries(d), 0);
        /* before the first write: the plan's need (the kept bytes + 10 % and the floor) against the free space */
        TestOps ops2;
        CutEnv env2{&av, &ops2, &clock, nullptr};
        const std::uint64_t need = edit_space_need(q.facts, V[80] - V[5], q.floor_bytes);
        ops2.free_bytes = static_cast<std::int64_t>(need);
        r = run_cut(env2, q);
        CHECK(r.ok); /* exactly enough */
        if (r.ok) posix_file_ops().unlink(r.pieces[0].temp_path);
        ops2.free_bytes = static_cast<std::int64_t>(need) - 1;
        r = run_cut(env2, q);
        CHECK(!r.ok && r.error == CutError::NoSpace);
        CHECK_EQ(r.text, space_short_text(static_cast<std::int64_t>(need) - 1, need));
        CHECK(r.text.find(" free, ") != std::string::npos && r.text.find(" needed.") != std::string::npos);
        CHECK_EQ(temporaries(d), 0);
    }

    /* 11. the source changed: before (its size or mtime is not the facts'), and while it was being read */
    {
        CutRequest q = request(src, f, {piece(V[5], V[40])});
        q.facts.size += 1;
        CutResult r = run_cut(CutEnv{&av, nullptr, nullptr, nullptr}, q);
        CHECK(!r.ok && r.error == CutError::SourceChanged);
        CHECK_EQ(r.text, std::string(kCutSourceChanged));
        q = request(src, f, {piece(V[5], V[40])});
        q.src_mtime -= 100;
        r = run_cut(CutEnv{&av, nullptr, nullptr, nullptr}, q);
        CHECK(!r.ok && r.error == CutError::SourceChanged);
        TestOps ops;
        ops.watch = src;
        ops.change_from = 1; /* the first stat (the start) as it was, the last one (the end) changed */
        r = run_cut(CutEnv{&av, &ops, nullptr, nullptr}, request(src, f, {piece(V[5], V[40]), piece(V[40], V[60])}));
        CHECK(!r.ok && r.error == CutError::SourceChanged);
        CHECK_EQ(temporaries(d), 0);
    }

    /* 12. refusals: damaged, in the queue, unsupported, no FFmpeg */
    {
        SourceFacts g = f;
        g.damaged = true;
        CutResult r = run_cut(CutEnv{&av, nullptr, nullptr, nullptr}, request(src, g, {piece(V[5], V[40])}));
        CHECK(!r.ok && r.error == CutError::Refused && r.text == kEditDamaged);
        g = f;
        g.in_queue = true;
        r = run_cut(CutEnv{&av, nullptr, nullptr, nullptr}, request(src, g, {piece(V[5], V[40])}));
        CHECK(!r.ok && r.error == CutError::Refused && r.text == kEditInQueue);
        g = f;
        g.kind = SourceKind::Unsupported;
        r = run_cut(CutEnv{&av, nullptr, nullptr, nullptr}, request(src, g, {piece(V[5], V[40])}));
        CHECK(!r.ok && r.error == CutError::Refused && r.text == kEditUnsupported);
        g = f;
        g.kind = SourceKind::H264Mp4; /* the facts say H.264, the file is MJPEG */
        r = run_cut(CutEnv{&av, nullptr, nullptr, nullptr}, request(src, g, {piece(V[5], V[40])}));
        CHECK(!r.ok && r.error == CutError::Refused);
        r = run_cut(CutEnv{nullptr, nullptr, nullptr, nullptr}, request(src, f, {piece(V[5], V[40])}));
        CHECK(!r.ok && r.error == CutError::ReadFailed);
        CHECK_EQ(temporaries(d), 0);
    }

    CHECK(slurp(src) == before); /* the source was only ever read */
    rm_tree(d);
}

/* 48 kHz stereo (21.3 ms AAC frames), dropped frames, a time-lapse */
void mjpeg_more(const AvLibs &av)
{
    const std::string d = make_temp_dir("editcut2");
    /* 48 kHz stereo, frames 40-49 dropped (a gap of 333 ms) */
    const std::string src = d + "/scene_020_nodate.mkv";
    std::vector<int> drop;
    for (int i = 40; i < 50; ++i) drop.push_back(i);
    CHECK(make_mjpeg(av, src, 90, 30, 48000, 2, 60, drop));
    const Rd in = read_all(av, src);
    CHECK_EQ(in.v.size(), 80u);
    if (in.v.size() == 80u) {
        const SourceFacts f = facts_of(av, src, SourceKind::MjpegMkv, "MJPEG", "mkv", 30);
        std::int64_t src_clap = 0;
        CHECK(clap_offset(av, src, jpeg_frame(60, true), src_clap));
        /* [frame 30, frame 70): ids 30-39 and 50-69, 30 frames; the gap is kept as it was (timestamps copied) */
        const std::int64_t a = in.v[30].ms, b = in.v[60].ms; /* index 60 in the file is frame 70 */
        const CutResult r = run_cut(CutEnv{&av, nullptr, nullptr, nullptr}, request(src, f, {piece(a, b)}));
        CHECK(r.ok);
        if (r.ok) {
            const CutPiece &c = r.pieces[0];
            CHECK_EQ(c.frames, 30);
            const Rd out = read_all(av, c.temp_path);
            const std::vector<int> ids = ids_of(out);
            CHECK(ids.size() == 30u && ids.front() == 30 && ids[9] == 39 && ids[10] == 50 && ids.back() == 69);
            if (out.v.size() == 30u) CHECK_EQ(out.v[10].ms - out.v[9].ms, in.v[40].ms - in.v[39].ms);
            CHECK(c.sound_head_ms <= 0 && c.sound_head_ms > -22);
            CHECK(c.sound_end_ms >= c.duration_ms - 34 && c.sound_end_ms < c.duration_ms + 22);
            std::int64_t off = 0;
            CHECK(clap_offset(av, c.temp_path, jpeg_frame(60, true), off));
            std::fprintf(stderr, "editcut: MJPEG 48 kHz stereo cut: the clap's sound - picture = %lld ms (source %lld)\n", static_cast<long long>(off),
                         static_cast<long long>(src_clap));
            CHECK(std::llabs(off - src_clap) <= 22);
        }
    }

    /* a time-lapse: 30 fps, no sound; the result carries its frames */
    const std::string tl = d + "/scene_021_nodate.mkv";
    CHECK(make_mjpeg(av, tl, 60, 30, 0, 0, -1));
    const Rd tin = read_all(av, tl);
    CHECK(tin.v.size() == 60u && tin.a.empty());
    if (tin.v.size() == 60u) {
        SourceFacts f = facts_of(av, tl, SourceKind::TimelapseMkv, "MJPEG", "mkv", 30);
        f.tl_frames = 60;
        EditModel m(f);
        CHECK(m.set_start(tin.v[15].ms) == EditRefusal::None);
        CHECK(m.split(tin.v[30].ms) == EditRefusal::None);
        const std::vector<Piece> ps = m.pieces();
        const CutResult r = run_cut(CutEnv{&av, nullptr, nullptr, nullptr}, request(tl, f, ps));
        CHECK(r.ok);
        if (r.ok) {
            CHECK_EQ(r.pieces.size(), 2u);
            CHECK_EQ(r.pieces[0].tl_frames, 15);
            CHECK_EQ(r.pieces[1].tl_frames, 30);
            CHECK_EQ(r.pieces[0].tl_frames, ps[0].frames); /* the plan's count agrees with the file's */
            CHECK_EQ(r.pieces[1].tl_frames, ps[1].frames);
            CHECK(!r.pieces[0].has_sound && r.pieces[0].audio_packets == 0);
            CHECK(consecutive(ids_of(read_all(av, r.pieces[1].temp_path)), 30, 59));
        }
    }
    rm_tree(d);
}

/* ------------------------------------------------------------------------------------------------ H.264 */

void h264_cuts(const AvLibs &av)
{
    if (!av.find_encoder_by_name("libx264")) {
        SKIP("editcut: this FFmpeg has no libx264 (the H.264 cuts)");
        return;
    }
    const std::string d = make_temp_dir("editcut3");
    const std::string src = d + "/scene_030_20261213-100000.mp4";
    /* 150 frames (5 s), a key frame a second, 16 kHz mono, the clap at frame 75 (2.5 s) */
    CHECK(make_h264(av, src, 150, 75));
    const Rd in = read_all(av, src);
    CHECK_EQ(in.v.size(), 150u);
    if (in.v.size() != 150u) {
        rm_tree(d);
        return;
    }
    const std::string before = slurp(src);
    std::vector<std::int64_t> V, keys;
    for (const Pk &p : in.v) {
        V.push_back(p.ms);
        if (p.key) keys.push_back(p.ms);
    }
    CHECK(keys.size() >= 5u);
    auto key_at_or_before = [&](std::int64_t t) {
        std::int64_t k = keys.front();
        for (std::int64_t x : keys)
            if (x <= t) k = x;
        return k;
    };
    auto index_of = [&](std::int64_t ms) { return static_cast<int>(std::lower_bound(V.begin(), V.end(), ms) - V.begin()); };
    const SourceFacts f = facts_of(av, src, SourceKind::H264Mp4, "H.264", "mp4", 30);
    std::int64_t src_clap = 0;
    const std::vector<std::uint8_t> clap = in.v[75].data;
    CHECK(clap_offset(av, src, clap, src_clap));

    /* 1. a piece from a frame between two key frames: it starts at the key frame before; the end is any frame */
    {
        const std::int64_t a = V[45], b = V[105];
        const CutResult r = run_cut(CutEnv{&av, nullptr, nullptr, nullptr}, request(src, f, {piece(a, b)}));
        CHECK(r.ok);
        CHECK_EQ(r.detail, std::string());
        if (r.ok) {
            const CutPiece &c = r.pieces[0];
            const std::int64_t k = key_at_or_before(a);
            CHECK(k < a);
            CHECK_EQ(c.src_start_ms, k);
            CHECK_EQ(c.frames, 105 - index_of(k));
            CHECK_EQ(c.name, std::string("scene_030_20261213-100000-cut1.mp4"));
            CHECK_EQ(c.temp_path, d + "/.scene_030_20261213-100000-cut1.edit.mp4");
            const Rd out = read_all(av, c.temp_path);
            CHECK(!out.v.empty() && out.v.front().key);
            /* the same packets, in order */
            bool same = out.v.size() == static_cast<std::size_t>(c.frames);
            for (std::size_t i = 0; same && i < out.v.size(); ++i) same = out.v[i].data == in.v[static_cast<std::size_t>(index_of(k)) + i].data;
            CHECK(same);
            int out_keys = 0;
            for (const Pk &p : out.v) out_keys += p.key;
            int in_keys = 0;
            for (int i = index_of(k); i < 105; ++i) in_keys += in.v[static_cast<std::size_t>(i)].key;
            CHECK_EQ(out_keys, in_keys);
            CHECK(c.has_sound && c.sound_head_ms <= 0 && c.sound_head_ms > -64);
            std::int64_t off = 0;
            CHECK(clap_offset(av, c.temp_path, clap, off));
            std::fprintf(stderr, "editcut: H.264 MP4 cut: the clap's sound - picture = %lld ms (source %lld)\n", static_cast<long long>(off),
                         static_cast<long long>(src_clap));
            CHECK(std::llabs(off - src_clap) <= 64);
            const SceneMeta pm = probe_movie(av, c.temp_path);
            CHECK(pm.ok && pm.codec == "H.264" && pm.w == 160 && pm.h == 96);
            posix_file_ops().unlink(c.temp_path);
        }
    }

    /* 2. the model's marks (the real key frames known): Start, a Split and End snap to key frames; two pieces */
    {
        SourceFacts g = f;
        g.keyframes = keys;
        EditModel m(g);
        CHECK(m.set_start(V[40]) == EditRefusal::None);
        CHECK(m.split(V[80]) == EditRefusal::None);
        CHECK(m.set_end(V[130]) == EditRefusal::None);
        const std::vector<Piece> ps = m.pieces();
        CHECK_EQ(ps.size(), 2u);
        const CutResult r = run_cut(CutEnv{&av, nullptr, nullptr, nullptr}, request(src, g, ps));
        CHECK(r.ok);
        if (r.ok && ps.size() == 2) {
            CHECK_EQ(r.pieces[0].src_start_ms, key_at_or_before(V[40]));
            CHECK_EQ(r.pieces[1].src_start_ms, key_at_or_before(V[80]));
            CHECK_EQ(r.pieces[0].frames, index_of(key_at_or_before(V[80])) - index_of(key_at_or_before(V[40])));
            /* End keeps its key frame as the last frame */
            CHECK_EQ(r.pieces[1].src_start_ms + r.pieces[1].last_frame_ms, key_at_or_before(V[130]));
            for (const CutPiece &c : r.pieces) {
                const Rd out = read_all(av, c.temp_path);
                CHECK(!out.v.empty() && out.v.front().key);
                posix_file_ops().unlink(c.temp_path);
            }
        }
    }

    /* 3. the engine snaps by itself (marks not on key frames, the model's nominal grid): the pieces stay contiguous */
    {
        const CutResult r = run_cut(CutEnv{&av, nullptr, nullptr, nullptr}, request(src, f, {piece(V[50], V[85]), piece(V[85], V[140])}));
        CHECK(r.ok);
        if (r.ok) {
            const std::int64_t k1 = key_at_or_before(V[50]), k2 = key_at_or_before(V[85]);
            CHECK_EQ(r.pieces[0].src_start_ms, k1);
            CHECK_EQ(r.pieces[1].src_start_ms, k2);
            CHECK_EQ(r.pieces[0].frames, index_of(k2) - index_of(k1));
            CHECK_EQ(r.pieces[1].frames, 140 - index_of(k2));
            CHECK_EQ(r.pieces[0].src_end_ms, k2);
            for (const CutPiece &c : r.pieces) posix_file_ops().unlink(c.temp_path);
        }
    }

    /* 4. two pieces on one key frame: refused with the key-frame words; nothing written */
    {
        const std::int64_t k = key_at_or_before(V[50]);
        const CutResult r = run_cut(CutEnv{&av, nullptr, nullptr, nullptr}, request(src, f, {piece(k + 40, k + 200), piece(k + 200, k + 600)}));
        CHECK(!r.ok && r.error == CutError::BadPieces);
        CHECK_EQ(r.text, std::string(kEditTooCloseKey));
        CHECK_EQ(temporaries(d), 0);
    }

    /* 5. ENOSPC in an MP4 piece; cancel */
    {
        CutEnv env{&av, nullptr, nullptr, nullptr};
        env.write_fault = [](int, std::uint64_t bytes) { return bytes > 2000 ? -ENOSPC : 0; };
        CutResult r = run_cut(env, request(src, f, {piece(V[30], V[120])}));
        CHECK(!r.ok && r.error == CutError::DiskFull);
        std::atomic<bool> cancel{false};
        env.write_fault = [&](int, std::uint64_t bytes) {
            if (bytes > 1000) cancel = true;
            return 0;
        };
        r = run_cut(env, request(src, f, {piece(V[30], V[120])}), nullptr, &cancel);
        CHECK(!r.ok && r.error == CutError::Cancelled);
        CHECK_EQ(temporaries(d), 0);
    }

    CHECK(slurp(src) == before);
    rm_tree(d);
}

} // namespace

void test_edit_cut()
{
    CHECK_EQ(edit_temp_name("scene_014_20261114-185200-cut1.mkv"), std::string(".scene_014_20261114-185200-cut1.edit.mkv"));
    CHECK_EQ(edit_temp_name("clip-h264-cut2.mp4"), std::string(".clip-h264-cut2.edit.mp4"));
    std::string why;
    const AvLibs *avp = real_av_libs(&why);
    if (!avp) {
        SKIP(("editcut: the cut engine needs FFmpeg's libraries (" + why + ")").c_str());
        return;
    }
    mjpeg_cuts(*avp);
    mjpeg_more(*avp);
    h264_cuts(*avp);
}
