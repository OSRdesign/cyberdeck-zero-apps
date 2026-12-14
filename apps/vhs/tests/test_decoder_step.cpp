/*
 * SPDX-License-Identifier: MIT
 *
 * VHS tests, 0.8.0 (Edit, report 065 task E6), group `decstep`: the decoder's exact steps for the Edit page
 * (VideoDecoder::step, Movie::step) and the key-frame index (KeyIndex). Files made with the build box's FFmpeg as in the
 * E3 / E4 tests, but with real pictures: every frame carries its own number drawn as 16 black or white blocks, read back
 * from the decoded picture, so "exact" is checked on the pixels, not only on the times. An MJPEG MKV with AAC (dropped
 * frames: a gap; a damaged frame), a longer one for the cost check, and H.264 fragmented MP4s from libx264 (a key frame a
 * second, and one every two seconds). Walks the whole file forward and back frame by frame and compares the pts and the
 * numbers with the file's packets; the first and last frames; second steps; positions; a seek, then a step; playback on
 * from a step; key-frame steps against EditModel's snapping with the file's real key frames; the Movie thread's steps,
 * its hold while paused and its status.
 */
#include "check.hpp"

#include "edit/plan.hpp"
#include "jpeg/turbojpeg.hpp"
#include "live/clock.hpp"
#include "modes/formats.hpp"
#include "movie/key_index.hpp"
#include "movie/movie.hpp"
#include "movie/video_decoder.hpp"
#include "record/av_libs.hpp"
#include "record/mkv_writer.hpp"
#include "record/pixconv.hpp"
#include "record/video_encoder.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <thread>

using namespace vhs;

namespace {

using Step = VideoDecoder::Step;

constexpr int kW = 256, kH = 64; /* 16 blocks of 16 x 16 across the top: the frame's number, bit 0 on the left */

/* ------------------------------------------------------------------------------------------------ the key-frame index */

void key_index()
{
    using A = KeyIndex::Answer;
    KeyIndex ix;
    std::int64_t k = -7;
    CHECK(ix.at_or_before(500, k) == A::Unknown);
    CHECK(ix.at_or_after(500, k) == A::Unknown);
    /* a run from a seek: 1000 (key) .. 2966 */
    ix.start_run();
    for (int i = 30; i < 90; ++i) ix.add(i * 1000 / 30, i % 30 == 0);
    CHECK(ix.at_or_before(1500, k) == A::Found && k == 1000);
    CHECK(ix.at_or_before(2966, k) == A::Found && k == 2000);
    CHECK(ix.at_or_after(1001, k) == A::Found && k == 2000);
    CHECK(ix.at_or_after(2001, k) == A::Unknown); /* not read past 2966 */
    CHECK(ix.at_or_before(999, k) == A::Unknown); /* before the span */
    CHECK(ix.at_or_before(3500, k) == A::Unknown);
    CHECK_EQ(ix.spans(), static_cast<std::size_t>(1));
    CHECK(!ix.complete());
    /* a run from the file's start, 0 .. 1033: it meets the first span and they merge */
    ix.start_run();
    for (int i = 0; i < 32; ++i) {
        ix.add(i * 1000 / 30, i % 30 == 0);
        if (i == 0) ix.mark_bof();
    }
    CHECK_EQ(ix.spans(), static_cast<std::size_t>(1));
    CHECK(ix.at_or_before(999, k) == A::Found && k == 0);
    CHECK(ix.at_or_before(-5, k) == A::None); /* before the file's first frame: nothing */
    CHECK(ix.at_or_after(-5, k) == A::Found && k == 0);
    /* a run from 4000 to the end */
    ix.start_run();
    for (int i = 120; i < 150; ++i) ix.add(i * 1000 / 30, i % 30 == 0);
    ix.mark_eof();
    CHECK_EQ(ix.spans(), static_cast<std::size_t>(2));
    CHECK(ix.at_or_after(4001, k) == A::None);       /* read to the end: no key frame after 4000 */
    CHECK(ix.at_or_after(3500, k) == A::Unknown);    /* 2966 .. 4000 never read */
    CHECK(ix.at_or_before(9999, k) == A::Found && k == 4000);
    CHECK(!ix.complete());
    /* the hole read: one span, the whole file */
    ix.start_run();
    for (int i = 88; i < 122; ++i) ix.add(i * 1000 / 30, i % 30 == 0);
    CHECK_EQ(ix.spans(), static_cast<std::size_t>(1));
    CHECK(ix.complete());
    CHECK(ix.at_or_after(3500, k) == A::Found && k == 4000);
    CHECK(ix.at_or_after(2001, k) == A::Found && k == 3000);
    CHECK(ix.keys() == std::vector<std::int64_t>({0, 1000, 2000, 3000, 4000}));
    /* a key frame read twice stays once; the version moves only on news */
    const std::uint64_t v = ix.version();
    ix.start_run();
    ix.add(2000, true);
    ix.add(2033, false);
    CHECK_EQ(ix.keys().size(), static_cast<std::size_t>(5));
    CHECK_EQ(ix.version(), v);
    /* reordered frames switch it off */
    KeyIndex ro;
    ro.start_run();
    ro.add(0, true);
    ro.add(66, false);
    ro.add(33, false);
    CHECK(ro.disabled());
    CHECK(ro.at_or_before(10, k) == A::Unknown);
    CHECK(ro.keys().empty());
    /* the bound: past kMaxKeys it starts again from the packet that crossed it */
    KeyIndex big;
    big.start_run();
    for (std::int64_t i = 0; i <= static_cast<std::int64_t>(KeyIndex::kMaxKeys); ++i) big.add(i, true);
    CHECK(big.keys().size() <= KeyIndex::kMaxKeys);
    CHECK(big.at_or_before(static_cast<std::int64_t>(KeyIndex::kMaxKeys), k) == A::Found && k == static_cast<std::int64_t>(KeyIndex::kMaxKeys));
    CHECK(big.at_or_before(5, k) == A::Unknown);
    KeyIndex many;
    for (std::int64_t i = 0; i < static_cast<std::int64_t>(KeyIndex::kMaxSpans) + 10; ++i) {
        many.start_run();
        many.add(i * 10, true);
    }
    CHECK(many.spans() <= KeyIndex::kMaxSpans);
}

/* ------------------------------------------------------------------------------------------------ fixtures */

std::vector<std::uint8_t> numbered_jpeg(int n)
{
    std::vector<std::uint8_t> bgrx(static_cast<std::size_t>(kW) * kH * 4, 128);
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < kW; ++x) {
            const std::uint8_t v = (n >> (x / 16)) & 1 ? 235 : 20;
            std::uint8_t *p = &bgrx[(static_cast<std::size_t>(y) * kW + static_cast<std::size_t>(x)) * 4];
            p[0] = p[1] = p[2] = v;
        }
    std::vector<std::uint8_t> out;
    JpegEncoder enc;
    if (!enc.ok() || !enc.encode_bgrx(bgrx.data(), kW, kH, 90, out)) out.clear();
    return out;
}

