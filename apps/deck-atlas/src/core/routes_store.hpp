/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Routes (0.7.0, P5a phase A): the store. One GPX file per route in the Routes folder (default
 * ~/.local/share/cyberdeckzero/routes, next to Places and Tracks), the rules of the tracks store (tracks_store.hpp) applied to routes:
 *
 *  - the files are the canonical store, there is no index; the list is made by reading every file once (numbers only, points not kept)
 *    and is kept in step by the store's own changes; it is sorted by name (case folded), then id;
 *  - a file name is the route's id: "route-20261210-143207.gpx" (the UTC time it was made; "-2", "-3" when taken), unique on disk and
 *    in the list; the display name lives in the file's <name> (a rename rewrites the file), so any script can be a name;
 *  - every write is a temporary file, fsync, rename (FileIo::write_atomic); a failed write leaves the memory and the disk as they were;
 *  - a file that cannot be read as GPX is renamed to <file>.gpx.damaged and reported, never fatal; a file that is too big or cannot be
 *    opened is left alone (reported); a valid GPX without a route is left alone and not listed; a file with several <rte> is listed as
 *    its first route (extra_routes says how many more; a rename or an edit rewrites the file with all of them);
 *  - delete copies the file as it was to last-deleted.gpx.bak first (one backup, replaced at the next delete; best effort);
 *  - at most kRoutesMax (100) routes of kRoutePointsMin..kRoutePointsMax points (routes_model.hpp).
 *
 * The disk goes through TrackFileIo (tracks_store.hpp; FakeTrackIo in the tests). LVGL-free, nothing of Bluetooth; not thread safe (load on
 * a worker into a store of its own, hand it over on the LVGL thread, as Places and Tracks do).
 */
#pragma once

#include "routes_gpx.hpp"
#include "routes_model.hpp"
#include "tracks_store.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace atlas {

/* $DECKATLAS_ROUTES_DIR (tests), else $XDG_DATA_HOME/cyberdeckzero/routes, else ~/.local/share/cyberdeckzero/routes; "" without a home. */
std::string routes_dir();

enum class RouteResult { Ok, Full, Invalid, NotFound, SaveFailed, ReadFailed, TooBig, TooLong };

/* One row of the list (numbers from the file, points not kept). */
struct RouteInfo {
    std::string id;                  /* the file name without ".gpx" */
    std::string name;
    int points = 0;
    int named = 0;
    double length_m = 0;
    bool has_box = false;
    Box box;
    bool too_long = false;           /* over kRoutePointsMax points: listed, cannot be opened */
    int extra_routes = 0;            /* more <rte> in the same file (not listed) */
    std::uint64_t shape = 0;         /* RouteStats::shape */
};

struct RoutesLoadReport {
    int listed = 0;
    std::vector<std::string> damaged;  /* ids renamed to .gpx.damaged */
    int unreadable = 0;                /* could not be opened or too big: left alone, not listed */
    int not_routes = 0;                /* valid GPX files without a route: left alone, not listed */
    int not_listed = 0;                /* beyond the kRoutesListCap files a list holds */
    bool no_folder = false;
    bool folder_unreadable = false;
};

/* What an import would do (nothing is written until apply_import). The counts: New (add), Already here, No points, Too long, Over the
 * limit; tracks and waypoints of the file are only counted. */
struct RoutesImportPlan {
    std::vector<Route> add;            /* the new routes, named, in file order, within the room left */
    int total = 0;                     /* <rte> in the file */
    int already_here = 0;              /* same name (case folded) and the same positions as a stored route or an earlier one of the file */
    int no_points = 0;                 /* fewer than kRoutePointsMin usable points */
    int too_long = 0;                  /* over kRoutePointsMax points */
    int over_limit = 0;                /* new ones that would pass kRoutesMax (or were beyond the reader's keep) */
    int bad_points = 0;                /* points without a usable position, skipped inside the routes that are added */
    int tracks_ignored = 0;
    int waypoints_ignored = 0;
    int skipped() const { return already_here + no_points + too_long + over_limit; }
};

struct RouteExportOutcome {            /* ExportOutcome's words for routes (tracks_store.hpp) */
    ExportError error = ExportError::None;
    SaveError save_error = SaveError::None;
    int routes = 0;
    std::vector<std::string> files;
    std::uint64_t needed = 0, free = 0;
    bool ok() const { return error == ExportError::None; }
};

constexpr int kRoutesListCap = 1000;

class RoutesStore {
public:
    RoutesStore(std::string dir, TrackFileIo &io);

    RoutesLoadReport load();
    const std::vector<RouteInfo> &list() const { return list_; }
    int size() const { return static_cast<int>(list_.size()); }
    bool full() const { return size() >= kRoutesMax; }
    const RouteInfo *find(const std::string &id) const;
    const std::string &dir() const { return dir_; }
    TrackFileIo &io() { return *io_; }
    SaveError last_save_error() const { return save_error_; }

    std::string path_of(const std::string &id) const { return dir_ + "/" + id + ".gpx"; }
    std::string backup_path() const { return dir_ + "/last-deleted.gpx.bak"; }
    static bool valid_id(const std::string &id);

    /* A new id for a route made at `now_utc`, free on disk and in the list. */
    std::string new_id(std::int64_t now_utc) const;

    /* The whole route (points kept). ReadFailed: unreadable or damaged since the load; TooBig; TooLong. */
    RouteResult load_route(const std::string &id, Route &out) const;
    /* A new route: checked (check_route after the name rules; an empty name becomes the auto name of now_utc), written under a new id,
     * listed. Full at kRoutesMax; Invalid: fewer than 2 points or a bad position; TooLong: over kRoutePointsMax. id_out: the new id. */
    RouteResult add_route(Route r, std::int64_t now_utc, std::string *id_out = nullptr);
    /* The edited points and name of a stored route, written over its file (the other <rte> of the file stay). */
    RouteResult update_route(const std::string &id, Route r, std::int64_t now_utc);
    RouteResult rename(const std::string &id, const std::string &name);   /* an empty name is Invalid */
    RouteResult remove(const std::string &id);                            /* with the one backup */
    bool last_backup_ok() const { return backup_ok_; }

    /* ---- export: one route or the given ones (the list's order) as GPX files in `dest_dir` ---- */
    RouteExportOutcome export_routes(const std::vector<std::string> &ids, const std::string &dest_dir, std::int64_t now_utc, bool all = false);
    RouteExportOutcome export_all(const std::string &dest_dir, std::int64_t now_utc);

    /* ---- import ---- */
    static RoutesGpxResult read_file(TrackFileIo &io, const std::string &path, const RoutesParseOptions &opt = RoutesParseOptions());
    RoutesImportPlan plan_import(const RoutesGpxResult &file, std::int64_t now_utc) const;
    /* Writes the plan's routes, one file each; SaveFailed or Full stops at the first failure, the files already written stay. */
    RouteResult apply_import(const RoutesImportPlan &plan, std::int64_t now_utc, int *written = nullptr);

private:
    RouteResult write_file(const std::string &id, const std::string &text);
    RouteResult rewrite_first(const std::string &id, const Route *points, const std::string &name);
    void insert_info(const RouteInfo &i);
    static RouteInfo info_of(const std::string &id, const ParsedRoute &p, int extra);
    void set_error();

    std::string dir_;
    TrackFileIo *io_;
    std::vector<RouteInfo> list_;
    bool backup_ok_ = true;
    SaveError save_error_ = SaveError::None;
};

} // namespace atlas
