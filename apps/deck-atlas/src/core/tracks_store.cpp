/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, GPX tracks: the store, the disk, export, import and recovery (see tracks_store.hpp).
 */
#include "tracks_store.hpp"

#include "place.hpp"
#include "places_model.hpp"
#include "settings.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <dirent.h>
#include <fcntl.h>
#include <set>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include <utility>

namespace atlas {

SaveError save_error_of(IoError e)
{
    switch (e) {
    case IoError::None: return SaveError::None;
    case IoError::DiskFull: return SaveError::DiskFull;
    case IoError::NoDevice: return SaveError::NoStick;
    case IoError::ReadOnly:
    case IoError::Other: return SaveError::CannotWrite;
    }
    return SaveError::CannotWrite;
}

/* ------------------------------------------------------------------------------------------------ the real disk */

void PosixTrackIo::fail(int e)
{
    switch (e) {
    case ENOSPC:
#ifdef EDQUOT
    case EDQUOT:
#endif
        err_ = IoError::DiskFull;
        break;
    case EROFS:
    case EACCES:
    case EPERM:
        err_ = IoError::ReadOnly;
        break;
    case ENODEV:
    case ENXIO:
    case EIO:
    case ESTALE:
    case ENOTCONN:
    case ENOENT:
        err_ = IoError::NoDevice;
        break;
    default: err_ = IoError::Other;
    }
}

bool PosixTrackIo::read(const std::string &path, std::string &out, std::size_t max_bytes)
{
    err_ = IoError::None;
    errno = 0;
    if (read_small_file(path, out, max_bytes)) return true;
    fail(errno);
    return false;
}

bool PosixTrackIo::write_atomic(const std::string &path, const std::string &data)
{
    err_ = IoError::None;
    const std::string tmp = path + ".tmp";
    const int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) {
        fail(errno);
        return false;
    }
    std::size_t done = 0;
    while (done < data.size()) {
        const ssize_t n = ::write(fd, data.data() + done, data.size() - done);
        if (n < 0) {
            if (errno == EINTR) continue;
            const int e = errno;
            ::close(fd);
            ::unlink(tmp.c_str());
            fail(e);
            return false;
        }
        done += static_cast<std::size_t>(n);
    }
    if (::fsync(fd) != 0) {
        const int e = errno;
        ::close(fd);
        ::unlink(tmp.c_str());
        fail(e);
        return false;
    }
    if (::close(fd) != 0) {
        const int e = errno;
        ::unlink(tmp.c_str());
        fail(e);
        return false;
    }
    if (::rename(tmp.c_str(), path.c_str()) != 0) {
        const int e = errno;
        ::unlink(tmp.c_str());
        fail(e);
        return false;
    }
    const std::size_t slash = path.find_last_of('/');
    const std::string dir = slash == std::string::npos ? "." : (slash == 0 ? "/" : path.substr(0, slash));
    const int dfd = ::open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (dfd >= 0) {
        (void)::fsync(dfd);
        ::close(dfd);
    }
    return true;
}

bool PosixTrackIo::exists(const std::string &path)
{
    struct stat st;
    return ::stat(path.c_str(), &st) == 0;
}

bool PosixTrackIo::make_dirs(const std::string &path)
{
    err_ = IoError::None;
    errno = 0;
    if (atlas::make_dirs(path)) return true;
    fail(errno);
    return false;
}

bool PosixTrackIo::append(const std::string &path, const std::string &data)
{
    err_ = IoError::None;
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
    if (fd < 0) {
        fail(errno);
        return false;
    }
    std::size_t done = 0;
    while (done < data.size()) {
        const ssize_t n = ::write(fd, data.data() + done, data.size() - done);
        if (n < 0) {
            if (errno == EINTR) continue;
            const int e = errno;
            ::close(fd);
            fail(e);
            return false;
        }
        done += static_cast<std::size_t>(n);
    }
    const int se = ::fsync(fd) == 0 ? 0 : errno;
    const int ce = ::close(fd) == 0 ? 0 : errno;
    if (se || ce) {
        fail(se ? se : ce);
        return false;
    }
    return true;
}

bool PosixTrackIo::remove(const std::string &path)
{
    err_ = IoError::None;
    if (::unlink(path.c_str()) == 0 || errno == ENOENT) return true;
    fail(errno);
    return false;
}