/* the number drawn in a decoded picture (XRGB8888 at kW x kH), -1 when it is not such a picture */
int number_of(const Picture &p)
{
    if (p.fmt != PixFmt::XRGB8888 || p.w != kW || p.h != kH || p.px.size() < static_cast<std::size_t>(p.stride) * kH) return -1;
    int v = 0;
    for (int b = 0; b < 16; ++b)
        if (p.px[static_cast<std::size_t>(8) * p.stride + static_cast<std::size_t>(b * 16 + 8) * 4 + 1] > 128) v |= 1 << b;
    return v;
}

/* AAC packets of silence, `ms` long */
std::vector<EncodedAudio> silence(const AvLibs &av, int rate, std::int64_t ms)
{
    AacEncoder enc;
    std::string err;
    std::vector<EncodedAudio> out;
    if (!enc.open(av, rate, 1, &err)) return out;
    std::vector<std::int16_t> pcm(static_cast<std::size_t>(rate * ms / 1000), 0);
    enc.push(pcm.data(), pcm.size());
    enc.finish();
    EncodedAudio ea;
    while (enc.pop(ea)) out.push_back(ea);
    return out;
}

/* An MJPEG MKV as a recording writes it: frame i (its number drawn) at i x 1000 / 30 ms, 16 kHz AAC; `drop` frames left
 * out, `bad` frames written as bytes that are no JPEG. */
bool make_mjpeg(const AvLibs &av, const std::string &path, int frames, const std::vector<int> &drop, const std::vector<int> &bad)
{
    const std::vector<EncodedAudio> audio = silence(av, 16000, static_cast<std::int64_t>(frames) * 1000 / 30 + 100);
    AacEncoder enc;
    std::string err;
    if (!enc.open(av, 16000, 1, &err)) return false;
    MkvMuxer m;
    VideoFormat vf;
    vf.w = kW;
    vf.h = kH;
    vf.fps = 30;
    if (!m.open(av, path, vf, &enc, &err)) return false;
    std::size_t ai = 0;
    auto audio_ms = [&](std::size_t k) { return rescale(audio[k].pts, 1000, 16000); };
    for (int i = 0; i < frames; ++i) {
        const std::int64_t pts = static_cast<std::int64_t>(i) * 1000 / 30;
        while (ai < audio.size() && audio_ms(ai) <= pts) {
            m.write_audio(audio[ai].data.data(), audio[ai].data.size(), audio_ms(ai), rescale(audio[ai].duration, 1000, 16000));
            ++ai;
        }
        if (std::find(drop.begin(), drop.end(), i) != drop.end()) continue;
        std::vector<std::uint8_t> f;
        if (std::find(bad.begin(), bad.end(), i) != bad.end()) {
            const char junk[] = "\xFF\xD8 not a picture \xFF\xD9";
            f.assign(junk, junk + sizeof junk - 1);
        } else {
            f = numbered_jpeg(i);
        }
        if (f.empty() || m.write_video(f.data(), f.size(), pts, 33, true) < 0) return false;
    }
    for (; ai < audio.size(); ++ai) m.write_audio(audio[ai].data.data(), audio[ai].data.size(), audio_ms(ai), rescale(audio[ai].duration, 1000, 16000));
    return m.close(&err) == 0;
}

/* H.264 (libx264, no B-frames, a key frame every gop_s seconds) in a fragmented MP4 with 16 kHz AAC; frame i's number drawn */
bool make_h264(const AvLibs &av, const std::string &path, int frames, int gop_s)
{
    const int fps = 30;
    H264Encoder enc;
    EncoderPlan plan;
    plan.enc = EncKind::Software;
    plan.ffname = "libx264";
    plan.preset = "ultrafast";
    plan.crf = 18;
    plan.gop_seconds = gop_s;
    std::string err;
    if (!enc.open(av, plan, FrameSrc::I420, kW, kH, fps, &err)) return false;
    AacEncoder aenc;
    if (!aenc.open(av, 16000, 1, &err)) return false;
    const std::vector<EncodedAudio> audio = silence(av, 16000, static_cast<std::int64_t>(frames) * 1000 / fps + 100);
    MkvMuxer m;
    VideoFormat vf;
    vf.codec = VideoCodec::H264;
    vf.w = kW;
    vf.h = kH;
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
        for (int y = 0; y < kH; ++y)
            for (int x = 0; x < kW; ++x) dst.y[y * dst.ys + x] = y < 16 ? ((i >> (x / 16)) & 1 ? 220 : 30) : 128;
        for (int y = 0; y < kH / 2; ++y) {
            std::memset(dst.u + y * dst.us, 128, kW / 2);
            std::memset(dst.v + y * dst.vs, 128, kW / 2);
        }
        if (enc.submit(i) < 0) return false;
        while (enc.pop(ev)) put_video(ev);
    }
    enc.finish();
    while (enc.pop(ev)) put_video(ev);
    for (; ai < audio.size(); ++ai) m.write_audio(audio[ai].data.data(), audio[ai].data.size(), audio_ms(ai), rescale(audio[ai].duration, 1000, 16000));
    return m.close(&err) >= 0;
}

