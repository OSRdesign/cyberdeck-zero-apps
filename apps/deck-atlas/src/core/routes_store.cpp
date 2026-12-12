/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Routes: the store, export and import (see routes_store.hpp). The disk class (PosixTrackIo) and the export words are the
 * tracks store's.
 */
#include "routes_store.hpp"

#include "place.hpp"
#include "places_model.hpp"
#include "routes_text.hpp"

#include <algorithm>
#include <cstdlib>
#include <set>
#include <utility>

namespace atlas {

std::string routes_dir()
{
    if (const char *d = std::getenv("DECKATLAS_ROUTES_DIR"); d && *d) return d;
    if (const char *x = std::getenv("XDG_DATA_HOME"); x && *x) return std::string(x) + "/cyberdeckzero/routes";
    if (const char *h = std::getenv("HOME"); h && *h) return std::string(h) + "/.local/share/cyberdeckzero/routes";
    return std::string();
}

namespace {

bool ends_with(const std::string &s, const char *suffix)
{
    const std::string x = suffix;
    return s.size() >= x.size() && s.compare(s.size() - x.size(), x.size(), x) == 0;
}

bool before(const RouteInfo &a, const RouteInfo &b)
{
    const std::string fa = fold_case(a.name), fb = fold_case(b.name);
    if (fa != fb) return fa < fb;
    return a.id < b.id;
}

std::string id_stamp(std::int64_t t)
{
    const std::string iso = format_gpx_time(t); /* 2026-12-10T14:32:07Z */
    if (iso.size() < 19) return std::string();
    return iso.substr(0, 4) + iso.substr(5, 2) + iso.substr(8, 2) + "-" + iso.substr(11, 2) + iso.substr(14, 2) + iso.substr(17, 2);
}

/* the name rules for a route about to be written: cleaned names, the auto name for none */
void normalise(Route &r, std::int64_t now_utc)
{
    r.name = route_name_or_auto(r.name, now_utc);
    for (RoutePoint &p : r.pts) p.name = clean_route_name(p.name);
}

RouteResult check_result(const Route &r)
{
    const RouteCheck c = check_route(r);
    switch (c.problem) {
    case RouteProblem::None: return RouteResult::Ok;
    case RouteProblem::TooManyPoints: return RouteResult::TooLong;
    case RouteProblem::TooFewPoints:
    case RouteProblem::BadPosition:
    case RouteProblem::NoName: return RouteResult::Invalid;
    }
    return RouteResult::Invalid;
}

struct DupKey {
    std::string name;
    int points;
    std::uint64_t shape;
    bool operator<(const DupKey &o) const
    {
        if (name != o.name) return name < o.name;
        if (points != o.points) return points < o.points;
        return shape < o.shape;
    }
};

} // namespace

RoutesStore::RoutesStore(std::string dir, TrackFileIo &io) : dir_(std::move(dir)), io_(&io) {}

bool RoutesStore::valid_id(const std::string &id)
{
    if (id.empty() || id.size() > 120 || id[0] == '.') return false;
    for (char c : id)
        if (c == '/' || c == '\0' || c == '\\') return false;
    return true;
}

RouteInfo RoutesStore::info_of(const std::string &id, const ParsedRoute &p, int extra)
{
    RouteInfo i;
    i.id = id;
    i.name = p.route.name.empty() ? std::string(txt::kRouteFallbackName) : p.route.name;
    i.points = p.points_total;
    i.named = p.stats.named;
    i.length_m = p.too_long ? 0 : p.stats.length_m;
    i.has_box = p.stats.has_box && !p.too_long;
    i.box = p.stats.box;
    i.too_long = p.too_long;
    i.extra_routes = extra;
    i.shape = p.stats.shape;
    return i;
}

void RoutesStore::insert_info(const RouteInfo &i)
{
    auto it = std::find_if(list_.begin(), list_.end(), [&](const RouteInfo &x) { return before(i, x); });
    list_.insert(it, i);
}

void RoutesStore::set_error()
{
    save_error_ = save_error_of(io_->last_error());
    if (save_error_ == SaveError::None) save_error_ = SaveError::CannotWrite;
}

const RouteInfo *RoutesStore::find(const std::string &id) const
{
    for (const RouteInfo &i : list_)
        if (i.id == id) return &i;
    return nullptr;
}

RoutesLoadReport RoutesStore::load()
{
    RoutesLoadReport r;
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
    RoutesParseOptions opt;
    opt.keep_points = false;
    for (const std::string &n : names) {
        if (!ends_with(n, ".gpx") || n.size() <= 4) continue;
        const std::string id = n.substr(0, n.size() - 4);
        if (!valid_id(id)) continue;
        if (size() >= kRoutesListCap) {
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
        RoutesGpxResult g = parse_routes_gpx(text, opt);
        if (g.error == RoutesFileError::CannotRead) {
            if (io_->rename_file(path, path + ".damaged")) r.damaged.push_back(id);
            else ++r.unreadable;
            continue;
        }
        if (g.error == RoutesFileError::TooBig) {
            ++r.unreadable;
            continue;
        }
        if (g.error == RoutesFileError::NoRoutes || g.routes.empty()) {
            ++r.not_routes;
            continue;
        }
        list_.push_back(info_of(id, g.routes[0], g.rte_total - 1));
    }
    std::stable_sort(list_.begin(), list_.end(), before);
    r.listed = size();
    return r;
}

std::string RoutesStore::new_id(std::int64_t now_utc) const
{
    std::string base = "route-" + id_stamp(now_utc);
    if (base == "route-") base = "route-untimed";
    std::string cand = base;
    for (int n = 2; n < 10000; ++n) {
        if (!find(cand) && !io_->exists(path_of(cand))) return cand;
        cand = base + "-" + std::to_string(n);
    }
    return cand;
}

/* ------------------------------------------------------------------------------------------------ one route */

RouteResult RoutesStore::load_route(const std::string &id, Route &out) const
{
    if (!valid_id(id)) return RouteResult::Invalid;
    const std::string path = path_of(id);
    if (!io_->exists(path)) return RouteResult::NotFound;
    std::uint64_t bytes = 0;
    if (!io_->file_size(path, bytes)) return RouteResult::ReadFailed;
    if (bytes > kGpxMaxBytes) return RouteResult::TooBig;
    std::string text;
    if (!io_->read(path, text, kGpxMaxBytes + 1)) return RouteResult::ReadFailed;
    RoutesGpxResult g = parse_routes_gpx(text);
    if (!g.ok() || g.routes.empty()) return RouteResult::ReadFailed;
    if (g.routes[0].too_long) return RouteResult::TooLong;
    out = std::move(g.routes[0].route);
    if (out.name.empty()) out.name = txt::kRouteFallbackName;
    return RouteResult::Ok;
}

RouteResult RoutesStore::write_file(const std::string &id, const std::string &text)
{
    if (dir_.empty()) {
        save_error_ = SaveError::CannotWrite;
        return RouteResult::SaveFailed;
    }
    if (!io_->make_dirs(dir_) || !io_->write_atomic(path_of(id), text)) {
        set_error();
        return RouteResult::SaveFailed;
    }
    return RouteResult::Ok;
}

RouteResult RoutesStore::add_route(Route r, std::int64_t now_utc, std::string *id_out)
{
    normalise(r, now_utc);
    const RouteResult c = check_result(r);
    if (c != RouteResult::Ok) return c;
    if (full()) return RouteResult::Full;
    const std::string id = new_id(now_utc);
    const RouteResult w = write_file(id, write_route_gpx(r));
    if (w != RouteResult::Ok) return w;
    ParsedRoute p;
    p.points_total = r.size();
    p.route.name = r.name;
    p.stats = route_stats(r);
    insert_info(info_of(id, p, 0));
    if (id_out) *id_out = id;
    return RouteResult::Ok;
}

/* The whole file is read and written again, so a file with several routes keeps all of them; the first route gets the new points (when
 * `points` is given) and the new name. */
RouteResult RoutesStore::rewrite_first(const std::string &id, const Route *points, const std::string &name)
{
    const std::string path = path_of(id);
    std::uint64_t bytes = 0;
    std::string text;
    if (!io_->file_size(path, bytes) || bytes > kGpxMaxBytes || !io_->read(path, text, kGpxMaxBytes + 1)) return RouteResult::ReadFailed;
    RoutesGpxResult g = parse_routes_gpx(text);
    if (!g.ok() || g.routes.empty()) return RouteResult::ReadFailed;
    if (g.not_kept > 0) return RouteResult::TooBig;
    std::vector<Route> all;
    for (std::size_t k = 0; k < g.routes.size(); ++k) {
        ParsedRoute &p = g.routes[k];
        if (p.too_long && !(k == 0 && points)) return RouteResult::TooLong;   /* a cut route would be written short: refused */
        if (p.route.name.empty()) p.route.name = txt::kRouteFallbackName;
        all.push_back(std::move(p.route));
    }
    if (points) all[0].pts = points->pts;
    all[0].name = name;
    if (!io_->write_atomic(path, write_routes_gpx(all))) {
        set_error();
        return RouteResult::SaveFailed;
    }
    for (RouteInfo &i : list_)
        if (i.id == id) {
            ParsedRoute p;
            p.points_total = all[0].size();
            p.route.name = all[0].name;
            p.stats = route_stats(all[0]);
            i = info_of(id, p, static_cast<int>(all.size()) - 1);
        }
    std::stable_sort(list_.begin(), list_.end(), before);
    return RouteResult::Ok;
}

RouteResult RoutesStore::update_route(const std::string &id, Route r, std::int64_t now_utc)
{
    if (!find(id)) return RouteResult::NotFound;
    normalise(r, now_utc);
    const RouteResult c = check_result(r);
    if (c != RouteResult::Ok) return c;
    return rewrite_first(id, &r, r.name);
}

RouteResult RoutesStore::rename(const std::string &id, const std::string &name)
{
    if (!find(id)) return RouteResult::NotFound;
    const std::string n = clean_route_name(name);
    if (n.empty()) return RouteResult::Invalid;
    return rewrite_first(id, nullptr, n);
}

RouteResult RoutesStore::remove(const std::string &id)
{
    if (!find(id)) return RouteResult::NotFound;
    const std::string path = path_of(id);
    std::string old;
    std::uint64_t bytes = 0;
    if (io_->file_size(path, bytes) && bytes <= kGpxMaxBytes && io_->read(path, old, kGpxMaxBytes + 1))
        backup_ok_ = !dir_.empty() && io_->make_dirs(dir_) && io_->write_atomic(backup_path(), old);
    else backup_ok_ = false;
    if (!io_->remove(path)) {
        set_error();
        return RouteResult::SaveFailed;
    }
    list_.erase(std::remove_if(list_.begin(), list_.end(), [&](const RouteInfo &i) { return i.id == id; }), list_.end());
    return RouteResult::Ok;
}

/* ------------------------------------------------------------------------------------------------ export */

RouteExportOutcome RoutesStore::export_routes(const std::vector<std::string> &ids, const std::string &dest_dir, std::int64_t now_utc, bool all)
{
    RouteExportOutcome out;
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
    const std::string head = routes_gpx_head(), tail = routes_gpx_tail();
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
        out.routes += in_part;
        in_part = 0;
        text = head;
        return true;
    };
    std::string base_name;
    int part = 1;
    for (const std::string &id : ids) {
        Route r;
        if (load_route(id, r) != RouteResult::Ok) {
            out.error = ExportError::ReadFailed;
            return out;
        }
        const std::string x = route_xml(r);
        if (base_name.empty()) base_name = single ? export_name_one(r.name) : "routes-" + date + ".gpx";
        if (in_part > 0 && text.size() + x.size() + tail.size() > kExportPartBytes) {
            if (!flush(base_name)) return out;
            ++part;
            base_name = "routes-" + date + "-part" + std::to_string(part) + ".gpx";
        }
        text += x;
        ++in_part;
    }
    flush(base_name);
    return out;
}

RouteExportOutcome RoutesStore::export_all(const std::string &dest_dir, std::int64_t now_utc)
{
    std::vector<std::string> ids;
    for (const RouteInfo &i : list_) ids.push_back(i.id);
    return export_routes(ids, dest_dir, now_utc, true);
}

/* ------------------------------------------------------------------------------------------------ import */

RoutesGpxResult RoutesStore::read_file(TrackFileIo &io, const std::string &path, const RoutesParseOptions &opt)
{
    RoutesGpxResult r;
    std::uint64_t bytes = 0;
    if (!io.file_size(path, bytes)) {
        r.error = RoutesFileError::CannotRead;
        return r;
    }
    if (bytes > opt.max_bytes) {
        r.error = RoutesFileError::TooBig;
        r.detail = GpxError::TooBig;
        return r;
    }
    std::string text;
    if (!io.read(path, text, opt.max_bytes + 1)) {
        r.error = RoutesFileError::CannotRead;
        return r;
    }
    return parse_routes_gpx(text, opt);
}

RoutesImportPlan RoutesStore::plan_import(const RoutesGpxResult &file, std::int64_t now_utc) const
{
    RoutesImportPlan plan;
    plan.total = file.rte_total;
    plan.tracks_ignored = file.trk_count;
    plan.waypoints_ignored = file.wpt_count;
    std::set<DupKey> seen;
    for (const RouteInfo &i : list_) seen.insert(DupKey{fold_case(i.name), i.points, i.shape});
    int room = kRoutesMax - size();
    if (room < 0) room = 0;
    for (const ParsedRoute &p : file.routes) {
        if (p.too_long) {
            ++plan.too_long;
            continue;
        }
        if (p.too_few()) {
            ++plan.no_points;
            continue;
        }
        Route r = p.route;
        normalise(r, now_utc);
        const DupKey k{fold_case(r.name), p.points_total, p.stats.shape};
        if (seen.count(k)) {
            ++plan.already_here;
            continue;
        }
        if (static_cast<int>(plan.add.size()) >= room) {
            ++plan.over_limit;
            continue;
        }
        seen.insert(k);
        plan.bad_points += p.bad_points;
        plan.add.push_back(std::move(r));
    }
    plan.over_limit += file.not_kept;
    return plan;
}

RouteResult RoutesStore::apply_import(const RoutesImportPlan &plan, std::int64_t now_utc, int *written)
{
    if (written) *written = 0;
    int n = 0;
    for (const Route &r : plan.add) {
        const RouteResult res = add_route(r, now_utc);
        if (res != RouteResult::Ok) {
            if (written) *written = n;
            return res;
        }
        ++n;
    }
    if (written) *written = n;
    return RouteResult::Ok;
}

} // namespace atlas
