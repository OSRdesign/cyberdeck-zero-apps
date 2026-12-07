/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Places: the store, the import's plan, sorting and search (see places_store.hpp).
 */
#include "places_store.hpp"

#include "places_geo.hpp"
#include "settings.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <sys/stat.h>
#include <unordered_map>
#include <utility>

namespace atlas {

/* ------------------------------------------------------------------------------------------------ files */

bool PosixFileIo::read(const std::string &path, std::string &out, std::size_t max_bytes) { return read_small_file(path, out, max_bytes); }
bool PosixFileIo::write_atomic(const std::string &path, const std::string &data) { return write_file_atomic(path, data); }
bool PosixFileIo::exists(const std::string &path)
{
    struct stat st;
    return ::stat(path.c_str(), &st) == 0;
}
bool PosixFileIo::make_dirs(const std::string &path) { return atlas::make_dirs(path); }

std::string places_dir()
{
    if (const char *d = std::getenv("DECKATLAS_PLACES_DIR"); d && *d) return d;
    if (const char *x = std::getenv("XDG_DATA_HOME"); x && *x) return std::string(x) + "/cyberdeckzero/places";
    if (const char *h = std::getenv("HOME"); h && *h) return std::string(h) + "/.local/share/cyberdeckzero/places";
    return std::string();
}

/* ------------------------------------------------------------------------------------------------ the store */

PlacesStore::PlacesStore(std::string dir, FileIo &io) : dir_(std::move(dir)), io_(&io) {}

std::string PlacesStore::gpx_path() const { return dir_ + "/places.gpx"; }
std::string PlacesStore::backup_path() const { return dir_ + "/places.gpx.bak"; }

LoadState PlacesStore::load(std::atomic<int> *progress)
{
    places_.clear();
    last_id_ = 0;
    if (progress) progress->store(0, std::memory_order_relaxed);
    if (dir_.empty()) return load_state_ = LoadState::Missing;
    if (!io_->exists(gpx_path())) return load_state_ = LoadState::Missing;
    std::string text;
    if (!io_->read(gpx_path(), text, kGpxMaxBytes + 1)) return load_state_ = LoadState::Unreadable; /* the file is left alone */
    GpxResult r = parse_gpx(text, progress);
    if (r.error == GpxError::TooBig) return load_state_ = LoadState::TooBig;
    if (!r.ok()) {
        /* damaged: kept as it is, next to the new file, and the store starts empty */
        (void)io_->write_atomic(dir_ + "/places.gpx.damaged", text);
        return load_state_ = LoadState::Damaged;
    }
    for (Place &p : r.places) {
        if (static_cast<int>(places_.size()) >= kPlacesMax) break;
        if (p.name.empty()) p.name = default_name(next_default_number(places_));
        p.id = take_id();
        places_.push_back(std::move(p));
    }
    return load_state_ = LoadState::Ok;
}

const Place *PlacesStore::find(std::uint32_t id) const
{
    const int i = index_of(id);
    return i < 0 ? nullptr : &places_[static_cast<std::size_t>(i)];
}

int PlacesStore::index_of(std::uint32_t id) const
{
    if (id == 0) return -1;
    for (std::size_t i = 0; i < places_.size(); ++i)
        if (places_[i].id == id) return static_cast<int>(i);
    return -1;
}

std::string PlacesStore::next_default_name() const { return default_name(next_default_number(places_)); }

bool PlacesStore::save(const std::vector<Place> &next)
{
    if (dir_.empty() || load_state_ == LoadState::Unreadable || load_state_ == LoadState::TooBig) return false; /* a file we could not read is never replaced */
    if (!io_->make_dirs(dir_)) return false;
    const std::string text = write_gpx(next);
    std::string old;
    if (io_->exists(gpx_path()) && io_->read(gpx_path(), old, kGpxMaxBytes + 1)) (void)io_->write_atomic(backup_path(), old); /* best effort */
    if (!io_->write_atomic(gpx_path(), text)) return false;
    if (load_state_ == LoadState::Missing) load_state_ = LoadState::Ok;
    return true;
}

StoreResult PlacesStore::add(Place p, std::uint32_t *id_out)
{
    if (full()) return StoreResult::Full;
    if (!valid_lat(p.lat) || !valid_lon(p.lon)) return StoreResult::Invalid;
    p.name = clean_name(p.name);
    if (p.name.empty()) p.name = next_default_name();
    p.note = clean_note(p.note);
    p.sym = clean_sym(p.sym);
    if (p.has_ele && !std::isfinite(p.ele)) p.has_ele = false;
    std::vector<Place> next = places_;
    p.id = last_id_ + 1;
    next.push_back(p);
    if (!save(next)) return StoreResult::SaveFailed;
    ++last_id_;
    places_ = std::move(next);
    if (id_out) *id_out = p.id;
    return StoreResult::Ok;
}

StoreResult PlacesStore::rename(std::uint32_t id, const std::string &name)
{
    const int i = index_of(id);
    if (i < 0) return StoreResult::NotFound;
    const std::string n = clean_name(name);
    if (n.empty()) return StoreResult::Invalid;
    std::vector<Place> next = places_;
    next[static_cast<std::size_t>(i)].name = n;
    if (!save(next)) return StoreResult::SaveFailed;
    places_ = std::move(next);
    return StoreResult::Ok;
}

StoreResult PlacesStore::set_position(std::uint32_t id, double lat, double lon, bool has_ele, double ele)
{
    const int i = index_of(id);
    if (i < 0) return StoreResult::NotFound;
    if (!valid_lat(lat) || !valid_lon(lon)) return StoreResult::Invalid;
    std::vector<Place> next = places_;
    next[static_cast<std::size_t>(i)].lat = lat;
    next[static_cast<std::size_t>(i)].lon = lon;
    next[static_cast<std::size_t>(i)].has_ele = has_ele && std::isfinite(ele);
    next[static_cast<std::size_t>(i)].ele = has_ele && std::isfinite(ele) ? ele : 0;
    if (!save(next)) return StoreResult::SaveFailed;
    places_ = std::move(next);
    return StoreResult::Ok;
}

StoreResult PlacesStore::remove(std::uint32_t id)
{
    const int i = index_of(id);
    if (i < 0) return StoreResult::NotFound;
    std::vector<Place> next = places_;
    next.erase(next.begin() + i);
    if (!save(next)) return StoreResult::SaveFailed;
    places_ = std::move(next);
    return StoreResult::Ok;
}

/* ------------------------------------------------------------------------------------------------ import */

namespace {

struct Spot {
    double lat, lon;
};

/* the places seen so far, by folded name; a nameless one (it will be "Place n") is compared with the places that have a default name */
struct SeenIndex {
    std::unordered_map<std::string, std::vector<Spot>> by_name;
    std::vector<Spot> defaults;