/* the file's video packets in file order: ms as VideoDecoder reports them, key flags */
struct VPk {
    std::int64_t ms = 0;
    bool key = false;
};
std::vector<VPk> video_packets(const AvLibs &av, const std::string &path)
{
    std::vector<VPk> v;
    av::FormatContext *ic = nullptr;
    if (av.open_input(&ic, path.c_str(), nullptr, nullptr) < 0 || !ic) return v;
    av.find_stream_info(ic, nullptr);
    int vs = -1;
    av::Rational tb{1, 1000};
    for (unsigned i = 0; i < av.fmt_nb_streams(ic) && vs < 0; ++i)
        if (av.at<int>(av.stream_par(av.fmt_stream(ic, i)), av.off.par_codec_type) == av::kMediaVideo) {
            vs = static_cast<int>(i);
            tb = av.stream_time_base(av.fmt_stream(ic, i));
        }
    av::Packet *pkt = av.packet_alloc();
    while (av.read_frame(ic, pkt) >= 0) {
        if (av.at<int>(pkt, av.off.pkt_stream_index) == vs) {
            VPk p;
            p.ms = rescale(av.at<std::int64_t>(pkt, av.off.pkt_pts), static_cast<std::int64_t>(tb.num) * 1000, tb.den);
            p.key = (av.at<int>(pkt, av.off.pkt_flags) & av::kPktKey) != 0;
            v.push_back(p);
        }
        av.packet_unref(pkt);
    }
    av.packet_free(&pkt);
    av.close_input(&ic);
    return v;
}

/* a frame of the walk: its pts and the number drawn in it */
struct Fr {
    std::int64_t ms;
    int n;
    bool operator==(const Fr &o) const { return ms == o.ms && n == o.n; }
};

/* the showable frame at or before t (the first one when none), from a list rising by ms */
Fr at_or_before(const std::vector<Fr> &fs, std::int64_t t)
{
    Fr r = fs.front();
    for (const Fr &f : fs)
        if (f.ms <= t) r = f;
    return r;
}

int index_of(const std::vector<Fr> &fs, std::int64_t ms)
{
    for (std::size_t i = 0; i < fs.size(); ++i)
        if (fs[i].ms == ms) return static_cast<int>(i);
    return -1;
}

/* ------------------------------------------------------------------------------------------------ MJPEG */

