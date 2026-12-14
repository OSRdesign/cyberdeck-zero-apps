/*
 * SPDX-License-Identifier: MIT
 *
 * VHS tests, 0.8.0 (Edit and Merge, report 065 task E7), group `editflow`: the Controller's two flows (controller_edit.cpp,
 * app/edit_flow.hpp) with the fake camera and real files made with the build box's FFmpeg and libturbojpeg (as the decstep group
 * makes them: every frame's number drawn as 16 blocks). The pure texts; the refusals (not a movie, in the convert queue, a save
 * running, a recording, a locked scene's Replace, too little space); T on the Playback page; the Edit page's steps and marks
 * (MJPEG frame-exact, H.264 on real key frames); the leave question; Save as new files, Replace original (its one confirmation);
 * Cancel; ENOSPC; the source changed; a hide during the save (it goes on, the toast comes when shown); a close during the save
 * (nothing kept); Merge mode (the lazy facts, "Not checked yet", every refusal reason, renumbering, the merge box, Delete originals
 * with a locked scene); the restart's notice.
 */
#include "check.hpp"

#include "app/controller.hpp"
#include "app/edit_flow.hpp"
#include "edit/texts.hpp"
#include "jpeg/turbojpeg.hpp"
#include "modes/formats.hpp"
#include "record/av_libs.hpp"
#include "record/mkv_writer.hpp"
#include "record/pixconv.hpp"
#include "record/video_encoder.hpp"
#include "scenes/fileops.hpp"
#include "scenes/index.hpp"

#include <sys/stat.h>
#include <utime.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <fstream>
#include <iterator>
#include <thread>

using namespace vhs;

namespace {

constexpr int kW = 256, kH = 64;

/* ------------------------------------------------------------------------------------------------ fixtures */

std::vector<std::uint8_t> numbered_jpeg(int n, int w = kW, int h = kH)
{
    std::vector<std::uint8_t> bgrx(static_cast<std::size_t>(w) * h * 4, 128);
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < w && x < 256; ++x) {
            const std::uint8_t v = (n >> (x / 16)) & 1 ? 235 : 20;
            std::uint8_t *p = &bgrx[(static_cast<std::size_t>(y) * w + static_cast<std::size_t>(x)) * 4];
            p[0] = p[1] = p[2] = v;
        }
    std::vector<std::uint8_t> out;
    JpegEncoder enc;
    if (!enc.ok() || !enc.encode_bgrx(bgrx.data(), w, h, 90, out)) out.clear();
    return out;
}

int number_of(const Picture &p)
{
    if (p.fmt != PixFmt::XRGB8888 || p.w != kW || p.h != kH || p.px.size() < static_cast<std::size_t>(p.stride) * kH) return -1;
    int v = 0;
    for (int b = 0; b < 16; ++b)
        if (p.px[static_cast<std::size_t>(8) * p.stride + static_cast<std::size_t>(b * 16 + 8) * 4 + 1] > 128) v |= 1 << b;
    return v;
}

std::vector<EncodedAudio> silence(const AvLibs &av, int rate, int ch, std::int64_t ms)
{
    AacEncoder enc;
    std::string err;
    std::vector<EncodedAudio> out;
    if (!enc.open(av, rate, ch, &err)) return out;
    std::vector<std::int16_t> pcm(static_cast<std::size_t>(rate * ms / 1000) * static_cast<std::size_t>(ch), 0);
    enc.push(pcm.data(), pcm.size() / static_cast<std::size_t>(ch));
    enc.finish();
    EncodedAudio ea;
    while (enc.pop(ea)) out.push_back(ea);
    return out;
}

/* An MJPEG MKV as a recording writes it: frame i (its number drawn) at i x 1000 / 30 ms, AAC at rate / ch. */
bool make_mjpeg(const AvLibs &av, const std::string &path, int frames, int rate = 16000, int ch = 1, int w = kW)
{
    const std::vector<EncodedAudio> audio = silence(av, rate, ch, static_cast<std::int64_t>(frames) * 1000 / 30 + 100);
    AacEncoder enc;
    std::string err;
    if (!enc.open(av, rate, ch, &err)) return false;
    MkvMuxer m;
    VideoFormat vf;
    vf.w = w;
    vf.h = kH;
    vf.fps = 30;
    if (!m.open(av, path, vf, &enc, &err)) return false;
    std::size_t ai = 0;
    auto audio_ms = [&](std::size_t k) { return rescale(audio[k].pts, 1000, rate); };
    for (int i = 0; i < frames; ++i) {
        const std::int64_t pts = static_cast<std::int64_t>(i) * 1000 / 30;
        while (ai < audio.size() && audio_ms(ai) <= pts) {
            m.write_audio(audio[ai].data.data(), audio[ai].data.size(), audio_ms(ai), rescale(audio[ai].duration, 1000, rate));
            ++ai;
        }
        const std::vector<std::uint8_t> f = numbered_jpeg(i, w, kH);
        if (f.empty() || m.write_video(f.data(), f.size(), pts, 33, true) < 0) return false;
    }
    for (; ai < audio.size(); ++ai) m.write_audio(audio[ai].data.data(), audio[ai].data.size(), audio_ms(ai), rescale(audio[ai].duration, 1000, rate));
    return m.close(&err) == 0;
}