bool PosixTrackIo::rename_file(const std::string &from, const std::string &to)
{
    err_ = IoError::None;
    if (::rename(from.c_str(), to.c_str()) == 0) return true;
    fail(errno);
    return false;
}

bool PosixTrackIo::list(const std::string &dir, std::vector<std::string> &names)
{
    err_ = IoError::None;
    names.clear();
    DIR *d = ::opendir(dir.c_str());
    if (!d) {
        fail(errno);
        return false;
    }
    while (struct dirent *e = ::readdir(d)) {
        const std::string n = e->d_name;
        if (n == "." || n == "..") continue;
        struct stat st;
        if (::stat((dir + "/" + n).c_str(), &st) == 0 && S_ISREG(st.st_mode)) names.push_back(n);
    }
    ::closedir(d);
    return true;
}

bool PosixTrackIo::file_size(const std::string &path, std::uint64_t &out)
{
    err_ = IoError::None;
    struct stat st;
    if (::stat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) {
        fail(errno);
        return false;
    }
    out = static_cast<std::uint64_t>(st.st_size);
    return true;
}

bool PosixTrackIo::free_bytes(const std::string &path, std::uint64_t &out)
{
    struct statvfs v;
    if (::statvfs(path.c_str(), &v) != 0) return false;
    out = static_cast<std::uint64_t>(v.f_bavail) * static_cast<std::uint64_t>(v.f_frsize);
    return true;
}

std::string tracks_dir()
{
    if (const char *d = std::getenv("DECKATLAS_TRACKS_DIR"); d && *d) return d;
    if (const char *x = std::getenv("XDG_DATA_HOME"); x && *x) return std::string(x) + "/cyberdeckzero/tracks";
    if (const char *h = std::getenv("HOME"); h && *h) return std::string(h) + "/.local/share/cyberdeckzero/tracks";
    return std::string();
}

/* ------------------------------------------------------------------------------------------------ the list */

namespace {

bool ends_with(const std::string &s, const char *suffix)
{
    const std::string x = suffix;
    return s.size() >= x.size() && s.compare(s.size() - x.size(), x.size(), x) == 0;
}

bool newer(const TrackInfo &a, const TrackInfo &b)
{
    if (a.has_start != b.has_start) return a.has_start;
    if (a.has_start && a.start_time != b.start_time) return a.start_time > b.start_time;
    if (!a.has_start) {
        const std::string fa = fold_case(a.name), fb = fold_case(b.name);
        if (fa != fb) return fa < fb;
    }
    return a.id > b.id;
}

std::string id_stamp(std::int64_t t)
{
    const std::string iso = format_gpx_time(t); /* 2026-12-08T14:32:07Z */
    if (iso.size() < 19) return std::string();
    return iso.substr(0, 4) + iso.substr(5, 2) + iso.substr(8, 2) + "-" + iso.substr(11, 2) + iso.substr(14, 2) + iso.substr(17, 2);
}

} // namespace

TracksStore::TracksStore(std::string dir, TrackFileIo &io) : dir_(std::move(dir)), io_(&io) {}

bool TracksStore::valid_id(const std::string &id)
{
    if (id.empty() || id.size() > 120 || id[0] == '.') return false;
    for (char c : id)
        if (c == '/' || c == '\0' || c == '\\') return false;
    return true;
}

TrackInfo TracksStore::info_of(const std::string &id, const ParsedTrack &p, int extra)
{
    const TrackStats &s = p.track.stats;
    TrackInfo i;
    i.id = id;
    i.name = p.track.name;
    i.has_start = s.has_start;
    i.start_time = s.start_time;
    i.distance_m = s.distance_m;
    i.has_time = s.has_time;
    i.time_s = s.time_s;
    i.up_m = s.up_m;
    i.down_m = s.down_m;
    i.has_ele = s.has_ele;
    i.min_ele = s.min_ele;
    i.max_ele = s.max_ele;
    i.points = p.points_total;
    i.segments = s.segments;
    i.extra_tracks = extra;
    i.has_box = s.has_box;
    i.box = s.box;
    if (i.name.empty()) i.name = s.has_start ? auto_track_name(s.start_time) : std::string("Track");
    return i;
}

void TracksStore::insert_info(const TrackInfo &i)
{
    auto it = std::find_if(list_.begin(), list_.end(), [&](const TrackInfo &x) { return newer(i, x); });
    list_.insert(it, i);
}