void mjpeg_steps(const AvLibs &av, const std::string &d)
{
    const std::string f = d + "/scene_001_20261213-120000.mkv";
    /* 96 frames (3.2 s): 40 and 41 dropped (a gap of 100 ms), 60 damaged */
    CHECK(make_mjpeg(av, f, 96, {40, 41}, {60}));
    const std::vector<VPk> pk = video_packets(av, f);
    CHECK_EQ(pk.size(), static_cast<std::size_t>(94));
    std::vector<Fr> fs; /* the frames that can be shown */
    for (int i = 0; i < 96; ++i)
        if (i != 40 && i != 41 && i != 60) fs.push_back(Fr{static_cast<std::int64_t>(i) * 1000 / 30, i});
    std::vector<std::int64_t> file_ms; /* every packet's time, for the numbers in the file */
    for (const VPk &p : pk) file_ms.push_back(p.ms);

    VideoDecoder dec;
    std::string why;
    CHECK(dec.open(av, f, kW, kH, PixFmt::XRGB8888, &why));
    CHECK(dec.mjpeg());
    CHECK_EQ(dec.first_ms(), 0ll); /* read at the open */
    Picture p;
    VideoDecoder::Shown sh;

    /* nothing shown yet: a frame step shows the first frame */
    CHECK_EQ(dec.step(Step::NextFrame, -1, 0, p, sh, &why), static_cast<int>(VideoDecoder::Moved));
    CHECK(sh.pts_ms == 0 && number_of(p) == 0 && sh.first && sh.key && sh.index == 0);

    /* forward, frame by frame, to the end */
    std::vector<Fr> walk{{sh.pts_ms, number_of(p)}};
    bool index_ok = true;
    int r;
    std::uint64_t worst_read = 0;
    for (int guard = 0; guard < 200; ++guard) {
        const std::uint64_t before = dec.packets_read();
        r = dec.step(Step::NextFrame, -1, 0, p, sh, &why);
        worst_read = std::max<std::uint64_t>(worst_read, dec.packets_read() - before);
        if (r != VideoDecoder::Moved) break;
        walk.push_back(Fr{sh.pts_ms, number_of(p)});
        const auto it = std::find(file_ms.begin(), file_ms.end(), sh.pts_ms);
        index_ok = index_ok && sh.index == it - file_ms.begin(); /* read on from the file's start: every number known */
    }
    CHECK(walk == fs);
    CHECK(index_ok);
    CHECK(worst_read <= 3); /* on from the reader: the frame (a damaged one before it) and one read ahead */
    CHECK_EQ(r, static_cast<int>(VideoDecoder::Stayed)); /* no step past the last frame */
    CHECK(sh.last && sh.pts_ms == fs.back().ms);
    CHECK_EQ(dec.last_ms(), fs.back().ms);
    CHECK_EQ(dec.step(Step::NextFrame, -1, 0, p, sh, &why), static_cast<int>(VideoDecoder::Stayed)); /* again: still stays */
    CHECK_EQ(number_of(p), 95);

    /* back, frame by frame, to the start: the gap and the damaged frame passed over */
    std::vector<Fr> back{{fs.back().ms, 95}};
    for (int guard = 0; guard < 200; ++guard) {
        r = dec.step(Step::PrevFrame, -1, 0, p, sh, &why);
        if (r != VideoDecoder::Moved) break;
        back.push_back(Fr{sh.pts_ms, number_of(p)});
        CHECK(sh.index == -1 || file_ms[static_cast<std::size_t>(sh.index)] == sh.pts_ms);
    }
    std::reverse(back.begin(), back.end());
    CHECK(back == fs);
    CHECK_EQ(r, static_cast<int>(VideoDecoder::Stayed)); /* the first frame: a no-op with the flag */
    CHECK(sh.first && sh.pts_ms == 0);

    /* the frame on show given by the caller (after playback) */
    CHECK_EQ(dec.step(Step::PrevFrame, fs[50].ms, 0, p, sh, &why), static_cast<int>(VideoDecoder::Moved));
    CHECK(sh.pts_ms == fs[49].ms && number_of(p) == fs[49].n);
    CHECK_EQ(dec.step(Step::NextFrame, fs[39].ms, 0, p, sh, &why), static_cast<int>(VideoDecoder::Moved)); /* over the gap */
    CHECK(sh.pts_ms == fs[40].ms && number_of(p) == 42);
    CHECK_EQ(dec.step(Step::NextFrame, fs[57].ms, 0, p, sh, &why), static_cast<int>(VideoDecoder::Moved)); /* 59, over the damage */
    CHECK(number_of(p) == 61);
    CHECK_EQ(dec.step(Step::PrevFrame, -1, 0, p, sh, &why), static_cast<int>(VideoDecoder::Moved));
    CHECK(number_of(p) == 59);
    /* key steps are frame steps on MJPEG */
    CHECK_EQ(dec.step(Step::NextKey, -1, 0, p, sh, &why), static_cast<int>(VideoDecoder::Moved));
    CHECK(number_of(p) == 61 && sh.key);
    CHECK_EQ(dec.step(Step::PrevKey, -1, 0, p, sh, &why), static_cast<int>(VideoDecoder::Moved));
    CHECK(number_of(p) == 59);

    /* positions (the seek bar's tap): the frame at or before, the first before the start, the last past the end */
    bool at_ok = true;
    for (std::int64_t t = -40; t <= 3400; t += 7) {
        r = dec.step(Step::At, -1, t, p, sh, &why);
        const Fr want = at_or_before(fs, t);
        if (r != VideoDecoder::Moved || sh.pts_ms != want.ms || number_of(p) != want.n) {
            at_ok = false;
            std::fprintf(stderr, "decstep: MJPEG At %lld: %d %lld #%d, want %lld #%d\n", static_cast<long long>(t), r,
                         static_cast<long long>(sh.pts_ms), number_of(p), static_cast<long long>(want.ms), want.n);
        }
    }
    CHECK(at_ok);
    CHECK_EQ(dec.step(Step::AtKey, -1, 2000, p, sh, &why), static_cast<int>(VideoDecoder::Moved)); /* MJPEG: the frame */
    CHECK(sh.pts_ms == 59 * 1000 / 30 && number_of(p) == 59); /* 60 (2000 ms) is damaged: the one before */

    /* second steps: the frame at or before the target (at least one frame); past an end the last / first */
    bool sec_ok = true;
    for (std::size_t i = 0; i < fs.size(); i += 3) {
        dec.step(Step::At, -1, fs[i].ms, p, sh, &why);
        r = dec.step(Step::Forward, -1, 1000, p, sh, &why);
        Fr want = at_or_before(fs, fs[i].ms + 1000);
        if (i + 1 == fs.size()) sec_ok = sec_ok && r == VideoDecoder::Stayed && sh.last;
        else sec_ok = sec_ok && r == VideoDecoder::Moved && sh.pts_ms == want.ms && number_of(p) == want.n;
        dec.step(Step::At, -1, fs[i].ms, p, sh, &why);
        r = dec.step(Step::Back, -1, 1000, p, sh, &why);
        want = at_or_before(fs, fs[i].ms - 1000);
        if (i == 0) sec_ok = sec_ok && r == VideoDecoder::Stayed && sh.first;
        else sec_ok = sec_ok && r == VideoDecoder::Moved && sh.pts_ms == want.ms && number_of(p) == want.n;
    }
    CHECK(sec_ok);
    dec.step(Step::At, -1, fs.back().ms, p, sh, &why);
    CHECK_EQ(dec.step(Step::Forward, -1, 1000, p, sh, &why), static_cast<int>(VideoDecoder::Stayed));

    /* a seek (playback), then a step from where it is */
    std::int64_t pts = -1;
    CHECK(dec.seek(1500));
    CHECK_EQ(dec.next(p, pts, false), static_cast<int>(VideoDecoder::Picture_));
    CHECK(pts == 1500 && number_of(p) == 45);
    CHECK_EQ(dec.step(Step::NextFrame, -1, 0, p, sh, &why), static_cast<int>(VideoDecoder::Moved));
    CHECK(sh.pts_ms == fs[45 - 2 + 1].ms && number_of(p) == 46);
    CHECK_EQ(dec.step(Step::PrevFrame, -1, 0, p, sh, &why), static_cast<int>(VideoDecoder::Moved));
    CHECK(number_of(p) == 45);
    /* playback goes on from the step's frame */
    CHECK_EQ(dec.next(p, pts, false), static_cast<int>(VideoDecoder::Picture_));
    CHECK(number_of(p) == 46 && pts == fs[44].ms);
    CHECK_EQ(dec.next(p, pts, false), static_cast<int>(VideoDecoder::Picture_));
    CHECK(number_of(p) == 47);
    /* a late frame dropped by playback: the step does not trust the reader and goes from the frame given */
    CHECK_EQ(dec.next(p, pts, true), static_cast<int>(VideoDecoder::Skipped));
    CHECK_EQ(dec.step(Step::NextFrame, fs[45].ms, 0, p, sh, &why), static_cast<int>(VideoDecoder::Moved));
    CHECK(number_of(p) == 48);
    dec.close();
}

