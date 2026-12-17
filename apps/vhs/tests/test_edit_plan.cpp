/*
 * SPDX-License-Identifier: MIT
 *
 * VHS tests, 0.8.0 (Edit and Merge, report 065 tasks E1 and E2), group `editplan`:
 *   the pure plan (core/edit/plan.hpp): the source kinds, the marks, snapping on key frames, the shortest piece, Remove, the
 *   pieces and the readout, every refusal and its words, the join reasons in their order, the space, the time texts;
 *   the names (core/scenes/naming.hpp: "-cutN", the merge's name, the 0.7.0 names unchanged); the MetaCache's new fields
 *   (a 0.7.0 cache file loads); MkvMuxer's copy mode on the build box's FFmpeg (MKV with AAC, and H.264 MP4 when libx264 is there).
 */
#include "check.hpp"

#include "edit/plan.hpp"
#include "edit/texts.hpp"
#include "jpeg/turbojpeg.hpp"
#include "record/av_libs.hpp"
#include "record/mkv_writer.hpp"
#include "record/pixconv.hpp"
#include "record/video_encoder.hpp"
#include "scenes/fileops.hpp"
#include "scenes/index.hpp"
#include "scenes/naming.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <sstream>

using namespace vhs;

namespace {

/* ------------------------------------------------------------------------------------------------ names */

void names()
{
    SceneName n;
    /* the 0.7.0 names parse as before */
    CHECK(parse_scene_name("scene_007_20261114-190000.mkv", n) && n.tag.empty());
    CHECK(parse_scene_name("scene_007_20261114-190000-h264.mp4", n) && n.tag == "h264");
    CHECK(parse_scene_name("scene_007_20261114-190000-h265-2.mp4", n) && n.tag == "h265-2");
    CHECK(parse_scene_name("scene_005_20261113-210044-h264_p2.mp4", n) && n.tag == "h264" && n.part == 2);
    CHECK(parse_scene_name("Trip_013_nodate-av1.mp4", n) && n.tag == "av1" && n.when == "nodate");
    CHECK(!parse_scene_name("scene_007_20261114-190000-h264-12345.mp4", n));
    CHECK(!parse_scene_name("scene_007_20261114-190000-xyz.mp4", n));
    /* 0.8.0: -cutN alone or after the codec tag */
    CHECK(parse_scene_name("scene_014_20261114-185200-cut1.mkv", n));
    CHECK_EQ(n.tag, std::string("cut1"));
    CHECK_EQ(n.number, 14);
    CHECK_EQ(n.when, std::string("20261114-185200"));
    CHECK_EQ(format_scene_name(n), std::string("scene_014_20261114-185200-cut1.mkv"));
    CHECK(parse_scene_name("scene_007_20261114-190000-h264-cut12.mp4", n) && n.tag == "h264-cut12");
    CHECK(parse_scene_name("scene_007_20261114-190000-h264-2-cut3.mp4", n) && n.tag == "h264-2-cut3");
    CHECK(parse_scene_name("scene_007_nodate-cut999_p2.mkv", n) && n.tag == "cut999" && n.part == 2 && n.when == "nodate");
    CHECK(parse_scene_name("My film_003_20261114-190000-cut2.mkv", n) && n.prefix == "My film");
    CHECK(!parse_scene_name("scene_014_20261114-185200-cut0.mkv", n));
    CHECK(!parse_scene_name("scene_014_20261114-185200-cut.mkv", n));
    CHECK(!parse_scene_name("scene_014_20261114-185200-cutx.mkv", n));
    CHECK(!parse_scene_name("scene_014_20261114-185200-cut1000.mkv", n));
    CHECK(!parse_scene_name("scene_014_20261114-185200-cut01.mkv", n));
    CHECK(!parse_scene_name("scene_014_20261114-185200-cut1-h264.mkv", n)); /* the codec tag comes first */
    CHECK(!parse_scene_name("scene_014_20261114-185200-cut1-cut2.mkv", n));
    CHECK(!parse_scene_name("scene_014_20261114-185200-h264-2-3.mp4", n));
    CHECK(!parse_scene_name("scene_014_20261114-185200-h264-2-cut1-x.mp4", n));
    CHECK(!parse_scene_name("photo_014_20261114-185200-cut1.jpg", n)); /* photos have no tags */
    CHECK(valid_scene_tag("cut1") && valid_scene_tag("h264-cut1") && valid_scene_tag("av1-3-cut9") && !valid_scene_tag("cut"));
    CHECK_EQ(tag_codec("h264-2-cut3"), std::string("h264-2"));
    CHECK_EQ(tag_codec("cut3"), std::string(""));
    CHECK_EQ(tag_codec("h265"), std::string("h265"));
    CHECK_EQ(tag_cut("h264-2-cut3"), 3);
    CHECK_EQ(tag_cut("h264-2"), 0);
    CHECK_EQ(tag_cut("bad"), 0);
    CHECK_EQ(highest_number({"scene_021_20261114-190000-h264-cut2.mp4", "scene_003_20261113-090000.mkv"}), 21);

    /* the cut names: the next free numbers of the stem */
    auto none = [](const std::string &) { return false; };
    std::vector<std::string> taken;
    auto in = [&](const std::string &s) { return std::find(taken.begin(), taken.end(), s) != taken.end(); };
    CHECK((cut_names("scene_014_20261114-185200.mkv", 1, none) == std::vector<std::string>{"scene_014_20261114-185200-cut1.mkv"}));
    CHECK((cut_names("scene_014_20261114-185200.mkv", 3, none) ==
           std::vector<std::string>{"scene_014_20261114-185200-cut1.mkv", "scene_014_20261114-185200-cut2.mkv", "scene_014_20261114-185200-cut3.mkv"}));
    taken = {"scene_014_20261114-185200-cut1.mkv", "scene_014_20261114-185200-cut3.mkv"};
    CHECK((cut_names("scene_014_20261114-185200.mkv", 2, in) ==
           std::vector<std::string>{"scene_014_20261114-185200-cut2.mkv", "scene_014_20261114-185200-cut4.mkv"}));
    /* a part drops _pN, the numbers go on */
    taken = {"scene_014_20261114-185200-cut1.mkv", "scene_014_20261114-185200-cut2.mkv"};
    CHECK((cut_names("scene_014_20261114-185200_p2.mkv", 1, in) == std::vector<std::string>{"scene_014_20261114-185200-cut3.mkv"}));
    /* a converted copy keeps its codec tag; a cut of a cut takes the stem's next number */
    CHECK((cut_names("scene_007_20261114-190000-h264.mp4", 1, none) == std::vector<std::string>{"scene_007_20261114-190000-h264-cut1.mp4"}));
    CHECK((cut_names("scene_007_20261114-190000-h264-2.mp4", 1, none) == std::vector<std::string>{"scene_007_20261114-190000-h264-2-cut1.mp4"}));
    taken = {"scene_014_20261114-185200-cut1.mkv"};
    CHECK((cut_names("scene_014_20261114-185200-cut1.mkv", 1, in) == std::vector<std::string>{"scene_014_20261114-185200-cut2.mkv"}));
    CHECK((cut_names("Trip_013_nodate.mp4", 1, none) == std::vector<std::string>{"Trip_013_nodate-cut1.mp4"}));
    CHECK((cut_names("holiday film.mkv", 2, none) == std::vector<std::string>{"holiday film-cut1.mkv", "holiday film-cut2.mkv"}));
    CHECK((cut_names("clip.MOV", 1, none) == std::vector<std::string>{"clip-cut1.mp4"}));
    CHECK(cut_names("scene_014_20261114-185200.mkv", 0, none).empty());
    for (const std::string &c : cut_names("scene_014_20261114-185200.mkv", 3, none)) CHECK(parse_scene_name(c, n) && n.number == 14);
    /* Convert of a cut keeps the cut ("-h264-cut1"), numbered when taken */
    CHECK_EQ(converted_name("scene_014_20261114-185200-cut1.mkv", "h264", none), std::string("scene_014_20261114-185200-h264-cut1.mp4"));
    taken = {"scene_014_20261114-185200-h264-cut1.mp4"};
    CHECK_EQ(converted_name("scene_014_20261114-185200-cut1.mkv", "h264", in), std::string("scene_014_20261114-185200-h264-2-cut1.mp4"));
    CHECK_EQ(converted_name("scene_007_20261114-190000.mkv", "h264", none), std::string("scene_007_20261114-190000-h264.mp4"));

    /* the merge's name: a new number, the first scene's prefix and extension, the merge's time */
    CHECK_EQ(merge_scene_name("scene_014_20261114-185200.mkv", 22, "20261213-153000", "scene"), std::string("scene_022_20261213-153000.mkv"));
    CHECK_EQ(merge_scene_name("Trip_005_20261114-185200-h264-cut2_p2.mp4", 23, "20261213-153000", "scene"), std::string("Trip_023_20261213-153000.mp4"));
    CHECK_EQ(merge_scene_name("holiday film.mkv", 24, "", "clip"), std::string("clip_024_nodate.mkv"));
    CHECK_EQ(merge_scene_name("holiday film.mov", 25, "nodate", ""), std::string("scene_025_nodate.mkv"));
    CHECK_EQ(merge_scene_name("scene_001_nodate.mov", 1234, "nodate", "scene"), std::string("scene_1234_nodate.mp4"));
    CHECK(parse_scene_name(merge_scene_name("scene_014_20261114-185200.mkv", 22, "20261213-153000", "scene"), n) && n.number == 22 && n.tag.empty());

    /* the Scenes row: a cut is not "Converted"; a converted cut is */
    SceneEntry e;
    e.kind = SceneKind::Movie;
    e.size = 150000000;
    e.meta.ok = true;
    e.meta.duration_ms = 600000;
    e.meta.codec = "MJPEG";
    e.meta.w = 1280;
    e.meta.h = 720;
    e.name = "scene_014_20261114-185200-cut1.mkv";
    e.parsed = parse_scene_name(e.name, e.sn);
    CHECK(scene_meta_text(e, false, true).find("Converted") == std::string::npos);
    CHECK_EQ(scene_label(e, false, "scene"), std::string("scene_014_20261114-185200-cut1"));
    CHECK_EQ(scene_label(e, true, "scene"), std::string("scene_014 cut1"));
    e.name = "scene_014_20261114-185200-h264-cut1.mp4";
    e.parsed = parse_scene_name(e.name, e.sn);
    e.meta.codec = "H.264";
    CHECK(scene_meta_text(e, false, true).find("H.264 720p - Converted") != std::string::npos);
}

/* ------------------------------------------------------------------------------------------------ facts */

SourceFacts mjpeg(std::int64_t dur = 10000, int fps = 30)
{
    SourceFacts f;
    f.name = "scene_001_nodate.mkv";
    f.kind = SourceKind::MjpegMkv;
    f.codec = "MJPEG";
    f.ext = "mkv";
    f.w = 1280;
    f.h = 720;
    f.fps = fps;
    f.sound = SoundFacts{"AAC", 16000, 1};
    f.duration_ms = dur;
    f.size = 1000000000ull;
    f.joinable_known = true;
    return f;
}

SourceFacts h264(std::int64_t dur = 10000)
{
    SourceFacts f = mjpeg(dur);
    f.name = "scene_002_nodate.mp4";
    f.kind = SourceKind::H264Mp4;
    f.codec = "H.264";
    f.ext = "mp4";
    f.keyframe_ms = 1000;
    f.extradata_hash = "00112233aabbccdd";
    return f;
}

SourceFacts timelapse(int frames = 24)
{
    SourceFacts f = mjpeg(frames * 1000 / 30 + 33);
    f.name = "scene_003_nodate.mkv";
    f.kind = SourceKind::TimelapseMkv;
    f.sound = SoundFacts{};
    f.tl_frames = frames;
    return f;
}

void facts()
{
    CHECK(classify_source("MJPEG", "mkv", false, 0) == SourceKind::MjpegMkv);
    CHECK(classify_source("MJPEG", "mkv", false, 12) == SourceKind::TimelapseMkv);
    CHECK(classify_source("H.264", "mp4", false, 0) == SourceKind::H264Mp4);
    CHECK(classify_source("H.264", "mp4", true, 0) == SourceKind::ConvertedMp4);
    CHECK(classify_source("HEVC", "mp4", true, 0) == SourceKind::Unsupported); /* until its reorder is tested */
    CHECK(classify_source("AV1", "mp4", true, 0) == SourceKind::Unsupported);
    CHECK(classify_source("H.264", "mov", false, 0) == SourceKind::Unsupported);
    CHECK(classify_source("MJPEG", "mp4", false, 0) == SourceKind::Unsupported);
    CHECK(classify_source("", "mkv", false, 0) == SourceKind::Unsupported);
    CHECK_EQ(std::string(source_kind_name(SourceKind::H264Mp4)), std::string("h264-mp4"));
    CHECK_EQ(std::string(source_kind_name(SourceKind::Unsupported)), std::string("unsupported"));

    SceneEntry e;
    e.name = "scene_005_20261113-210044.MKV";
    e.kind = SceneKind::Movie;
    e.parsed = parse_scene_name(e.name, e.sn);
    e.size = 4242;
    e.meta.ok = true;
    e.meta.codec = "MJPEG";
    e.meta.w = 1280;
    e.meta.h = 720;
    e.meta.duration_ms = 61000;
    SourceFacts f = source_facts(e, false);
    CHECK(f.kind == SourceKind::MjpegMkv);
    CHECK_EQ(f.ext, std::string("mkv"));
    CHECK(!f.keyframe_cuts());
    CHECK(!f.joinable_known); /* not probed yet */
    CHECK_EQ(f.duration_ms, 61000ll);
    CHECK_EQ(f.size, 4242ull);
    CHECK(edit_refusal(f) == EditRefusal::None);
    e.meta.join_facts = true;
    e.meta.fps = 30;
    e.meta.sound_codec = "AAC";
    e.meta.sound_rate = 48000;
    e.meta.sound_channels = 2;
    f = source_facts(e, false);
    CHECK(f.joinable_known && f.fps == 30 && f.sound.rate == 48000 && f.sound.channels == 2);
    CHECK_EQ(f.frame_ms(), 33ll);
    CHECK_EQ(f.min_piece_ms(), 33ll);
    /* a time-lapse: 30 fps, no sound, known without a probe */
    e.meta = SceneMeta{};
    e.meta.ok = true;
    e.meta.codec = "MJPEG";
    e.tl_frames = 240;
    f = source_facts(e, false);
    CHECK(f.kind == SourceKind::TimelapseMkv && f.fps == 30 && f.joinable_known && !f.sound.present() && f.tl_frames == 240);
    /* H.264: key frames a second; a converted copy */
    e.tl_frames = 0;
    e.name = "scene_005_20261113-210044.mp4";
    e.meta.codec = "H.264";
    f = source_facts(e, false);
    CHECK(f.kind == SourceKind::H264Mp4 && f.keyframe_ms == 1000 && f.min_piece_ms() == 1000);
    e.name = "scene_005_20261113-210044-h264-cut1.mp4";
    e.parsed = parse_scene_name(e.name, e.sn);
    CHECK(source_facts(e, false).kind == SourceKind::ConvertedMp4);
    e.name = "scene_005_20261113-210044-cut1.mp4";
    e.parsed = parse_scene_name(e.name, e.sn);
    CHECK(source_facts(e, false).kind == SourceKind::H264Mp4); /* a cut of a recording is still a recording */
    /* not probed, a photo */
    e.meta.ok = false;
    CHECK(source_facts(e, false).kind == SourceKind::Unsupported);
    e.meta.ok = true;
    e.kind = SceneKind::Photo;
    CHECK(source_facts(e, false).kind == SourceKind::Unsupported);
    e.kind = SceneKind::Movie;
    /* the marks: damaged, in the queue, locked */
    e.damaged = true;
    CHECK(edit_refusal(source_facts(e, false)) == EditRefusal::Damaged);
    e.damaged = false;
    CHECK(edit_refusal(source_facts(e, true)) == EditRefusal::InQueue);
    e.locked = true;
    f = source_facts(e, false);
    CHECK(edit_refusal(f) == EditRefusal::None); /* Save as new files works on a locked scene */
    CHECK(replace_refusal(f) == EditRefusal::Locked);
    e.locked = false;
    CHECK(replace_refusal(source_facts(e, false)) == EditRefusal::None);
    CHECK(replace_refusal(source_facts(e, true)) == EditRefusal::InQueue);
    e.meta.codec = "HEVC";
    CHECK(edit_refusal(source_facts(e, false)) == EditRefusal::Unsupported);

    /* the words */
    CHECK_EQ(std::string(edit_refusal_text(EditRefusal::InQueue)), std::string("That scene is in the convert queue."));
    CHECK_EQ(std::string(edit_refusal_text(EditRefusal::Damaged)), std::string("That scene is damaged."));
    CHECK_EQ(std::string(edit_refusal_text(EditRefusal::Unsupported)), std::string("This scene cannot be edited."));
    CHECK_EQ(std::string(edit_refusal_text(EditRefusal::Locked)), std::string("The scene is locked."));
    CHECK_EQ(std::string(edit_refusal_text(EditRefusal::TooClose)), std::string("Too close to another mark."));
    CHECK_EQ(std::string(edit_refusal_text(EditRefusal::TooClose, true)), std::string("Too close to another mark: pieces are at least one key frame apart."));
    CHECK_EQ(std::string(edit_refusal_text(EditRefusal::NothingToSave)), std::string("Nothing to save: set a start, an end or a split."));
    CHECK_EQ(std::string(edit_refusal_text(EditRefusal::None)), std::string(""));
    for (EditRefusal r : {EditRefusal::StartAfterEnd, EditRefusal::EndBeforeStart, EditRefusal::StartPastSplit, EditRefusal::EndBeforeSplit,
                          EditRefusal::SplitOutside, EditRefusal::TooMany})
        CHECK(std::strlen(edit_refusal_text(r)) > 10);
}

/* ------------------------------------------------------------------------------------------------ EditModel: MJPEG */

void edit_mjpeg()
{
    EditModel m(mjpeg(10000));
    /* nothing set: the whole scene, nothing to save */
    CHECK(!m.changed());
    CHECK(m.can_save() == EditRefusal::NothingToSave);
    CHECK_EQ(m.readout(), std::string("1 piece, 0:10 kept"));
    CHECK_EQ(m.pieces().size(), 1u);
    CHECK_EQ(m.out_ms(), 10000ll);
    CHECK_EQ(m.end_mark_ms(), 9967ll);
    CHECK(m.keyframe_note().empty());
    CHECK_EQ(std::string(m.split_label(5000)), std::string("Split"));
    /* MJPEG marks are frame-exact: no snapping, only the scene's bounds */
    CHECK_EQ(m.snap(1234), 1234ll);
    CHECK_EQ(m.snap(-5), 0ll);
    CHECK_EQ(m.snap(20000), 9967ll);
    CHECK_EQ(m.key_after(1234), 1234ll);
    CHECK_EQ(m.key_before(1234), 1234ll);

    /* Start, End: the shown frames are the first and the last kept */
    CHECK(m.set_start(2000) == EditRefusal::None);
    CHECK(m.set_end(7967) == EditRefusal::None);
    CHECK_EQ(m.out_ms(), 8000ll);
    CHECK_EQ(m.kept_ms(), 6000ll);
    CHECK_EQ(m.readout(), std::string("1 piece, 0:06 kept"));
    CHECK(m.changed() && m.can_save() == EditRefusal::None);
    CHECK(m.mark_at(2000) == MarkKind::Start && m.mark_at(7967) == MarkKind::End && m.mark_at(5000) == MarkKind::None);
    CHECK(m.mark_at(2001) == MarkKind::Start); /* a millisecond's rounding is the same frame */
    CHECK_EQ(std::string(m.split_label(2000)), std::string("Remove"));

    /* Split, and Remove on its mark */
    CHECK(m.split(4000) == EditRefusal::None);
    std::vector<Piece> p = m.pieces();
    CHECK_EQ(p.size(), 2u);
    CHECK(p.size() == 2 && p[0].start_ms == 2000 && p[0].end_ms == 4000 && p[1].start_ms == 4000 && p[1].end_ms == 8000);
    CHECK(p.size() == 2 && p[0].index == 1 && p[1].index == 2 && p[0].frames == 60 && p[1].frames == 120);
    CHECK_EQ(m.readout(), std::string("2 pieces, 0:06 kept"));
    CHECK(m.mark_at(4000) == MarkKind::Split);
    CHECK_EQ(std::string(m.split_label(4000)), std::string("Remove"));
    CHECK(m.split(4000) == EditRefusal::None); /* on its mark: removed */
    CHECK(m.splits().empty());
    CHECK(m.split(4000) == EditRefusal::None);
    CHECK(m.split(3000) == EditRefusal::None);
    CHECK((m.splits() == std::vector<std::int64_t>{3000, 4000})); /* kept rising */

    /* the refusals, each with its reason */
    CHECK(m.split(1000) == EditRefusal::SplitOutside);  /* before the start */
    CHECK(m.split(9000) == EditRefusal::SplitOutside);  /* after the end */
    CHECK(m.split(2010) == EditRefusal::TooClose);      /* inside the start's frame */
    CHECK(m.split(3010) == EditRefusal::TooClose);      /* next to a split, under half a frame */
    CHECK(m.split(7960) == EditRefusal::TooClose);      /* next to the End */
    CHECK(m.set_start(5000) == EditRefusal::StartPastSplit);
    CHECK(m.set_start(3000) == EditRefusal::TooClose);  /* on a split: an empty piece */
    CHECK(m.set_end(3500) == EditRefusal::EndBeforeSplit);
    CHECK(m.set_end(1000) == EditRefusal::EndBeforeStart);
    CHECK(m.set_end(4005) == EditRefusal::TooClose);
    CHECK(m.set_start(2000) == EditRefusal::None);      /* the same place again: nothing changes */
    CHECK_EQ(m.pieces().size(), 3u);
    /* the End on the last split's frame: a last piece of one frame (the shortest piece) */
    CHECK(m.set_end(4000) == EditRefusal::None);
    p = m.pieces();
    CHECK(p.size() == 3 && p[2].start_ms == 4000 && p[2].end_ms == 4033 && p[2].length_ms() == m.facts().frame_ms());
    CHECK(m.set_end(7967) == EditRefusal::None);

    /* Tab and Shift+Tab: the marks in order */
    CHECK_EQ(m.next_mark(0), 2000ll);
    CHECK_EQ(m.next_mark(2000), 3000ll);
    CHECK_EQ(m.next_mark(4000), 7967ll);
    CHECK_EQ(m.next_mark(7967), -1ll);
    CHECK_EQ(m.prev_mark(7967), 4000ll);
    CHECK_EQ(m.prev_mark(2500), 2000ll);
    CHECK_EQ(m.prev_mark(2000), -1ll);

    /* Remove on Start and End gives back the scene's own bounds */
    CHECK(m.split(2000) == EditRefusal::None);
    CHECK(!m.has_start());
    CHECK_EQ(m.start_ms(), 0ll);
    CHECK(m.remove(7967));
    CHECK(!m.has_end());
    CHECK_EQ(m.out_ms(), 10000ll);
    CHECK(!m.remove(5555));
    CHECK_EQ(m.pieces().size(), 3u);
    CHECK(m.split(0) == EditRefusal::SplitOutside);  /* the first frame: an empty first piece */
    CHECK(m.split(10) == EditRefusal::SplitOutside);
    CHECK(m.split(9967) == EditRefusal::None);       /* the last frame: a last piece of one frame */
    CHECK_EQ(m.pieces().back().length_ms(), 33ll);
    m.clear();
    CHECK(!m.changed() && m.splits().empty() && !m.has_start() && !m.has_end());

    /* Start and End on one frame: a piece of one frame */
    CHECK(m.set_start(5000) == EditRefusal::None);
    CHECK(m.set_end(5000) == EditRefusal::None);
    CHECK_EQ(m.kept_ms(), 33ll);
    CHECK(m.mark_at(5000) == MarkKind::Start);
    CHECK(m.set_start(5100) == EditRefusal::StartAfterEnd);
    CHECK(m.set_start(4990) == EditRefusal::TooClose);
    m.clear();
    /* adjacent frames of a variable rate (33 and 34 ms apart) are distinct marks */
    CHECK(m.split(33) == EditRefusal::None);
    CHECK(m.split(66) == EditRefusal::None);
    CHECK(m.split(100) == EditRefusal::None);
    CHECK_EQ(m.pieces().size(), 4u);
    m.clear();
    /* an End at the scene's last frame alone changes nothing */
    CHECK(m.set_end(20000) == EditRefusal::None);
    CHECK_EQ(m.end_mark_ms(), 9967ll);
    CHECK(!m.changed());
    CHECK(m.set_start(0) == EditRefusal::None);
    CHECK(!m.changed());
    m.clear();

    /* up to 99 pieces */
    for (int k = 1; k <= 98; ++k) CHECK(m.split(k * 100) == EditRefusal::None);
    CHECK_EQ(m.pieces().size(), 99u);
    CHECK(m.split(9900) == EditRefusal::TooMany);
    CHECK_EQ(std::string(edit_refusal_text(EditRefusal::TooMany)), std::string("Up to 99 pieces."));

    /* the readout's numbers: "3 pieces, 2:29 kept" */
    EditModel r(mjpeg(200000));
    CHECK(r.set_start(1000) == EditRefusal::None);
    CHECK(r.set_end(149967) == EditRefusal::None);
    CHECK(r.split(50000) == EditRefusal::None);
    CHECK(r.split(100000) == EditRefusal::None);
    CHECK_EQ(r.readout(), std::string("3 pieces, 2:29 kept"));
    CHECK_EQ(piece_row_text(r.pieces()[0]), std::string("1  00:01.00 - 00:50.00  49.0 s"));
    /* an unknown duration: no bounds, an End always changes */
    SourceFacts u = mjpeg(0);
    EditModel q(u);
    CHECK_EQ(q.snap(123456), 123456ll);
    CHECK(q.set_end(5000) == EditRefusal::None && q.changed());
    /* refused sources cannot be saved */
    SourceFacts d = mjpeg();
    d.damaged = true;
    EditModel dm(d);
    CHECK(dm.split(5000) == EditRefusal::None);
    CHECK(dm.can_save() == EditRefusal::Damaged);
}

/* ------------------------------------------------------------------------------------------------ EditModel: key frames */

void edit_keyframes()
{
    EditModel m(h264(10000));
    CHECK(m.facts().keyframe_cuts());
    CHECK_EQ(m.keyframe_note(), std::string("H.264 scenes are cut at key frames, about every second."));
    /* the nominal grid: the key frame at or before the shown frame */
    CHECK_EQ(m.snap(2500), 2000ll);
    CHECK_EQ(m.snap(2999), 2000ll);
    CHECK_EQ(m.snap(3000), 3000ll);
    CHECK_EQ(m.snap(99999), 9000ll);
    CHECK_EQ(m.key_after(2500), 3000ll);
    CHECK_EQ(m.key_before(2500), 2000ll);
    CHECK_EQ(m.key_before(2000), 1000ll);
    CHECK_EQ(m.key_before(0), 0ll);
    CHECK_EQ(m.key_after(9500), 9000ll); /* the last key frame: stays */
    CHECK(m.set_start(2500) == EditRefusal::None);
    CHECK_EQ(m.start_ms(), 2000ll);
    CHECK(m.split(4700) == EditRefusal::None);
    CHECK((m.splits() == std::vector<std::int64_t>{4000}));
    CHECK_EQ(std::string(m.split_label(4999)), std::string("Remove")); /* the picture jumps to 4000: a mark */
    CHECK_EQ(std::string(m.split_label(2400)), std::string("Remove")); /* the Start's key frame */
    CHECK_EQ(std::string(m.split_label(3100)), std::string("Split"));
    /* the shortest piece is one key-frame interval: two cuts on one key frame are refused */
    CHECK(m.set_end(4300) == EditRefusal::TooClose);
    CHECK_EQ(std::string(edit_refusal_text(EditRefusal::TooClose, m.facts().keyframe_cuts())),
             std::string("Too close to another mark: pieces are at least one key frame apart."));
    CHECK(m.set_end(3500) == EditRefusal::EndBeforeSplit); /* key frame 3000, before the split at 4000 */
    CHECK(m.set_end(2900) == EditRefusal::TooClose);       /* key frame 2000: the Start's */
    CHECK(m.set_end(5100) == EditRefusal::None);
    CHECK_EQ(m.end_mark_ms(), 5000ll);
    CHECK_EQ(m.out_ms(), 5033ll);
    std::vector<Piece> p = m.pieces();
    CHECK(p.size() == 2 && p[0].length_ms() == 2000 && p[1].length_ms() == 1033);
    for (const Piece &x : p) CHECK(x.length_ms() >= m.facts().min_piece_ms());
    CHECK(m.split(4999) == EditRefusal::None); /* Remove */
    CHECK(m.split(2400) == EditRefusal::None); /* Remove: the Start goes */
    CHECK(!m.has_start());
    CHECK(m.set_start(5000) == EditRefusal::TooClose);      /* on the End's key frame */
    CHECK(m.set_start(6000) == EditRefusal::StartAfterEnd);
    m.clear();
    CHECK(m.set_end(500) == EditRefusal::TooClose);         /* the first key frame alone: shorter than an interval */
    CHECK(m.split(300) == EditRefusal::SplitOutside);       /* key frame 0: the first frame */
    CHECK(m.split(1300) == EditRefusal::None);
    CHECK(m.split(1900) == EditRefusal::None);              /* on its mark: Remove */
    CHECK(m.splits().empty());

    /* the real key frames, when the engine read them (irregular, as a hardware encoder may give) */
    SourceFacts f = h264(10000);
    f.keyframes = {0, 1000, 2100, 3050, 3050, 6000};
    EditModel k(f);
    CHECK_EQ(k.snap(2099), 1000ll);
    CHECK_EQ(k.snap(2100), 2100ll);
    CHECK_EQ(k.snap(5999), 3050ll);
    CHECK_EQ(k.snap(9000), 6000ll);
    CHECK_EQ(k.key_after(1000), 2100ll);
    CHECK_EQ(k.key_after(2500), 3050ll);
    CHECK_EQ(k.key_after(6500), 6000ll);
    CHECK_EQ(k.key_before(2100), 1000ll);
    CHECK_EQ(k.key_before(2500), 2100ll);
    CHECK_EQ(k.key_before(0), 0ll);
    CHECK(k.set_start(2500) == EditRefusal::None && k.start_ms() == 2100);
    CHECK(k.split(4000) == EditRefusal::None);
    CHECK((k.splits() == std::vector<std::int64_t>{3050}));
    CHECK(k.split(3500) == EditRefusal::None); /* the same key frame: Remove */
    CHECK(k.splits().empty());

    /* a converted copy reads its own codec */
    SourceFacts c = h264();
    c.kind = SourceKind::ConvertedMp4;
    CHECK_EQ(EditModel(c).keyframe_note(), std::string("H.264 scenes are cut at key frames, about every second."));
}

/* ------------------------------------------------------------------------------------------------ time-lapse */

void edit_timelapse()
{
    CHECK_EQ(timelapse_frames_in(0, 800, 30, 24), 24);
    CHECK_EQ(timelapse_frames_in(0, 800, 30, 0), 24);
    CHECK_EQ(timelapse_frames_in(0, 400, 30, 0), 12);   /* frames 0..11 (pts 0..366); frame 12 is at 400 */
    CHECK_EQ(timelapse_frames_in(400, 800, 30, 0), 12);
    CHECK_EQ(timelapse_frames_in(33, 67, 30, 0), 2);    /* pts 33 and 66 */
    CHECK_EQ(timelapse_frames_in(0, 100000, 30, 24), 24);
    CHECK_EQ(timelapse_frames_in(500, 400, 30, 24), 0);
    CHECK_EQ(timelapse_frames_in(0, 1000, 0, 24), 0);
    /* the pieces of a time-lapse carry their own frames; together they are the whole */
    EditModel m(timelapse(24)); /* 24 frames, pts i x 1000 / 30, 0 .. 766 */
    CHECK(m.split(400) == EditRefusal::None);
    std::vector<Piece> p = m.pieces();
    CHECK(p.size() == 2 && p[0].frames == 12 && p[1].frames == 12);
    CHECK(m.set_end(766) == EditRefusal::None); /* the last frame */
    p = m.pieces();
    CHECK(p.size() == 2 && p[1].frames == 12);
    CHECK(m.set_end(733) == EditRefusal::None); /* drops the last frame */
    p = m.pieces();
    CHECK(p.size() == 2 && p[1].frames == 11);
    CHECK(m.set_start(66) == EditRefusal::None); /* drops frames 0 and 1 */
    p = m.pieces();
    CHECK(p.size() == 2 && p[0].frames == 10);
}

/* ------------------------------------------------------------------------------------------------ Merge */

void merge()
{
    const SourceFacts a = mjpeg(10000);
    JoinCheck j = join_reason(a, a);
    CHECK(j.ok() && j.text.empty());
    SourceFacts c = a;
    c.damaged = true;
    c.w = 1920; /* the order: damaged comes first */
    j = join_reason(a, c);
    CHECK(j.reason == JoinReason::Damaged && j.text == "Damaged scene");
    c = a;
    c.in_queue = true;
    c.fps = 15;
    CHECK_EQ(join_reason(a, c).text, std::string("In the convert queue"));
    c = h264();
    j = join_reason(a, c);
    CHECK(j.reason == JoinReason::Format);
    CHECK_EQ(j.text, std::string("Different format: H.264 720p"));
    c = a;
    c.ext = "mp4";
    CHECK(join_reason(a, c).reason == JoinReason::Format);
    c = a;
    c.kind = SourceKind::Unsupported;
    CHECK(join_reason(a, c).reason == JoinReason::Format);
    c = a;
    c.w = 1920;
    c.h = 1080;
    c.fps = 15; /* size before the rate */
    j = join_reason(a, c);
    CHECK(j.reason == JoinReason::Size);
    CHECK_EQ(j.text, std::string("Different size: 1920x1080"));
    c = a;
    c.joinable_known = false;
    j = join_reason(a, c);
    CHECK(j.reason == JoinReason::Unknown && j.text == "Not checked yet");
    c = a;
    c.fps = 15;
    c.sound = SoundFacts{};
    j = join_reason(a, c);
    CHECK(j.reason == JoinReason::FrameRate);
    CHECK_EQ(j.text, std::string("Different frame rate: 15 fps"));
    c = a;
    c.fps = 0;
    CHECK(join_reason(a, c).reason == JoinReason::Unknown);
    c = a;
    c.sound = SoundFacts{};
    j = join_reason(a, c);
    CHECK(j.reason == JoinReason::Sound && j.text == "No sound");
    j = join_reason(c, a);
    CHECK(j.reason == JoinReason::Sound && j.text == "Has sound");
    c = a;
    c.sound = SoundFacts{"AAC", 48000, 2};
    CHECK_EQ(join_reason(a, c).text, std::string("Different sound: 48 kHz stereo"));
    c.sound = SoundFacts{"AAC", 44100, 6};
    CHECK_EQ(join_reason(a, c).text, std::string("Different sound: 44.1 kHz 6 channels"));
    c.sound = SoundFacts{"Opus", 16000, 1};
    CHECK_EQ(join_reason(a, c).text, std::string("Different sound: Opus 16 kHz mono"));
    c.sound = SoundFacts{"AAC", 16000, 2};
    CHECK_EQ(join_reason(a, c).text, std::string("Different sound: 16 kHz stereo"));
    /* MJPEG has no extradata to compare */
    c = a;
    c.extradata_hash = "ffff";
    CHECK(join_reason(a, c).ok());
    /* H.264: the same encoder settings (the avcC bytes) */
    const SourceFacts h = h264();
    SourceFacts h2 = h264();
    CHECK(join_reason(h, h2).ok());
    h2.extradata_hash = "0000000000000001";
    j = join_reason(h, h2);
    CHECK(j.reason == JoinReason::Settings && j.text == "Recorded with other settings");
    h2.extradata_hash.clear();
    CHECK(join_reason(h, h2).reason == JoinReason::Settings);
    h2 = h264();
    h2.kind = SourceKind::ConvertedMp4; /* a converted copy with the same avcC joins a recording */
    CHECK(join_reason(h, h2).ok());
    /* a time-lapse joins 30 fps MJPEG of its size without sound */
    const SourceFacts t = timelapse();
    SourceFacts silent = a;
    silent.sound = SoundFacts{};
    CHECK(join_reason(t, silent).ok());
    CHECK(join_reason(silent, t).ok());
    CHECK_EQ(join_reason(t, a).text, std::string("Has sound"));
    CHECK_EQ(std::string(kMergeNotAvailable) + join_reason(a, h).text, std::string("Not available: Different format: H.264 720p"));
    CHECK_EQ(format_chip(SourceFacts{}), std::string("video 0x0"));
    CHECK_EQ(sound_text(SoundFacts{}), std::string("No sound"));

    /* the whole merge: two scenes at least, then each against the first, then the space */
    j = merge_check({a}, -1);
    CHECK(j.reason == JoinReason::TooFew && j.text == "Merging needs two scenes.");
    j = merge_check({}, -1);
    CHECK(j.reason == JoinReason::TooFew);
    SourceFacts b = a, b2 = a;
    b.size = 300000000;
    b2.size = 200000000;
    std::vector<SourceFacts> three = {a, b, b2}; /* 1.5 GB */
    CHECK(merge_check(three, -1).ok());
    CHECK(merge_check(three, 10000000000ll).ok());
    const std::uint64_t need = merge_space_need(three);
    CHECK_EQ(need, static_cast<std::uint64_t>(1500000000.0 * 1.05) + (500ull << 20));
    j = merge_check(three, 100000000);
    CHECK(j.reason == JoinReason::Space);
    CHECK_EQ(j.text, std::string("100 MB free, 2.1 GB needed."));
    CHECK(merge_check(three, static_cast<std::int64_t>(need)).ok());
    std::vector<SourceFacts> bad = {a, b, h};
    CHECK(merge_check(bad, 100000000).reason == JoinReason::Format); /* the join before the space */
    std::vector<SourceFacts> damaged_first = {a, b};
    damaged_first[0].damaged = true;
    CHECK(merge_check(damaged_first, -1).reason == JoinReason::Damaged);

    /* the strip and the summary */
    CHECK_EQ(merge_strip_text(three), std::string("3 scenes - 00:30 - 1.5 GB"));
    MergeSummary s = merge_summary(three);
    CHECK(s.duration_ms == 30000 && s.bytes == 1500000000ull && s.tl_frames == 0);
    s = merge_summary({timelapse(24), timelapse(10)});
    CHECK_EQ(s.tl_frames, 34);
    s = merge_summary({timelapse(24), silent});
    CHECK_EQ(s.tl_frames, 0);
}

/* ------------------------------------------------------------------------------------------------ space and texts */

void space_and_texts()
{
    SourceFacts f = mjpeg(100000);
    CHECK_EQ(edit_kept_bytes(f, 50000), 550000000ull);
    CHECK_EQ(edit_kept_bytes(f, 200000), 1100000000ull); /* at most the whole */
    CHECK_EQ(edit_space_need(f, 50000), 550000000ull + (500ull << 20));
    CHECK_EQ(edit_space_need(f, 50000, 100ull << 20), 550000000ull + (100ull << 20));
    f.duration_ms = 0;
    CHECK_EQ(edit_kept_bytes(f, 50000), 1100000000ull);
    CHECK(space_short_text(-1, 5).empty());
    CHECK(space_short_text(5000000000ll, 1000).empty());
    CHECK_EQ(space_short_text(1200000000ll, 3600000000ull), std::string("1.2 GB free, 3.6 GB needed."));
    CHECK_EQ(space_short_text(0, 1074288000ull), std::string("1 KB free, 1.1 GB needed."));

    CHECK_EQ(nominal_fps({33, 34, 33, 33, 34}), 30);
    CHECK_EQ(nominal_fps({40, 40, 40}), 25);
    CHECK_EQ(nominal_fps({41, 42, 42}), 24);
    CHECK_EQ(nominal_fps({66, 67, 67}), 15);
    CHECK_EQ(nominal_fps({16, 17, 17}), 60);
    CHECK_EQ(nominal_fps({20, 20}), 50);
    CHECK_EQ(nominal_fps({100, 100, 300}), 10); /* a dropped frame does not move the rate */
    CHECK_EQ(nominal_fps({33, 33, 33, 500}), 30);
    CHECK_EQ(nominal_fps({}), 0);
    CHECK_EQ(nominal_fps({0, -5}), 0);
    /* 0.9.0 (the board test, phase C): the first 2 s of three network scenes at 17.4 fps (the camera's frame times in ms):
     * the recording (frames skipped), a sibling, and a cut of the recording from 10 s on (none skipped). The median rule said
     * 17, 17 and 18 (57 and 58 ms intervals, the median 58 / 58 / 57): Merge refused the cut, "Different frame rate: 18 fps".
     * The mean of the regular intervals says 17 for all three. */
    auto intervals = [](const std::vector<std::int64_t> &pts) {
        std::vector<std::int64_t> iv;
        for (std::size_t i = 1; i < pts.size(); ++i) iv.push_back(pts[i] - pts[i - 1]);
        return iv;
    };
    const std::vector<std::int64_t> rec = {0,   57,  115, 172, 287,  345,  459,  517,  574,  632,  689,  804,  861,
                                           976, 1034, 1149, 1206, 1321, 1378, 1493, 1551, 1723, 1780, 1895, 1952, 2010};
    const std::vector<std::int64_t> sib = {0,    115,  172,  230,  287,  345,  402,  459,  517,  574,  689,  747,  861,  976, 1091,
                                           1149, 1206, 1263, 1321, 1378, 1436, 1493, 1551, 1608, 1665, 1723, 1780, 1895, 1953, 2067};
    const std::vector<std::int64_t> cut = {0,    58,   115,  173,  230,  288,  345,  402,  460,  517,  575,  632,
                                           690,  747,  804,  862,  919,  977,  1034, 1092, 1149, 1206, 1264, 1321,
                                           1379, 1436, 1494, 1551, 1608, 1723, 1781, 1838, 1896, 1953, 2010};
    CHECK_EQ(nominal_fps(intervals(rec)), 17);
    CHECK_EQ(nominal_fps(intervals(sib)), 17);
    CHECK_EQ(nominal_fps(intervals(cut)), 17);
    CHECK(std::fabs(nominal_rate(intervals(cut)) - 17.42) < 0.1);
    CHECK(std::fabs(nominal_rate(intervals(rec)) - 17.42) < 0.1);
    /* a 17.4 fps camera's intervals alone, from any start: 17 */
    for (int start = 0; start < 12; ++start) {
        std::vector<std::int64_t> pts;
        for (int i = start; i < start + 36; ++i) pts.push_back(static_cast<std::int64_t>(i * 12000.0 / 209.0)); /* 209/12 fps */
        CHECK_EQ(nominal_fps(intervals(pts)), 17);
        /* every third frame skipped: half the intervals are double (the median rule said 12) */
        std::vector<std::int64_t> sk;
        for (std::size_t i = 0; i < pts.size(); ++i)
            if (i % 3 != 2) sk.push_back(pts[i]);
        CHECK_EQ(nominal_fps(intervals(sk)), 17);
    }
    /* the network camera's other rates at its cap of 20 (net_view.hpp): 20, 12, 8; 27.8 within 8 % of 30 snaps */
    CHECK_EQ(nominal_fps({50, 50, 50, 100, 50}), 20);
    CHECK_EQ(nominal_fps({83, 84, 83, 167}), 12);
    CHECK_EQ(nominal_fps({125, 125, 250, 125}), 8);
    CHECK_EQ(nominal_fps({36, 36, 36, 72}), 30);
    /* really different rates stay different: 15 and 17, 17 and 20 */
    CHECK_EQ(nominal_fps({66, 67, 67, 133}), 15);
    CHECK(nominal_fps({66, 67, 67}) != nominal_fps(intervals(cut)));
    CHECK(nominal_fps({50, 50, 50}) != nominal_fps(intervals(cut)));
    CHECK_EQ(fps_of_rate(17.42), 17);
    CHECK_EQ(fps_of_rate(29.97), 30);
    CHECK_EQ(fps_of_rate(0), 0);
    CHECK(std::fabs(snap_rate(29.0) - 30.0) < 1e-9);
    CHECK(std::fabs(snap_rate(17.42) - 17.42) < 1e-9);
    CHECK(standard_fps(30) && standard_fps(15) && standard_fps(24) && !standard_fps(17) && !standard_fps(18) && !standard_fps(20));
    /* the Edit page's frame: the measured period when there is one (57 ms at 17.4 fps, not 1000 / 17 = 58) */
    SourceFacts pf = mjpeg(10000);
    pf.fps = 17;
    CHECK_EQ(pf.frame_ms(), 58);
    pf.period_ms = 57;
    CHECK_EQ(pf.frame_ms(), 57);
    pf.fps = 30;
    pf.period_ms = 0;
    CHECK_EQ(pf.frame_ms(), 33);

    const std::uint8_t x[] = {1, 0x64, 0, 0x1f};
    const std::uint8_t y[] = {1, 0x64, 0, 0x20};
    CHECK_EQ(extradata_hash(x, sizeof x).size(), 16u);
    CHECK_EQ(extradata_hash(x, sizeof x), extradata_hash(x, sizeof x));
    CHECK(extradata_hash(x, sizeof x) != extradata_hash(y, sizeof y));
    CHECK_EQ(extradata_hash(nullptr, 0), std::string(""));
    CHECK_EQ(extradata_hash(x, 0), std::string(""));
    CHECK_EQ(extradata_hash(reinterpret_cast<const std::uint8_t *>("a"), 1), std::string("af63dc4c8601ec8c")); /* FNV-1a 64 of "a" */

    CHECK_EQ(mark_time_text(12400), std::string("00:12.40"));
    CHECK_EQ(mark_time_text(0), std::string("00:00.00"));
    CHECK_EQ(mark_time_text(-3), std::string("00:00.00"));
    CHECK_EQ(mark_time_text(200033), std::string("03:20.03"));
    CHECK_EQ(mark_time_text(3723400), std::string("1:02:03.40"));
    CHECK_EQ(kept_time_text(149000), std::string("2:29"));
    CHECK_EQ(kept_time_text(10000), std::string("0:10"));
    CHECK_EQ(kept_time_text(499), std::string("0:00"));
    CHECK_EQ(kept_time_text(3723000), std::string("1:02:03"));
    Piece p;
    p.index = 1;
    p.start_ms = 0;
    p.end_ms = 12400;
    CHECK_EQ(piece_row_text(p), std::string("1  00:00.00 - 00:12.40  12.4 s"));
    p.index = 2;
    p.end_ms = 149000;
    CHECK_EQ(piece_row_text(p), std::string("2  00:00.00 - 02:29.00  2:29"));
}

/* ------------------------------------------------------------------------------------------------ MetaCache */

void meta_cache()
{
    FileOps &ops = posix_file_ops();
    const std::string d = make_temp_dir("editcache");
    const std::string path = d + "/index.json";
    /* a cache file of 0.7.0: no join facts */
    CHECK(write_file(path, "{\n  \"entries\": {\n"
                           "    \"scene_001_nodate.mkv\": {\"size\": 1000, \"mtime\": 77, \"duration_ms\": 5000, \"codec\": \"MJPEG\", \"w\": 1280, \"h\": 720},\n"
                           "    \"scene_002_nodate.mp4\": {\"size\": 2000, \"mtime\": 78, \"duration_ms\": 6000, \"codec\": \"H.264\", \"w\": 1920, \"h\": 1080,"
                           " \"join\": 5}\n"
                           "  }\n}\n"));
    MetaCache mc;
    mc.load(ops, path);
    CHECK_EQ(mc.size(), 2u);
    SceneEntry e1;
    e1.name = "scene_001_nodate.mkv";
    e1.size = 1000;
    e1.mtime = 77;
    SceneMeta m;
    CHECK(mc.get(e1, m));
    CHECK(m.ok && m.duration_ms == 5000 && m.codec == "MJPEG" && m.w == 1280 && m.h == 720);
    CHECK(!m.join_facts && m.fps == 0 && m.sound_codec.empty() && m.extradata_hash.empty());
    SceneEntry e2;
    e2.name = "scene_002_nodate.mp4";
    e2.size = 2000;
    e2.mtime = 78;
    CHECK(mc.get(e2, m));
    CHECK(m.ok && m.w == 1920 && !m.join_facts); /* a bad "join" is ignored */
    CHECK_EQ(mc.save(ops), 1); /* nothing changed: not written */
    /* the probed join facts are stored and read back */
    SceneMeta jm;
    jm.ok = true;
    jm.duration_ms = 6000;
    jm.codec = "H.264";
    jm.w = 1920;
    jm.h = 1080;
    jm.join_facts = true;
    jm.sound_codec = "AAC";
    jm.sound_rate = 48000;
    jm.sound_channels = 2;
    jm.fps = 30;
    jm.extradata_hash = "0123456789abcdef";
    mc.put(e2, jm);
    CHECK_EQ(mc.save(ops), 0);
    std::ifstream in(path);
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string text = ss.str();
    CHECK(text.find("\"join\"") != std::string::npos);
    CHECK(text.find("\"extradata\": \"0123456789abcdef\"") != std::string::npos);
    MetaCache again;
    again.load(ops, path);
    SceneMeta r;
    CHECK(again.get(e2, r));
    CHECK(r.join_facts && r.sound_codec == "AAC" && r.sound_rate == 48000 && r.sound_channels == 2 && r.fps == 30);
    CHECK(r.extradata_hash == "0123456789abcdef" && r.codec == "H.264" && r.duration_ms == 6000);
    CHECK(again.get(e1, r));
    CHECK(!r.join_facts && r.codec == "MJPEG"); /* the old entry stays as it was */
    /* a scene without sound keeps "no sound" as a known fact */
    SceneMeta silent = jm;
    silent.sound_codec.clear();
    silent.sound_rate = silent.sound_channels = 0;
    again.put(e1, silent);
    CHECK_EQ(again.save(ops), 0);
    MetaCache third;
    third.load(ops, path);
    CHECK(third.get(e1, r) && r.join_facts && r.sound_codec.empty());
    /* the facts flow into SourceFacts */
    SceneEntry se = e2;
    se.kind = SceneKind::Movie;
    se.meta = jm;
    const SourceFacts f = source_facts(se, false);
    CHECK(f.joinable_known && f.fps == 30 && f.sound.rate == 48000 && f.extradata_hash == "0123456789abcdef");
    CHECK(text.find("\"fps_rule\": 2") != std::string::npos); /* 0.9.0: written with the rule that made it */

    /* 0.9.0: join facts stored by 0.8.0's median rule (no "fps_rule"): a standard rate stays, another (a network scene's 18
     * or 17) is probed again (not known), and one written with the rule stays whatever its rate */
    const std::string p2 = d + "/index2.json";
    CHECK(write_file(p2, "{\"entries\": {\n"
                         " \"a.mkv\": {\"size\": 1, \"mtime\": 1, \"duration_ms\": 5000, \"codec\": \"MJPEG\", \"w\": 1280, \"h\": 720,"
                         " \"join\": {\"sound\": \"AAC\", \"rate\": 16000, \"channels\": 1, \"fps\": 30, \"extradata\": \"\"}},\n"
                         " \"b.mkv\": {\"size\": 2, \"mtime\": 2, \"duration_ms\": 5000, \"codec\": \"MJPEG\", \"w\": 1280, \"h\": 720,"
                         " \"join\": {\"sound\": \"AAC\", \"rate\": 16000, \"channels\": 1, \"fps\": 18, \"extradata\": \"\"}},\n"
                         " \"c.mkv\": {\"size\": 3, \"mtime\": 3, \"duration_ms\": 5000, \"codec\": \"MJPEG\", \"w\": 1280, \"h\": 720,"
                         " \"join\": {\"sound\": \"AAC\", \"rate\": 16000, \"channels\": 1, \"fps\": 17, \"extradata\": \"\", \"fps_rule\": 2}}\n"
                         "}}\n"));
    MetaCache old;
    old.load(ops, p2);
    auto entry = [](const char *n, std::uint64_t sz, std::int64_t mt) {
        SceneEntry x;
        x.name = n;
        x.size = sz;
        x.mtime = mt;
        return x;
    };
    SceneMeta om;
    CHECK(old.get(entry("a.mkv", 1, 1), om) && om.join_facts && om.fps == 30 && om.sound_rate == 16000);
    CHECK(old.get(entry("b.mkv", 2, 2), om) && om.ok && om.w == 1280 && !om.join_facts && om.fps == 0 && om.sound_codec.empty());
    CHECK(old.get(entry("c.mkv", 3, 3), om) && om.join_facts && om.fps == 17);
    rm_tree(d);
}

/* ------------------------------------------------------------------------------------------------ E2: MkvMuxer copy mode */

struct Pk {
    bool video = false;
    std::int64_t pts = 0, dts = 0, dur = 0;
    bool key = false;
    std::vector<std::uint8_t> data;
};

struct FileRead {
    bool ok = false;
    av::Rational tb[2] = {{1, 1000}, {1, 1000}}; /* video, audio */
    int video_codec = -1;
    int extradata = 0;
    std::vector<Pk> pk;
};

FileRead read_file(const AvLibs &av, const std::string &path, av::FormatContext **keep = nullptr)
{
    FileRead fr;
    av::FormatContext *ic = nullptr;
    if (av.open_input(&ic, path.c_str(), nullptr, nullptr) < 0 || !ic) return fr;
    av.find_stream_info(ic, nullptr);
    const unsigned n = av.fmt_nb_streams(ic);
    std::vector<int> kind(n, -1);
    for (unsigned i = 0; i < n; ++i) {
        av::Stream *s = av.fmt_stream(ic, i);
        av::CodecParameters *p = av.stream_par(s);
        kind[i] = av.at<int>(p, av.off.par_codec_type);
        if (kind[i] == av::kMediaVideo) {
            fr.tb[0] = av.stream_time_base(s);
            fr.video_codec = av.at<int>(p, av.off.par_codec_id);
            fr.extradata = av.at<int>(p, av.off.par_extradata_size);
        } else if (kind[i] == av::kMediaAudio) {
            fr.tb[1] = av.stream_time_base(s);
        }
    }
    av::Packet *pkt = av.packet_alloc();
    while (av.read_frame(ic, pkt) >= 0) {
        const int si = av.at<int>(pkt, av.off.pkt_stream_index);
        if (si >= 0 && static_cast<unsigned>(si) < n && (kind[si] == av::kMediaVideo || kind[si] == av::kMediaAudio)) {
            Pk p;
            p.video = kind[si] == av::kMediaVideo;
            p.pts = av.at<std::int64_t>(pkt, av.off.pkt_pts);
            p.dts = av.at<std::int64_t>(pkt, av.off.pkt_dts);
            p.dur = av.at<std::int64_t>(pkt, av.off.pkt_duration);
            p.key = (av.at<int>(pkt, av.off.pkt_flags) & av::kPktKey) != 0;
            const std::uint8_t *d = av.at<std::uint8_t *>(pkt, av.off.pkt_data);
            p.data.assign(d, d + av.at<int>(pkt, av.off.pkt_size));
            fr.pk.push_back(std::move(p));
        }
        av.packet_unref(pkt);
    }
    av.packet_free(&pkt);
    if (keep) *keep = ic;
    else av.close_input(&ic);
    fr.ok = true;
    return fr;
}

std::int64_t to_ms(std::int64_t t, av::Rational tb)
{
    return rescale(t, static_cast<std::int64_t>(tb.num) * 1000, tb.den);
}

std::vector<std::uint8_t> frame_bytes(int i)
{
    static JpegEncoder *enc = TurboJpeg::get().can_encode() ? new JpegEncoder() : nullptr;
    std::vector<std::uint8_t> out;
    if (enc && enc->ok()) {
        std::vector<std::uint8_t> bgrx(64 * 48 * 4, static_cast<std::uint8_t>(i * 7));
        if (enc->encode_bgrx(bgrx.data(), 64, 48, 80, out)) return out;
    }
    /* no libturbojpeg: bytes the muxer copies all the same (nothing decodes them here) */
    out = {0xFF, 0xD8, static_cast<std::uint8_t>(i), 1, 2, 3, 0xFF, 0xD9};
    return out;
}

/* the copy loop of a cut: the input's video packets in [a, b) and the AAC packets overlapping it, rebased by a */
int copy_range(const AvLibs &av, const std::string &in, const std::string &out, std::int64_t a_ms, std::int64_t b_ms, bool mp4, bool pass_dts,
               std::string &err)
{
    av::FormatContext *ic = nullptr;
    const FileRead src = read_file(av, in, &ic);
    if (!src.ok) return -1;
    const av::CodecParameters *vpar = nullptr, *apar = nullptr;
    for (unsigned i = 0; i < av.fmt_nb_streams(ic); ++i) {
        av::CodecParameters *p = av.stream_par(av.fmt_stream(ic, i));
        if (av.at<int>(p, av.off.par_codec_type) == av::kMediaVideo && !vpar) vpar = p;
        else if (av.at<int>(p, av.off.par_codec_type) == av::kMediaAudio && !apar) apar = p;
    }
    MuxExtra x;
    x.mp4 = mp4;
    x.video_copy = vpar;
    x.audio_copy = apar;
    x.video_tb = src.tb[0];
    x.audio_tb = src.tb[1];
    MkvMuxer m;
    VideoFormat vf;
    vf.codec = mp4 ? VideoCodec::H264 : VideoCodec::Mjpeg;
    int written = -1;
    if (m.open(av, out, vf, nullptr, &err, nullptr, nullptr, &x)) {
        written = 0;
        CHECK(m.input_time_base(true).num == src.tb[0].num && m.input_time_base(true).den == src.tb[0].den);
        /* the rebase: the range's start (a negative start copies the priming too, unshifted) */
        const std::int64_t base_ms = std::max<std::int64_t>(0, a_ms);
        const std::int64_t va = rescale(base_ms, src.tb[0].den, static_cast<std::int64_t>(src.tb[0].num) * 1000);
        const std::int64_t aa = rescale(base_ms, src.tb[1].den, static_cast<std::int64_t>(src.tb[1].num) * 1000);
        for (const Pk &p : src.pk) {
            const av::Rational tb = src.tb[p.video ? 0 : 1];
            const std::int64_t s = to_ms(p.pts, tb), e = to_ms(p.pts + p.dur, tb);
            const bool in_range = p.video ? (s >= a_ms && s < b_ms) : (e > a_ms && s < b_ms);
            if (!in_range) continue;
            const std::int64_t base = p.video ? va : aa;
            const int r = m.write_copy(p.video, p.data.data(), p.data.size(), p.pts - base, pass_dts ? p.dts - base : av::kNoPts, p.dur, p.key);
            if (r < 0) {
                err = "write: " + av.error_text(r);
                written = -1;
                break;
            }
            if (p.video) ++written;
        }
        CHECK_EQ(m.video_packets(), static_cast<std::uint64_t>(std::max(0, written)));
        std::string cerr;
        if (m.close(&cerr) < 0) {
            err = cerr;
            written = -1;
        }
    }
    av.close_input(&ic);
    return written;
}

void mux_copy()
{
    std::string why;
    const AvLibs *avp = real_av_libs(&why);
    if (!avp) {
        SKIP(("editplan: MkvMuxer copy mode needs FFmpeg's libraries (" + why + ")").c_str());
        return;
    }
    const AvLibs &av = *avp;
    const std::string d = make_temp_dir("editmux");

    /* 1. an MJPEG MKV with 48 kHz stereo AAC, written as a recording is (30 frames at 30 fps, 1 s of sound) */
    const std::string src = d + "/scene_001_nodate.mkv";
    {
        AacEncoder enc;
        std::string err;
        CHECK(enc.open(av, 48000, 2, &err));
        MkvMuxer m;
        VideoFormat vf;
        vf.w = 64;
        vf.h = 48;
        CHECK(m.open(av, src, vf, &enc, &err));
        std::vector<std::int16_t> pcm(48000 * 2);
        for (std::size_t i = 0; i < pcm.size() / 2; ++i)
            pcm[2 * i] = pcm[2 * i + 1] = static_cast<std::int16_t>(8000 * std::sin(2 * 3.14159265 * 440 * static_cast<double>(i) / 48000));
        enc.push(pcm.data(), pcm.size() / 2);
        enc.finish();
        EncodedAudio ea;
        int fi = 0;
        std::vector<EncodedAudio> audio;
        while (enc.pop(ea)) audio.push_back(ea);
        std::size_t ai = 0;
        for (fi = 0; fi < 30; ++fi) {
            const std::int64_t pts = fi * 1000 / 30;
            while (ai < audio.size() && audio[ai].pts * 1000 / 48000 <= pts) {
                CHECK(m.write_audio(audio[ai].data.data(), audio[ai].data.size(), rescale(audio[ai].pts, 1000, 48000), rescale(audio[ai].duration, 1000, 48000)) >= 0);
                ++ai;
            }
            const std::vector<std::uint8_t> f = frame_bytes(fi);
            CHECK(m.write_video(f.data(), f.size(), pts, 33, true) >= 0);
        }
        for (; ai < audio.size(); ++ai) m.write_audio(audio[ai].data.data(), audio[ai].data.size(), rescale(audio[ai].pts, 1000, 48000), rescale(audio[ai].duration, 1000, 48000));
        CHECK_EQ(m.close(&err), 0);
    }
    const FileRead in = read_file(av, src);
    CHECK(in.ok);
    std::size_t in_video = 0, in_audio = 0;
    for (const Pk &p : in.pk) (p.video ? in_video : in_audio)++;
    CHECK_EQ(in_video, 30u);
    CHECK(in_audio >= 40);

    /* 2. the whole file in copy mode: every packet, the same timestamps, the same bytes */
    std::string err;
    const std::string all = d + "/.scene_001_nodate-cut1.edit.mkv";
    CHECK_EQ(copy_range(av, src, all, -1000000, 1000000, false, true, err), 30);
    CHECK(err.empty());
    const FileRead out = read_file(av, all);
    CHECK(out.ok);
    CHECK_EQ(out.video_codec, av::kCodecMjpeg);
    std::vector<std::int64_t> vin, vout;
    std::size_t out_audio = 0;
    for (const Pk &p : in.pk)
        if (p.video) vin.push_back(to_ms(p.pts, in.tb[0]));
    bool same_bytes = true;
    std::size_t k = 0;
    for (const Pk &p : out.pk) {
        if (p.video) {
            vout.push_back(to_ms(p.pts, out.tb[0]));
            CHECK(p.key);
            while (k < in.pk.size() && !in.pk[k].video) ++k;
            if (k < in.pk.size()) same_bytes = same_bytes && in.pk[k].data == p.data;
            ++k;
        } else {
            ++out_audio;
        }
    }
    CHECK(vin == vout);
    CHECK(same_bytes);
    CHECK_EQ(out_audio, in_audio);
    const SceneMeta pm = probe_movie(av, all);
    CHECK(pm.ok && pm.codec == "MJPEG" && pm.w == 64 && pm.h == 48);
    CHECK(pm.duration_ms >= 950 && pm.duration_ms <= 1100);

    /* 3. a cut [333, 666): 10 frames from 0, the sound overlapping it (its first packet may start before 0), dts = pts */
    const std::string cut = d + "/.scene_001_nodate-cut2.edit.mkv";
    CHECK_EQ(copy_range(av, src, cut, 333, 666, false, false, err), 10);
    const FileRead c = read_file(av, cut);
    std::vector<std::int64_t> cv;
    std::int64_t a_first = 1 << 30, a_last = -1;
    for (const Pk &p : c.pk) {
        if (p.video) cv.push_back(to_ms(p.pts, c.tb[0]));
        else {
            a_first = std::min(a_first, to_ms(p.pts, c.tb[1]));
            a_last = std::max(a_last, to_ms(p.pts + p.dur, c.tb[1]));
        }
    }
    CHECK_EQ(cv.size(), 10u);
    /* the muxer may shift both streams alike for a negative first audio pts (avoid_negative_ts): compare to the first frame */
    if (!cv.empty()) {
        for (std::size_t i = 1; i < cv.size(); ++i) CHECK(cv[i] - cv[i - 1] >= 33 && cv[i] - cv[i - 1] <= 34);
        CHECK(a_first - cv.front() >= -22 && a_first - cv.front() <= 0); /* within one 48 kHz AAC frame (21.3 ms) before the first frame */
        CHECK(a_last - cv.front() >= 333 && a_last - cv.front() <= 333 + 22);
    }

    /* 4. H.264 in a fragmented MP4 (libx264): copy mode keeps the avcC, the key flags and the timestamps in the input's time base */
    if (!av.find_encoder_by_name("libx264")) {
        SKIP("editplan: this FFmpeg has no libx264 (the MP4 copy mode)");
        rm_tree(d);
        return;
    }
    const std::string hsrc = d + "/scene_002_nodate.mp4";
    {
        H264Encoder enc;
        EncoderPlan plan;
        plan.enc = EncKind::Software;
        plan.ffname = "libx264";
        plan.preset = "ultrafast";
        plan.crf = 30;
        CHECK(enc.open(av, plan, FrameSrc::I420, 160, 96, 30, &err));
        MkvMuxer m;
        VideoFormat vf;
        vf.codec = VideoCodec::H264;
        vf.w = 160;
        vf.h = 96;
        vf.fps = 30;
        CHECK(m.open(av, hsrc, vf, nullptr, &err, enc.context(), &enc.headers()));
        EncodedVideo ev;
        for (int i = 0; i < 75; ++i) {
            I420Dst dst;
            CHECK(enc.frame_planes(dst) == 0);
            for (int y = 0; y < 96; ++y) std::memset(dst.y + y * dst.ys, (i * 3 + y) & 255, 160);
            for (int y = 0; y < 48; ++y) {
                std::memset(dst.u + y * dst.us, 128, 80);
                std::memset(dst.v + y * dst.vs, 128, 80);
            }
            CHECK(enc.submit(i) >= 0);
            while (enc.pop(ev)) m.write_video(ev.data.data(), ev.data.size(), ev.pts_ms, ev.dur_ms, ev.key);
        }
        enc.finish();
        while (enc.pop(ev)) m.write_video(ev.data.data(), ev.data.size(), ev.pts_ms, ev.dur_ms, ev.key);
        CHECK(m.close(&err) >= 0); /* the MP4 trailer may answer a positive number */
    }
    const FileRead hin = read_file(av, hsrc);
    CHECK(hin.ok && hin.video_codec == av::kCodecH264 && hin.extradata > 0);
    const std::string hall = d + "/.scene_002_nodate-cut1.edit.mp4";
    CHECK_EQ(copy_range(av, hsrc, hall, -1000000, 1000000, true, true, err), 75);
    CHECK(err.empty());
    const FileRead hout = read_file(av, hall);
    CHECK(hout.ok);
    CHECK_EQ(hout.video_codec, av::kCodecH264);
    CHECK_EQ(hout.extradata, hin.extradata); /* the avcC came with the parameters */
    std::vector<std::int64_t> hv_in, hv_out;
    int keys_in = 0, keys_out = 0;
    for (const Pk &p : hin.pk)
        if (p.video) {
            hv_in.push_back(to_ms(p.pts, hin.tb[0]));
            keys_in += p.key;
        }
    for (const Pk &p : hout.pk)
        if (p.video) {
            hv_out.push_back(to_ms(p.pts, hout.tb[0]));
            keys_out += p.key;
        }
    CHECK(hv_in == hv_out);
    CHECK(keys_in >= 2 && keys_out == keys_in);
    const SceneMeta hm = probe_movie(av, hall);
    CHECK(hm.ok && hm.codec == "H.264" && hm.w == 160 && hm.h == 96);
    /* a cut from the second key frame: it starts on a key frame, 30 frames */
    std::int64_t k2 = -1;
    for (const Pk &p : hin.pk)
        if (p.video && p.key && to_ms(p.pts, hin.tb[0]) > 0) {
            k2 = to_ms(p.pts, hin.tb[0]);
            break;
        }
    CHECK(k2 > 0);
    if (k2 > 0) {
        const std::string hcut = d + "/.scene_002_nodate-cut2.edit.mp4";
        CHECK_EQ(copy_range(av, hsrc, hcut, k2, k2 + 1000, true, false, err), 30);
        const FileRead hc = read_file(av, hcut);
        bool first_key = false, seen = false;
        for (const Pk &p : hc.pk)
            if (p.video && !seen) {
                first_key = p.key;
                seen = true;
            }
        CHECK(first_key);
        CHECK(hc.extradata > 0);
    }
    /* an MP4 in copy mode from parameters without extradata (an H.264 stream with no avcC) is refused */
    {
        av::FormatContext *ic = nullptr;
        const FileRead mk = read_file(av, src, &ic);
        CHECK(mk.ok);
        av::CodecParameters *p = nullptr;
        for (unsigned i = 0; i < av.fmt_nb_streams(ic); ++i)
            if (av.at<int>(av.stream_par(av.fmt_stream(ic, i)), av.off.par_codec_type) == av::kMediaVideo) p = av.stream_par(av.fmt_stream(ic, i));
        if (p) {
            const int id = av.at<int>(p, av.off.par_codec_id);
            av.at<int>(p, av.off.par_codec_id) = av::kCodecH264; /* pretend: MJPEG's parameters carry no extradata */
            MuxExtra x;
            x.video_copy = p;
            MkvMuxer m;
            VideoFormat vf;
            vf.codec = VideoCodec::H264;
            std::string e;
            CHECK(!m.open(av, d + "/.bad.edit.mp4", vf, nullptr, &e, nullptr, nullptr, &x));
            CHECK(e.find("SPS and PPS") != std::string::npos);
            av.at<int>(p, av.off.par_codec_id) = id;
        }
        av.close_input(&ic);
    }
    rm_tree(d);
}

} // namespace

void test_edit_plan()
{
    names();
    facts();
    edit_mjpeg();
    edit_keyframes();
    edit_timelapse();
    merge();
    space_and_texts();
    meta_cache();
    mux_copy();
}
