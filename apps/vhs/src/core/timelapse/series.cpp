/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.6.0: a time-lapse's pictures and its movie (see series.hpp).
 */
#include "series.hpp"

#include "record/av_libs.hpp"
#include "record/disk_guard.hpp"
#include "record/journal.hpp"
#include "record/mkv_writer.hpp"
#include "scenes/atomic_file.hpp"
#include "scenes/fileops.hpp"
#include "timelapse.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace vhs {

std::vector<std::string> tl_list_pictures(FileOps &ops, const std::string &dir)
{
    std::vector<std::string> names, out;
    if (ops.list_dir(dir, names) != 0) return out;
    for (const std::string &n : names)
        if (tl_is_picture_name(n)) out.push_back(n);
    std::sort(out.begin(), out.end(), [](const std::string &a, const std::string &b) {
        const long na = std::atol(a.c_str() + 6), nb = std::atol(b.c_str() + 6);
        return na != nb ? na < nb : a < b;
    });
    return out;
}

int tl_write_picture(FileOps &ops, const std::string &dir, int n, const std::uint8_t *data, std::size_t size)
{
    const int r = make_dirs(ops, dir);
    if (r != 0) return r;
    return atomic_write_file(ops, dir + "/" + tl_picture_name(n), std::string(reinterpret_cast<const char *>(data), size));
}

long long tl_count_video_packets(const AvLibs &av, const std::string &path)
{
    av::FormatContext *ic = nullptr;
    if (av.open_input(&ic, path.c_str(), nullptr, nullptr) < 0) return -1;
    if (av.find_stream_info(ic, nullptr) < 0) {
        av.close_input(&ic);
        return -1;
    }
    const unsigned n = av.fmt_nb_streams(ic);
    std::vector<int> video(n, 0);
    for (unsigned i = 0; i < n; ++i)
        video[i] = av.at<int>(av.stream_par(av.fmt_stream(ic, i)), av.off.par_codec_type) == av::kMediaVideo;
    long long count = 0;
    av::Packet *pkt = av.packet_alloc();
    for (;;) {
        const int r = av.read_frame(ic, pkt);
        if (r < 0) {
            if (r != av::kErrEof) count = -1; /* a read error: the file is not whole */
            break;
        }
        const int si = av.at<int>(pkt, av.off.pkt_stream_index);
        if (si >= 0 && static_cast<unsigned>(si) < n && video[static_cast<std::size_t>(si)]) ++count;
        av.packet_unref(pkt);
    }
    av.packet_free(&pkt);
    av.close_input(&ic);
    return count;
}

std::vector<std::string> tl_open_series(FileOps &ops, const std::string &folder)
{
    std::vector<std::string> out, names;
    if (ops.list_dir(folder + "/.journal", names) != 0) return out;
    for (const std::string &n : names) {
        if (n.size() < 6 || n.compare(n.size() - 5, 5, ".json") != 0) continue;
        Journal j;
        if (journal_read(ops, folder + "/.journal/" + n, j) && j.timelapse() && j.state == "open") out.push_back(n.substr(0, n.size() - 5));
    }
    std::sort(out.begin(), out.end());
    return out;
}