/* a damaged file: every frame no JPEG; and a first frame that is damaged */
void mjpeg_damaged(const AvLibs &av, const std::string &d)
{
    std::vector<int> all;
    for (int i = 0; i < 70; ++i) all.push_back(i);
    const std::string f = d + "/scene_002_20261213-120000.mkv";
    CHECK(make_mjpeg(av, f, 70, {}, all));
    VideoDecoder dec;
    std::string why;
    CHECK(dec.open(av, f, kW, kH, PixFmt::XRGB8888, &why));
    Picture p;
    VideoDecoder::Shown sh;
    const auto t0 = std::chrono::steady_clock::now();
    CHECK_EQ(dec.step(Step::At, -1, 1000, p, sh, &why), static_cast<int>(VideoDecoder::Failed));
    CHECK_EQ(dec.step(Step::NextFrame, 0, 0, p, sh, &why), static_cast<int>(VideoDecoder::Failed));
    const int r = dec.step(Step::PrevFrame, 2000, 0, p, sh, &why);
    CHECK(r == VideoDecoder::Failed || r == VideoDecoder::Stayed);
    CHECK(std::chrono::steady_clock::now() - t0 < std::chrono::seconds(20)); /* never hangs */
    dec.close();

    const std::string g = d + "/scene_003_20261213-120000.mkv";
    CHECK(make_mjpeg(av, g, 30, {}, {0, 1}));
    CHECK(dec.open(av, g, kW, kH, PixFmt::XRGB8888, &why));
    CHECK_EQ(dec.step(Step::At, -1, 0, p, sh, &why), static_cast<int>(VideoDecoder::Moved)); /* the first good frame */
    CHECK(number_of(p) == 2);
    CHECK_EQ(dec.step(Step::PrevFrame, -1, 0, p, sh, &why), static_cast<int>(VideoDecoder::Stayed)); /* nothing good before */
    CHECK(number_of(p) == 2 && sh.pts_ms == 66);
    dec.close();
}

/* a longer scene: no step reads more than about two clusters (1 s each), wherever it is */
void mjpeg_cost(const AvLibs &av, const std::string &d)
{
    const std::string f = d + "/scene_004_20261213-120000.mkv";
    CHECK(make_mjpeg(av, f, 900, {}, {})); /* 30 s */
    VideoDecoder dec;
    std::string why;
    CHECK(dec.open(av, f, kW, kH, PixFmt::XRGB8888, &why));
    Picture p;
    VideoDecoder::Shown sh;
    std::uint64_t worst = 0;
    bool ok = true;
    const Step kinds[] = {Step::At, Step::PrevFrame, Step::NextFrame, Step::PrevFrame, Step::Back, Step::Forward, Step::NextFrame};
    for (std::int64_t t : {29000LL, 15000LL, 500LL, 22222LL, 29966LL}) {
        for (Step k : kinds) {
            const std::uint64_t before = dec.packets_read();
            const int r = dec.step(k, -1, k == Step::At ? t : 1000, p, sh, &why);
            worst = std::max<std::uint64_t>(worst, dec.packets_read() - before);
            ok = ok && r != VideoDecoder::Failed && number_of(p) == static_cast<int>((sh.pts_ms * 30 + 29) / 1000); /* pts = i x 1000 / 30 */
        }
    }
    CHECK(ok);
    CHECK(worst <= 3 * 31);
    std::fprintf(stderr, "decstep: MJPEG 30 s scene: at most %llu packets read by one step (no file scan)\n",
                 static_cast<unsigned long long>(worst));
    dec.close();
}

/* ------------------------------------------------------------------------------------------------ H.264 */

SourceFacts h264_facts(const std::vector<VPk> &pk)
{
    SourceFacts f;
    f.kind = SourceKind::H264Mp4;
    f.codec = "H.264";
    f.ext = "mp4";
    f.w = kW;
    f.h = kH;
    f.fps = 30;
    f.keyframe_ms = 1000;
    for (const VPk &p : pk)
        if (p.key) f.keyframes.push_back(p.ms);
    f.duration_ms = pk.back().ms + 33;
    return f;
}

