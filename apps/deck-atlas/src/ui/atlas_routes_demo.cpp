/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Routes: the scenes' made-up routes (see atlas_routes_demo.hpp). Harness only.
 */
#include "atlas_routes_demo.hpp"

#ifdef CDK_APP_DIR

#include "places_demo.hpp"

#include <cmath>
#include <cstdlib>
#include <sstream>

namespace atlasui {

namespace {

constexpr std::int64_t kDay = 86400;
constexpr std::int64_t kDec02 = 1796169600;   /* 2026-12-02 00:00 UTC */

atlas::RoutePoint at(double lat, double lon, double bearing, double metres, const std::string &name = std::string())
{
    atlas::RoutePoint p;
    atlas::offset_point(lat, lon, bearing, metres, p.lat, p.lon);
    p.name = name;
    return p;
}

} // namespace

atlas::Route demo_route(const std::string &which, double lat, double lon)
{
    atlas::Route r;
    if (which == "harbour") {
        /* Harbour loop: 12 points on a ring of 738 m round a centre south-west of the point, about 4.2 km */
        r.name = "Harbour loop";
        double clat = 0, clon = 0;
        atlas::offset_point(lat, lon, 225, 520, clat, clon);
        const char *names[12] = {"Start pier", "Mark 3", "Water point", "Lookout post", "", "", "", "", "", "", "", ""};
        for (int k = 0; k < 12; ++k) r.pts.push_back(at(clat, clon, 20.0 + 30.0 * k, 738, names[k]));
    } else if (which == "dune") {
        /* Dune walk to the lighthouse: 9 points east in a zigzag, about 16.2 km */
        r.name = "Dune walk to the lighthouse";
        for (int k = 0; k < 9; ++k) r.pts.push_back(at(lat, lon, 80.0 + ((k % 2) ? 6.0 : -6.0), 300.0 + 1470.0 * k, k == 0 ? "Dune car park" : k == 8 ? "Lighthouse" : ""));
    } else if (which == "old") {
        /* Old town: 6 points north-west in a zigzag, about 3.2 km */
        r.name = "Old town";
        for (int k = 0; k < 6; ++k) r.pts.push_back(at(lat, lon, 315.0 + ((k % 2) ? 12.0 : -12.0), 250.0 + 380.0 * k, k == 0 ? "Market square" : ""));
    } else if (which == "cjk") {
        r.name = "海辺の散歩道と灯台";
        r.pts.push_back(at(lat, lon, 160, 400, "灯台"));
        r.pts.push_back(at(lat, lon, 170, 900, "展望台"));
        r.pts.push_back(at(lat, lon, 185, 1400));
    } else if (which == "longname") {
        /* a long Latin name (44 characters; the BLE GPS keeps its first 24: "Lighthouse and dune path"): 9 points south-east in a zigzag, about 5.4 km */
        r.name = "Lighthouse and dune path via the old harbour";
        for (int k = 0; k < 9; ++k) r.pts.push_back(at(lat, lon, 135.0 + ((k % 2) ? 8.0 : -8.0), 300.0 + 400.0 * k, k == 0 ? "Old harbour" : ""));
    }
    return r;
}

bool DemoRoutes::token(const char *t) const
{
    std::stringstream ss(scenario);
    std::string x;
    while (std::getline(ss, x, '+'))
        if (x == t) return true;
    return false;
}

std::shared_ptr<DemoRoutes> demo_routes_start(const std::string &dir, atlas::TrackFileIo &io, double lat, double lon)
{
    auto d = std::make_shared<DemoRoutes>();
    const char *sc = std::getenv("DECKATLAS_ROUTES");
    d->scenario = sc && *sc ? sc : "";   /* unset: no route (the older scenes) */
    io.make_dirs(dir);
    std::vector<std::string> old;
    if (io.list(dir, old))
        for (const std::string &n : old) (void)io.remove(dir + "/" + n);
    if (d->token("none")) return d;
    atlas::RoutesStore store(dir, io);
    store.load();
    auto add = [&](const atlas::Route &r, std::int64_t made, bool shown) {
        std::string id;
        if (store.add_route(r, made, &id) == atlas::RouteResult::Ok && shown) d->shown_ids.push_back(id);
        return id;
    };
    if (d->token("sample") || d->token("cjk") || d->token("long") || d->token("farleg") || d->token("many") || d->token("full")) {
        const std::string hid = add(demo_route("harbour", lat, lon), kDec02 + 2 * kDay + 36900, true);   /* 2026-12-04 10:15 */
        if (d->token("sent")) d->sent_id = hid;
        add(demo_route("dune", lat, lon), kDec02 + kDay + 60000, false);   /* 2026-12-03 16:40 */
        add(demo_route("old", lat, lon), kDec02 + 34200, true);           /* 2026-12-02 09:30 */
    }
    if (d->token("cjk")) add(demo_route("cjk", lat, lon), kDec02 + 2 * kDay + 40000, true);
    if (d->token("longname")) add(demo_route("longname", lat, lon), kDec02 + 2 * kDay + 40500, true);
    if (d->token("long")) {
        atlas::Route l;
        l.name = "Coastal path with every bend";   /* 28 characters, 28 bytes: over the BLE GPS's 24 */
        for (int k = 0; k < 1500; ++k) {
            const double t = k / 1499.0;
            atlas::RoutePoint p = at(lat, lon, 100.0 + 30.0 * std::sin(t * 9.0), 200.0 + 6000.0 * t);
            if (k == 0) p.name = "Harbour master";
            if (k == 700) p.name = "Old lime kilns";
            if (k == 1499) p.name = "Northern breakwater";
            l.pts.push_back(p);
        }
        add(l, kDec02 + 2 * kDay + 41000, false);
    }
    if (d->token("farleg")) {
        atlas::Route f;
        f.name = "Ferry crossing";
        f.pts.push_back(at(lat, lon, 0, 100, "Quay"));
        f.pts.push_back(at(lat, lon, 0, 250000, "Far quay"));
        add(f, kDec02 + 2 * kDay + 42000, false);
    }
    const int extra = d->token("full") ? 97 : d->token("many") ? 37 : 0;
    for (int k = 0; k < extra; ++k) {
        atlas::Route r;
        char nm[40];
        std::snprintf(nm, sizeof nm, "Walk %02d", k + 1);
        r.name = nm;
        r.pts.push_back(at(lat, lon, 7.0 * k, 3000.0 + 60.0 * k));
        r.pts.push_back(at(lat, lon, 7.0 * k + 3.0, 3400.0 + 60.0 * k));
        add(r, kDec02 - kDay * (k + 1), false);
    }
    return d;
}

namespace {

/* reads pass to the card; every write fails as on a card mounted read-only */
class ReadOnlyIo : public atlas::TrackFileIo {
public:
    bool read(const std::string &path, std::string &out, std::size_t max_bytes) override { return io_.read(path, out, max_bytes); }
    bool write_atomic(const std::string &, const std::string &) override { return no(); }
    bool exists(const std::string &path) override { return io_.exists(path); }
    bool make_dirs(const std::string &path) override { return io_.make_dirs(path); }
    bool append(const std::string &, const std::string &) override { return no(); }
    bool remove(const std::string &) override { return no(); }
    bool rename_file(const std::string &, const std::string &) override { return no(); }
    bool list(const std::string &dir, std::vector<std::string> &names) override { return io_.list(dir, names); }
    bool file_size(const std::string &path, std::uint64_t &out) override { return io_.file_size(path, out); }
    bool free_bytes(const std::string &path, std::uint64_t &out) override { return io_.free_bytes(path, out); }
    atlas::IoError last_error() const override { return err_; }

private:
    bool no()
    {
        err_ = atlas::IoError::ReadOnly;
        return false;
    }
    atlas::PosixTrackIo io_;
    atlas::IoError err_ = atlas::IoError::None;
};

} // namespace

std::unique_ptr<atlas::TrackFileIo> demo_routes_io(const DemoRoutes &d)
{
    if (!d.token("rofail")) return nullptr;
    return std::make_unique<ReadOnlyIo>();
}

void demo_routes_spoil(const DemoRoutes &d, const atlas::RoutesStore &store, atlas::TrackFileIo &io)
{
    if (!d.token("unreadable")) return;
    for (const atlas::RouteInfo &i : store.list())
        if (i.name == "Old town") (void)io.write_atomic(store.path_of(i.id), "this is not a GPX file\n");
}

} // namespace atlasui

#endif /* CDK_APP_DIR */
