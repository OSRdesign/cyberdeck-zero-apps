/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: file names and the shared counter (brief section 8; Cassette's naming adapted). LVGL-free.
 *
 *   <prefix>_<NNN>_<when>[-<tag>][_p<N>].<ext>
 *   prefix  movies: Settings > Name prefix (default "scene", Cassette's prefix rule); photos: always "photo"
 *   NNN     decimal, zero-padded to at least 3 digits; ONE counter for movies and photos (scene_014 after photo_013)
 *   when    local YYYYMMDD-HHMMSS, or "nodate" while the clock is not synchronised (the boards have no RTC)
 *   -tag    0.5.0 (P3a): a converted copy: "-h264", "-h265" or "-av1", and "-2", "-3" ... when that name is taken;
 *           0.8.0: a piece cut out by Edit: "-cut1", "-cut2" ..., after the codec tag when there is one ("-h264-cut1")
 *   _pN     auto-split part 2, 3 ... (part 1 has no suffix); movies only
 *   ext     mkv, mp4, mov (movies); jpg, jpeg (photos)
 * Parsed from the right, so a prefix may hold '_', '-' and inner spaces. A name outside the grammar is a foreign file:
 * listed, never renamed.
 *
 * The counter: <folder>/.counter holds the last number handed out (decimal), replaced atomically. A new number is
 * max(counter, the highest number in the folder's names and in .journal/ (recordings in progress)) + 1, so numbers never
 * repeat after deletes or a lost counter.
 */
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace vhs {

class FileOps;

constexpr const char *kPhotoPrefix = "photo";
constexpr const char *kTimesyncMarker = "/run/systemd/timesync/synchronized";

enum class SceneKind { Movie, Photo };

struct SceneName {
    std::string prefix;
    int number = 0;
    std::string when;  /* "20261114-185200" or "nodate" */
    std::string tag;   /* 0.5.0: a converted copy: "h264", "h265", "av1", with "-2" ... when taken ("" = a scene as recorded) */
    int part = 1;      /* 1: no suffix */
    std::string ext;   /* lower case, no dot */
    SceneKind kind() const;
};

/* false: a foreign name (outside the grammar). */
bool parse_scene_name(const std::string &file, SceneName &out);
std::string format_scene_name(const SceneName &n);
/* "YYYYMMDD-HHMMSS" of a wall-clock second in local time (utc: UTC), or "nodate" when the clock is not synchronised. */
std::string when_text(std::int64_t wall_s, bool synchronized, bool utc = false);
/* systemd-timesyncd's marker exists (Cassette's TimesyncClockState): the clock was synchronised since boot. */
bool clock_synchronized(const std::string &marker = kTimesyncMarker);

/* The tag a codec's converted copy carries ("h264", "h265", "av1"); a tag word is one of these, optionally followed by -N.
 * 0.8.0: a piece cut out of a scene (Edit) adds "cut<M>" (M 1..999), alone or after the codec tag:
 *   tag = codec [ "-" N ] [ "-cut" M ]  |  "cut" M        ("h264", "h264-2", "cut3", "h264-cut1", "h264-2-cut1")
 * Every name of 0.7.0 parses as before. */
bool valid_scene_tag(const std::string &tag);
/* The converted copy's half of a tag ("h264-2" of "h264-2-cut1"; "" for "cut3" or a bad tag) and the cut's number (0 when none). */
std::string tag_codec(const std::string &tag);
int tag_cut(const std::string &tag);
/* 0.8.0 (Edit): the names of `count` pieces cut out of `src_name`: the source's name without its _pN, with "-cut<M>" after the
 * codec tag, M the next free numbers for that stem ("scene_014_20261114-185200-cut1.mkv", "...-h264-cut2.mp4"); a cut of a
 * cut takes the next free numbers of the same stem. A name outside the grammar gets "-cut<M>" before its extension. A .mov
 * source gives .mp4 names. `taken` says a name exists. */
std::vector<std::string> cut_names(const std::string &src_name, int count, const std::function<bool(const std::string &)> &taken);
/* 0.8.0 (Merge): a new scene number with the first scene's prefix and extension and the merge's time `when`
 * ("scene_022_20261213-153000.mkv"); no tag, no part. A first scene outside the grammar gives movie_prefix (Settings' prefix). */
std::string merge_scene_name(const std::string &first_name, int number, const std::string &when, const std::string &movie_prefix);
/* The name of the converted copy of `src`: the same name with the codec's tag and ".mp4" ("scene_007_20261114-190000-h264.mp4"),
 * the tag numbered ("-h264-2", "-h264-3") when `taken` says the name exists; a name outside VHS's grammar gets "-<tag>" before its
 * extension the same way. */
std::string converted_name(const std::string &src_name, const std::string &tag, const std::function<bool(const std::string &)> &taken);
/* The hidden file a conversion writes ("." + the result's stem + ".part.mp4"), and whether a name is one. */
std::string part_name(const std::string &result_name);
bool is_part_name(const std::string &name);

/* The highest number of the names that parse (0 when none). Journal names (<stem>.json) count by their stem. */
int highest_number(const std::vector<std::string> &names);

/* The next number for a new scene or photo (the header comment); the counter file is written before it returns.
 * -errno when the counter cannot be written (the number is then not handed out). */
int next_scene_number(FileOps &ops, const std::string &folder, int &number);

} // namespace vhs
