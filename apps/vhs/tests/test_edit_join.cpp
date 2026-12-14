/*
 * SPDX-License-Identifier: MIT
 *
 * VHS tests, 0.8.0 (Merge, report 065 task E4), group `editjoin`: the join engine (core/edit/join.hpp) on real files made with
 * the build box's FFmpeg (6.1 in WSL), as the `editcut` group makes them: MJPEG MKV with and without AAC (16 kHz mono, 48 kHz
 * stereo) whose scenes each carry a "clap" (a white frame and a tone burst at one instant) and some a late or early sound,
 * time-lapse MKV (30 fps, no sound), H.264 fragmented MP4 with AAC from libx264. Joins of two, three and four scenes: frame
 * counts, the frames' bytes in order, durations that add up, timestamps that rise strictly, the claps in sync at every join
 * (by the timestamps, and played back to back: within half an AAC frame, not growing over 3 joins), the silent fill and its
 * AudioSpecificConfig, the split rule at a lowered limit (MKV and MP4), one-frame scenes, every refusal (format, size, frame
 * rate, sound, extradata, damaged, unreadable, the files disagreeing with the row's facts), cancel in the middle of a scene,
 * ENOSPC and EIO, the floor, too little space, a source changed before and during. Every failure must leave no temporary and
 * the sources unchanged.
 */
#include "check.hpp"

#include "edit/join.hpp"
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
#include <thread>

using namespace vhs;