TlBuild tl_finish(FileOps &ops, const AvLibs &av, const std::string &folder, const std::string &stem, std::uint64_t split_bytes)
{
    TlBuild b;
    b.stem = stem;
    Journal j;
    if (!journal_read(ops, journal_path(folder, stem), j)) {
        j = Journal();
        j.kind = "timelapse";
        j.series = stem;
    }
    const std::string series = j.series.empty() ? stem : j.series;
    const std::string dir = folder + "/" + series;
    const std::vector<std::string> pics = tl_list_pictures(ops, dir);
    b.frames = static_cast<int>(pics.size());
    if (pics.empty()) { /* nothing was taken: nothing to make, nothing left behind */
        b.empty = true;
        ops.rmdir(dir);
        ops.unlink(journal_path(folder, stem));
        ops.fsync_dir(folder);
        std::fprintf(stderr, "[vhs] time-lapse: %s has no picture: nothing made\n", stem.c_str());
        return b;
    }
    auto fail = [&](const std::string &why, const std::vector<std::string> &tmps) {
        for (const std::string &t : tmps) ops.unlink(t);
        b.ok = false;
        b.error = why;
        b.pictures_kept = true;
        j.state = "damaged";
        j.kind = "timelapse";
        j.series = series;
        journal_write(ops, folder, stem, j);
        std::fprintf(stderr, "[vhs] time-lapse: %s: the movie was not made (%s): the %d pictures stay in %s\n", stem.c_str(), why.c_str(),
                     b.frames, dir.c_str());
        return b;
    };
    std::string first;
    int w = 0, h = 0;
    if (read_small_file(ops, dir + "/" + pics.front(), first, 64u << 20) != 0 ||
        !tl_jpeg_size(reinterpret_cast<const std::uint8_t *>(first.data()), first.size(), w, h))
        return fail("the first picture is not a JPEG", {});
    VideoFormat vf;
    vf.codec = VideoCodec::Mjpeg;
    vf.w = w;
    vf.h = h;
    vf.fps = kTlMovieFps;
    MkvMuxer mux;
    std::vector<std::string> tmps, names;
    std::vector<long long> per_part;
    std::uint64_t part_bytes = 0;
    int k = 0, part_first = 0, skipped = 0;
    std::string err;
    auto open_part = [&]() -> bool {
        const int part = static_cast<int>(names.size()) + 1;
        const std::string pstem = stem + (part >= 2 ? "_p" + std::to_string(part) : std::string());
        names.push_back(pstem + ".mkv");
        tmps.push_back(folder + "/." + pstem + ".build.mkv");
        ops.unlink(tmps.back()); /* a build a kill interrupted */
        part_bytes = 0;
        part_first = k;
        return mux.open(av, tmps.back(), vf, nullptr, &err);
    };
    auto close_part = [&]() -> bool {
        per_part.push_back(k - part_first);
        const bool ok = mux.close(&err) >= 0;
        int fd = ops.open(tmps.back(), 0 /* O_RDONLY */, 0);
        if (fd >= 0) {
            ops.fsync(fd);
            ops.close(fd);
        }
        return ok;
    };
    for (const std::string &p : pics) {
        std::string data;
        if (read_small_file(ops, dir + "/" + p, data, 64u << 20) != 0 || data.size() < 4) {
            ++skipped; /* a picture that cannot be read is left out (logged) */
            std::fprintf(stderr, "[vhs] time-lapse: %s/%s cannot be read: left out\n", series.c_str(), p.c_str());
            continue;
        }
        if (!mux.is_open() && !open_part()) return fail("the movie cannot be written: " + err, tmps);
        if (split_due(part_bytes, data.size(), split_bytes)) { /* D32: the recorder's split rule */
            if (!close_part()) return fail("the movie cannot be finished: " + err, tmps);
            if (!open_part()) return fail("the movie cannot be written: " + err, tmps);
        }
        const std::int64_t i = k - part_first;
        const std::int64_t pts = rescale(i, 1000, kTlMovieFps);
        const std::int64_t dur = std::max<std::int64_t>(1, rescale(i + 1, 1000, kTlMovieFps) - pts);
        if (mux.write_video(reinterpret_cast<const std::uint8_t *>(data.data()), data.size(), pts, dur, true) < 0)
            return fail("a frame could not be written", tmps);
        part_bytes += data.size();
        ++k;
    }
    if (k == 0) return fail("no picture could be read", tmps);
    if (mux.is_open() && !close_part()) return fail("the movie cannot be finished: " + err, tmps);
    /* the check: every part read back, its video packets as many as the pictures written into it */
    for (std::size_t i = 0; i < tmps.size(); ++i) {
        const long long got = tl_count_video_packets(av, tmps[i]);
        if (got != per_part[i])
            return fail("the movie reads back " + std::to_string(got) + " of " + std::to_string(per_part[i]) + " frames", tmps);
    }
    for (std::size_t i = 0; i < tmps.size(); ++i) {
        if (ops.rename(tmps[i], folder + "/" + names[i]) != 0) {
            for (std::size_t m = 0; m < i; ++m) ops.unlink(folder + "/" + names[m]);
            return fail("the movie cannot be renamed", tmps);
        }
        StatInfo st;
        if (ops.stat(folder + "/" + names[i], st) == 0) b.bytes += st.size;
    }
    ops.fsync_dir(folder);
    b.ok = true;
    b.files = names;
    b.frames = k;
    b.duration_ms = rescale(k, 1000, kTlMovieFps);
    j.state = "closed";
    j.kind = "timelapse";
    j.series = series;
    j.file = names.front();
    j.parts = names;
    j.frames = k;
    journal_write(ops, folder, stem, j); /* closed before a picture goes: a kill in between leaves a movie and some pictures */
    b.pictures_kept = j.keep || skipped > 0;
    if (!b.pictures_kept) {
        for (const std::string &p : pics) ops.unlink(dir + "/" + p);
        ops.rmdir(dir);
        ops.fsync_dir(folder);
    }
    std::fprintf(stderr, "[vhs] time-lapse: %s: %d frames, %zu part(s), %llu bytes, %lld ms at %d fps, checked; pictures %s\n", stem.c_str(),
                 k, names.size(), static_cast<unsigned long long>(b.bytes), static_cast<long long>(b.duration_ms), kTlMovieFps,
                 b.pictures_kept ? "kept" : "deleted");
    return b;
}

} // namespace vhs