    void add(const std::string &name, double lat, double lon)
    {
        by_name[fold_case(name)].push_back({lat, lon});
        if (default_name_number(name) > 0) defaults.push_back({lat, lon});
    }
    static bool near(const std::vector<Spot> &v, double lat, double lon)
    {
        for (const Spot &s : v)
            if (distance_m(s.lat, s.lon, lat, lon) <= kSamePlaceM) return true;
        return false;
    }
    bool has(const std::string &name, double lat, double lon) const
    {
        if (name.empty()) return near(defaults, lat, lon);
        const auto it = by_name.find(fold_case(name));
        return it != by_name.end() && near(it->second, lat, lon);
    }
};

} // namespace

ImportPlan PlacesStore::plan_import(const GpxResult &file) const
{
    ImportPlan plan;
    plan.total = file.wpt_total;
    plan.no_position = file.no_position;
    SeenIndex seen;
    for (const Place &p : places_) seen.add(p.name, p.lat, p.lon);
    int room = kPlacesMax - size();
    if (room < 0) room = 0;
    int next_n = next_default_number(places_);
    for (const Place &in : file.places) {
        if (seen.has(in.name, in.lat, in.lon)) {
            ++plan.already_here;
            continue;
        }
        if (static_cast<int>(plan.add.size()) >= room) {
            ++plan.over_limit;
            continue;
        }
        Place p = in;
        p.id = 0;
        if (p.name.empty()) p.name = default_name(next_n);
        const int n = default_name_number(p.name);
        if (n >= next_n) next_n = n + 1;
        seen.add(p.name, p.lat, p.lon);
        plan.add.push_back(std::move(p));
    }
    plan.over_limit += file.not_kept;
    return plan;
}

StoreResult PlacesStore::apply_import(const ImportPlan &plan)
{
    if (plan.add.empty()) return StoreResult::Ok;
    std::vector<Place> next = places_;
    std::uint32_t id = last_id_;
    for (const Place &in : plan.add) {
        if (static_cast<int>(next.size()) >= kPlacesMax) break;
        Place p = in;
        p.id = ++id;
        next.push_back(std::move(p));
    }
    if (!save(next)) return StoreResult::SaveFailed;
    last_id_ = id;
    places_ = std::move(next);
    return StoreResult::Ok;
}

/* ------------------------------------------------------------------------------------------------ order and search */

std::vector<int> sort_order(const std::vector<Place> &places, SortMode mode, bool has_pos, double lat, double lon)
{
    std::vector<int> idx(places.size());
    for (std::size_t i = 0; i < idx.size(); ++i) idx[i] = static_cast<int>(i);
    auto name_less = [&](int a, int b) {
        const std::string fa = fold_case(places[static_cast<std::size_t>(a)].name), fb = fold_case(places[static_cast<std::size_t>(b)].name);
        if (fa != fb) return fa < fb;
        return places[static_cast<std::size_t>(a)].name < places[static_cast<std::size_t>(b)].name;
    };
    if (mode == SortMode::Nearest && !has_pos) mode = SortMode::Newest;
    if (mode == SortMode::Name) {
        std::stable_sort(idx.begin(), idx.end(), [&](int a, int b) { return name_less(a, b); });
    } else if (mode == SortMode::Newest) {
        std::stable_sort(idx.begin(), idx.end(), [&](int a, int b) {
            const Place &pa = places[static_cast<std::size_t>(a)], &pb = places[static_cast<std::size_t>(b)];
            if (pa.has_time != pb.has_time) return pa.has_time;
            if (pa.has_time && pa.time != pb.time) return pa.time > pb.time;
            return a > b; /* the later added first */
        });
    } else {
        std::vector<double> d(places.size());
        for (std::size_t i = 0; i < places.size(); ++i) d[i] = distance_m(lat, lon, places[i].lat, places[i].lon);
        std::stable_sort(idx.begin(), idx.end(), [&](int a, int b) {
            if (d[static_cast<std::size_t>(a)] != d[static_cast<std::size_t>(b)]) return d[static_cast<std::size_t>(a)] < d[static_cast<std::size_t>(b)];
            return name_less(a, b);
        });
    }
    return idx;
}

std::vector<int> filter_places(const std::vector<Place> &places, const std::vector<int> &order, const std::string &query)
{
    if (query.empty()) return order;
    const std::string q = fold_case(query);
    std::vector<int> out;
    for (int i : order) {
        const Place &p = places[static_cast<std::size_t>(i)];
        if (fold_case(p.name).find(q) != std::string::npos || fold_case(p.note).find(q) != std::string::npos) out.push_back(i);
    }
    return out;
}

} // namespace atlas
