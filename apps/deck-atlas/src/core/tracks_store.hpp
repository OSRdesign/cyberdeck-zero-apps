/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, GPX tracks: the store. One GPX file per track in the Tracks folder (default ~/.local/share/cyberdeckzero/tracks, next to
 * Places): the files are the canonical store, there is no index; the list is made by reading every file once (numbers only, the
 * points are not kept) and is kept in step by the store's own changes. Rules:
 *
 *  - a file name is the track's id: "track-20261208-143207.gpx" (UTC start time; "-2", "-3" when taken); the display name lives in
 *    the file's <name> (a rename rewrites the file, atomically), so any script can be a name and the file name is plain ASCII;
 *  - every write is a temporary file, fsync, rename (FileIo::write_atomic); a failed write leaves the memory and the disk as they were;
 *  - a file that cannot be read as GPX is renamed to <file>.gpx.damaged and left out of the list; a file that is too big or cannot be
 *    opened is left alone (reported); a valid GPX without a track (a copy of places.gpx) is left alone and not listed; a file with
 *    several <trk> is listed as its first track (extra_tracks says how many more it holds; nothing of it is rewritten except by a rename);
 *  - delete copies the file as it was to last-deleted.gpx.bak first (one backup, replaced at the next delete; best effort: a full disk
 *    must not stop the user freeing space);
 *  - at most kTracksMax (200) tracks; 100,000 points each (the reader flags a longer one);
 *  - the autosave file of a recording is <id>.gpx.rec (see tracks_recorder.hpp): recoverable() lists the ones a power loss left behind,
 *    keep_recovered() makes them real tracks, discard_recovered() removes them (after the one backup).
 *
 * The disk goes through TrackFileIo (a fake in the tests). LVGL-free; not thread safe (load on a worker into a store of its own, hand
 * it over on the LVGL thread, as Places does).
 */
#pragma once

#include "places_store.hpp"
#include "tracks_gpx.hpp"
#include "tracks_model.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace atlas {

/* why a disk call failed, as far as the system said */
enum class IoError { None, Other, DiskFull, ReadOnly, NoDevice };
/* the canvas' words: "Cannot save", "disk full", "no stick" */
enum class SaveError { None, CannotWrite, DiskFull, NoStick };
SaveError save_error_of(IoError e);

/* FileIo plus what tracks need: appending (the autosave file), removing, renaming, listing, sizes. */
class TrackFileIo : public FileIo {
public:
    virtual bool append(const std::string &path, const std::string &data) = 0;      /* creates the file when missing */
    virtual bool remove(const std::string &path) = 0;
    virtual bool rename_file(const std::string &from, const std::string &to) = 0;   /* replaces the target */
    virtual bool list(const std::string &dir, std::vector<std::string> &names) = 0; /* plain file names, no "." / ".." */
    virtual bool file_size(const std::string &path, std::uint64_t &out) = 0;
    virtual bool free_bytes(const std::string &path, std::uint64_t &out) { (void)path; (void)out; return false; } /* false: unknown */
    virtual IoError last_error() const = 0;                                         /* of the last failed call */
};

class PosixTrackIo : public TrackFileIo {
public:
    bool read(const std::string &path, std::string &out, std::size_t max_bytes) override;
    bool write_atomic(const std::string &path, const std::string &data) override;
    bool exists(const std::string &path) override;
    bool make_dirs(const std::string &path) override;
    bool append(const std::string &path, const std::string &data) override;
    bool remove(const std::string &path) override;
    bool rename_file(const std::string &from, const std::string &to) override;
    bool list(const std::string &dir, std::vector<std::string> &names) override;
    bool file_size(const std::string &path, std::uint64_t &out) override;
    bool free_bytes(const std::string &path, std::uint64_t &out) override;
    IoError last_error() const override { return err_; }

private:
    void fail(int e);
    IoError err_ = IoError::None;
};

/* $DECKATLAS_TRACKS_DIR (tests), else $XDG_DATA_HOME/cyberdeckzero/tracks, else ~/.local/share/cyberdeckzero/tracks; "" without a home. */
std::string tracks_dir();

enum class TrackResult { Ok, Full, Invalid, NotFound, SaveFailed, ReadFailed, TooBig, TooLong };

/* One row of the list (numbers from the file, points not kept). */
struct TrackInfo {
    std::string id;                  /* the file name without ".gpx" */
    std::string name;
    bool has_start = false;
    std::int64_t start_time = 0;     /* UTC */
    double distance_m = 0;
    bool has_time = false;
    std::int64_t time_s = 0;         /* recorded time */
    double up_m = 0, down_m = 0;
    bool has_ele = false;
    double min_ele = 0, max_ele = 0;
    int points = 0;
    int segments = 0;
    int extra_tracks = 0;            /* more <trk> in the same file (not listed) */
    bool has_box = false;
    Box box;
};

struct LoadReport {
    int listed = 0;
    std::vector<std::string> damaged;  /* ids renamed to .gpx.damaged: "<id>.gpx was damaged. A copy is kept as <id>.gpx.damaged" */
    int unreadable = 0;                /* could not be opened or too big: left alone, not listed */
    int not_tracks = 0;                /* valid GPX files without a track: left alone, not listed */
    int not_listed = 0;                /* beyond the 1000 files a list holds */
    bool no_folder = false;            /* the folder does not exist yet (an empty store) */
    bool folder_unreadable = false;
};