void TracksStore::set_error()
{
    save_error_ = save_error_of(io_->last_error());
    if (save_error_ == SaveError::None) save_error_ = SaveError::CannotWrite;
}

const TrackInfo *TracksStore::find(const std::string &id) const
{
    for (const TrackInfo &i : list_)
        if (i.id == id) return &i;
    return nullptr;
}

LoadReport TracksStore::load()
{
    LoadReport r;
    list_.clear();
    if (dir_.empty()) {
        r.no_folder = true;
        return r;
    }
    std::vector<std::string> names;
    if (!io_->list(dir_, names)) {
        if (!io_->exists(dir_)) r.no_folder = true;
        else r.folder_unreadable = true;
        return r;
    }
    std::sort(names.begin(), names.end());
    TracksParseOptions opt;
    opt.keep_points = false;
    for (const std::string &n : names) {
        if (!ends_with(n, ".gpx") || n.size() <= 4) continue;
        const std::string id = n.substr(0, n.size() - 4);
        if (!valid_id(id)) continue;
        if (size() >= kTracksListCap) {
            ++r.not_listed;
            continue;
        }
        const std::string path = path_of(id);
        std::uint64_t bytes = 0;
        std::string text;
        if (!io_->file_size(path, bytes) || bytes > kGpxMaxBytes || !io_->read(path, text, kGpxMaxBytes + 1)) {
            ++r.unreadable;
            continue;
        }
        TracksGpxResult g = parse_tracks_gpx(text, opt);
        if (g.error == TracksFileError::CannotRead) {
            if (io_->rename_file(path, path + ".damaged")) r.damaged.push_back(id);
            else ++r.unreadable;
            continue;
        }
        if (g.error == TracksFileError::TooBig) {
            ++r.unreadable;
            continue;
        }
        if (g.error == TracksFileError::NoTracks || g.tracks.empty()) {
            ++r.not_tracks;
            continue;
        }
        list_.push_back(info_of(id, g.tracks[0], g.trk_total - 1));
    }
    std::stable_sort(list_.begin(), list_.end(), newer);
    r.listed = size();
    return r;
}

std::string TracksStore::new_id(bool has_start, std::int64_t start) const
{
    std::string base = "track-" + (has_start ? id_stamp(start) : std::string());
    if (base == "track-") base = "track-untimed";
    std::string cand = base;
    for (int n = 2; n < 10000; ++n) {
        if (!find(cand) && !io_->exists(path_of(cand)) && !io_->exists(rec_path_of(cand))) return cand;
        cand = base + "-" + std::to_string(n);
    }
    return cand;
}

/* ------------------------------------------------------------------------------------------------ one track */

TrackResult TracksStore::load_track(const std::string &id, Track &out) const
{
    if (!valid_id(id)) return TrackResult::Invalid;
    const std::string path = path_of(id);
    std::uint64_t bytes = 0;
    if (!io_->exists(path)) return TrackResult::NotFound;
    if (!io_->file_size(path, bytes)) return TrackResult::ReadFailed;
    if (bytes > kGpxMaxBytes) return TrackResult::TooBig;
    std::string text;
    if (!io_->read(path, text, kGpxMaxBytes + 1)) return TrackResult::ReadFailed;
    TracksGpxResult g = parse_tracks_gpx(text);
    if (!g.ok() || g.tracks.empty()) return TrackResult::ReadFailed;
    if (g.tracks[0].too_long) return TrackResult::TooLong;
    out = std::move(g.tracks[0].track);
    if (out.name.empty()) out.name = out.stats.has_start ? auto_track_name(out.stats.start_time) : std::string("Track");
    return TrackResult::Ok;
}

TrackResult TracksStore::write_new(const Track &t, const std::string &id)
{
    if (dir_.empty()) {
        save_error_ = SaveError::CannotWrite;
        return TrackResult::SaveFailed;
    }
    if (!io_->make_dirs(dir_) || !io_->write_atomic(path_of(id), write_track_gpx(t))) {
        set_error();
        return TrackResult::SaveFailed;
    }
    return TrackResult::Ok;
}

