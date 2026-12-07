/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Places: the store. The places are one GPX file, <dir>/places.gpx (default dir ~/.local/share/cyberdeckzero/places),
 * the canonical copy; every change writes it whole, atomically (a temporary file, fsync, rename), after copying the file as it
 * was to places.gpx.bak (one backup: the file before the last change). A change that cannot be saved leaves the memory and the
 * file as they were. A file that cannot be read as GPX is kept as places.gpx.damaged and the store starts empty (the next save
 * does not destroy it).
 *
 * Also here, because they are rules of the data and not of a page: the limits (2000 places), adding with the cleaned text and
 * the default name, the duplicate rule of an import (the same name, trimmed and ignoring case, within 5 m of a stored place:
 * "Already here"), sorting (Nearest, Name, Newest) and the search (name or note). The disk goes through FileIo (a fake in the
 * tests). LVGL-free; not thread safe: load on a worker into a store of its own, then hand it over (move) on the LVGL thread.
 */
#pragma once

#include "place.hpp"
#include "places_gpx.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace atlas {

class FileIo {
public:
    virtual ~FileIo() = default;
    /* false when missing, unreadable or over max_bytes */
    virtual bool read(const std::string &path, std::string &out, std::size_t max_bytes) = 0;
    virtual bool write_atomic(const std::string &path, const std::string &data) = 0;
    virtual bool exists(const std::string &path) = 0;
    virtual bool make_dirs(const std::string &path) = 0;
};

class PosixFileIo : public FileIo {
public:
    bool read(const std::string &path, std::string &out, std::size_t max_bytes) override;
    bool write_atomic(const std::string &path, const std::string &data) override;
    bool exists(const std::string &path) override;
    bool make_dirs(const std::string &path) override;
};

/* $DECKATLAS_PLACES_DIR (tests), else $XDG_DATA_HOME/cyberdeckzero/places, else ~/.local/share/cyberdeckzero/places; "" without a home. */
std::string places_dir();

enum class StoreResult { Ok, Full, Invalid, NotFound, SaveFailed };

enum class LoadState { Ok, Missing, Damaged, TooBig, Unreadable };

/* What an import would do (nothing is written until apply_import). */
struct ImportPlan {
    std::vector<Place> add;       /* new places, named, in file order, within the room left */
    int already_here = 0;         /* same name and position (within 5 m) as a stored place, or as an earlier one of the file */
    int no_position = 0;          /* the file's waypoints without a usable position */
    int over_limit = 0;           /* new ones that would pass kPlacesMax */
    int total = 0;                /* the file's waypoints */
    int skipped() const { return already_here + no_position + over_limit; }
};

enum class SortMode { Nearest, Name, Newest };

class PlacesStore {
public:
    PlacesStore(std::string dir, FileIo &io);

    /* Reads places.gpx (progress: the number of waypoints read so far). A missing file is an empty store (Missing). */
    LoadState load(std::atomic<int> *progress = nullptr);
    LoadState load_state() const { return load_state_; }

    const std::string &dir() const { return dir_; }
    std::string gpx_path() const;
    std::string backup_path() const;
    const std::vector<Place> &places() const { return places_; }
    int size() const { return static_cast<int>(places_.size()); }
    bool full() const { return size() >= kPlacesMax; }
    const Place *find(std::uint32_t id) const;
    int index_of(std::uint32_t id) const;   /* -1 when not stored */
    /* the next free "Place n" */
    std::string next_default_name() const;

    /* Adds one place: the text is cleaned (an empty name gets the default one), the position must be valid. id_out: the new id. */
    StoreResult add(Place p, std::uint32_t *id_out = nullptr);
    StoreResult rename(std::uint32_t id, const std::string &name);   /* an empty name is Invalid */
    /* a moved place: its elevation is the one given (none by default: a typed move or the map centre has no elevation), never the old one */
    StoreResult set_position(std::uint32_t id, double lat, double lon, bool has_ele = false, double ele = 0);
    StoreResult remove(std::uint32_t id);

    /* The import's plan against what is stored now (pure), and its application: all the new places in one save. */
    ImportPlan plan_import(const GpxResult &file) const;
    StoreResult apply_import(const ImportPlan &plan);

    /* The file text of the places (for an export of all, or of one). */
    std::string gpx_text() const { return write_gpx(places_); }

private:
    bool save(const std::vector<Place> &next);   /* backup, then the atomic write; false when it could not be written */
    std::uint32_t take_id() { return ++last_id_; }

    std::string dir_;
    FileIo *io_;
    std::vector<Place> places_;
    std::uint32_t last_id_ = 0;
    LoadState load_state_ = LoadState::Missing;
};

/* The order of the places to show: indexes into `places`. has_pos / lat / lon: where the user is (Nearest). Nearest: the
 * distance, the name for a tie; Name: ignoring ASCII case, other scripts by code point; Newest: the created time, a place
 * without one last, a tie the later added first. */
std::vector<int> sort_order(const std::vector<Place> &places, SortMode mode, bool has_pos, double lat, double lon);
/* The indexes (in the order given) of the places whose name or note contains `query`, ignoring ASCII case; an empty query keeps all. */
std::vector<int> filter_places(const std::vector<Place> &places, const std::vector<int> &order, const std::string &query);

} // namespace atlas