void h264_steps(const AvLibs &av, const std::string &d, int gop_s)
{
    const std::string f = d + "/scene_010_20261213-120000-g" + std::to_string(gop_s) + ".mp4";
    const int n = 150; /* 5 s */
    if (!make_h264(av, f, n, gop_s)) {
        SKIP("decstep H.264: the build box's FFmpeg has no libx264");
        return;
    }
    const std::vector<VPk> pk = video_packets(av, f);
    CHECK_EQ(pk.size(), static_cast<std::size_t>(n));
    std::vector<Fr> fs;
    for (int i = 0; i < n; ++i) fs.push_back(Fr{pk[static_cast<std::size_t>(i)].ms, i});
    const SourceFacts facts = h264_facts(pk);
    const EditModel model(facts);
    std::fprintf(stderr, "decstep: H.264 (a key frame every %d s): %zu key frames\n", gop_s, facts.keyframes.size());
    CHECK(facts.keyframes.size() >= static_cast<std::size_t>(5 / gop_s));
    auto is_key = [&](std::int64_t ms) { return std::find(facts.keyframes.begin(), facts.keyframes.end(), ms) != facts.keyframes.end(); };

    VideoDecoder dec;
    std::string why;
    CHECK(dec.open(av, f, kW, kH, PixFmt::XRGB8888, &why));
    CHECK(!dec.mjpeg());
    Picture p;
    VideoDecoder::Shown sh;

    /* forward, frame by frame: every frame, each the right picture */
    CHECK_EQ(dec.step(Step::At, -1, 0, p, sh, &why), static_cast<int>(VideoDecoder::Moved));
    CHECK(sh.first && sh.key && sh.index == 0 && number_of(p) == 0);
    std::vector<Fr> walk{{sh.pts_ms, number_of(p)}};
    bool flags_ok = true;
    int r;
    for (int guard = 0; guard < 300; ++guard) {
        r = dec.step(Step::NextFrame, -1, 0, p, sh, &why);
        if (r != VideoDecoder::Moved) break;
        walk.push_back(Fr{sh.pts_ms, number_of(p)});
        flags_ok = flags_ok && sh.key == is_key(sh.pts_ms) && sh.index == static_cast<std::int64_t>(walk.size()) - 1;
    }
    CHECK(walk == fs);
    CHECK(flags_ok);
    CHECK_EQ(r, static_cast<int>(VideoDecoder::Stayed));
    CHECK(sh.last && sh.pts_ms == fs.back().ms);
    /* the index has seen the whole file: exactly the file's key frames */
    CHECK(dec.key_index().complete());
    CHECK(dec.key_index().keys() == facts.keyframes);

    /* back, frame by frame: from the key frame before, decoded forward */
    std::vector<Fr> back{{fs.back().ms, n - 1}};
    for (int guard = 0; guard < 300; ++guard) {
        r = dec.step(Step::PrevFrame, -1, 0, p, sh, &why);
        if (r != VideoDecoder::Moved) break;
        back.push_back(Fr{sh.pts_ms, number_of(p)});
    }
    std::reverse(back.begin(), back.end());
    CHECK(back == fs);
    CHECK_EQ(r, static_cast<int>(VideoDecoder::Stayed));
    CHECK(sh.first && sh.pts_ms == 0);

    /* key-frame steps, from every frame: EditModel's key_after / key_before with the file's key frames */
    bool keys_ok = true;
    for (int i = 0; i < n; i += 2) {
        const std::int64_t from = fs[static_cast<std::size_t>(i)].ms;
        dec.step(Step::At, -1, from, p, sh, &why);
        r = dec.step(Step::NextKey, -1, 0, p, sh, &why);
        const std::int64_t want = model.key_after(from); /* past the last key frame the model stays on it: the step stays */
        bool ok = want > from ? r == VideoDecoder::Moved && sh.pts_ms == want && sh.key && number_of(p) == index_of(fs, want)
                              : r == VideoDecoder::Stayed && sh.pts_ms == from;
        dec.step(Step::At, -1, from, p, sh, &why);
        r = dec.step(Step::PrevKey, -1, 0, p, sh, &why);
        const std::int64_t wantb = model.key_before(from);
        ok = ok && (wantb < from ? r == VideoDecoder::Moved && sh.pts_ms == wantb && sh.key && number_of(p) == index_of(fs, wantb)
                                 : r == VideoDecoder::Stayed && sh.pts_ms == from);
        if (!ok) {
            keys_ok = false;
            std::fprintf(stderr, "decstep: H.264 key steps from %lld: now %lld (model %lld / %lld)\n", static_cast<long long>(from),
                         static_cast<long long>(sh.pts_ms), static_cast<long long>(want), static_cast<long long>(wantb));
        }
    }
    CHECK(keys_ok);
    /* a walk over the key frames alone, forward and back */
    dec.step(Step::At, -1, 0, p, sh, &why);
    std::vector<std::int64_t> kw{sh.pts_ms};
    while (dec.step(Step::NextKey, -1, 0, p, sh, &why) == VideoDecoder::Moved) kw.push_back(sh.pts_ms);
    CHECK(kw == facts.keyframes);
    std::vector<std::int64_t> kb{sh.pts_ms};
    while (dec.step(Step::PrevKey, -1, 0, p, sh, &why) == VideoDecoder::Moved) kb.push_back(sh.pts_ms);
    std::reverse(kb.begin(), kb.end());
    CHECK(kb == facts.keyframes);

    /* positions: At the frame at or before; AtKey EditModel's snap (the key frame a mark really uses) */
    bool at_ok = true;
    for (std::int64_t t = -30; t <= 5200; t += 37) {
        r = dec.step(Step::At, -1, t, p, sh, &why);
        const Fr want = at_or_before(fs, t);
        at_ok = at_ok && r == VideoDecoder::Moved && sh.pts_ms == want.ms && number_of(p) == want.n;
        r = dec.step(Step::AtKey, -1, t, p, sh, &why);
        const std::int64_t k = model.snap(t);
        at_ok = at_ok && r == VideoDecoder::Moved && sh.pts_ms == k && sh.key && number_of(p) == index_of(fs, k);
        if (!at_ok) {
            std::fprintf(stderr, "decstep: H.264 At / AtKey %lld: %lld #%d\n", static_cast<long long>(t), static_cast<long long>(sh.pts_ms), number_of(p));
            break;
        }
    }
    CHECK(at_ok);

    /* second steps: the key frame at or after (on) / at or before (back) the target; past an end the last / first */
    bool sec_ok = true;
    for (int i = 0; i < n; i += 5) {
        const std::int64_t from = fs[static_cast<std::size_t>(i)].ms;
        dec.step(Step::At, -1, from, p, sh, &why);
        r = dec.step(Step::Forward, -1, 1000, p, sh, &why);
        std::int64_t want = -1;
        for (std::int64_t k : facts.keyframes)
            if (k >= from + 1000) {
                want = k;
                break;
            }
        if (want < 0 && facts.keyframes.back() > from) want = facts.keyframes.back();
        sec_ok = sec_ok && (want < 0 ? r == VideoDecoder::Stayed && sh.pts_ms == from
                                     : r == VideoDecoder::Moved && sh.pts_ms == want && number_of(p) == index_of(fs, want));
        dec.step(Step::At, -1, from, p, sh, &why);
        r = dec.step(Step::Back, -1, 1000, p, sh, &why);
        want = facts.keyframes.front();
        for (std::int64_t k : facts.keyframes)
            if (k <= from - 1000) want = k;
        sec_ok = sec_ok && (want >= from ? r == VideoDecoder::Stayed && sh.pts_ms == from
                                         : r == VideoDecoder::Moved && sh.pts_ms == want && number_of(p) == index_of(fs, want));
    }
    CHECK(sec_ok);

    /* a seek (playback), then steps; playback on from a step */
    std::int64_t pts = -1;
    CHECK(dec.seek(2500));
    CHECK_EQ(dec.next(p, pts, false), static_cast<int>(VideoDecoder::Picture_));
    const int at = number_of(p);
    CHECK(at >= 74 && at <= 76);
    CHECK_EQ(dec.step(Step::NextFrame, -1, 0, p, sh, &why), static_cast<int>(VideoDecoder::Moved));
    CHECK(number_of(p) == at + 1 && sh.pts_ms == fs[static_cast<std::size_t>(at + 1)].ms);
    CHECK_EQ(dec.step(Step::PrevFrame, -1, 0, p, sh, &why), static_cast<int>(VideoDecoder::Moved));
    CHECK(number_of(p) == at);
    CHECK_EQ(dec.step(Step::PrevFrame, -1, 0, p, sh, &why), static_cast<int>(VideoDecoder::Moved));
    CHECK(number_of(p) == at - 1);
    for (int i = 0; i < 3; ++i) {
        CHECK_EQ(dec.next(p, pts, false), static_cast<int>(VideoDecoder::Picture_));
        CHECK(number_of(p) == at + i && pts == fs[static_cast<std::size_t>(at + i)].ms);
    }
    /* past the end and before the start */
    CHECK_EQ(dec.step(Step::At, -1, 99999, p, sh, &why), static_cast<int>(VideoDecoder::Moved));
    CHECK(number_of(p) == n - 1 && sh.last);
    CHECK_EQ(dec.step(Step::NextKey, -1, 0, p, sh, &why), static_cast<int>(VideoDecoder::Stayed));
    CHECK_EQ(dec.step(Step::At, -1, -500, p, sh, &why), static_cast<int>(VideoDecoder::Moved));
    CHECK(number_of(p) == 0 && sh.first);
    CHECK_EQ(dec.step(Step::PrevKey, -1, 0, p, sh, &why), static_cast<int>(VideoDecoder::Stayed));
    CHECK_EQ(dec.step(Step::Back, -1, 1000, p, sh, &why), static_cast<int>(VideoDecoder::Stayed));
    CHECK(sh.first);
    dec.close();

    /* a fresh decoder: the key steps work from a partial index (only what the steps read) */
    VideoDecoder d2;
    CHECK(d2.open(av, f, kW, kH, PixFmt::XRGB8888, &why));
    CHECK_EQ(d2.step(Step::At, -1, 3333, p, sh, &why), static_cast<int>(VideoDecoder::Moved));
    CHECK(!d2.key_index().complete());
    r = d2.step(Step::PrevKey, -1, 0, p, sh, &why);
    CHECK(r == VideoDecoder::Moved && sh.pts_ms == model.key_before(3333));
    r = d2.step(Step::NextKey, -1, 0, p, sh, &why);
    CHECK(r == VideoDecoder::Moved && sh.pts_ms == model.key_after(model.key_before(3333)));
    d2.close();
}