TrackResult TracksStore::save_track(Track t, const std::string &id, bool enforce_limit)
{
    if (!valid_id(id) || find(id)) return TrackResult::Invalid;
    if (t.point_count() == 0) return TrackResult::Invalid;
    if (t.point_count() > kTrackPointsMax) return TrackResult::TooLong;
    if (enforce_limit && full()) return TrackResult::Full;
    t.recompute();
    t.name = clean_track_name(t.name);
    if (t.name.empty()) t.name = t.stats.has_start ? auto_track_name(t.stats.start_time) : std::string("Track");
    const TrackResult w = write_new(t, id);
    if (w != TrackResult::Ok) return w;
    ParsedTrack p;
    p.points_total = t.point_count();
    p.track.name = t.name;
    p.track.stats = t.stats;
    insert_info(info_of(id, p, 0));
    return TrackResult::Ok;
}

TrackResult TracksStore::rename(const std::string &id, const std::string &name)
{
    const TrackInfo *info = find(id);
    if (!info) return TrackResult::NotFound;
    const std::string n = clean_track_name(name);
    if (n.empty()) return TrackResult::Invalid;
    /* the whole file is read and written again, so a file with several tracks keeps all of them */
    const std::string path = path_of(id);
    std::uint64_t bytes = 0;
    std::string text;
    if (!io_->file_size(path, bytes) || bytes > kGpxMaxBytes || !io_->read(path, text, kGpxMaxBytes + 1)) return TrackResult::ReadFailed;
    TracksGpxResult g = parse_tracks_gpx(text);
    if (!g.ok() || g.tracks.empty()) return TrackResult::ReadFailed;
    std::vector<Track> all;
    for (ParsedTrack &p : g.tracks) {
        if (p.too_long) return TrackResult::TooLong;
        all.push_back(std::move(p.track));
    }
    if (g.not_kept > 0) return TrackResult::TooBig;
    all[0].name = n;
    if (!io_->write_atomic(path, write_tracks_gpx(all))) {
        set_error();
        return TrackResult::SaveFailed;
    }
    for (TrackInfo &i : list_)
        if (i.id == id) i.name = n;
    return TrackResult::Ok;
}

bool TracksStore::backup_text(const std::string &gpx_text)
{
    backup_ok_ = !dir_.empty() && io_->make_dirs(dir_) && io_->write_atomic(backup_path(), gpx_text);
    return backup_ok_;
}

TrackResult TracksStore::remove(const std::string &id)
{
    if (!find(id)) return TrackResult::NotFound;
    const std::string path = path_of(id);
    std::string old;
    std::uint64_t bytes = 0;
    if (io_->file_size(path, bytes) && bytes <= kGpxMaxBytes && io_->read(path, old, kGpxMaxBytes + 1)) (void)backup_text(old);
    else backup_ok_ = false;
    if (!io_->remove(path)) {
        set_error();
        return TrackResult::SaveFailed;
    }
    list_.erase(std::remove_if(list_.begin(), list_.end(), [&](const TrackInfo &i) { return i.id == id; }), list_.end());
    return TrackResult::Ok;
}

/* ------------------------------------------------------------------------------------------------ export */

ExportOutcome TracksStore::export_tracks(const std::vector<std::string> &ids, const std::string &dest_dir, std::int64_t now_utc, bool all)
{
    ExportOutcome out;
    if (ids.empty()) {
        out.error = ExportError::Nothing;
        return out;
    }
    if (dest_dir.empty() || !io_->exists(dest_dir)) {
        out.error = ExportError::NoStick;
        out.save_error = SaveError::NoStick;
        return out;
    }
    const bool single = ids.size() == 1 && !all;
    std::string date = format_gpx_time(now_utc).substr(0, 10);
    if (date.size() < 10) date = "1970-01-01";
    const std::string head = tracks_gpx_head(), tail = tracks_gpx_tail();
    std::string text = head;
    int in_part = 0;
    auto flush = [&](const std::string &base) -> bool {
        if (in_part == 0) return true;
        text += tail;
        const std::string name = unique_file_name(base, [&](const std::string &n) { return io_->exists(dest_dir + "/" + n); });
        std::uint64_t free_b = 0;
        if (io_->free_bytes(dest_dir, free_b) && free_b < text.size()) {
            out.error = ExportError::NoSpace;
            out.needed = text.size();
            out.free = free_b;
            return false;
        }
        if (!io_->write_atomic(dest_dir + "/" + name, text)) {
            out.save_error = save_error_of(io_->last_error());
            if (out.save_error == SaveError::None) out.save_error = SaveError::CannotWrite;
            out.error = out.save_error == SaveError::DiskFull ? ExportError::NoSpace : out.save_error == SaveError::NoStick ? ExportError::NoStick : ExportError::CannotWrite;
            if (out.error == ExportError::NoSpace) {
                out.needed = text.size();
                io_->free_bytes(dest_dir, out.free);
            }
            return false;
        }
        out.files.push_back(name);
        out.tracks += in_part;
        in_part = 0;
        text = head;
        return true;
    };
    std::string base_name;
    int part = 1;
    for (const std::string &id : ids) {
        Track t;
        if (load_track(id, t) != TrackResult::Ok) {
            out.error = ExportError::ReadFailed;
            return out;
        }
        const std::string x = track_xml(t);
        if (base_name.empty()) base_name = single ? export_name_one(t.name) : "tracks-" + date + ".gpx";
        if (in_part > 0 && text.size() + x.size() + tail.size() > kExportPartBytes) {
            if (!flush(base_name)) return out;
            ++part;
            base_name = "tracks-" + date + "-part" + std::to_string(part) + ".gpx";
        }
        text += x;
        ++in_part;
    }
    flush(base_name);
    return out;
}

