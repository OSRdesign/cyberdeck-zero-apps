/*
 * SPDX-License-Identifier: MIT
 *
 * VHS tests, P2a (0.2.0): H.264 recording. The pixel conversions that feed the encoders (pure), the fragmented-MP4 repair on
 * hand-built box files (a cut in every place a power pull can land), then the recorder on the build box's real libavcodec
 * (x264, FFmpeg 6.1 = the 60 set in WSL) with MJPEG frames of the ffmpeg-made 720p fixture and with synthetic YUYV frames:
 * a fragmented MP4 with AAC, a constant-rate timeline, every fragment decodable, a split at a keyframe, the hardware encoder
 * missing (the recorder stops with the Encoder reason and leaves no file), and the repair of files cut at fixed-seed offsets.
 */
#include "check.hpp"
#include "fixtures_seveninch.hpp"

#include "modes/formats.hpp"
#include "record/av_libs.hpp"
#include "record/fmp4_repair.hpp"
#include "record/journal.hpp"
#include "record/pixconv.hpp"
#include "record/recorder.hpp"
#include "scenes/fileops.hpp"
#include "scenes/index.hpp"

#include <sys/stat.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <thread>

using namespace vhs;

namespace {

/* ------------------------------------------------------------------------------------------------ the conversions */

void pixconv()
{
    CHECK_EQ(static_cast<int>(luma_full_to_video(0)), 16);
    CHECK_EQ(static_cast<int>(luma_full_to_video(255)), 235);
    CHECK_EQ(static_cast<int>(luma_full_to_video(128)), 126); /* mid grey: 16 + 128 * 219 / 255 = 125.9 */
    CHECK_EQ(static_cast<int>(chroma_full_to_video(128)), 128);
    CHECK_EQ(static_cast<int>(chroma_full_to_video(0)), 16);
    CHECK_EQ(static_cast<int>(chroma_full_to_video(255)), 240);
    bool mono = true;
    for (int i = 1; i < 256; ++i)
        mono = mono && luma_full_to_video(static_cast<std::uint8_t>(i)) >= luma_full_to_video(static_cast<std::uint8_t>(i - 1)) &&
               chroma_full_to_video(static_cast<std::uint8_t>(i)) >= chroma_full_to_video(static_cast<std::uint8_t>(i - 1));
    CHECK(mono);

    /* YUYV 4x2: Y values 10..17, the chroma of the line pair averaged */
    const std::uint8_t yuyv[16] = {10, 100, 11, 200, 12, 110, 13, 210, /* line 0: Y U Y V Y U Y V */
                                   14, 102, 15, 202, 16, 112, 17, 212}; /* line 1 */
    std::uint8_t y[8], u[2], v[2];
    I420Dst d;
    d.y = y, d.u = u, d.v = v, d.ys = 4, d.us = 2, d.vs = 2;
    yuyv_to_i420(yuyv, 8, 4, 2, d);
    for (int i = 0; i < 8; ++i) CHECK_EQ(static_cast<int>(y[i]), 10 + i);
    CHECK_EQ(static_cast<int>(u[0]), 101); /* (100 + 102 + 1) / 2 */
    CHECK_EQ(static_cast<int>(v[0]), 201);
    CHECK_EQ(static_cast<int>(u[1]), 111);
    CHECK_EQ(static_cast<int>(v[1]), 211);

    /* planar 4:2:2 (a JPEG's yuvj422p) to 4:2:0 in the video range: the chroma of two lines averaged, the range squeezed */
    const std::uint8_t sy[8] = {0, 255, 0, 255, 0, 255, 0, 255};
    const std::uint8_t su[4] = {128, 128, 0, 255}; /* 2 wide, 2 lines */
    const std::uint8_t sv[4] = {128, 128, 255, 0};
    PlanarSrc s;
    s.y = sy, s.u = su, s.v = sv, s.ys = 4, s.us = 2, s.vs = 2;
    s.chroma_422 = true;
    s.full_range = true;
    std::uint8_t y2[8], u2[2], v2[2];
    I420Dst d2;
    d2.y = y2, d2.u = u2, d2.v = v2, d2.ys = 4, d2.us = 2, d2.vs = 2;
    planar_to_i420(s, 4, 2, d2);
    CHECK_EQ(static_cast<int>(y2[0]), 16);
    CHECK_EQ(static_cast<int>(y2[1]), 235);
    CHECK_EQ(static_cast<int>(u2[0]), static_cast<int>(chroma_full_to_video(64))); /* (128 + 0 + 1) / 2 = 64, then squeezed */
    CHECK_EQ(static_cast<int>(u2[1]), static_cast<int>(chroma_full_to_video(192))); /* (128 + 255 + 1) / 2 = 192 */
    /* 4:2:0 limited range is a plain copy */
    PlanarSrc c = s;
    c.chroma_422 = false;
    c.full_range = false;
    const std::uint8_t cu[2] = {90, 91}, cv[2] = {92, 93};
    c.u = cu, c.v = cv;
    c.y = sy;
    planar_to_i420(c, 4, 2, d2);
    CHECK_EQ(static_cast<int>(y2[1]), 255);
    CHECK_EQ(static_cast<int>(u2[0]), 90);
    CHECK_EQ(static_cast<int>(v2[1]), 93);
}

/* the SPS and PPS an encoder with no extradata of its own (the V4L2 one) puts in its first keyframe */
void annexb_headers()
{
    auto bytes = [](std::initializer_list<int> v) {
        std::vector<std::uint8_t> out;
        for (int x : v) out.push_back(static_cast<std::uint8_t>(x));
        return out;
    };
    /* SPS, PPS, an SEI, then the IDR slice: the SPS and PPS come back with 4-byte start codes, the SEI and the slice do not */
    std::vector<std::uint8_t> k = bytes({0, 0, 0, 1, 0x67, 0x64, 0x00, 0x1f, 0, 0, 0, 1, 0x68, 0xee, 0x3c, 0x80, 0, 0, 1, 0x06, 0x05, 0x01, 0, 0, 0, 1, 0x65,
                                         0x88, 0x84, 0x00, 0x20});
    std::vector<std::uint8_t> h = h264_annexb_headers(k.data(), k.size());
    CHECK(h == bytes({0, 0, 0, 1, 0x67, 0x64, 0x00, 0x1f, 0, 0, 0, 1, 0x68, 0xee, 0x3c, 0x80}));
    /* 3-byte start codes in the stream */
    k = bytes({0, 0, 1, 0x67, 0x42, 0xc0, 0x1e, 0, 0, 1, 0x68, 0xce, 0x38, 0x80, 0, 0, 1, 0x65, 0x88});
    h = h264_annexb_headers(k.data(), k.size());
    CHECK(h == bytes({0, 0, 0, 1, 0x67, 0x42, 0xc0, 0x1e, 0, 0, 0, 1, 0x68, 0xce, 0x38, 0x80}));
    /* no headers: the packet starts at a slice; or it is empty; or it is not Annex B */
    k = bytes({0, 0, 0, 1, 0x41, 0x9a, 0x00, 0x10});
    CHECK(h264_annexb_headers(k.data(), k.size()).empty());
    CHECK(h264_annexb_headers(k.data(), 0).empty());
    k = bytes({0x65, 0x88, 0x84});
    CHECK(h264_annexb_headers(k.data(), k.size()).empty());
    /* a start code at the very end does not run past it */
    k = bytes({0, 0, 0, 1, 0x67, 0x64, 0, 0, 0, 1});
    h = h264_annexb_headers(k.data(), k.size());
    CHECK(h == bytes({0, 0, 0, 1, 0x67, 0x64}));
}

/* The board test of 2026-12-03 (Pi 4B, h264_v4l2m2m): the recording's moov had an empty avcC and its first packet no SPS or PPS. */
void seveninch_sample()
{
    FileOps &ops = posix_file_ops();
    /* the real first sample, in Annex B form again: an IDR slice and nothing before it, so the header code finds none */
    std::vector<std::uint8_t> annexb = {0, 0, 0, 1};
    annexb.insert(annexb.end(), kSeveninchFirstSample + 4, kSeveninchFirstSample + sizeof kSeveninchFirstSample);
    CHECK_EQ(static_cast<int>(annexb[4] & 0x1F), 5);
    CHECK(h264_annexb_headers(annexb.data(), annexb.size()).empty());
    /* with an SPS and a PPS in front of the same real slice, they come out exactly (the in-band form of an encoder without the
     * global-header flag) */
    const std::vector<std::uint8_t> sps = {0, 0, 0, 1, 0x67, 0x64, 0x00, 0x1f, 0xac, 0xd9, 0x40}, pps = {0, 0, 0, 1, 0x68, 0xee, 0x3c, 0x80};
    std::vector<std::uint8_t> with = sps;
    with.insert(with.end(), pps.begin(), pps.end());
    const std::vector<std::uint8_t> want = with;
    with.insert(with.end(), annexb.begin(), annexb.end());
    CHECK(h264_annexb_headers(with.data(), with.size()) == want);
    /* a 3-byte start code in front of the slice and of the PPS */
    std::vector<std::uint8_t> three = sps;
    three.insert(three.end(), {0, 0, 1, 0x68, 0xee, 0x3c, 0x80, 0, 0, 1});
    three.insert(three.end(), kSeveninchFirstSample + 4, kSeveninchFirstSample + sizeof kSeveninchFirstSample);
    CHECK(h264_annexb_headers(three.data(), three.size()) == want);

    /* the real moov: its avcC box is 8 bytes (empty): not a playable header */
    const std::string dir = make_temp_dir("sev");
    std::string file(reinterpret_cast<const char *>(kSeveninchFtyp), sizeof kSeveninchFtyp);
    file.append(reinterpret_cast<const char *>(kSeveninchMoov), sizeof kSeveninchMoov);
    const std::string p = dir + "/sev.mp4";
    CHECK(write_file(p, file));
    int avcc = -1;
    CHECK(!fmp4_has_avcc(ops, p, &avcc));
    CHECK_EQ(avcc, 8);
    /* a header with a real avcC (6 record bytes, one SPS, one PPS) is */
    std::string moov = "moov";
    std::string avc = "avcC";
    avc += std::string("\x01\x64\x00\x1f\xff\xe1", 6) + std::string("\x00\x03\x67\x64\x00", 5) + std::string("\x01\x00\x02\x68\xee", 5);
    const std::uint32_t al = static_cast<std::uint32_t>(avc.size() + 4);
    std::string box_a;
    for (int i = 3; i >= 0; --i) box_a += static_cast<char>((al >> (8 * i)) & 0xFF);
    box_a += avc;
    const std::uint32_t ml = static_cast<std::uint32_t>(8 + box_a.size());
    std::string good(reinterpret_cast<const char *>(kSeveninchFtyp), sizeof kSeveninchFtyp);
    for (int i = 3; i >= 0; --i) good += static_cast<char>((ml >> (8 * i)) & 0xFF);
    good += moov + box_a;
    CHECK(write_file(p, good));
    CHECK(fmp4_has_avcc(ops, p, &avcc) && avcc == static_cast<int>(al));
    CHECK(!fmp4_has_avcc(ops, dir + "/missing.mp4"));
    CHECK(write_file(p, std::string("not an mp4 at all, only text, no boxes")));
    CHECK(!fmp4_has_avcc(ops, p));
    rm_tree(dir);
}

/* ------------------------------------------------------------------------------------------------ box files */

std::string box(const char *type, std::size_t payload, bool wide = false)
{
    std::string b;
    const std::uint64_t size = payload + (wide ? 16 : 8);
    if (wide) {
        b += std::string("\0\0\0\1", 4);
        b += type;
        for (int i = 7; i >= 0; --i) b += static_cast<char>((size >> (8 * i)) & 0xFF);
    } else {
        for (int i = 3; i >= 0; --i) b += static_cast<char>((size >> (8 * i)) & 0xFF);
        b += type;
    }
    b += std::string(payload, 'x');
    return b;
}

void fmp4_boxes()
{
    FileOps &ops = posix_file_ops();
    const std::string dir = make_temp_dir("fmp4");
    const std::string head = box("ftyp", 16) + box("moov", 200);
    const std::string f1 = box("moof", 40) + box("mdat", 1000);
    const std::string f2 = box("moof", 40, true) + box("mdat", 900); /* a 64-bit size box */
    const std::string f3 = box("moof", 40) + box("mdat", 1100);
    const std::string full = head + f1 + f2 + f3;
    const std::string p = dir + "/a.mp4";

    CHECK(write_file(p, full));
    Fmp4Scan s = fmp4_scan(ops, p);
    CHECK(s.ok && s.fragments == 3 && s.has_moov);
    CHECK_EQ(s.good_end, static_cast<std::uint64_t>(full.size()));
    CHECK_EQ(s.size, static_cast<std::uint64_t>(full.size()));

    /* a power pull inside the last fragment's mdat, between its moof and mdat, inside its moof */
    const std::size_t end2 = (head + f1 + f2).size();
    for (std::size_t cut : {full.size() - 1, full.size() - 600, end2 + 40 + 8 + 5, end2 + 20, end2 + 3, end2 + 1}) {
        CHECK(write_file(p, full.substr(0, cut)));
        s = fmp4_trim(ops, p);
        CHECK(s.ok);
        CHECK_EQ(s.fragments, 2);
        CHECK_EQ(s.good_end, static_cast<std::uint64_t>(end2));
        struct stat sb;
        CHECK(stat(p.c_str(), &sb) == 0 && static_cast<std::size_t>(sb.st_size) == end2); /* trimmed on disk */
        CHECK(fmp4_scan(ops, p).ok);
    }
    /* a cut exactly at a fragment's end loses nothing */
    CHECK(write_file(p, full.substr(0, end2)));
    s = fmp4_trim(ops, p);
    CHECK(s.ok && s.fragments == 2 && s.good_end == s.size);
    /* garbage after the last fragment (a zero-filled tail after a power cut) */
    CHECK(write_file(p, full + std::string(4096, '\0')));
    s = fmp4_trim(ops, p);
    CHECK(s.ok && s.fragments == 3 && s.good_end == full.size());
    /* a closed file's mfra at the end stays */
    CHECK(write_file(p, full + box("mfra", 32)));
    s = fmp4_trim(ops, p);
    CHECK(s.ok && s.good_end == full.size() + 40);
    /* nothing to save: the cut came before the first fragment, inside the header, or the file is no MP4 */
    CHECK(write_file(p, head + f1.substr(0, 30)));
    CHECK(!fmp4_scan(ops, p).ok);
    CHECK(write_file(p, head));
    CHECK(!fmp4_scan(ops, p).ok);
    CHECK(write_file(p, head.substr(0, head.size() - 5)));
    CHECK(!fmp4_scan(ops, p).ok);
    CHECK(write_file(p, std::string("this is not an MP4 file at all, only text\n")));
    CHECK(!fmp4_scan(ops, p).ok);
    CHECK(!fmp4_trim(ops, dir + "/missing.mp4").ok);
    /* a moof with no header before it is not believed */
    CHECK(write_file(p, box("ftyp", 16) + f1));
    CHECK(!fmp4_scan(ops, p).ok);
    rm_tree(dir);
}

/* ------------------------------------------------------------------------------------------------ the recorder */

bool have_tool(const char *t)
{
    return std::system(("command -v " + std::string(t) + " > /dev/null 2>&1").c_str()) == 0;
}

std::string run_cmd(const std::string &cmd)
{
    std::string out;
    FILE *p = popen(cmd.c_str(), "r");
    if (!p) return out;
    char buf[65536];
    std::size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, p)) > 0) out.append(buf, n);
    pclose(p);
    return out;
}