/* ------------------------------------------------------------------------------------------------ the Movie thread */

void movie_steps(const AvLibs &av, const std::string &d)
{
    const std::string f = d + "/scene_001_20261213-120000.mkv"; /* made by mjpeg_steps: 96 frames, 40-41 dropped, 60 damaged */
    std::atomic<bool> playing{false};
    std::atomic<std::int64_t> clk{0};
    Movie mv(av, [&] { return clk.load(); }, [&] { return playing.load(); });
    std::string why;
    CHECK(mv.open(f, kW, kH, PixFmt::XRGB8888, &why));
    CHECK(wait_for(3000, [&] { return mv.presenter().full(); })); /* decoded ahead from the start, as before */

    std::uint64_t n = mv.step(Step::At, 1000);
    CHECK(wait_for(3000, [&] { return mv.picture_ready(n); }));
    MovieStatus st = mv.status();
    CHECK(st.step_done == n && st.step_result == VideoDecoder::Moved && st.step_pts_ms == 1000 && st.step_key);
    CHECK_EQ(mv.presenter().size(), static_cast<std::size_t>(1));
    std::int64_t pts = -1;
    auto pic = mv.presenter().pick(1000, &pts);
    CHECK(pic && pts == 1000 && number_of(*pic) == 30);
    /* the hold: nothing decoded ahead while paused */
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    CHECK_EQ(mv.presenter().size(), static_cast<std::size_t>(0));

    /* steps asked faster than they run: done in order, each from the one before */
    for (int i = 0; i < 5; ++i) n = mv.step(Step::NextFrame);
    CHECK(wait_for(3000, [&] { return mv.picture_ready(n); }));
    st = mv.status();
    CHECK(st.step_done == n && st.step_pts_ms == 35 * 1000 / 30);
    pic = mv.presenter().pick(5000, &pts);
    CHECK(pic && number_of(*pic) == 35 && mv.presenter().size() == 0);
    n = mv.step(Step::NextFrame, 0, 1300); /* the caller's frame on show: 39, then over the gap */
    CHECK(wait_for(3000, [&] { return mv.picture_ready(n); }));
    CHECK_EQ(mv.status().step_pts_ms, 42ll * 1000 / 30);

    /* the first frame: a no-op with the flag, no picture */
    n = mv.step(Step::At, 0);
    CHECK(wait_for(3000, [&] { return mv.picture_ready(n); }));
    mv.presenter().clear();
    n = mv.step(Step::PrevFrame);
    CHECK(wait_for(3000, [&] { return mv.picture_ready(n); }));
    st = mv.status();
    CHECK(st.step_result == VideoDecoder::Stayed && st.step_first && st.step_pts_ms == 0);
    CHECK_EQ(mv.presenter().size(), static_cast<std::size_t>(0));

    /* playing again: on from the frame shown */
    n = mv.step(Step::At, 2500);
    CHECK(wait_for(3000, [&] { return mv.picture_ready(n); }));
    CHECK(mv.presenter().pick(2500, &pts) && pts == 2500);
    clk = 2500;
    playing = true;
    CHECK(wait_for(3000, [&] { return mv.presenter().next_pts() >= 0; }));
    pic = mv.presenter().pick(2533, &pts);
    CHECK(pic && number_of(*pic) == 76 && pts == 76 * 1000 / 30);
    playing = false;

    /* a seek drops the steps not done yet */
    for (int i = 0; i < 10; ++i) mv.step(Step::NextFrame);
    const std::uint64_t s = mv.seek(2000);
    CHECK(wait_for(3000, [&] { return mv.picture_ready(s) && mv.presenter().next_pts() >= 0; }));
    CHECK(std::llabs(mv.presenter().next_pts() - 2000) <= 34);
    CHECK(mv.keyframes().empty()); /* MJPEG: every frame is a key frame, none listed */
    mv.close();
}