ExportOutcome TracksStore::export_all(const std::string &dest_dir, std::int64_t now_utc)
{
    std::vector<std::string> ids;
    for (const TrackInfo &i : list_) ids.push_back(i.id);
    return export_tracks(ids, dest_dir, now_utc, true);
}

/* ------------------------------------------------------------------------------------------------ import */

TracksGpxResult TracksStore::read_file(TrackFileIo &io, const std::string &path, const TracksParseOptions &opt)
{
    TracksGpxResult r;
    std::uint64_t bytes = 0;
    if (!io.file_size(path, bytes)) {
        r.error = TracksFileError::CannotRead;
        return r;
    }
    if (bytes > opt.max_bytes) {
        r.error = TracksFileError::TooBig;
        r.detail = GpxError::TooBig;
        return r;
    }
    std::string text;
    if (!io.read(path, text, opt.max_bytes + 1)) {
        r.error = TracksFileError::CannotRead;
        return r;
    }
    return parse_tracks_gpx(text, opt);
}

namespace {

struct DupKey {
    std::string name;
    bool has_start;
    std::int64_t start;
    int points;
    bool operator<(const DupKey &o) const
    {
        if (name != o.name) return name < o.name;
        if (has_start != o.has_start) return has_start < o.has_start;
        if (has_start) return start < o.start;
        return points < o.points;
    }
};

DupKey key_of(const std::string &name, bool has_start, std::int64_t start, int points)
{
    return DupKey{fold_case(name), has_start, has_start ? start : 0, has_start ? 0 : points};
}

} // namespace

TracksImportPlan TracksStore::plan_import(const TracksGpxResult &file) const
{
    TracksImportPlan plan;
    plan.total = file.trk_total;
    plan.routes_ignored = file.rte_count;
    plan.waypoints_ignored = file.wpt_count;
    std::set<DupKey> seen;
    for (const TrackInfo &i : list_) seen.insert(key_of(i.name, i.has_start, i.start_time, i.points));
    int room = kTracksMax - size();
    if (room < 0) room = 0;
    int index = 0;
    for (const ParsedTrack &p : file.tracks) {
        ++index;
        if (p.no_points()) {
            ++plan.no_points;
            continue;
        }
        if (p.too_long) {
            ++plan.too_long;
            continue;
        }
        Track t = p.track;
        t.name = clean_track_name(t.name);
        if (t.name.empty()) t.name = t.stats.has_start ? auto_track_name(t.stats.start_time) : "Track " + std::to_string(index);
        const DupKey k = key_of(t.name, t.stats.has_start, t.stats.start_time, p.points_total);
        if (seen.count(k)) {
            ++plan.already_here;
            continue;
        }
        if (static_cast<int>(plan.add.size()) >= room) {
            ++plan.over_limit;
            continue;
        }
        seen.insert(k);
        plan.add.push_back(std::move(t));
    }
    plan.over_limit += file.not_kept;
    return plan;
}