/* H.264 (libx264, no B-frames, a key frame a second) in a fragmented MP4 with 16 kHz AAC */
bool make_h264(const AvLibs &av, const std::string &path, int frames)
{
    const int fps = 30;
    H264Encoder enc;
    EncoderPlan plan;
    plan.enc = EncKind::Software;
    plan.ffname = "libx264";
    plan.preset = "ultrafast";
    plan.crf = 18;
    plan.gop_seconds = 1;
    std::string err;
    if (!enc.open(av, plan, FrameSrc::I420, kW, kH, fps, &err)) return false;
    AacEncoder aenc;
    if (!aenc.open(av, 16000, 1, &err)) return false;
    const std::vector<EncodedAudio> audio = silence(av, 16000, 1, static_cast<std::int64_t>(frames) * 1000 / fps + 100);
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

std::string slurp(const std::string &path)
{
    std::ifstream f(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

bool exists(const std::string &p)
{
    struct stat st;
    return ::stat(p.c_str(), &st) == 0;
}

int temporaries(const std::string &dir)
{
    std::vector<std::string> names;
    posix_file_ops().list_dir(dir, names);
    int n = 0;
    for (const std::string &s : names)
        if (!s.empty() && s[0] == '.' && (s.find(".edit.") != std::string::npos || s.find(".merge.") != std::string::npos || s == ".edit-commit.json")) ++n;
    return n;
}

int files_with(const std::string &dir, const std::string &part)
{
    std::vector<std::string> names;
    posix_file_ops().list_dir(dir, names);
    int n = 0;
    for (const std::string &s : names)
        if (!s.empty() && s[0] != '.' && s.find(part) != std::string::npos) ++n;
    return n;
}

/* ------------------------------------------------------------------------------------------------ driving the Controller */

ControllerConfig cfg(const std::string &folder, const std::string &overrides = "min_free_mb=100")
{
    ControllerConfig c;
    c.fake = true;
    c.fake_opt.frames = 2;
    c.persist = false;
    c.log_every = 1000;
    c.ui_tid = current_tid();
    c.folder = folder;
    c.soc_override = "bcm2837";
    c.clock_synced = 0;
    c.utc = true;
    c.fmt = PixFmt::XRGB8888;
    c.settings_overrides = overrides;
    return c;
}

std::shared_ptr<Picture> g_last;

void pump(Controller &c)
{
    c.step(mono_ms());
    if (auto p = c.playback_picture()) g_last = p;
}

bool until(Controller &c, int ms, const std::function<bool()> &pred)
{
    return wait_for(ms, [&] {
        pump(c);
        return pred();
    });
}

bool settle(Controller &c)
{
    return until(c, 8000, [&] { return !c.edit_view().stepping; });
}

/* Waits for a toast; other toasts on the way are dismissed (and logged). */
bool notice_is(Controller &c, const std::string &text, int ms = 10000)
{
    return wait_for(ms, [&] {
        if (auto p = c.playback_picture()) g_last = p;
        const Snapshot s = c.step(mono_ms());
        if (s.notice.text == text) {
            c.dismiss_notice(mono_ms());
            return true;
        }
        if (!s.notice.text.empty()) {
            std::fprintf(stderr, "  (toast: %s)\n", s.notice.text.c_str());
            c.dismiss_notice(mono_ms());
        }
        return false;
    });
}

bool listed(Controller &c, std::size_t n)
{
    return until(c, 8000, [&] { return !c.scenes().loading && c.scenes().rows.size() >= n; });
}

const SceneRow *row(Controller &c, const std::string &name)
{
    for (const SceneRow &r : c.scenes().rows)
        if (r.e.name == name) return &r;
    return nullptr;
}

const MergeRowState *mrow(const MergeView &v, const std::string &name)
{
    for (const MergeRowState &r : v.rows)
        if (r.name == name) return &r;
    return nullptr;
}

/* ------------------------------------------------------------------------------------------------ the pure texts */

void texts()
{
    CHECK_EQ(edit_save_summary(3, 149000, 820ull * 1000 * 1000, false), std::string("3 new scenes, 2:29, about 820 MB"));
    CHECK_EQ(edit_save_summary(1, 10000, 62ull * 1000 * 1000, false), std::string("1 new scene, 0:10, about 62 MB"));
    CHECK_EQ(edit_save_summary(1, 10000, 62ull * 1000 * 1000, true), std::string("Replaces the original: 1 scene, 0:10, about 62 MB"));
    CHECK_EQ(save_progress_title(false, false, 1, 1), std::string("Saving"));
    CHECK_EQ(save_progress_title(false, false, 2, 3), std::string("Saving 2 of 3"));
    CHECK_EQ(save_progress_title(true, false, 1, 2), std::string("Merging 1 of 2"));
    CHECK_EQ(save_progress_title(false, true, 3, 3), std::string("Checking 3 of 3"));
    CHECK_EQ(save_progress_line(0, 0, -1), std::string("Preparing"));
    CHECK(save_progress_line(630ull * 1000 * 1000, 1400ull * 1000 * 1000, 41).find(" of ") != std::string::npos);
    CHECK_EQ(merge_parts_note(1ull << 30, 4096ull << 20), std::string());
    CHECK_EQ(merge_parts_note(5ull << 30, 4096ull << 20), std::string("Written in 2 parts of 4 GiB."));
    CHECK_EQ(merge_parts_note(5ull << 30, 0), std::string()); /* Split Off */
    CHECK_EQ(merge_parts_note(300ull << 20, 128ull << 20), std::string("Written in 3 parts of 128 MiB."));
    CHECK_EQ(merge_delete_title(3), std::string("Delete the 3 original scenes?"));
    CHECK_EQ(scene_short_name("scene_022_20261213-153000.mkv"), std::string("scene_022"));
    CHECK_EQ(scene_short_name("scene_007_nodate_p2.mkv"), std::string("scene_007"));
    CHECK_EQ(scene_short_name("holiday.mov"), std::string("holiday"));
    CHECK_EQ(edit_done_text(CommitMode::NewFiles, 3), std::string("Saved 3 new scenes."));
    CHECK_EQ(edit_done_text(CommitMode::NewFiles, 1), std::string("Saved 1 new scene."));
    CHECK_EQ(edit_done_text(CommitMode::ReplaceOriginal, 1), std::string("The original scene was replaced."));
    CHECK_EQ(edit_done_text(CommitMode::ReplaceOriginal, 3), std::string("The original scene was replaced by 3 scenes."));
    CHECK_EQ(merge_done_text(3, "scene_022_20261213-153000.mkv", 0), std::string("Merged 3 scenes into scene_022."));
    CHECK_EQ(merge_done_text(3, "scene_022_20261213-153000.mkv", 1), std::string("Merged 3 scenes into scene_022. 1 locked scene stays."));
    CHECK_EQ(merge_done_text(3, "scene_022_20261213-153000.mkv", 2), std::string("Merged 3 scenes into scene_022. 2 locked scenes stay."));
}

/* ------------------------------------------------------------------------------------------------ the flows */

const std::string A = "scene_001_20261213-100000.mkv", B = "scene_002_20261213-100100.mkv", H = "scene_003_20261213-100200.mp4",
                  W = "scene_004_20261213-100300.mkv", S = "scene_005_20261213-100400.mkv", Q = "Hike_000_nodate.mkv",
                  P = "photo_006_20261213-100500.jpg";
const std::string A1 = "scene_001_20261213-100000-cut1.mkv", A2 = "scene_001_20261213-100000-cut2.mkv";

struct Hooks {
    std::atomic<int> slow_ms{0};
    std::atomic<bool> enospc{false};
};

void flows(const AvLibs &av, const std::string &f)
{
    auto hooks = std::make_shared<Hooks>();
    ControllerConfig c = cfg(f);
    c.fake_convert = "seed=Hike:paused";
    c.edit_write_fault = [hooks](int, std::uint64_t) {
        if (const int ms = hooks->slow_ms.load()) std::this_thread::sleep_for(std::chrono::milliseconds(ms));
        return hooks->enospc.load() ? -ENOSPC : 0;
    };
    Controller ctl(c);
    ctl.scenes_open(64, 36, false);
    CHECK(listed(ctl, 7));
    const std::string a_bytes = slurp(f + "/" + A);

    /* ---- refusals at the door */
    CHECK(!ctl.edit_open(P, kW, kH));
    CHECK(notice_is(ctl, kEditUnsupported));
    CHECK(!ctl.edit_open("nothing.mkv", kW, kH));
    CHECK(notice_is(ctl, kEditUnsupported));
    CHECK(!ctl.edit_open(Q, kW, kH)); /* in the convert queue: the existing toast */
    CHECK(notice_is(ctl, "That scene is in the convert queue."));
    CHECK(!ctl.merge_open(Q));
    CHECK(notice_is(ctl, "That scene is in the convert queue."));
    CHECK(!ctl.edit_view().open && !ctl.merge_view().open);

    /* ---- T on the Playback page: Edit at the frame shown; Esc without marks goes back, the movie stays */
    ctl.playback_open(A, kW, kH);
    until(ctl, 400, [] { return false; });
    ctl.playback_pause();
    pump(ctl);
    CHECK(ctl.edit_from_playback());
    EditView v = ctl.edit_view();
    CHECK(v.open && v.from_playback && !v.playing && !v.keyframe_cuts && v.keyframe_note.empty());
    CHECK(v.pos_ms > 0);
    CHECK(ctl.edit_escape() == Controller::EditEsc::Closed);
    CHECK(!ctl.edit_view().open && ctl.playback().open);
    ctl.playback_close();

    /* ---- Edit, MJPEG: frame-exact steps and marks, two pieces, Save as new files */
    CHECK(ctl.edit_open(A, kW, kH));
    v = ctl.edit_view();
    CHECK(v.open && !v.from_playback && v.pos_ms == 0 && !v.playing);
    CHECK_EQ(v.split_label, std::string("Split"));
    CHECK(!v.can_save && v.save_why == kEditNothing);
    ctl.edit_save(); /* nothing to save */
    CHECK(notice_is(ctl, kEditNothing));
    CHECK(ctl.save_view().stage == SaveView::Stage::Idle);
    for (int i = 0; i < 3; ++i) ctl.edit_step_frame(+1);
    CHECK(settle(ctl));
    until(ctl, 300, [] { return false; });
    v = ctl.edit_view();
    CHECK_EQ(v.pos_ms, 100LL);
    CHECK(g_last && number_of(*g_last) == 3);
    ctl.edit_set_start();
    ctl.edit_step_seconds(+1);
    ctl.edit_split(); /* set when the step lands */
    CHECK(settle(ctl));
    CHECK_EQ(ctl.edit_view().pos_ms, 1100LL);
    CHECK(ctl.edit_view().mark_here == MarkKind::Split);
    CHECK_EQ(ctl.edit_view().split_label, std::string("Remove"));
    ctl.edit_step_seconds(+1);
    CHECK(settle(ctl));
    ctl.edit_set_end();
    v = ctl.edit_view();
    CHECK(v.has_start && v.has_end && v.start_ms == 100 && v.end_ms == 2100);
    CHECK_EQ(v.marks.size(), static_cast<std::size_t>(3));
    CHECK_EQ(v.pieces.size(), static_cast<std::size_t>(2));
    CHECK_EQ(v.readout, std::string("2 pieces, 0:02 kept"));
    CHECK(v.can_save);
    /* a refused mark says why */
    ctl.edit_step_frame(-1); /* 2066 */
    CHECK(settle(ctl));
    ctl.edit_set_start();
    CHECK(notice_is(ctl, kEditStartPastSplit));
    /* Tab / Shift+Tab: the marks */
    ctl.edit_jump_mark(-1);
    CHECK(settle(ctl));
    CHECK_EQ(ctl.edit_view().pos_ms, 1100LL);
    ctl.edit_jump_mark(-1);
    CHECK(settle(ctl));
    CHECK_EQ(ctl.edit_view().pos_ms, 100LL);
    /* the leave question: Esc asks, No stays, Esc again closes the question */
    CHECK(ctl.edit_escape() == Controller::EditEsc::Asked);
    CHECK(ctl.edit_view().leave_asking && ctl.edit_view().leave_title == kEditLeaveTitle);
    ctl.edit_leave(false);
    CHECK(ctl.edit_view().open && !ctl.edit_view().leave_asking);
    CHECK(ctl.edit_escape() == Controller::EditEsc::Asked);
    CHECK(ctl.edit_escape() == Controller::EditEsc::Stayed);
    CHECK(ctl.edit_view().open);
    /* the save box: new files by default */
    ctl.edit_save();
    SaveView sv = ctl.save_view();
    CHECK(sv.stage == SaveView::Stage::Box && sv.kind == SaveView::Kind::Edit && !sv.replace && sv.replace_ok && sv.can_go);
    CHECK(sv.summary.find("2 new scenes, 0:02, about ") == 0);
    CHECK(ctl.edit_escape() == Controller::EditEsc::Back); /* Esc: the box closes */
    CHECK(ctl.save_view().stage == SaveView::Stage::Idle && ctl.edit_view().open);
    ctl.edit_save();
    ctl.save_go();
    CHECK(ctl.save_view().stage == SaveView::Stage::Progress && ctl.save_view().cancel_offered);
    CHECK(notice_is(ctl, "Saved 2 new scenes."));
    CHECK(!ctl.save_running() && !ctl.edit_view().open && !ctl.playback().open);
    CHECK(exists(f + "/" + A1) && exists(f + "/" + A2));
    CHECK(slurp(f + "/" + A) == a_bytes); /* the source untouched */
    CHECK_EQ(temporaries(f), 0);
    CHECK_EQ(ctl.scenes().select, A1);
    {
        const SceneMeta m1 = probe_movie(av, f + "/" + A1), m2 = probe_movie(av, f + "/" + A2);
        CHECK(m1.ok && m1.codec == "MJPEG");
        CHECK_NEAR(m1.duration_ms, 1000, 120);
        CHECK_NEAR(m2.duration_ms, 1033, 120);
    }
    CHECK(listed(ctl, 9));

    /* ---- Replace original (its one confirmation), on B */
    const std::uint64_t sel = ctl.scenes().select_seq;
    CHECK(ctl.edit_open(B, kW, kH));
    ctl.edit_seek(1000);
    ctl.edit_set_start();
    CHECK(settle(ctl));
    CHECK(ctl.edit_view().has_start && ctl.edit_view().start_ms == 1000);
    ctl.edit_save();
    ctl.save_set_replace(true);
    sv = ctl.save_view();
    CHECK(sv.replace && sv.summary.find("Replaces the original: 1 scene") == 0);
    ctl.save_go();
    CHECK(ctl.save_view().stage == SaveView::Stage::Confirm && ctl.save_view().confirm_title == kEditReplaceTitle);
    ctl.save_back();
    CHECK(ctl.save_view().stage == SaveView::Stage::Box && ctl.save_view().replace);
    ctl.save_go();
    ctl.save_go();
    CHECK(ctl.save_view().stage == SaveView::Stage::Progress);
    CHECK(notice_is(ctl, "The original scene was replaced."));
    CHECK(exists(f + "/" + B) && files_with(f, "scene_002_20261213-100100-cut") == 0);
    CHECK_NEAR(probe_movie(av, f + "/" + B).duration_ms, 1000, 250); /* the last piece keeps the sound after the last frame */
    CHECK(ctl.scenes().select == B && ctl.scenes().select_seq == sel + 1);
    CHECK_EQ(temporaries(f), 0);

    /* ---- a locked scene: Replace is dimmed and says why */
    ctl.scene_toggle_lock(A1);
    CHECK(until(ctl, 5000, [&] {
        const SceneRow *r = row(ctl, A1);
        return r && r->e.locked;
    }));
    CHECK(ctl.edit_open(A1, kW, kH));
    ctl.edit_seek(500);
    ctl.edit_set_start();
    CHECK(settle(ctl));
    ctl.edit_save();
    CHECK(!ctl.save_view().replace_ok && ctl.save_view().replace_why == kEditLocked);
    ctl.save_set_replace(true);
    CHECK(notice_is(ctl, kEditLocked));
    CHECK(!ctl.save_view().replace);
    ctl.save_back();
    CHECK(ctl.edit_escape() == Controller::EditEsc::Asked);
    ctl.edit_leave(true);
    CHECK(!ctl.edit_view().open && !ctl.playback().open);

    /* ---- H.264: marks on real key frames */
    CHECK(ctl.edit_open(H, kW, kH));
    v = ctl.edit_view();
    CHECK(v.keyframe_cuts && v.keyframe_note == "H.264 scenes are cut at key frames, about every second.");
    ctl.edit_toggle_play();
    until(ctl, 1300, [] { return false; });
    ctl.edit_toggle_play();
    pump(ctl);
    const std::int64_t shown = ctl.edit_view().pos_ms;
    CHECK(shown > 900);
    ctl.edit_set_start(); /* the picture jumps to the key frame at or before the frame shown */
    CHECK(settle(ctl));
    v = ctl.edit_view();
    CHECK(v.has_start && v.start_ms % 1000 == 0 && v.start_ms <= shown && v.start_ms > 0);
    CHECK_EQ(v.pos_ms, v.start_ms);
    const std::int64_t start = v.start_ms;
    ctl.edit_step_frame(+1); /* the next key frame */
    CHECK(settle(ctl));
    CHECK_EQ(ctl.edit_view().pos_ms, start + 1000);
    ctl.edit_set_end();
    v = ctl.edit_view();
    CHECK(v.has_end && v.end_ms == start + 1000);
    ctl.edit_save();
    ctl.save_go();
    CHECK(notice_is(ctl, "Saved 1 new scene."));
    {
        const std::string r = "scene_003_20261213-100200-cut1.mp4";
        const SceneMeta m = probe_movie(av, f + "/" + r);
        CHECK(m.ok && m.codec == "H.264");
        CHECK_NEAR(m.duration_ms, 1033, 150);
    }
    CHECK_EQ(temporaries(f), 0);

    /* ---- Cancel, ENOSPC, the source changed: nothing kept, the marks stay */
    CHECK(ctl.edit_open(W, kW, kH));
    ctl.edit_seek(300);
    ctl.edit_set_start();
    CHECK(settle(ctl));
    hooks->slow_ms = 25;
    ctl.edit_save();
    ctl.save_go();
    CHECK(until(ctl, 5000, [&] { return ctl.save_view().fraction > 0; }));
    /* a second Edit, Merge or Copy is refused meanwhile */
    CHECK(!ctl.edit_open(B, kW, kH));
    CHECK(notice_is(ctl, kEditBusy));
    CHECK(!ctl.merge_open(B));
    CHECK(notice_is(ctl, kEditBusy));
    ctl.copy_request(B);
    CHECK(notice_is(ctl, kEditBusy));
    CHECK(ctl.edit_escape() == Controller::EditEsc::Cancelling); /* Esc presses Cancel */
    CHECK(ctl.save_view().cancelling);
    CHECK(until(ctl, 10000, [&] { return !ctl.save_running(); }));
    CHECK(ctl.save_view().stage == SaveView::Stage::Idle && ctl.edit_view().open && ctl.edit_view().has_start);
    CHECK_EQ(temporaries(f), 0);
    CHECK_EQ(files_with(f, "scene_004_20261213-100300-cut"), 0);
    hooks->slow_ms = 0;
    hooks->enospc = true;
    ctl.edit_save();
    ctl.save_go();
    CHECK(until(ctl, 10000, [&] { return !ctl.save_running(); }));
    {
        const Snapshot s = ctl.step(mono_ms());
        CHECK(s.notice.text == kCutDiskFull && s.notice.red);
        ctl.dismiss_notice(mono_ms());
    }
    hooks->enospc = false;
    CHECK(ctl.edit_view().open && ctl.edit_view().has_start);
    CHECK_EQ(temporaries(f), 0);
    hooks->slow_ms = 25;
    ctl.edit_save();
    ctl.save_go();
    CHECK(until(ctl, 5000, [&] { return ctl.save_view().fraction > 0; }));
    {
        std::ofstream app(f + "/" + W, std::ios::binary | std::ios::app);
        app << "changed";
    }
    CHECK(notice_is(ctl, kCutSourceChanged, 20000));
    hooks->slow_ms = 0;
    CHECK(!ctl.save_running() && ctl.edit_view().open);
    CHECK_EQ(temporaries(f), 0);
    CHECK_EQ(files_with(f, "scene_004_20261213-100300-cut"), 0);
    ctl.edit_close();
    ctl.scenes_open(64, 36, false); /* the changed file listed again */

    /* ---- hidden during the save: it goes on (the commit on the scenes worker), the toast comes when shown again */
    CHECK(ctl.edit_open(S, kW, kH));
    ctl.edit_seek(500);
    ctl.edit_set_start();
    CHECK(settle(ctl));
    hooks->slow_ms = 10;
    ctl.edit_save();
    ctl.save_go();
    pump(ctl);
    ctl.stop(); /* the hide: the camera released; no step() runs while hidden */
    CHECK(wait_for(20000, [&] { return exists(f + "/scene_005_20261213-100400-cut1.mkv"); }));
    CHECK(ctl.save_running()); /* nothing is told until VHS shows again */
    hooks->slow_ms = 0;
    CHECK(notice_is(ctl, "Saved 1 new scene."));
    CHECK(!ctl.save_running() && !ctl.edit_view().open);
    CHECK_EQ(temporaries(f), 0);

    /* ---- Merge mode */
    CHECK(listed(ctl, 11));
    CHECK(ctl.merge_open(A));
    MergeView mv = ctl.merge_view();
    CHECK(mv.open && mv.probing && mv.chosen.size() == 1 && mv.chosen[0] == A);
    {
        const MergeRowState *rb = mrow(mv, B);
        CHECK(rb && !rb->available && rb->pending && rb->reason == std::string(kMergeNotAvailable) + kMergeUnknown);
        const MergeRowState *ra = mrow(mv, A);
        CHECK(ra && ra->number == 1 && ra->available);
    }
    CHECK(until(ctl, 15000, [&] { return !ctl.merge_view().probing; }));
    mv = ctl.merge_view();
    {
        const MergeRowState *rb = mrow(mv, B), *rh = mrow(mv, H), *rw = mrow(mv, W), *rs = mrow(mv, S), *rq = mrow(mv, Q);
        CHECK(rb && rb->available && !rb->pending);
        CHECK(rh && !rh->available && rh->reason == std::string(kMergeNotAvailable) + kMergeFormat + "H.264 256x64");
        CHECK(rw && !rw->available && rw->reason == std::string(kMergeNotAvailable) + kMergeSound + "48 kHz stereo");
        CHECK(rs && !rs->available && rs->reason == std::string(kMergeNotAvailable) + kMergeSize + "320x64");
        CHECK(rq && !rq->available && rq->reason == std::string(kMergeNotAvailable) + kMergeInQueue);
        CHECK(!mrow(mv, P)); /* photos are not merge rows */
    }
    CHECK(!mv.can_merge && mv.merge_why == kMergeNeedsTwo);
    ctl.merge_request();
    CHECK(notice_is(ctl, kMergeNeedsTwo));
    ctl.merge_toggle(H); /* a dimmed row repeats its reason */
    CHECK(notice_is(ctl, std::string(kMergeFormat) + "H.264 256x64"));
    ctl.merge_toggle(B);
    ctl.merge_toggle(A1);
    mv = ctl.merge_view();
    CHECK(mv.chosen.size() == 3 && mrow(mv, B)->number == 2 && mrow(mv, A1)->number == 3);
    ctl.merge_toggle(B); /* dropped: the later ones renumber */
    mv = ctl.merge_view();
    CHECK(mv.chosen.size() == 2 && !mrow(mv, B)->number && mrow(mv, A1)->number == 2);
    CHECK(mv.can_merge && mv.strip.find("2 scenes - ") == 0);
    ctl.merge_request();
    sv = ctl.save_view();
    CHECK(sv.stage == SaveView::Stage::Box && sv.kind == SaveView::Kind::Merge && !sv.delete_originals && sv.can_go);
    CHECK(sv.name.find("scene_0") == 0 && sv.parts_note.empty() && sv.locked == 1);
    const std::string merged = sv.name;
    ctl.save_set_delete(true);
    ctl.save_go();
    CHECK(ctl.save_view().stage == SaveView::Stage::Confirm && ctl.save_view().confirm_title == "Delete the 2 original scenes?");
    ctl.save_go();
    CHECK(ctl.save_view().stage == SaveView::Stage::Progress);
    CHECK(notice_is(ctl, "Merged 2 scenes into " + merged + ". 1 locked scene stays.", 20000));
    CHECK(!ctl.merge_view().open && !ctl.save_running());
    CHECK(!exists(f + "/" + A));   /* deleted after the result */
    CHECK(exists(f + "/" + A1));   /* locked: it stays */
    CHECK(ctl.scenes().select.find(merged + "_nodate") == 0);
    {
        const SceneMeta m = probe_movie(av, f + "/" + ctl.scenes().select);
        CHECK(m.ok && m.codec == "MJPEG");
        CHECK_NEAR(m.duration_ms, 3000 + 1000, 150);
    }
    CHECK_EQ(temporaries(f), 0);
    /* Merge keeping the originals */
    CHECK(listed(ctl, 11));
    CHECK(ctl.merge_open(B));
    CHECK(until(ctl, 15000, [&] { return !ctl.merge_view().probing; }));
    ctl.merge_toggle(A2);
    ctl.merge_request();
    ctl.save_go();
    CHECK(until(ctl, 20000, [&] { return !ctl.save_running(); }));
    CHECK(exists(f + "/" + B) && exists(f + "/" + A2));
    CHECK_EQ(temporaries(f), 0);
    ctl.merge_close();
    ctl.scenes_close();
}

/* closed during the save: the save is cancelled, its temporaries go, nothing new is listed */
void close_during_save(const std::string &f)
{
    int before = 0;
    {
        std::vector<std::string> names;
        posix_file_ops().list_dir(f, names);
        before = static_cast<int>(names.size());
    }
    {
        ControllerConfig c = cfg(f);
        c.edit_kbps = 20;
        auto ctl = std::make_unique<Controller>(c);
        ctl->scenes_open(64, 36, false);
        CHECK(listed(*ctl, 5));
        CHECK(ctl->edit_open(W, kW, kH));
        ctl->edit_seek(300);
        ctl->edit_set_start();
        CHECK(settle(*ctl));
        ctl->edit_save();
        ctl->save_go();
        CHECK(until(*ctl, 5000, [&] { return ctl->save_view().fraction > 0; }));
        ctl.reset(); /* the launcher's close */
    }
    std::vector<std::string> names;
    posix_file_ops().list_dir(f, names);
    CHECK_EQ(static_cast<int>(names.size()), before);
    CHECK_EQ(temporaries(f), 0);
    CHECK_EQ(files_with(f, "scene_004_20261213-100300-cut"), 0);
}

/* the save box when the space is short: Save dimmed with Convert's words */
void space_short(const std::string &f)
{
    ControllerConfig c = cfg(f);
    c.fake_free_mb = 50; /* under the 100 MB floor */
    Controller ctl(c);
    ctl.scenes_open(64, 36, false);
    CHECK(listed(ctl, 5));
    CHECK(ctl.edit_open(B, kW, kH));
    ctl.edit_seek(300);
    ctl.edit_set_start();
    CHECK(settle(ctl));
    ctl.edit_save();
    const SaveView sv = ctl.save_view();
    CHECK(sv.stage == SaveView::Stage::Box && !sv.can_go && sv.space_short.find(" free, ") != std::string::npos);
    ctl.save_go();
    CHECK(notice_is(ctl, sv.space_short));
    CHECK(ctl.save_view().stage == SaveView::Stage::Box && !ctl.save_running());
    ctl.save_back();
    ctl.edit_close();
}

/* the next start: an edit's temporary left by a kill is removed, with the notice */
void restart_notice(const std::string &f)
{
    const std::string t = f + "/.scene_002_20261213-100100-cut9.edit.mkv";
    CHECK(write_file(t, "half a file"));
    struct utimbuf ut;
    ut.actime = ut.modtime = 1700000000; /* older than the run */
    utime(t.c_str(), &ut);
    Controller ctl(cfg(f));
    CHECK(notice_is(ctl, kEditRolledBack));
    CHECK(!exists(t));
}

/* a recording refuses Edit and Merge */
void recording_refusal(const AvLibs &av)
{
    const std::string d = make_temp_dir("editflow-rec");
    const std::string f = d + "/VHS";
    make_dirs(f);
    CHECK(make_mjpeg(av, f + "/" + A, 30));
    Controller ctl(cfg(f));
    ctl.scenes_open(64, 36, false);
    CHECK(listed(ctl, 1));
    ctl.start();
    CHECK(until(ctl, 5000, [&] { return ctl.step(mono_ms()).state == CamState::Streaming; }));
    std::this_thread::sleep_for(std::chrono::milliseconds(600));
    ctl.record(mono_ms());
    CHECK(until(ctl, 5000, [&] { return ctl.recording(); }));
    CHECK(!ctl.edit_open(A, kW, kH));
    CHECK(notice_is(ctl, kEditRecording));
    CHECK(!ctl.merge_open(A));
    CHECK(notice_is(ctl, kEditRecording));
    ctl.record(mono_ms());
    CHECK(until(ctl, 5000, [&] { return !ctl.recording(); }));
    ctl.stop();
    rm_tree(d);
}

} // namespace

void test_edit_flow()
{
    texts();
    std::string why;
    const AvLibs *av = real_av_libs(&why);
    if (!av || !TurboJpeg::get().can_encode()) {
        SKIP("editflow: needs FFmpeg's libraries and libturbojpeg");
        return;
    }
    const std::string d = make_temp_dir("editflow");
    const std::string f = d + "/VHS";
    make_dirs(f);
    bool ok = make_mjpeg(*av, f + "/" + A, 90) && make_mjpeg(*av, f + "/" + B, 60) && make_h264(*av, f + "/" + H, 150) &&
              make_mjpeg(*av, f + "/" + W, 60, 48000, 2) && make_mjpeg(*av, f + "/" + S, 60, 16000, 1, 320) && make_mjpeg(*av, f + "/" + Q, 30);
    const std::vector<std::uint8_t> photo = numbered_jpeg(1);
    ok = ok && write_file(f + "/" + P, std::string(photo.begin(), photo.end()));
    CHECK(ok);
    if (!ok) {
        rm_tree(d);
        return;
    }
    flows(*av, f);
    close_during_save(f);
    space_short(f);
    restart_notice(f);
    rm_tree(d);
    recording_refusal(*av);
}