std::map<std::string, std::string> kv_lines(const std::string &text)
{
    std::map<std::string, std::string> m;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        const std::size_t eq = line.find('=');
        if (eq != std::string::npos) m[line.substr(0, eq)] = line.substr(eq + 1);
    }
    return m;
}

std::map<std::string, std::string> probe_stream(const std::string &file, const char *sel)
{
    return kv_lines(run_cmd(std::string("ffprobe -v error -select_streams ") + sel +
                            " -count_packets -show_entries stream=codec_name,profile,pix_fmt,nb_read_packets,sample_rate,channels,"
                            "width,height -of default=nw=1 '" + file + "' 2>&1"));
}

std::vector<double> video_pts(const std::string &file)
{
    std::vector<double> v;
    std::istringstream in(run_cmd("ffprobe -v error -select_streams v -show_entries packet=pts_time -of csv=p=0 '" + file + "'"));
    std::string line;
    while (std::getline(in, line))
        if (!line.empty() && line != "N/A") v.push_back(std::atof(line.c_str()));
    return v;
}

/* what ffmpeg says decoding the whole file (empty: clean) */
std::string decode_errors(const std::string &file)
{
    return run_cmd("ffmpeg -v error -i '" + file + "' -f null - 2>&1");
}

std::vector<std::string> load_jpegs()
{
    std::vector<std::string> v;
    const std::string p = fixture("testsrc-720.mjpg");
    std::string all;
    if (!p.empty()) {
        std::ifstream in(p, std::ios::binary);
        all.assign((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    }
    std::size_t at = 0;
    while (at + 4 < all.size()) {
        const std::size_t s = all.find("\xFF\xD8", at);
        if (s == std::string::npos) break;
        const std::size_t e = all.find("\xFF\xD9", s + 2);
        if (e == std::string::npos) break;
        v.push_back(all.substr(s, e + 2 - s));
        at = e + 2;
    }
    return v;
}

struct Run {
    FrameSrc src = FrameSrc::Mjpeg;
    int w = 1280, h = 720, fps = 30, frames = 90;
    bool audio = true;
    std::string folder, stem;
    EncoderPlan plan;
    std::uint64_t split = 0, margin = 16ull << 20;
    int rate = 16000, ch = 2;
};

EncoderPlan x264(const char *preset = "ultrafast", int crf = 28)
{
    EncoderPlan e;
    e.enc = EncKind::Software;
    e.ffname = "libx264";
    e.preset = preset;
    e.crf = crf;
    return e;
}

RecorderStatus record(const AvLibs &av, const std::vector<std::string> &jpegs, const Run &o)
{
    RecorderConfig rc;
    rc.av = &av;
    rc.ops = &posix_file_ops();
    rc.folder = o.folder;
    rc.stem = o.stem;
    rc.video.codec = VideoCodec::H264;
    rc.video.w = o.w;
    rc.video.h = o.h;
    rc.video.fps = o.fps;
    rc.enc = o.plan;
    rc.src = o.src;
    if (o.audio) {
        rc.audio_rate = o.rate;
        rc.audio_channels = o.ch;
    }
    rc.split_bytes = o.split;
    rc.split_margin = o.margin;
    rc.min_free_bytes = 0;
    rc.ring_seconds = 60; /* the test pushes faster than real time */
    rc.free_space = [] { return UINT64_MAX / 2; };
    rc.started_unix = 1763145120;
    Recorder r(rc);
    r.start();
    const std::int64_t ta0 = 2000LL * 1000000000LL; /* the microphone started 0.5 s before the first frame */
    const std::int64_t tv0_us = (ta0 + 500000000LL) / 1000 + 137;
    auto t_of = [&](std::uint64_t p) { return ta0 + static_cast<std::int64_t>(std::llround(static_cast<double>(p) / o.rate * 1e9)); };
    auto ts_of = [&](int i) { return tv0_us + static_cast<std::int64_t>(i) * 1000000 / o.fps; };
    std::uint64_t pushed = 0, next_clock = 1024;
    std::vector<std::int16_t> chunk(1024 * static_cast<std::size_t>(o.ch));
    auto push_audio_until = [&](std::int64_t ns) {
        while (o.audio && t_of(pushed + 1024) <= ns) {
            for (int i = 0; i < 1024; ++i) {
                const double ph = 2 * M_PI * 440.0 * static_cast<double>(pushed + static_cast<std::uint64_t>(i)) / o.rate;
                for (int c = 0; c < o.ch; ++c) chunk[static_cast<std::size_t>(i * o.ch + c)] = static_cast<std::int16_t>(std::lround(8000.0 * std::sin(ph)));
            }
            r.write(chunk.data(), 1024);
            pushed += 1024;
            if (pushed >= next_clock) {
                r.audio_clock(t_of(pushed), pushed);
                next_clock += static_cast<std::uint64_t>(o.rate) * 2;
            }
        }
    };
    std::string yuyv;
    if (o.src == FrameSrc::Yuyv) yuyv.assign(static_cast<std::size_t>(o.w) * static_cast<std::size_t>(o.h) * 2, 0);
    for (int i = 0; i < o.frames; ++i) {
        push_audio_until(ts_of(i) * 1000 + 40000000LL);
        if (o.src == FrameSrc::Yuyv) { /* a moving gradient */
            for (int y = 0; y < o.h; ++y)
                for (int x = 0; x < o.w; ++x) {
                    const std::size_t at = (static_cast<std::size_t>(y) * static_cast<std::size_t>(o.w) + static_cast<std::size_t>(x)) * 2;
                    yuyv[at] = static_cast<char>(16 + ((x + 3 * i) * 219 / o.w) % 220);
                    yuyv[at + 1] = static_cast<char>(128);
                }
            r.push_video(reinterpret_cast<const std::uint8_t *>(yuyv.data()), yuyv.size(), ts_of(i));
        } else {
            const std::string &j = jpegs[static_cast<std::size_t>(i) % jpegs.size()];
            r.push_video(reinterpret_cast<const std::uint8_t *>(j.data()), j.size(), ts_of(i));
        }
        if (r.status().finished) break;
    }
    push_audio_until(ts_of(o.frames) * 1000 + 100000000LL);
    wait_for(20000, [&] { return r.status().frames >= static_cast<std::uint64_t>(o.frames) || r.status().finished; });
    r.request_stop(RecStop::User);
    r.join();
    return r.status();
}

void recorder_h264()
{
    std::string why;
    const AvLibs *av = real_av_libs(&why);
    if (!av) {
        SKIP(("h264: no FFmpeg libraries on the build box (" + why + ")").c_str());
        return;
    }
    const AvLibs &lib = *av;
    if (!lib.find_encoder_by_name("libx264")) {
        SKIP("h264: this FFmpeg has no libx264");
        return;
    }
    const bool probe = have_tool("ffprobe") && have_tool("ffmpeg");
    if (!probe) std::fprintf(stderr, "h264: ffprobe / ffmpeg MISSING on the build box: the ffprobe checks are NOT run\n");
    const std::vector<std::string> jpegs = load_jpegs();
    const std::string dir = make_temp_dir("h264");

    /* 1. 3 s of MJPEG 1280x720 through x264 with a 16 kHz stereo tone: a fragmented MP4, H.264 + AAC, 90 packets */
    if (jpegs.size() >= 2) {
        Run o;
        o.folder = dir;
        o.stem = "scene_001_nodate";
        o.plan = x264();
        const RecorderStatus st = record(lib, jpegs, o);
        CHECK(st.error.empty());
        CHECK_EQ(st.frames, 90ull);
        CHECK_EQ(st.skipped, 0ull);
        CHECK_EQ(st.ring_drops, 0ull);
        CHECK(st.audio);
        CHECK_EQ(st.parts, 1);
        CHECK(st.stop == RecStop::User);
        CHECK_EQ(st.encoder, std::string("libx264"));
        CHECK(st.queue_cap > 0);
        const std::string f = dir + "/scene_001_nodate.mp4";
        struct stat sb;
        CHECK(stat(f.c_str(), &sb) == 0 && sb.st_size > 1000);
        CHECK(stat((dir + "/scene_001_nodate.mkv").c_str(), &sb) != 0); /* H.264 is never in MKV */
        Journal j;
        CHECK(journal_read(posix_file_ops(), journal_path(dir, "scene_001_nodate"), j));
        CHECK_EQ(j.state, std::string("closed"));
        CHECK(j.parts.size() == 1 && j.parts[0] == "scene_001_nodate.mp4");
        const Fmp4Scan fs = fmp4_scan(posix_file_ops(), f);
        CHECK(fs.ok && fs.fragments >= 1 && fs.good_end == fs.size);
        /* the Scenes list's probe: the codec, the size and the duration of a fragmented MP4 (it has none in its header) */
        const SceneMeta pm = probe_movie(lib, f);
        CHECK(pm.ok && pm.codec == "H.264" && pm.w == 1280 && pm.h == 720);
        CHECK(pm.duration_ms >= 2900 && pm.duration_ms <= 3200);
        std::fprintf(stderr, "h264: 3 s of 720p MJPEG through x264: %llu bytes, %d fragment(s)\n", static_cast<unsigned long long>(st.bytes), fs.fragments);
        if (probe) {
            auto v = probe_stream(f, "v:0");
            auto a = probe_stream(f, "a:0");
            CHECK_EQ(v["codec_name"], std::string("h264"));
            CHECK_EQ(v["width"], std::string("1280"));
            CHECK_EQ(v["height"], std::string("720"));
            CHECK_EQ(v["pix_fmt"], std::string("yuv420p"));
            CHECK_EQ(v["nb_read_packets"], std::string("90"));
            CHECK_EQ(a["codec_name"], std::string("aac"));
            CHECK_EQ(a["sample_rate"], std::string("16000"));
            const std::vector<double> vp = video_pts(f);
            CHECK_EQ(vp.size(), static_cast<std::size_t>(90));
            bool cfr = vp.size() == 90;
            for (std::size_t i = 1; i < vp.size() && cfr; ++i) cfr = std::fabs((vp[i] - vp[i - 1]) - 1.0 / 30) < 0.0021;
            CHECK(cfr); /* a constant-rate timeline: every step 33 or 34 ms */
            CHECK(decode_errors(f).empty());
            const std::string kf = run_cmd("ffprobe -v error -select_streams v -show_entries packet=flags -of csv=p=0 '" + f + "'");
            int keys = 0;
            std::istringstream in(kf);
            std::string line;
            while (std::getline(in, line)) keys += line.find('K') != std::string::npos;
            CHECK(keys >= 3 && keys <= 4); /* a keyframe every second */
        }
    } else {
        SKIP("h264: no MJPEG fixture (no ffmpeg on the build box)");
    }

    /* 2. packed YUYV 640x480 (the Zero 2 W's default) without sound */
    {
        Run o;
        o.folder = dir;
        o.stem = "scene_002_nodate";
        o.src = FrameSrc::Yuyv;
        o.w = 640;
        o.h = 480;
        o.audio = false;
        o.frames = 60;
        o.plan = x264();
        const RecorderStatus st = record(lib, jpegs, o);
        CHECK(st.error.empty());
        CHECK_EQ(st.frames, 60ull);
        CHECK(!st.audio);
        const std::string f = dir + "/scene_002_nodate.mp4";
        if (probe) {
            auto v = probe_stream(f, "v:0");
            CHECK_EQ(v["codec_name"], std::string("h264"));
            CHECK_EQ(v["width"], std::string("640"));
            CHECK_EQ(v["nb_read_packets"], std::string("60"));
            CHECK(decode_errors(f).empty());
            CHECK(probe_stream(f, "a:0").count("codec_name") == 0);
        }
    }

    /* 3. the hardware encoder is missing (this box has no V4L2 codec node): the recorder stops with the Encoder reason and
     * leaves no file and no journal, so the controller can fall back */
    if (jpegs.size() >= 2) {
        Run o;
        o.folder = dir;
        o.stem = "scene_003_nodate";
        o.audio = false;
        o.frames = 10;
        o.plan.enc = EncKind::Hardware;
        o.plan.ffname = "h264_v4l2m2m";
        o.plan.kbps = 4000;
        const RecorderStatus st = record(lib, jpegs, o);
        CHECK(st.stop == RecStop::Encoder);
        CHECK_EQ(st.frames, 0ull);
        CHECK(!st.error.empty());
        struct stat sb;
        CHECK(stat((dir + "/scene_003_nodate.mp4").c_str(), &sb) != 0);
        CHECK(stat(journal_path(dir, "scene_003_nodate").c_str(), &sb) != 0);
        std::fprintf(stderr, "h264: the hardware encoder missing: %s\n", st.error.c_str());
    }

    /* 4. a split at a keyframe: every part starts with one and plays alone, no frame lost */
    if (jpegs.size() >= 2 && probe) {
        Run o;
        o.folder = dir;
        o.stem = "scene_004_nodate";
        o.frames = 210;
        o.plan = x264();
        o.split = 120000;
        o.margin = 2000;
        const RecorderStatus st = record(lib, jpegs, o);
        CHECK(st.error.empty());
        CHECK(st.parts >= 2);
        long total = 0;
        for (const std::string &name : st.files) {
            const std::string f = dir + "/" + name;
            CHECK(name.size() > 4 && name.substr(name.size() - 4) == ".mp4");
            CHECK(decode_errors(f).empty());
            total += std::atol(probe_stream(f, "v:0")["nb_read_packets"].c_str());
            const std::string first = run_cmd("ffprobe -v error -select_streams v -read_intervals %+#1 -show_entries packet=flags -of csv=p=0 '" + f + "'");
            CHECK(first.find('K') != std::string::npos);
            const std::vector<double> vp = video_pts(f);
            CHECK(!vp.empty() && vp.front() < 0.25); /* each part starts at its own 0 */
        }
        CHECK_EQ(total, 210l);
        std::fprintf(stderr, "h264: split at a keyframe: %d parts, %ld frames in all\n", st.parts, total);
    }

    /* 4b. an encoder whose headers come from the context's extradata read after its first packet, or from the first packet
     * (the way FFmpeg's V4L2 encoder gives them; libx264 stands in on the PC): both paths end in an MP4 whose avcC is there */
    if (jpegs.size() >= 2 && probe) {
        for (int gh = 1; gh >= 0; --gh) {
            Run o;
            o.folder = dir;
            o.stem = gh ? "scene_006_nodate" : "scene_007_nodate";
            o.audio = false;
            o.frames = 60;
            o.plan = x264();
            o.plan.enc = EncKind::Hardware; /* the probe path */
            o.plan.global_header = gh != 0;
            const RecorderStatus st = record(lib, jpegs, o);
            CHECK(st.error.empty());
            CHECK_EQ(st.frames, 60ull);
            CHECK(!st.bad_header);
            const std::string f = dir + "/" + o.stem + ".mp4";
            int avcc = 0;
            CHECK(fmp4_has_avcc(posix_file_ops(), f, &avcc));
            CHECK(avcc > 18);
            CHECK(decode_errors(f).empty());
            const SceneMeta pm = probe_movie(lib, f);
            CHECK(pm.ok && pm.codec == "H.264" && pm.w == 1280);
            std::fprintf(stderr, "h264: probe path, global header %s: avcC %d bytes, file plays\n", gh ? "on" : "off", avcc);
        }
        /* an encoder that gives no headers at all (libx264 without the flag, used as a software row): no MP4 is started, the
         * recorder stops with the Encoder reason, no file and no journal are left (the controller goes on in MJPEG copy) */
        Run o;
        o.folder = dir;
        o.stem = "scene_008_nodate";
        o.audio = false;
        o.frames = 20;
        o.plan = x264();
        o.plan.global_header = false;
        const RecorderStatus st = record(lib, jpegs, o);
        CHECK(st.stop == RecStop::Encoder);
        CHECK_EQ(st.frames, 0ull);
        CHECK(st.error.find("SPS and PPS") != std::string::npos);
        struct stat sb;
        CHECK(stat((dir + "/scene_008_nodate.mp4").c_str(), &sb) != 0);
        CHECK(stat(journal_path(dir, "scene_008_nodate").c_str(), &sb) != 0);
        /* the repair of a file whose header has no SPS and PPS (the sample of the Pi 4B): trimmed but not claimed repaired */
        std::string bad(reinterpret_cast<const char *>(kSeveninchFtyp), sizeof kSeveninchFtyp);
        bad.append(reinterpret_cast<const char *>(kSeveninchMoov), sizeof kSeveninchMoov);
        bad += box("moof", 40) + box("mdat", 1000) + box("moof", 40) + std::string(30, 'x');
        const std::string rep2 = dir + "/rep2";
        make_dirs(rep2);
        CHECK(write_file(rep2 + "/nohdr.mp4", bad));
        Journal jn;
        jn.file = "nohdr.mp4";
        jn.parts = {jn.file};
        CHECK_EQ(journal_write(posix_file_ops(), rep2, "nohdr", jn), 0);
        const std::vector<RepairItem> ri = repair_open_journals(posix_file_ops(), lib, rep2);
        CHECK(ri.size() == 1 && ri[0].damaged && !ri[0].repaired);
        CHECK(ri[0].error.find("avcC") != std::string::npos);
    }

    /* 5. the repair: a 7 s scene cut at fixed-seed offsets, as a power pull leaves it */
    if (jpegs.size() >= 2 && probe) {
        Run o;
        o.folder = dir;
        o.stem = "scene_005_nodate";
        o.frames = 210;
        o.plan = x264();
        const RecorderStatus st = record(lib, jpegs, o);
        CHECK(st.error.empty());
        const std::string src = dir + "/scene_005_nodate.mp4";
        std::string whole;
        {
            std::ifstream in(src, std::ios::binary);
            whole.assign((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        }
        const Fmp4Scan full = fmp4_scan(posix_file_ops(), src);
        CHECK(full.ok && full.fragments >= 3);
        const std::string rep = dir + "/rep";
        make_dirs(rep);
        unsigned seed = 20261202;
        int repaired = 0, cuts = 0;
        for (int k = 0; k < 8; ++k) {
            seed = seed * 1103515245u + 12345u;
            /* after the first fragment (the header comes with it); the last cut is 1 byte short of the end */
            const double frac = 0.3 + 0.7 * static_cast<double>((seed >> 8) & 0xFFFF) / 65535.0;
            const std::size_t cut = k == 7 ? whole.size() - 1 : static_cast<std::size_t>(frac * static_cast<double>(whole.size()));
            const std::string stem = "cut" + std::to_string(k);
            CHECK(write_file(rep + "/" + stem + ".mp4", whole.substr(0, cut)));
            Journal j;
            j.file = stem + ".mp4";
            j.parts = {j.file};
            CHECK_EQ(journal_write(posix_file_ops(), rep, stem, j), 0);
            ++cuts;
            const std::vector<RepairItem> items = repair_open_journals(posix_file_ops(), lib, rep);
            const RepairItem *it = nullptr;
            for (const RepairItem &x : items)
                if (x.stem == stem) it = &x;
            if (!it || !it->repaired) {
                std::fprintf(stderr, "h264 repair: cut %d at %zu of %zu bytes was not repaired\n", k, cut, whole.size());
                CHECK(false);
                continue;
            }
            ++repaired;
            Journal after;
            CHECK(journal_read(posix_file_ops(), journal_path(rep, stem), after));
            CHECK_EQ(after.state, std::string("closed"));
            CHECK(after.repaired);
            CHECK(decode_errors(rep + "/" + stem + ".mp4").empty());
            const SceneMeta rm = probe_movie(lib, rep + "/" + stem + ".mp4");
            CHECK(rm.ok && rm.codec == "H.264"); /* the repaired file lists as a movie (its duration comes from the packets) */
            const std::vector<double> vp = video_pts(rep + "/" + stem + ".mp4");
            /* plays to within a fragment (2 s) and a keyframe interval (1 s) of the cut */
            const double cut_s = 7.0 * static_cast<double>(cut) / static_cast<double>(whole.size());
            CHECK(!vp.empty() && vp.back() >= cut_s - 4.5);
            std::fprintf(stderr, "h264 repair: cut at %.0f %% (about %.2f s): repaired, %zu frames, last at %.2f s\n",
                         100.0 * static_cast<double>(cut) / static_cast<double>(whole.size()), cut_s, vp.size(), vp.empty() ? 0.0 : vp.back());
        }
        CHECK_EQ(repaired, cuts);
        /* a cut inside the header: nothing to save, the original stays, the journal says damaged */
        CHECK(write_file(rep + "/early.mp4", whole.substr(0, 300)));
        Journal je;
        je.file = "early.mp4";
        je.parts = {je.file};
        CHECK_EQ(journal_write(posix_file_ops(), rep, "early", je), 0);
        const std::vector<RepairItem> ei = repair_open_journals(posix_file_ops(), lib, rep);
        bool seen = false;
        for (const RepairItem &x : ei)
            if (x.stem == "early") {
                seen = true;
                CHECK(x.damaged && !x.repaired);
            }
        CHECK(seen);
        Journal jd;
        CHECK(journal_read(posix_file_ops(), journal_path(rep, "early"), jd));
        CHECK_EQ(jd.state, std::string("damaged"));
    }
    if (std::getenv("VHS_KEEP_TEST_FILES")) std::fprintf(stderr, "h264: kept %s\n", dir.c_str());
    else rm_tree(dir);
}

} // namespace

void test_h264()
{
    pixconv();
    annexb_headers();
    seveninch_sample();
    fmp4_boxes();
    recorder_h264();
}