TrackResult TracksStore::apply_import(const TracksImportPlan &plan, int *written)
{
    if (written) *written = 0;
    int n = 0;
    for (const Track &t : plan.add) {
        const std::string id = new_id(t.stats.has_start, t.stats.start_time);
        const TrackResult r = save_track(t, id, true);
        if (r != TrackResult::Ok) {
            if (written) *written = n;
            return r;
        }
        ++n;
    }
    if (written) *written = n;
    return TrackResult::Ok;
}

/* ------------------------------------------------------------------------------------------------ recovery */

bool TracksStore::salvage_rec(const std::string &id, TracksGpxResult &r, bool keep_points) const
{
    const std::string path = rec_path_of(id);
    std::uint64_t bytes = 0;
    std::string text;
    if (!io_->file_size(path, bytes) || bytes > kGpxMaxBytes || !io_->read(path, text, kGpxMaxBytes + 1)) return false;
    TracksParseOptions opt;
    opt.keep_points = keep_points;
    opt.salvage = true;
    r = parse_tracks_gpx(text, opt);
    return true;
}

std::vector<RecoverInfo> TracksStore::recoverable(const std::string &skip_id)
{
    std::vector<RecoverInfo> out;
    std::vector<std::string> names;
    if (dir_.empty() || !io_->list(dir_, names)) return out;
    std::sort(names.begin(), names.end());
    for (const std::string &n : names) {
        if (!ends_with(n, ".gpx.rec")) continue;
        const std::string id = n.substr(0, n.size() - 8);
        if (!valid_id(id) || id == skip_id) continue;
        if (io_->exists(path_of(id))) { /* the save finished, the removal did not */
            (void)io_->remove(rec_path_of(id));
            continue;
        }
        TracksGpxResult g;
        if (!salvage_rec(id, g, false)) continue; /* unreadable: left alone */
        if (!g.ok() || g.tracks.empty() || g.tracks[0].points_total == 0) {
            (void)io_->remove(rec_path_of(id)); /* nothing to recover */
            continue;
        }
        const TrackInfo ti = info_of(id, g.tracks[0], 0);
        RecoverInfo r;
        r.id = id;
        r.name = ti.name;
        r.has_start = ti.has_start;
        r.start_time = ti.start_time;
        r.distance_m = ti.distance_m;
        r.has_time = ti.has_time;
        r.time_s = ti.time_s;
        r.points = ti.points;
        out.push_back(std::move(r));
    }
    std::stable_sort(out.begin(), out.end(), [](const RecoverInfo &a, const RecoverInfo &b) {
        if (a.has_start != b.has_start) return a.has_start;
        if (a.start_time != b.start_time) return a.start_time > b.start_time;
        return a.id > b.id;
    });
    return out;
}

TrackResult TracksStore::keep_recovered(const std::string &id)
{
    if (!valid_id(id)) return TrackResult::Invalid;
    if (io_->exists(path_of(id))) {
        (void)io_->remove(rec_path_of(id));
        return TrackResult::Ok;
    }
    TracksGpxResult g;
    if (!io_->exists(rec_path_of(id))) return TrackResult::NotFound;
    if (!salvage_rec(id, g, true) || !g.ok() || g.tracks.empty()) return TrackResult::ReadFailed;
    if (g.tracks[0].no_points()) return TrackResult::Invalid;
    if (g.tracks[0].too_long) return TrackResult::TooLong;
    const TrackResult r = save_track(std::move(g.tracks[0].track), id, true);
    if (r != TrackResult::Ok) return r;
    (void)io_->remove(rec_path_of(id));
    return TrackResult::Ok;
}

TrackResult TracksStore::discard_recovered(const std::string &id)
{
    if (!valid_id(id)) return TrackResult::Invalid;
    if (!io_->exists(rec_path_of(id))) return TrackResult::NotFound;
    TracksGpxResult g;
    if (salvage_rec(id, g, true) && g.ok() && !g.tracks.empty() && g.tracks[0].points_total > 0 && !g.tracks[0].too_long) {
        Track t = std::move(g.tracks[0].track);
        if (t.name.empty()) t.name = "Track";
        (void)backup_text(write_track_gpx(t));
    } else {
        backup_ok_ = false;
    }
    if (!io_->remove(rec_path_of(id))) {
        set_error();
        return TrackResult::SaveFailed;
    }
    return TrackResult::Ok;
}

} // namespace atlas