namespace {

/* ------------------------------------------------------------------------------------------------ fixtures */

/* A tiny JPEG the read-back accepts (SOI, a COM with the frame's id, a SOF0, EOI); the clap frame says WHITE. */
std::vector<std::uint8_t> jpeg_frame(int id, bool white, int w = 64, int h = 48)
{
    char com[32];
    std::snprintf(com, sizeof com, "F=%06d%s", id, white ? " WHITE" : "");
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

bool is_white(const std::vector<std::uint8_t> &d)
{
    const char *w = "WHITE";
    return std::search(d.begin(), d.end(), w, w + 5) != d.end();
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

struct Mj {
    int frames = 60, fps = 30, rate = 16000, ch = 1, clap = -1, first_id = 0, w = 64, h = 48;
    std::int64_t audio_from_ms = INT64_MIN, audio_to_ms = INT64_MAX; /* the sound packets kept: a late start, an early end */
};

/* An MJPEG MKV as a recording writes it: frame i at i x 1000 / fps ms with the id first_id + i, AAC at rate / ch (0: none). */
bool make_mjpeg(const AvLibs &av, const std::string &path, const Mj &o)
{
    std::vector<EncodedAudio> audio;
    const std::int64_t total = static_cast<std::int64_t>(o.frames) * 1000 / o.fps + 100;
    if (o.rate > 0) audio = tone(av, o.rate, o.ch, total, o.clap >= 0 ? static_cast<std::int64_t>(o.clap) * 1000 / o.fps : -1);
    AacEncoder enc;
    std::string err;
    if (o.rate > 0 && !enc.open(av, o.rate, o.ch, &err)) return false;
    MkvMuxer m;
    VideoFormat vf;
    vf.w = o.w;
    vf.h = o.h;
    vf.fps = o.fps;
    if (!m.open(av, path, vf, o.rate > 0 ? &enc : nullptr, &err)) return false;
    std::size_t ai = 0;
    auto audio_ms = [&](std::size_t k) { return rescale(audio[k].pts, 1000, o.rate); };
    auto put_audio = [&](std::size_t k) {
        const std::int64_t t = audio_ms(k);
        if (t < o.audio_from_ms || t >= o.audio_to_ms) return;
        m.write_audio(audio[k].data.data(), audio[k].data.size(), t, rescale(audio[k].duration, 1000, o.rate));
    };
    for (int i = 0; i < o.frames; ++i) {
        const std::int64_t pts = static_cast<std::int64_t>(i) * 1000 / o.fps;
        while (ai < audio.size() && audio_ms(ai) <= pts) put_audio(ai++);
        const std::vector<std::uint8_t> f = jpeg_frame(o.first_id + i, i == o.clap, o.w, o.h);
        if (m.write_video(f.data(), f.size(), pts, 1000 / o.fps, true) < 0) return false;
    }
    for (; ai < audio.size(); ++ai) put_audio(ai);
    return m.close(&err) == 0;
}

/* H.264 (libx264, a key frame a second, no B-frames) in a fragmented MP4 with 16 kHz mono AAC; the clap frame is white. */
bool make_h264(const AvLibs &av, const std::string &path, int frames, int clap, const char *preset = "ultrafast", int shade = 0)
{
    const int fps = 30;
    H264Encoder enc;
    EncoderPlan plan;
    plan.enc = EncKind::Software;
    plan.ffname = "libx264";
    plan.preset = preset;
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
        const int luma = i == clap ? 235 : 40 + shade + (i % 8) * 4;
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
    std::int64_t pts = 0;  /* the stream's time base */
    double ms = 0, end_ms = 0;
    bool key = false;
    std::vector<std::uint8_t> data;
};

struct Rd {
    bool ok = false;
    std::vector<Pk> v, a; /* in file order */
    std::vector<std::uint8_t> asc;
    int rate = 0;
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
        av::CodecParameters *par = av.stream_par(av.fmt_stream(ic, i));
        kind[i] = av.at<int>(par, av.off.par_codec_type);
        tb[i] = av.stream_time_base(av.fmt_stream(ic, i));
        if (kind[i] == av::kMediaAudio) {
            const std::uint8_t *e = av.at<std::uint8_t *>(par, av.off.par_extradata);
            const int es = av.at<int>(par, av.off.par_extradata_size);
            if (e && es > 0) rd.asc.assign(e, e + es);
        }
    }
    av::Packet *pkt = av.packet_alloc();
    while (av.read_frame(ic, pkt) >= 0) {
        const int si = av.at<int>(pkt, av.off.pkt_stream_index);
        if (si >= 0 && static_cast<unsigned>(si) < n && (kind[si] == av::kMediaVideo || kind[si] == av::kMediaAudio)) {
            Pk p;
            const std::int64_t pts = av.at<std::int64_t>(pkt, av.off.pkt_pts);
            const std::int64_t dur = av.at<std::int64_t>(pkt, av.off.pkt_duration);
            const av::Rational t = tb[static_cast<std::size_t>(si)];
            p.pts = pts;
            p.ms = static_cast<double>(pts) * t.num * 1000.0 / t.den;
            p.end_ms = static_cast<double>(pts + dur) * t.num * 1000.0 / t.den;
            p.key = (av.at<int>(pkt, av.off.pkt_flags) & av::kPktKey) != 0;
            const std::uint8_t *d = av.at<std::uint8_t *>(pkt, av.off.pkt_data);
            p.data.assign(d, d + av.at<int>(pkt, av.off.pkt_size));
            (kind[si] == av::kMediaVideo ? rd.v : rd.a).push_back(std::move(p));
        }
        av.packet_unref(pkt);
    }
    av.packet_free(&pkt);
    av.close_input(&ic);
    rd.ok = true;
    return rd;
}

bool rising(const std::vector<Pk> &ps)
{
    for (std::size_t i = 1; i < ps.size(); ++i)
        if (!(ps[i].pts > ps[i - 1].pts)) return false;
    return true;
}

/* The tone bursts of a file's sound: where each starts by the timestamps (the decoded frame's pts) and played back to back
 * (the first sound packet's time + 1024 samples for every packet before it). ms. */
struct Onset {
    double ts = 0, b2b = 0;
};

std::vector<Onset> onsets(const AvLibs &av, const std::string &path)
{
    std::vector<Onset> out;
    const Rd rd = read_all(av, path);
    av::FormatContext *ic = nullptr;
    if (rd.a.empty() || av.open_input(&ic, path.c_str(), nullptr, nullptr) < 0 || !ic) return out;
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
    const av::Codec *c = as >= 0 ? av.find_decoder(av.at<int>(par, av.off.par_codec_id)) : nullptr;
    av::CodecContext *dec = c ? av.alloc_context(c) : nullptr;
    if (dec && av.parameters_to_context(dec, par) >= 0 && av.open2(dec, c, nullptr) >= 0) {
        av::Packet *pkt = av.packet_alloc();
        av::Frame *fr = av.frame_alloc();
        double quiet_ms = 1e9; /* the quiet before a burst */
        while (av.read_frame(ic, pkt) >= 0) {
            if (av.at<int>(pkt, av.off.pkt_stream_index) == as && av.send_packet(dec, pkt) >= 0) {
                while (av.receive_frame(dec, fr) >= 0) {
                    const int ns = av.at<int>(fr, av.off.frame_nb_samples);
                    const int rate = av.at<int>(fr, av.off.frame_sample_rate);
                    const std::int64_t fpts = av.at<std::int64_t>(fr, av.off.frame_pts);
                    const float *x = reinterpret_cast<const float *>(av.at<std::uint8_t *>(fr, av.off.frame_data));
                    if (!x || rate <= 0) continue;
                    /* its packet: the one with the frame's pts (its place in the file's order) */
                    std::size_t idx = 0;
                    for (std::size_t k = 0; k < rd.a.size(); ++k)
                        if (rd.a[k].pts == fpts) {
                            idx = k;
                            break;
                        }
                    const double base_ts = static_cast<double>(fpts) * tb.num * 1000.0 / tb.den;
                    const double base_b2b = rd.a.front().ms + static_cast<double>(idx) * 1024.0 * 1000.0 / rate;
                    for (int i = 0; i < ns; ++i) {
                        const float v = std::fabs(x[i]);
                        /* a burst: a loud sample after 150 ms without one (the sine's own zero crossings do not count) */
                        if (v > 0.15f) {
                            if (quiet_ms >= 150) out.push_back(Onset{base_ts + i * 1000.0 / rate, base_b2b + i * 1000.0 / rate});
                            quiet_ms = 0;
                        } else {
                            quiet_ms += 1000.0 / rate;
                        }
                    }
                }
            }
            av.packet_unref(pkt);
        }
        av.frame_free(&fr);
        av.packet_free(&pkt);
    }
    if (dec) av.free_codec_context(&dec);
    av.close_input(&ic);
    return out;
}

/* the white frames' times (ms), in order */
std::vector<double> claps(const Rd &rd)
{
    std::vector<double> c;
    for (const Pk &p : rd.v)
        if (is_white(p.data)) c.push_back(p.ms);
    return c;
}

/* ------------------------------------------------------------------------------------------------ the seams */

class TestOps : public FileOps {
public:
    FileOps &real = posix_file_ops();
    std::atomic<std::int64_t> free_bytes{-1};
    std::string watch;
    int stat_calls = 0, change_from = -1;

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

int temporaries(const std::string &dir)
{
    std::vector<std::string> names;
    posix_file_ops().list_dir(dir, names);
    int n = 0;
    for (const std::string &s : names)
        if (!s.empty() && s[0] == '.' && s.find(".merge.") != std::string::npos) ++n;
    return n;
}

/* The row's facts as the scenes worker would give them: the kind, the size, and the join facts read by the engine's probe. */
SourceFacts facts_of(const AvLibs &av, const std::string &path, SourceKind kind, int tl_frames = 0)
{
    SourceFacts f;
    f.name = path.substr(path.find_last_of('/') + 1);
    f.kind = kind;
    f.tl_frames = tl_frames;
    std::string why;
    CHECK(probe_join_facts(av, path, f, &why));
    f.kind = kind;
    const SceneMeta m = probe_movie(av, path);
    f.duration_ms = m.duration_ms;
    StatInfo st;
    posix_file_ops().stat(path, st);
    f.size = st.size;
    f.keyframe_ms = kind == SourceKind::H264Mp4 || kind == SourceKind::ConvertedMp4 ? 1000 : 0;
    return f;
}

JoinSource source(const std::string &path, const SourceFacts &f)
{
    JoinSource s;
    s.path = path;
    s.facts = f;
    StatInfo st;
    posix_file_ops().stat(path, st);
    s.mtime = st.mtime;
    return s;
}

JoinRequest request(std::vector<JoinSource> scenes, const std::string &name = "scene_099_20261213-153000.mkv")
{
    JoinRequest q;
    q.scenes = std::move(scenes);
    q.name = name;
    q.floor_bytes = 0;
    return q;
}

void remove_parts(const JoinResult &r)
{
    for (const JoinPart &p : r.parts) posix_file_ops().unlink(p.temp_path);
}

std::vector<int> ids_of(const Rd &rd)
{
    std::vector<int> ids;
    for (const Pk &p : rd.v) ids.push_back(frame_id(p.data));
    return ids;
}

std::vector<int> range_ids(int first, int n)
{
    std::vector<int> v;
    for (int i = 0; i < n; ++i) v.push_back(first + i);
    return v;
}

/* the frames of the scenes, in order */
std::vector<int> concat(std::initializer_list<std::vector<int>> parts)
{
    std::vector<int> v;
    for (const auto &p : parts) v.insert(v.end(), p.begin(), p.end());
    return v;
}

/* ------------------------------------------------------------------------------------------------ MJPEG */

/* two scenes, 16 kHz mono: the basics */
void join_two(const AvLibs &av)
{
    const std::string d = make_temp_dir("editjoin");
    const std::string a = d + "/scene_001_20261213-100000.mkv", b = d + "/scene_002_20261213-100100.mkv";
    Mj o;
    o.frames = 60;
    o.clap = 30;
    o.first_id = 1000;
    CHECK(make_mjpeg(av, a, o));
    o.frames = 45;
    o.clap = 20;
    o.first_id = 2000;
    CHECK(make_mjpeg(av, b, o));
    const std::string ba = slurp(a), bb = slurp(b);
    const Rd ra = read_all(av, a), rb = read_all(av, b);
    CHECK(ra.v.size() == 60u && rb.v.size() == 45u);
    const SourceFacts fa = facts_of(av, a, SourceKind::MjpegMkv), fb = facts_of(av, b, SourceKind::MjpegMkv);
    CHECK(fa.fps == 30 && fa.sound.codec == "AAC" && fa.sound.rate == 16000 && fa.sound.channels == 1 && fa.joinable_known);
    CHECK(join_reason(fa, fb).ok());

    std::vector<JoinProgress> seen;
    const JoinResult r = run_join(JoinEnv{&av, nullptr, nullptr, nullptr}, request({source(a, fa), source(b, fb)}),
                                  [&](const JoinProgress &p) { seen.push_back(p); });
    CHECK(r.ok);
    CHECK_EQ(r.detail, std::string());
    CHECK_EQ(r.parts.size(), 1u);
    if (r.ok && r.parts.size() == 1u) {
        const JoinPart &p = r.parts[0];
        CHECK_EQ(p.name, std::string("scene_099_20261213-153000.mkv"));
        CHECK_EQ(p.temp_path, d + "/.scene_099_20261213-153000.merge.mkv");
        CHECK_EQ(p.frames, 105);
        CHECK_EQ(r.frames, 105);
        CHECK_EQ(p.tl_frames, 0);
        CHECK(p.has_sound && p.audio_packets > 0);
        const Rd out = read_all(av, p.temp_path);
        CHECK(ids_of(out) == concat({range_ids(1000, 60), range_ids(2000, 45)}));
        CHECK(rising(out.v) && rising(out.a));
        CHECK(!out.v.empty() && out.v.front().key);
        CHECK(out.asc == ra.asc && !out.asc.empty()); /* the AudioSpecificConfig is the scenes' */
        /* scene 2 starts where scene 1's video ends (its last frame + its duration): the durations add up */
        const double end1 = ra.v.back().end_ms - ra.v.front().ms;
        if (out.v.size() == 105u) {
            CHECK_NEAR(out.v[60].ms - out.v[0].ms, end1, 0.5);
            CHECK_NEAR(out.v[104].ms - out.v[60].ms, rb.v.back().ms - rb.v.front().ms, 0.5);
            CHECK_NEAR(static_cast<double>(p.duration_ms), end1 + (rb.v.back().end_ms - rb.v.front().ms), 1);
        }
        CHECK_EQ(r.scenes.size(), 2u);
        if (r.scenes.size() == 2u) {
            CHECK_EQ(r.scenes[0].frames, 60);
            CHECK_EQ(r.scenes[1].frames, 45);
            CHECK_EQ(r.scenes[0].start_ms, 0);
            CHECK_NEAR(static_cast<double>(r.scenes[1].start_ms), end1, 1);
            CHECK(r.scenes[1].audio_dropped >= 1); /* scene 2's priming (and the packet under scene 1's tail) */
            CHECK(std::fabs(r.scenes[1].sync_ms) <= 32.5);
        }
        /* the claps: by the timestamps exact, back to back within half a frame */
        const std::vector<Onset> so_a = onsets(av, a), so_b = onsets(av, b), oo = onsets(av, p.temp_path);
        const std::vector<double> ca = claps(ra), cb = claps(rb), co = claps(out);
        CHECK(so_a.size() == 1u && so_b.size() == 1u && oo.size() == 2u && co.size() == 2u);
        if (so_a.size() == 1u && so_b.size() == 1u && oo.size() == 2u && co.size() == 2u) {
            const double src_a = so_a[0].ts - ca[0], src_b = so_b[0].ts - cb[0];
            std::fprintf(stderr, "editjoin: two scenes: clap 1 %.1f ms (source %.1f), clap 2 %.1f / back to back %.1f ms (source %.1f), sync %.1f\n",
                         oo[0].ts - co[0], src_a, oo[1].ts - co[1], oo[1].b2b - co[1], src_b, r.scenes[1].sync_ms);
            CHECK_NEAR(oo[0].ts - co[0], src_a, 2);
            CHECK_NEAR(oo[1].ts - co[1], src_b, 2);
            CHECK_NEAR(oo[1].b2b - co[1] - (so_b[0].b2b - cb[0]), r.scenes[1].sync_ms, 2);
            CHECK(std::fabs(oo[1].b2b - co[1] - (so_b[0].b2b - cb[0])) <= 32 + 2);
        }
        const SceneMeta pm = probe_movie(av, p.temp_path);
        CHECK(pm.ok && pm.codec == "MJPEG" && pm.w == 64 && pm.h == 48);
        const std::int64_t span = std::max(p.duration_ms, p.sound_end_ms) - std::min<std::int64_t>(0, p.sound_head_ms);
        CHECK_NEAR(pm.duration_ms, span, 64);
        StatInfo st;
        CHECK(posix_file_ops().stat(p.temp_path, st) == 0 && st.size == p.bytes);
    }
    /* progress: scene 1 then 2, bytes done never over the total, equal at the end, the last phase Checking */
    int max_scene = 0;
    for (const JoinProgress &p : seen) {
        max_scene = std::max(max_scene, p.scene);
        CHECK(p.scenes == 2 && p.bytes_done <= p.bytes_total && p.part == 1);
    }
    CHECK_EQ(max_scene, 2);
    CHECK(!seen.empty() && seen.back().bytes_done == seen.back().bytes_total && seen.back().phase == JoinPhase::Checking);
    remove_parts(r);

    /* a worker thread; the order picked is kept (b before a) */
    {
        JoinResult r2;
        const JoinRequest q = request({source(b, fb), source(a, fa)});
        std::thread t([&] { r2 = run_join(JoinEnv{&av, nullptr, nullptr, nullptr}, q); });
        t.join();
        CHECK(r2.ok);
        if (r2.ok) {
            CHECK(ids_of(read_all(av, r2.parts[0].temp_path)) == concat({range_ids(2000, 45), range_ids(1000, 60)}));
            remove_parts(r2);
        }
    }
    CHECK(slurp(a) == ba && slurp(b) == bb);
    CHECK_EQ(temporaries(d), 0);
    rm_tree(d);
}

/* four scenes (3 joins), 16 kHz mono, one with a late sound and one whose sound ends early: the silent fill; the claps in sync by
 * the timestamps, and back to back within half a frame at every join, not growing */
void join_four_sync(const AvLibs &av)
{
    const std::string d = make_temp_dir("editjoin2");
    std::vector<std::string> paths;
    std::vector<SourceFacts> facts;
    const int frames[] = {61, 52, 47, 58};
    const int clap[] = {30, 35, 15, 29};
    for (int k = 0; k < 4; ++k) {
        paths.push_back(d + "/scene_01" + std::to_string(k) + "_nodate.mkv");
        Mj o;
        o.frames = frames[k];
        o.clap = clap[k];
        o.first_id = (k + 1) * 1000;
        if (k == 1) o.audio_from_ms = 300;                                   /* its sound starts 300 ms late */
        if (k == 2) o.audio_to_ms = static_cast<std::int64_t>(frames[k]) * 1000 / 30 - 400; /* ends 400 ms early */
        CHECK(make_mjpeg(av, paths.back(), o));
        facts.push_back(facts_of(av, paths.back(), SourceKind::MjpegMkv));
    }
    std::vector<JoinSource> src;
    for (int k = 0; k < 4; ++k) src.push_back(source(paths[static_cast<std::size_t>(k)], facts[static_cast<std::size_t>(k)]));
    const JoinResult r = run_join(JoinEnv{&av, nullptr, nullptr, nullptr}, request(src));
    CHECK(r.ok);
    CHECK_EQ(r.detail, std::string());
    if (r.ok) {
        const JoinPart &p = r.parts[0];
        CHECK_EQ(p.frames, 61 + 52 + 47 + 58);
        const Rd out = read_all(av, p.temp_path);
        CHECK(ids_of(out) == concat({range_ids(1000, 61), range_ids(2000, 52), range_ids(3000, 47), range_ids(4000, 58)}));
        CHECK(rising(out.v) && rising(out.a));
        CHECK(p.silent_packets >= 5); /* scene 2's late start: about 300 ms of silence; scene 4 after scene 3's early end: about 400 */
        CHECK(r.scenes[1].silent_added >= 3 && r.scenes[3].silent_added >= 4);
        const std::vector<Onset> oo = onsets(av, p.temp_path);
        const std::vector<double> co = claps(out);
        CHECK(oo.size() == 4u && co.size() == 4u);
        double worst = 0;
        for (std::size_t k = 0; k < 4 && oo.size() == 4u && co.size() == 4u; ++k) {
            const Rd rs = read_all(av, paths[k]);
            const std::vector<Onset> so = onsets(av, paths[k]);
            const std::vector<double> cs = claps(rs);
            CHECK(so.size() == 1u && cs.size() == 1u);
            if (so.size() != 1u || cs.size() != 1u) continue;
            const double ts_err = (oo[k].ts - co[k]) - (so[0].ts - cs[0]);
            const double b2b_err = (oo[k].b2b - co[k]) - (so[0].b2b - cs[0]);
            std::fprintf(stderr, "editjoin: four scenes: clap %zu: timestamps %+.1f ms, back to back %+.1f ms (the engine's sync %+.1f), %d silent, %d dropped\n",
                         k + 1, ts_err, b2b_err, r.scenes[k].sync_ms, r.scenes[k].silent_added, r.scenes[k].audio_dropped);
            CHECK(std::fabs(ts_err) <= 2);
            CHECK(std::fabs(b2b_err) <= 32 + 2); /* half a 64 ms frame, at every join: it does not add up */
            CHECK_NEAR(b2b_err, r.scenes[k].sync_ms, 2);
            worst = std::max(worst, std::fabs(b2b_err));
        }
        CHECK(worst <= 34);
        remove_parts(r);
    }
    CHECK_EQ(temporaries(d), 0);
    rm_tree(d);
}

/* 48 kHz stereo (21.3 ms frames in a 1 ms time base), three scenes */
void join_48k(const AvLibs &av)
{
    const std::string d = make_temp_dir("editjoin3");
    std::vector<JoinSource> src;
    std::vector<std::string> paths;
    for (int k = 0; k < 3; ++k) {
        paths.push_back(d + "/scene_02" + std::to_string(k) + "_nodate.mkv");
        Mj o;
        o.frames = 40 + 7 * k;
        o.rate = 48000;
        o.ch = 2;
        o.clap = 20;
        o.first_id = (k + 1) * 1000;
        if (k == 2) o.audio_from_ms = 100;
        CHECK(make_mjpeg(av, paths.back(), o));
        src.push_back(source(paths.back(), facts_of(av, paths.back(), SourceKind::MjpegMkv)));
    }
    CHECK(src[0].facts.sound.rate == 48000 && src[0].facts.sound.channels == 2);
    const JoinResult r = run_join(JoinEnv{&av, nullptr, nullptr, nullptr}, request(src));
    CHECK(r.ok);
    if (r.ok) {
        const Rd out = read_all(av, r.parts[0].temp_path);
        CHECK_EQ(r.parts[0].frames, 40 + 47 + 54);
        CHECK(rising(out.v) && rising(out.a));
        CHECK(out.asc == read_all(av, paths[0]).asc);
        const std::vector<Onset> oo = onsets(av, r.parts[0].temp_path);
        const std::vector<double> co = claps(out);
        CHECK(oo.size() == 3u && co.size() == 3u);
        for (std::size_t k = 0; k < 3 && oo.size() == 3u && co.size() == 3u; ++k) {
            const std::vector<Onset> so = onsets(av, paths[k]);
            const std::vector<double> cs = claps(read_all(av, paths[k]));
            if (so.size() != 1u || cs.size() != 1u) {
                CHECK(false);
                continue;
            }
            const double ts_err = (oo[k].ts - co[k]) - (so[0].ts - cs[0]);
            const double b2b_err = (oo[k].b2b - co[k]) - (so[0].b2b - cs[0]);
            std::fprintf(stderr, "editjoin: 48 kHz stereo: clap %zu: timestamps %+.1f ms, back to back %+.1f ms\n", k + 1, ts_err, b2b_err);
            CHECK(std::fabs(ts_err) <= 2);
            CHECK(std::fabs(b2b_err) <= 10.7 + 2);
        }
        remove_parts(r);
    }
    rm_tree(d);
}

/* no sound, one-frame scenes, time-lapses */
void join_small(const AvLibs &av)
{
    const std::string d = make_temp_dir("editjoin4");
    /* one frame, 30 frames, one frame; no sound */
    const std::string a = d + "/scene_030_nodate.mkv", b = d + "/scene_031_nodate.mkv", c = d + "/scene_032_nodate.mkv";
    Mj o;
    o.rate = 0;
    o.frames = 1;
    o.first_id = 1000;
    CHECK(make_mjpeg(av, a, o));
    o.frames = 30;
    o.first_id = 2000;
    CHECK(make_mjpeg(av, b, o));
    o.frames = 1;
    o.first_id = 3000;
    CHECK(make_mjpeg(av, c, o));
    SourceFacts fa = facts_of(av, a, SourceKind::MjpegMkv), fb = facts_of(av, b, SourceKind::MjpegMkv), fc = facts_of(av, c, SourceKind::MjpegMkv);
    std::fprintf(stderr, "editjoin: a one-frame scene reads %d fps\n", fa.fps);
    if (fa.fps <= 0) fa.fps = fc.fps = 30; /* the row's fps when the file has no interval */
    CHECK(!fa.sound.present() && fb.fps == 30);
    JoinResult r = run_join(JoinEnv{&av, nullptr, nullptr, nullptr}, request({source(a, fa), source(b, fb), source(c, fc)}));
    CHECK(r.ok);
    CHECK_EQ(r.detail, std::string());
    if (r.ok) {
        CHECK_EQ(r.parts[0].frames, 32);
        CHECK(!r.parts[0].has_sound && r.parts[0].audio_packets == 0 && r.parts[0].silent_packets == 0);
        const Rd out = read_all(av, r.parts[0].temp_path);
        CHECK(ids_of(out) == concat({{1000}, range_ids(2000, 30), {3000}}));
        CHECK(rising(out.v) && out.a.empty());
        if (out.v.size() == 32u) {
            CHECK_NEAR(out.v[1].ms - out.v[0].ms, 33, 0.5); /* a one-frame scene lasts one frame */
            CHECK_NEAR(out.v[31].ms - out.v[30].ms, 33, 0.5);
        }
        remove_parts(r);
    }
    /* two one-frame scenes with sound */
    const std::string e = d + "/scene_033_nodate.mkv", f = d + "/scene_034_nodate.mkv";
    o = Mj();
    o.frames = 1;
    o.first_id = 5000;
    CHECK(make_mjpeg(av, e, o));
    o.first_id = 6000;
    CHECK(make_mjpeg(av, f, o));
    SourceFacts fe = facts_of(av, e, SourceKind::MjpegMkv), ff = facts_of(av, f, SourceKind::MjpegMkv);
    if (fe.fps <= 0) fe.fps = ff.fps = 30;
    r = run_join(JoinEnv{&av, nullptr, nullptr, nullptr}, request({source(e, fe), source(f, ff)}));
    CHECK(r.ok);
    CHECK_EQ(r.detail, std::string());
    if (r.ok) {
        CHECK_EQ(r.parts[0].frames, 2);
        CHECK(r.parts[0].has_sound);
        const Rd out = read_all(av, r.parts[0].temp_path);
        CHECK(ids_of(out) == std::vector<int>({5000, 6000}) && rising(out.a));
        remove_parts(r);
    }
    /* two time-lapses: their frames add up */
    const std::string t1 = d + "/scene_040_nodate.mkv", t2 = d + "/scene_041_nodate.mkv";
    o = Mj();
    o.rate = 0;
    o.frames = 45;
    o.first_id = 7000;
    CHECK(make_mjpeg(av, t1, o));
    o.frames = 20;
    o.first_id = 8000;
    CHECK(make_mjpeg(av, t2, o));
    r = run_join(JoinEnv{&av, nullptr, nullptr, nullptr},
                 request({source(t1, facts_of(av, t1, SourceKind::TimelapseMkv, 45)), source(t2, facts_of(av, t2, SourceKind::TimelapseMkv, 20))}));
    CHECK(r.ok);
    if (r.ok) {
        CHECK_EQ(r.parts[0].tl_frames, 65);
        CHECK_EQ(r.parts[0].frames, 65);
        remove_parts(r);
    }
    /* a time-lapse after a recording without sound: joins (30 fps, no sound), but the result is no time-lapse */
    r = run_join(JoinEnv{&av, nullptr, nullptr, nullptr},
                 request({source(b, fb), source(t2, facts_of(av, t2, SourceKind::TimelapseMkv, 20))}));
    CHECK(r.ok);
    if (r.ok) {
        CHECK_EQ(r.parts[0].tl_frames, 0);
        remove_parts(r);
    }
    CHECK_EQ(temporaries(d), 0);
    rm_tree(d);
}

/* the split rule at a lowered limit: parts _p2, _p3 ..., each from 0, the frames and the sound across them */
void join_split(const AvLibs &av)
{
    const std::string d = make_temp_dir("editjoin5");
    std::vector<JoinSource> src;
    std::uint64_t total = 0;
    for (int k = 0; k < 3; ++k) {
        const std::string p = d + "/scene_05" + std::to_string(k) + "_nodate.mkv";
        Mj o;
        o.frames = 60;
        o.clap = 30;
        o.first_id = (k + 1) * 1000;
        CHECK(make_mjpeg(av, p, o));
        src.push_back(source(p, facts_of(av, p, SourceKind::MjpegMkv)));
        for (const Pk &x : read_all(av, p).v) total += x.data.size();
        for (const Pk &x : read_all(av, p).a) total += x.data.size();
    }
    JoinEnv env{&av, nullptr, nullptr, nullptr};
    env.split_margin = 0;
    JoinRequest q = request(src);
    q.split_bytes = total / 4 + 1;
    const JoinResult r = run_join(env, q);
    CHECK(r.ok);
    CHECK_EQ(r.detail, std::string());
    std::fprintf(stderr, "editjoin: split at %llu of %llu packet bytes: %zu parts\n", static_cast<unsigned long long>(q.split_bytes),
                 static_cast<unsigned long long>(total), r.parts.size());
    CHECK(r.parts.size() >= 4u);
    if (r.ok) {
        std::vector<int> ids;
        int frames = 0;
        for (std::size_t i = 0; i < r.parts.size(); ++i) {
            const JoinPart &p = r.parts[i];
            CHECK_EQ(p.index, static_cast<int>(i) + 1);
            const std::string want = i == 0 ? std::string("scene_099_20261213-153000.mkv") : "scene_099_20261213-153000_p" + std::to_string(i + 1) + ".mkv";
            CHECK_EQ(p.name, want);
            CHECK_EQ(p.temp_path, d + "/." + want.substr(0, want.size() - 4) + ".merge.mkv");
            const Rd out = read_all(av, p.temp_path);
            CHECK(!out.v.empty() && out.v.front().key && rising(out.v) && rising(out.a));
            std::uint64_t bytes = 0;
            for (const Pk &x : out.v) bytes += x.data.size();
            for (const Pk &x : out.a) bytes += x.data.size();
            CHECK(bytes <= q.split_bytes + 1200); /* the limit, give or take the sound written after the last frame's check (two tone packets) */
            CHECK(p.has_sound && std::llabs(p.sound_head_ms) <= 64);
            CHECK(p.sound_end_ms >= p.duration_ms - 64); /* the sound before the split stayed in this part */
            const std::vector<int> pi = ids_of(out);
            ids.insert(ids.end(), pi.begin(), pi.end());
            frames += p.frames;
        }
        CHECK_EQ(frames, 180);
        CHECK(ids == concat({range_ids(1000, 60), range_ids(2000, 60), range_ids(3000, 60)}));
        remove_parts(r);
    }
    /* Split Off: one part */
    q.split_bytes = 0;
    const JoinResult r2 = run_join(env, q);
    CHECK(r2.ok && r2.parts.size() == 1u);
    remove_parts(r2);
    CHECK_EQ(temporaries(d), 0);
    rm_tree(d);
}

/* failures and refusals: nothing written, the sources untouched */
void join_failures(const AvLibs &av)
{
    const std::string d = make_temp_dir("editjoin6");
    const std::string a = d + "/scene_060_nodate.mkv", b = d + "/scene_061_nodate.mkv";
    Mj o;
    o.frames = 90;
    o.first_id = 1000;
    CHECK(make_mjpeg(av, a, o));
    o.first_id = 2000;
    CHECK(make_mjpeg(av, b, o));
    const std::string ba = slurp(a), bb = slurp(b);
    const SourceFacts fa = facts_of(av, a, SourceKind::MjpegMkv), fb = facts_of(av, b, SourceKind::MjpegMkv);
    const JoinEnv plain{&av, nullptr, nullptr, nullptr};

    /* cancel in the middle of scene 2, and from another thread */
    {
        std::atomic<bool> cancel{false};
        JoinEnv env = plain;
        env.write_fault = [&](int scene, int, std::uint64_t bytes) {
            if (scene == 1 && bytes > 3000) cancel = true;
            return 0;
        };
        JoinResult r = run_join(env, request({source(a, fa), source(b, fb)}), nullptr, &cancel);
        CHECK(!r.ok && r.error == JoinError::Cancelled);
        CHECK(r.text.empty() && r.parts.empty());
        CHECK_EQ(temporaries(d), 0);
        std::atomic<bool> c2{false}, started{false};
        JoinEnv slow = plain;
        slow.write_fault = [&](int, int, std::uint64_t) {
            started = true;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            return 0;
        };
        std::thread t([&] { r = run_join(slow, request({source(a, fa), source(b, fb)}), nullptr, &c2); });
        CHECK(wait_for(5000, [&] { return started.load(); }));
        c2 = true;
        t.join();
        CHECK(!r.ok && r.error == JoinError::Cancelled);
        CHECK_EQ(temporaries(d), 0);
    }
    /* ENOSPC in scene 2 (after a split: both parts removed), EIO in scene 1 */
    {
        JoinEnv env = plain;
        env.split_margin = 0;
        env.write_fault = [](int scene, int, std::uint64_t bytes) { return scene == 1 && bytes > 500 ? -ENOSPC : 0; };
        JoinRequest q = request({source(a, fa), source(b, fb)});
        q.split_bytes = 4000;
        JoinResult r = run_join(env, q);
        CHECK(!r.ok && r.error == JoinError::DiskFull);
        CHECK_EQ(r.text, std::string(kCutDiskFull));
        CHECK_EQ(temporaries(d), 0);
        env.write_fault = [](int, int, std::uint64_t bytes) { return bytes > 100 ? -EIO : 0; };
        r = run_join(env, request({source(a, fa), source(b, fb)}));
        CHECK(!r.ok && r.error == JoinError::WriteFailed);
        CHECK_EQ(r.text, std::string(kCutWriteFailed));
        CHECK_EQ(temporaries(d), 0);
    }
    /* the floor reached while writing; too little space before the first write (the sizes + 5 % + the floor) */
    {
        TestOps ops;
        StepClock clock;
        JoinEnv env{&av, &ops, &clock, nullptr};
        ops.free_bytes = 10ll << 30;
        env.write_fault = [&](int scene, int, std::uint64_t) {
            if (scene == 1) ops.free_bytes = 100ll << 20;
            return 0;
        };
        JoinRequest q = request({source(a, fa), source(b, fb)});
        q.floor_bytes = 500ull << 20;
        JoinResult r = run_join(env, q);
        CHECK(!r.ok && r.error == JoinError::DiskFull);
        CHECK_EQ(r.text, std::string(kCutDiskFull));
        CHECK_EQ(temporaries(d), 0);
        TestOps ops2;
        JoinEnv env2{&av, &ops2, &clock, nullptr};
        const std::uint64_t need = merge_space_need({fa, fb}, q.floor_bytes);
        ops2.free_bytes = static_cast<std::int64_t>(need);
        r = run_join(env2, q);
        CHECK(r.ok); /* exactly enough */
        remove_parts(r);
        ops2.free_bytes = static_cast<std::int64_t>(need) - 1;
        r = run_join(env2, q);
        CHECK(!r.ok && r.error == JoinError::NoSpace);
        CHECK_EQ(r.text, space_short_text(static_cast<std::int64_t>(need) - 1, need));
        CHECK_EQ(temporaries(d), 0);
    }
    /* a source changed: before (its size, its mtime), and while it was being read (scene 2, after its copy) */
    {
        JoinRequest q = request({source(a, fa), source(b, fb)});
        q.scenes[1].facts.size += 1;
        JoinResult r = run_join(plain, q);
        CHECK(!r.ok && r.error == JoinError::SourceChanged && r.scene == 2);
        CHECK_EQ(r.text, std::string(kCutSourceChanged));
        q = request({source(a, fa), source(b, fb)});
        q.scenes[0].mtime -= 100;
        r = run_join(plain, q);
        CHECK(!r.ok && r.error == JoinError::SourceChanged && r.scene == 1);
        TestOps ops;
        ops.watch = b;
        ops.change_from = 1; /* the pre-check's stat as it was, the one after its copy changed */
        r = run_join(JoinEnv{&av, &ops, nullptr, nullptr}, request({source(a, fa), source(b, fb)}));
        CHECK(!r.ok && r.error == JoinError::SourceChanged && r.scene == 2);
        CHECK_EQ(temporaries(d), 0);
    }
    /* the request: one scene, no name, no FFmpeg */
    {
        JoinResult r = run_join(plain, request({source(a, fa)}));
        CHECK(!r.ok && r.error == JoinError::Refused && r.reason == JoinReason::TooFew && r.text == kMergeNeedsTwo);
        r = run_join(plain, request({source(a, fa), source(b, fb)}, ""));
        CHECK(!r.ok && r.error == JoinError::BadRequest);
        r = run_join(JoinEnv{nullptr, nullptr, nullptr, nullptr}, request({source(a, fa), source(b, fb)}));
        CHECK(!r.ok && r.error == JoinError::ReadFailed);
    }
    /* damaged (the journal), in the convert queue, an unreadable file */
    {
        SourceFacts g = fb;
        g.damaged = true;
        JoinResult r = run_join(plain, request({source(a, fa), source(b, g)}));
        CHECK(!r.ok && r.error == JoinError::Refused && r.reason == JoinReason::Damaged && r.scene == 2 && r.text == kMergeDamaged);
        g = fb;
        g.in_queue = true;
        r = run_join(plain, request({source(a, fa), source(b, g)}));
        CHECK(!r.ok && r.reason == JoinReason::InQueue && r.text == kMergeInQueue);
        const std::string bad = d + "/scene_062_nodate.mkv";
        write_file(bad, std::string(4096, 'x'));
        SourceFacts gb = fb;
        gb.size = 0;
        r = run_join(plain, request({source(a, fa), source(bad, gb)}));
        CHECK(!r.ok && r.error == JoinError::Refused && r.reason == JoinReason::Damaged && r.scene == 2);
        CHECK_EQ(r.text, std::string(kMergeDamaged));
        /* a file cut short in its middle */
        const std::string cut = d + "/scene_063_nodate.mkv";
        write_file(cut, ba.substr(0, ba.size() / 2));
        SourceFacts gc = fa;
        gc.size = 0;
        r = run_join(plain, request({source(a, fa), source(cut, gc)}));
        std::fprintf(stderr, "editjoin: a scene cut short in its middle: %s (%s)\n", r.ok ? "joined" : r.text.c_str(), r.detail.c_str());
        remove_parts(r); /* the demuxer may read it to its last whole cluster: then it is a shorter scene, not a damaged one */
        CHECK_EQ(temporaries(d), 0);
    }
    CHECK(slurp(a) == ba && slurp(b) == bb);
    rm_tree(d);
}

/* every join rule, on the files: the row's facts may say yes, the files say no */
void join_refusals(const AvLibs &av)
{
    const std::string d = make_temp_dir("editjoin7");
    const std::string base = d + "/scene_070_nodate.mkv";
    Mj o;
    CHECK(make_mjpeg(av, base, o));
    const SourceFacts fbase = facts_of(av, base, SourceKind::MjpegMkv);
    struct Case {
        const char *what;
        Mj mj;
        JoinReason reason;
        std::string text;
    };
    std::vector<Case> cases;
    {
        Case c{"size", Mj(), JoinReason::Size, "Different size: 96x64"};
        c.mj.w = 96;
        c.mj.h = 64;
        cases.push_back(c);
    }
    {
        Case c{"frame rate", Mj(), JoinReason::FrameRate, "Different frame rate: 15 fps"};
        c.mj.fps = 15;
        c.mj.frames = 30;
        cases.push_back(c);
    }
    {
        Case c{"sound", Mj(), JoinReason::Sound, "Different sound: 48 kHz stereo"};
        c.mj.rate = 48000;
        c.mj.ch = 2;
        cases.push_back(c);
    }
    {
        Case c{"no sound", Mj(), JoinReason::Sound, "No sound"};
        c.mj.rate = 0;
        cases.push_back(c);
    }
    for (const Case &c : cases) {
        const std::string p = d + "/scene_071_nodate.mkv";
        CHECK(make_mjpeg(av, p, c.mj));
        /* the row's facts as the base's (the list would have let it through): the files refuse */
        SourceFacts row = fbase;
        StatInfo st;
        posix_file_ops().stat(p, st);
        row.size = st.size;
        JoinResult r = run_join(JoinEnv{&av, nullptr, nullptr, nullptr}, request({source(base, fbase), source(p, row)}));
        std::fprintf(stderr, "editjoin: refused (%s): %s\n", c.what, r.text.c_str());
        CHECK(!r.ok && r.error == JoinError::Refused && r.reason == c.reason && r.scene == 2);
        CHECK_EQ(r.text, c.text);
        CHECK(r.detail.find("the files") != std::string::npos);
        /* the row's own facts refuse it first, with the same words */
        r = run_join(JoinEnv{&av, nullptr, nullptr, nullptr}, request({source(base, fbase), source(p, facts_of(av, p, SourceKind::MjpegMkv))}));
        CHECK(!r.ok && r.reason == c.reason && r.text == c.text);
        CHECK(r.detail.find("the row's facts") != std::string::npos);
        posix_file_ops().unlink(p);
    }
    /* sound after none: "Has sound" */
    {
        const std::string q0 = d + "/scene_072_nodate.mkv";
        Mj m;
        m.rate = 0;
        CHECK(make_mjpeg(av, q0, m));
        const JoinResult r = run_join(JoinEnv{&av, nullptr, nullptr, nullptr},
                                      request({source(q0, facts_of(av, q0, SourceKind::MjpegMkv)), source(base, fbase)}));
        CHECK(!r.ok && r.reason == JoinReason::Sound && r.text == std::string(kMergeHasSound));
    }
    CHECK_EQ(temporaries(d), 0);
    rm_tree(d);
}

/* ------------------------------------------------------------------------------------------------ H.264 */

void join_h264(const AvLibs &av)
{
    if (!av.find_encoder_by_name("libx264")) {
        SKIP("editjoin: this FFmpeg has no libx264 (the H.264 joins)");
        return;
    }
    const std::string d = make_temp_dir("editjoin8");
    const std::string a = d + "/scene_080_20261213-100000.mp4", b = d + "/scene_081_20261213-100100.mp4";
    CHECK(make_h264(av, a, 90, 45));
    CHECK(make_h264(av, b, 75, 30, "ultrafast", 10));
    const Rd ra = read_all(av, a), rb = read_all(av, b);
    CHECK(ra.v.size() == 90u && rb.v.size() == 75u);
    const SourceFacts fa = facts_of(av, a, SourceKind::H264Mp4), fb = facts_of(av, b, SourceKind::H264Mp4);
    CHECK(!fa.extradata_hash.empty() && fa.extradata_hash == fb.extradata_hash && fa.fps == 30);
    const std::string mp4name = "scene_099_20261213-153000.mp4";
    const JoinResult r = run_join(JoinEnv{&av, nullptr, nullptr, nullptr}, request({source(a, fa), source(b, fb)}, mp4name));
    CHECK(r.ok);
    CHECK_EQ(r.detail, std::string());
    if (r.ok) {
        const JoinPart &p = r.parts[0];
        CHECK_EQ(p.temp_path, d + "/.scene_099_20261213-153000.merge.mp4");
        CHECK_EQ(p.frames, 165);
        const Rd out = read_all(av, p.temp_path);
        CHECK_EQ(out.v.size(), 165u);
        bool same = out.v.size() == 165u;
        for (std::size_t i = 0; same && i < 165u; ++i) same = out.v[i].data == (i < 90 ? ra.v[i].data : rb.v[i - 90].data) && out.v[i].key == (i < 90 ? ra.v[i].key : rb.v[i - 90].key);
        CHECK(same);
        CHECK(rising(out.v) && rising(out.a));
        if (out.v.size() == 165u) CHECK(out.v[90].key);
        const SceneMeta pm = probe_movie(av, p.temp_path);
        CHECK(pm.ok && pm.codec == "H.264" && pm.w == 160 && pm.h == 96);
        /* the claps (the bright frames) by the timestamps */
        const std::vector<Onset> oo = onsets(av, p.temp_path), sa = onsets(av, a), sb = onsets(av, b);
        CHECK(oo.size() == 2u && sa.size() == 1u && sb.size() == 1u);
        if (oo.size() == 2u && sa.size() == 1u && sb.size() == 1u && out.v.size() == 165u) {
            const double ts1 = (oo[0].ts - out.v[45].ms) - (sa[0].ts - ra.v[45].ms);
            const double ts2 = (oo[1].ts - out.v[120].ms) - (sb[0].ts - rb.v[30].ms);
            const double bb2 = (oo[1].b2b - out.v[120].ms) - (sb[0].b2b - rb.v[30].ms);
            std::fprintf(stderr, "editjoin: H.264: clap 1 %+.1f ms, clap 2 %+.1f ms (back to back %+.1f)\n", ts1, ts2, bb2);
            CHECK(std::fabs(ts1) <= 2 && std::fabs(ts2) <= 2 && std::fabs(bb2) <= 34);
        }
        remove_parts(r);
    }
    /* the split rule on an MP4: the sound of a fragment comes after its video, and stays in the part before the split */
    {
        JoinEnv env{&av, nullptr, nullptr, nullptr};
        env.split_margin = 0;
        StatInfo sa, sb;
        posix_file_ops().stat(a, sa);
        posix_file_ops().stat(b, sb);
        JoinRequest q = request({source(a, fa), source(b, fb)}, mp4name);
        q.split_bytes = (sa.size + sb.size) / 3;
        const JoinResult rs = run_join(env, q);
        CHECK(rs.ok);
        CHECK_EQ(rs.detail, std::string());
        CHECK(rs.parts.size() >= 2u);
        int frames = 0;
        for (const JoinPart &p : rs.parts) {
            frames += p.frames;
            const Rd out = read_all(av, p.temp_path);
            CHECK(!out.v.empty() && out.v.front().key && rising(out.v) && rising(out.a));
            CHECK(p.has_sound && p.sound_end_ms >= p.duration_ms - 64 && std::llabs(p.sound_head_ms) <= 64);
        }
        CHECK_EQ(frames, 165);
        if (rs.parts.size() >= 2u) CHECK_EQ(rs.parts[1].name, std::string("scene_099_20261213-153000_p2.mp4"));
        remove_parts(rs);
    }
    /* other settings: another preset gives other SPS / PPS: "Recorded with other settings" (from the files, the rows agreeing) */
    {
        const std::string c = d + "/scene_082_nodate.mp4";
        CHECK(make_h264(av, c, 60, 20, "veryfast"));
        SourceFacts fc = facts_of(av, c, SourceKind::H264Mp4);
        CHECK(fc.extradata_hash != fa.extradata_hash);
        JoinResult r2 = run_join(JoinEnv{&av, nullptr, nullptr, nullptr}, request({source(a, fa), source(c, fc)}, mp4name));
        CHECK(!r2.ok && r2.reason == JoinReason::Settings && r2.text == std::string(kMergeSettings));
        fc.extradata_hash = fa.extradata_hash; /* the row's cached hash agreeing: the files still refuse */
        r2 = run_join(JoinEnv{&av, nullptr, nullptr, nullptr}, request({source(a, fa), source(c, fc)}, mp4name));
        CHECK(!r2.ok && r2.reason == JoinReason::Settings && r2.detail.find("the files") != std::string::npos);
    }
    /* format: MJPEG after H.264 */
    {
        const std::string m = d + "/scene_083_nodate.mkv";
        CHECK(make_mjpeg(av, m, Mj()));
        const JoinResult r3 = run_join(JoinEnv{&av, nullptr, nullptr, nullptr},
                                       request({source(a, fa), source(m, facts_of(av, m, SourceKind::MjpegMkv))}, mp4name));
        CHECK(!r3.ok && r3.reason == JoinReason::Format && r3.text == std::string("Different format: MJPEG 64x48"));
        /* the row claiming H.264: the file says MJPEG */
        SourceFacts lie = fb;
        StatInfo st;
        posix_file_ops().stat(m, st);
        lie.size = st.size;
        const JoinResult r4 = run_join(JoinEnv{&av, nullptr, nullptr, nullptr}, request({source(a, fa), source(m, lie)}, mp4name));
        CHECK(!r4.ok && r4.reason == JoinReason::Format);
    }
    /* cancel and ENOSPC in an MP4 */
    {
        JoinEnv env{&av, nullptr, nullptr, nullptr};
        env.write_fault = [](int scene, int, std::uint64_t bytes) { return scene == 1 && bytes > 2000 ? -ENOSPC : 0; };
        JoinResult r5 = run_join(env, request({source(a, fa), source(b, fb)}, mp4name));
        CHECK(!r5.ok && r5.error == JoinError::DiskFull);
        std::atomic<bool> cancel{false};
        env.write_fault = [&](int scene, int, std::uint64_t) {
            if (scene == 1) cancel = true;
            return 0;
        };
        r5 = run_join(env, request({source(a, fa), source(b, fb)}, mp4name), nullptr, &cancel);
        CHECK(!r5.ok && r5.error == JoinError::Cancelled);
    }
    CHECK_EQ(temporaries(d), 0);
    rm_tree(d);
}

} // namespace

void test_edit_join()
{
    CHECK_EQ(merge_temp_name("scene_022_20261213-153000.mkv"), std::string(".scene_022_20261213-153000.merge.mkv"));
    CHECK_EQ(merge_part_name("scene_022_20261213-153000.mkv", 1), std::string("scene_022_20261213-153000.mkv"));
    CHECK_EQ(merge_part_name("scene_022_20261213-153000.mp4", 3), std::string("scene_022_20261213-153000_p3.mp4"));
    CHECK_EQ(merge_temp_name(merge_part_name("scene_022_nodate.mkv", 2)), std::string(".scene_022_nodate_p2.merge.mkv"));
    SceneName sn;
    CHECK(parse_scene_name(merge_part_name("scene_022_20261213-153000.mkv", 2), sn) && sn.part == 2 && sn.number == 22);
    std::string why;
    const AvLibs *avp = real_av_libs(&why);
    if (!avp) {
        SKIP(("editjoin: the join engine needs FFmpeg's libraries (" + why + ")").c_str());
        return;
    }
    join_two(*avp);
    join_four_sync(*avp);
    join_48k(*avp);
    join_small(*avp);
    join_split(*avp);
    join_failures(*avp);
    join_refusals(*avp);
    join_h264(*avp);
}