void movie_h264(const AvLibs &av, const std::string &d)
{
    const std::string f = d + "/scene_010_20261213-120000-g1.mp4"; /* made by h264_steps */
    const std::vector<VPk> pk = video_packets(av, f);
    if (pk.empty()) return;
    std::vector<std::int64_t> keys;
    for (const VPk &p : pk)
        if (p.key) keys.push_back(p.ms);
    std::atomic<bool> playing{false};
    Movie mv(av, [] { return 0; }, [&] { return playing.load(); });
    std::string why;
    CHECK(mv.open(f, kW, kH, PixFmt::XRGB8888, &why));
    std::uint64_t n = mv.step(Step::AtKey, 2600);
    CHECK(wait_for(5000, [&] { return mv.picture_ready(n); }));
    MovieStatus st = mv.status();
    CHECK(st.step_result == VideoDecoder::Moved && st.step_key);
    CHECK(std::find(keys.begin(), keys.end(), st.step_pts_ms) != keys.end() && st.step_pts_ms <= 2600);
    std::int64_t pts = -1;
    auto pic = mv.presenter().pick(st.step_pts_ms, &pts);
    CHECK(pic && pts == st.step_pts_ms);
    CHECK(pic && pk[static_cast<std::size_t>(number_of(*pic))].ms == pts);
    for (int i = 0; i < 3; ++i) n = mv.step(Step::NextKey);
    CHECK(wait_for(5000, [&] { return mv.picture_ready(n); }));
    st = mv.status();
    CHECK(std::find(keys.begin(), keys.end(), st.step_pts_ms) != keys.end());
    const std::vector<std::int64_t> known = mv.keyframes();
    bool subset = !known.empty();
    for (std::int64_t k : known) subset = subset && std::find(keys.begin(), keys.end(), k) != keys.end();
    CHECK(subset);
    mv.close();
}

} // namespace

void test_decoder_step()
{
    key_index();
    std::string why;
    const AvLibs *av = real_av_libs(&why);
    if (!av || !TurboJpeg::get().can_encode()) {
        SKIP("decstep: needs FFmpeg's libraries and libturbojpeg");
        return;
    }
    const std::string d = make_temp_dir("decstep");
    av->log_set_level(av::kLogQuiet); /* FFmpeg's stream probe says so for every damaged frame */
    mjpeg_steps(*av, d);
    mjpeg_damaged(*av, d);
    mjpeg_cost(*av, d);
    h264_steps(*av, d, 1);
    h264_steps(*av, d, 2);
    movie_steps(*av, d);
    movie_h264(*av, d);
    av->log_set_level(av::kLogError); /* as real_av_libs() left it */
    rm_tree(d);
}
