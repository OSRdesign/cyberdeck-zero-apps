/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.6.0 (P3b): a time-lapse's pictures and its movie, on files (the scenes worker; LVGL-free, unit-tested).
 *
 * A run names itself as a scene does (<prefix>_<NNN>_<when>, the shared counter) and keeps its pictures in the visible folder
 * <folder>/<stem>/ (frame_00001.jpg ..., the camera's JPEG with the Annex K tables added, nothing decoded), with the journal
 * <folder>/.journal/<stem>.json {"kind": "timelapse", "state": "open", "series": "<stem>"} from its first picture. Every
 * picture is written to a temporary name, synced and renamed: a kill or a power cut leaves whole pictures.
 *
 * The end (stopped by hand, a duration or a count, the camera unplugged, the disk nearly full, VHS hidden or closed) makes
 * <stem>.mkv: the pictures copied as MJPEG packets at 30 fps (pts = frame * 1000 / 30 ms), split into _p2, _p3 ... at the
 * Settings > Split size (D32: the recorder's rule). The movie is written to a hidden temporary name, read back (every part's
 * video packets counted: their sum must be the pictures' count), then renamed; only then are the pictures deleted (unless
 * Keep the single pictures is On) and the journal closed with its frames. A movie that does not check out is removed and the
 * pictures stay (the journal says "damaged"). At VHS's start every open time-lapse journal is finished the same way (the
 * recordings' repair pattern: automatic, a toast says so).
 */
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace vhs {

class FileOps;
struct AvLibs;

struct TlBuild {
    bool ok = false;               /* a movie was made and checked */
    std::string stem;
    int frames = 0;                /* the pictures found */
    std::vector<std::string> files;/* the movie's parts (names) */
    std::uint64_t bytes = 0;       /* the movie's size on disk */
    std::int64_t duration_ms = 0;
    bool pictures_kept = false;    /* Keep On, or the check failed */
    bool empty = false;            /* no picture: nothing made, the journal and the empty folder removed */
    std::string error;
};

/* The pictures of a series folder, in their numbers' order. */
std::vector<std::string> tl_list_pictures(FileOps &ops, const std::string &dir);
/* One picture written whole (temporary name, fsync, rename). 0 or -errno. */
int tl_write_picture(FileOps &ops, const std::string &dir, int n, const std::uint8_t *data, std::size_t size);
/* The video packets of a file (read back with libavformat); -1 when it cannot be read. */
long long tl_count_video_packets(const AvLibs &av, const std::string &path);
/* The movie made, checked and the pictures cleaned up (see above); the journal <stem> is read for Keep and written closed. */
TlBuild tl_finish(FileOps &ops, const AvLibs &av, const std::string &folder, const std::string &stem, std::uint64_t split_bytes);
/* The open time-lapse journals of a folder (what VHS left at a kill or a power cut). */
std::vector<std::string> tl_open_series(FileOps &ops, const std::string &folder);

} // namespace vhs