/* What an import would do (nothing is written until apply_import). The canvas' counts: New, Already here, No points, Too long. */
struct TracksImportPlan {
    std::vector<Track> add;            /* the new tracks, named, in file order, within the room left */
    int total = 0;                     /* <trk> in the file */
    int already_here = 0;              /* same name and same start time (without a time: same name and point count) as a stored track or an earlier one of the file */
    int no_points = 0;
    int too_long = 0;                  /* over kTrackPointsMax points */
    int over_limit = 0;                /* new ones that would pass kTracksMax (or were beyond the reader's keep) */
    int routes_ignored = 0;
    int waypoints_ignored = 0;
    int skipped() const { return already_here + no_points + too_long + over_limit; }
};

/* A recording an interrupted run left behind. */
struct RecoverInfo {
    std::string id;
    std::string name;
    bool has_start = false;
    std::int64_t start_time = 0;
    double distance_m = 0;
    bool has_time = false;
    std::int64_t time_s = 0;
    int points = 0;
};

enum class ExportError { None, Nothing, NoStick, NoSpace, CannotWrite, ReadFailed };
struct ExportOutcome {
    ExportError error = ExportError::None;
    SaveError save_error = SaveError::None;
    int tracks = 0;                    /* tracks written */
    std::vector<std::string> files;    /* the file names written (several only when all tracks do not fit one 16 MB file) */
    std::uint64_t needed = 0, free = 0; /* NoSpace: the file's bytes and the free bytes */
    bool ok() const { return error == ExportError::None; }
};

constexpr std::size_t kExportPartBytes = 15u * 1024u * 1024u;  /* an export-all file stays under the 16 MB the reader accepts */
constexpr int kTracksListCap = 1000;

class TracksStore {
public:
    TracksStore(std::string dir, TrackFileIo &io);

    LoadReport load();
    const std::vector<TrackInfo> &list() const { return list_; }   /* newest first */
    int size() const { return static_cast<int>(list_.size()); }
    bool full() const { return size() >= kTracksMax; }
    const TrackInfo *find(const std::string &id) const;
    const std::string &dir() const { return dir_; }
    TrackFileIo &io() { return *io_; }
    SaveError last_save_error() const { return save_error_; }      /* of the last failed write of this store */

    std::string path_of(const std::string &id) const { return dir_ + "/" + id + ".gpx"; }
    std::string rec_path_of(const std::string &id) const { return dir_ + "/" + id + ".gpx.rec"; }
    std::string backup_path() const { return dir_ + "/last-deleted.gpx.bak"; }
    static bool valid_id(const std::string &id);

    /* A new id for a track that starts at `start` (has_start false: no time), free on disk and in the list (also as a .rec). */
    std::string new_id(bool has_start, std::int64_t start) const;

    /* The whole track (points kept) of a stored track. ReadFailed: unreadable, damaged since the load; TooBig. */
    TrackResult load_track(const std::string &id, Track &out) const;
    /* Writes a new track file under `id` (atomic) and adds it to the list. enforce_limit: Full at 200 (a finished recording passes false:
     * it was allowed to start, its points must not be lost). Invalid: no points or a bad name. The name is cleaned (empty: auto name). */
    TrackResult save_track(Track t, const std::string &id, bool enforce_limit = true);
    TrackResult rename(const std::string &id, const std::string &name);   /* an empty name is Invalid */
    TrackResult remove(const std::string &id);                            /* with the one backup */
    bool last_backup_ok() const { return backup_ok_; }
    /* The one backup of a track that never became a file (a discarded recording): best effort, returns whether it was written. */
    bool backup_text(const std::string &gpx_text);

    /* ---- export: one track or the given ones (the list's order) as GPX files in `dest_dir` (the caller's Where choice) ---- */
    ExportOutcome export_tracks(const std::vector<std::string> &ids, const std::string &dest_dir, std::int64_t now_utc, bool all = false);
    ExportOutcome export_all(const std::string &dest_dir, std::int64_t now_utc);

    /* ---- import ---- */
    /* Reads a GPX file (never modifies it). CannotRead, TooBig and NoTracks come back in the result. */
    static TracksGpxResult read_file(TrackFileIo &io, const std::string &path, const TracksParseOptions &opt = TracksParseOptions());
    TracksImportPlan plan_import(const TracksGpxResult &file) const;
    /* Writes the plan's tracks, one file each; `written` (optional) counts them. SaveFailed stops at the first failure, the files already
     * written stay. */
    TrackResult apply_import(const TracksImportPlan &plan, int *written = nullptr);

    /* ---- recovery of recordings a power loss cut (call before the first recording of a run) ---- */
    /* Salvages every <id>.gpx.rec; one that holds no point, or whose track file exists already, is removed silently. Newest first.
     * skip_id: the recording of this run. */
    std::vector<RecoverInfo> recoverable(const std::string &skip_id = std::string());
    TrackResult keep_recovered(const std::string &id);      /* Full: 200 tracks; the autosave file stays */
    TrackResult discard_recovered(const std::string &id);   /* the one backup, then removed */

private:
    TrackResult write_new(const Track &t, const std::string &id);
    void insert_info(const TrackInfo &i);
    static TrackInfo info_of(const std::string &id, const ParsedTrack &p, int extra);
    bool salvage_rec(const std::string &id, TracksGpxResult &r, bool keep_points) const;
    void set_error();

    std::string dir_;
    TrackFileIo *io_;
    std::vector<TrackInfo> list_;
    bool backup_ok_ = true;
    SaveError save_error_ = SaveError::None;
};

} // namespace atlas
