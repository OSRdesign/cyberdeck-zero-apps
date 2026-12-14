/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: file names and the shared counter (see naming.hpp).
 */
#include "naming.hpp"

#include "atomic_file.hpp"
#include "fileops.hpp"
#include "settings/settings.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <sys/stat.h>

namespace vhs {
namespace {

bool all_digits(const std::string &s)
{
    if (s.empty()) return false;
    for (char c : s)
        if (!std::isdigit(static_cast<unsigned char>(c))) return false;
    return true;
}

std::string lower(std::string s)
{
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool when_ok(const std::string &w)
{
    if (w == "nodate") return true;
    if (w.size() != 15 || w[8] != '-') return false;
    return all_digits(w.substr(0, 8)) && all_digits(w.substr(9));
}

bool tag_word(const std::string &w)
{
    return w == "h264" || w == "h265" || w == "av1";
}

/* "cut1" .. "cut999" (0.8.0: a piece cut out of a scene) */
int cut_word(const std::string &w)
{
    if (w.size() < 4 || w.size() > 6 || w.compare(0, 3, "cut") != 0 || !all_digits(w.substr(3)) || w[3] == '0') return 0;
    return std::atoi(w.c_str() + 3);
}

/* The tag's two halves: the converted copy's ("h264", "h264-2") and the cut's number (0 when none). False outside the grammar
 *   tag = codec [ "-" N ] [ "-cut" M ]  |  "cut" M        N 1..3 digits, M 1..999 */
bool split_tag(const std::string &t, std::string &codec, int &cut)
{
    codec.clear();
    cut = 0;
    if (t.empty()) return false;
    std::vector<std::string> w;
    std::size_t from = 0;
    for (;;) {
        const std::size_t dash = t.find('-', from);
        w.push_back(t.substr(from, dash == std::string::npos ? std::string::npos : dash - from));
        if (dash == std::string::npos) break;
        from = dash + 1;
    }
    if (w.size() > 3) return false;
    if (const int c = cut_word(w.back())) {
        cut = c;
        w.pop_back();
        if (w.empty()) return true; /* "cut1" */
    }
    if (!tag_word(w[0])) return false;
    if (w.size() == 2 && !(all_digits(w[1]) && w[1].size() <= 3)) return false;
    if (w.size() > 2) return false;
    codec = w.size() == 2 ? w[0] + "-" + w[1] : w[0];
    return true;
}

/* "h264", "h264-2", "cut3", "h264-cut1", "h264-2-cut1" */
bool tag_ok(const std::string &t)
{
    std::string codec;
    int cut = 0;
    return split_tag(t, codec, cut);
}

std::string join_tag(const std::string &codec, int cut)
{
    if (cut <= 0) return codec;
    return (codec.empty() ? std::string() : codec + "-") + "cut" + std::to_string(cut);
}

/* a name outside the grammar: its stem and extension */
void stem_ext(const std::string &name, std::string &stem, std::string &ext)
{
    const std::size_t dot = name.find_last_of('.');
    if (dot == std::string::npos || dot == 0) {
        stem = name;
        ext.clear();
    } else {
        stem = name.substr(0, dot);
        ext = name.substr(dot + 1);
    }
}

} // namespace

std::string tag_codec(const std::string &tag)
{
    std::string codec;
    int cut = 0;
    return split_tag(tag, codec, cut) ? codec : std::string();
}

int tag_cut(const std::string &tag)
{
    std::string codec;
    int cut = 0;
    return split_tag(tag, codec, cut) ? cut : 0;
}

bool valid_scene_tag(const std::string &tag)
{
    return tag_ok(tag);
}

SceneKind SceneName::kind() const
{
    return (ext == "jpg" || ext == "jpeg") ? SceneKind::Photo : SceneKind::Movie;
}

bool parse_scene_name(const std::string &file, SceneName &out)
{
    const std::size_t dot = file.find_last_of('.');
    if (dot == std::string::npos || dot == 0) return false;
    SceneName n;
    n.ext = lower(file.substr(dot + 1));
    const bool movie = n.ext == "mkv" || n.ext == "mp4" || n.ext == "mov";
    const bool photo = n.ext == "jpg" || n.ext == "jpeg";
    if (!movie && !photo) return false;
    std::string stem = file.substr(0, dot);
    /* [_pN] */
    std::size_t us = stem.find_last_of('_');
    if (movie && us != std::string::npos && stem.size() > us + 2 && stem[us + 1] == 'p' && all_digits(stem.substr(us + 2))) {
        n.part = std::atoi(stem.c_str() + us + 2);
        if (n.part < 2) return false;
        stem = stem.substr(0, us);
    }
    /* _<when> */
    us = stem.find_last_of('_');
    if (us == std::string::npos) return false;
    n.when = stem.substr(us + 1);
    if (movie && !when_ok(n.when)) { /* 0.5.0: <when>-<tag> (a converted copy) */
        const std::size_t at = n.when.compare(0, 6, "nodate") == 0 ? 6 : 15;
        if (n.when.size() > at + 1 && n.when[at] == '-' && tag_ok(n.when.substr(at + 1)) && when_ok(n.when.substr(0, at))) {
            n.tag = n.when.substr(at + 1);
            n.when = n.when.substr(0, at);
        } else {
            return false;
        }
    }
    if (!when_ok(n.when)) return false;
    stem = stem.substr(0, us);
    /* _<NNN> */
    us = stem.find_last_of('_');
    if (us == std::string::npos) return false;
    const std::string num = stem.substr(us + 1);
    if (num.size() < 3 || num.size() > 9 || !all_digits(num)) return false;
    n.number = std::atoi(num.c_str());
    n.prefix = stem.substr(0, us);
    if (!valid_prefix(n.prefix)) return false;
    if (photo && n.prefix != kPhotoPrefix) return false;
    out = n;
    return true;
}

std::string format_scene_name(const SceneName &n)
{
    char num[16];
    std::snprintf(num, sizeof num, "%03d", n.number);
    std::string s = n.prefix + "_" + num + "_" + n.when;
    if (!n.tag.empty()) s += "-" + n.tag;
    if (n.part >= 2) s += "_p" + std::to_string(n.part);
    return s + "." + n.ext;
}

std::string converted_name(const std::string &src_name, const std::string &tag, const std::function<bool(const std::string &)> &taken)
{
    SceneName n;
    const bool parsed = parse_scene_name(src_name, n);
    const int cut = parsed ? tag_cut(n.tag) : 0; /* 0.8.0: a converted cut keeps its cut number ("-h264-cut1") */
    for (int i = 1; i < 1000; ++i) {
        const std::string t = i == 1 ? tag : tag + "-" + std::to_string(i);
        std::string out;
        if (parsed) {
            SceneName c = n;
            c.tag = join_tag(t, cut);
            c.ext = "mp4";
            out = format_scene_name(c);
        } else {
            const std::size_t dot = src_name.find_last_of('.');
            out = (dot == std::string::npos || dot == 0 ? src_name : src_name.substr(0, dot)) + "-" + t + ".mp4";
        }
        if (!taken || !taken(out)) return out;
    }
    return src_name + "-" + tag + ".mp4";
}

std::vector<std::string> cut_names(const std::string &src_name, int count, const std::function<bool(const std::string &)> &taken)
{
    std::vector<std::string> out;
    if (count <= 0) return out;
    SceneName n;
    const bool parsed = parse_scene_name(src_name, n);
    std::string codec, stem, ext;
    if (parsed) {
        codec = tag_codec(n.tag);
        n.part = 1; /* a cut of a part drops _pN */
        if (n.ext == "mov") n.ext = "mp4"; /* VHS writes MKV or MP4 */
    } else {
        stem_ext(src_name, stem, ext);
        if (lower(ext) == "mov") ext = "mp4";
    }
    for (int i = 1; i < 1000 && static_cast<int>(out.size()) < count; ++i) {
        std::string name;
        if (parsed) {
            SceneName c = n;
            c.tag = join_tag(codec, i);
            name = format_scene_name(c);
        } else {
            name = stem + "-cut" + std::to_string(i) + (ext.empty() ? std::string() : "." + ext);
        }
        if (taken && taken(name)) continue;
        out.push_back(name);
    }
    return out;
}

std::string merge_scene_name(const std::string &first_name, int number, const std::string &when, const std::string &movie_prefix)
{
    SceneName n;
    SceneName out;
    std::string stem, ext;
    if (parse_scene_name(first_name, n)) {
        out.prefix = n.prefix;
        out.ext = n.ext;
    } else {
        stem_ext(first_name, stem, ext);
        out.prefix = movie_prefix.empty() ? std::string("scene") : movie_prefix;
        out.ext = lower(ext);
        if (out.ext != "mkv" && out.ext != "mp4") out.ext = "mkv";
    }
    if (out.ext == "mov") out.ext = "mp4"; /* VHS writes MKV or MP4 */
    out.number = number;
    out.when = when.empty() ? std::string("nodate") : when;
    return format_scene_name(out);
}

std::string part_name(const std::string &result_name)
{
    const std::size_t dot = result_name.find_last_of('.');
    return "." + (dot == std::string::npos || dot == 0 ? result_name : result_name.substr(0, dot)) + ".part.mp4";
}

bool is_part_name(const std::string &name)
{
    return name.size() > 10 && name[0] == '.' && name.compare(name.size() - 9, 9, ".part.mp4") == 0;
}

std::string when_text(std::int64_t wall_s, bool synchronized, bool utc)
{
    if (!synchronized) return "nodate";
    const std::time_t t = static_cast<std::time_t>(wall_s);
    struct tm tmv;
    if (!(utc ? gmtime_r(&t, &tmv) : localtime_r(&t, &tmv))) return "nodate";
    char buf[32];
    if (std::strftime(buf, sizeof buf, "%Y%m%d-%H%M%S", &tmv) != 15) return "nodate";
    return buf;
}

bool clock_synchronized(const std::string &marker)
{
    struct stat st;
    return stat(marker.c_str(), &st) == 0;
}

int highest_number(const std::vector<std::string> &names)
{
    int best = 0;
    for (const std::string &raw : names) {
        std::string name = raw;
        if (name.size() > 5 && name.compare(name.size() - 5, 5, ".json") == 0) name = name.substr(0, name.size() - 5) + ".mkv";
        SceneName n;
        if (parse_scene_name(name, n)) best = std::max(best, n.number);
    }
    return best;
}

int next_scene_number(FileOps &ops, const std::string &folder, int &number)
{
    std::string text;
    int counter = 0;
    if (read_small_file(ops, folder + "/.counter", text, 64) == 0) counter = std::max(0, std::atoi(text.c_str()));
    std::vector<std::string> names, journal;
    ops.list_dir(folder, names);
    ops.list_dir(folder + "/.journal", journal);
    names.insert(names.end(), journal.begin(), journal.end());
    const int next = std::max(counter, highest_number(names)) + 1;
    const int r = atomic_write_file(ops, folder + "/.counter", std::to_string(next) + "\n");
    if (r != 0) return r;
    number = next;
    return 0;
}

} // namespace vhs
