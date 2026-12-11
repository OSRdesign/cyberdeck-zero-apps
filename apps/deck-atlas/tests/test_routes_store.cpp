/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas tests, Routes: the store (src/core/routes_store.*). Adding and listing (names, ids, the 100 limit, the checks), a folder read
 * again, damaged and foreign files (reported, never fatal), edit, rename and delete (the one backup, failures that change nothing),
 * export (one, all, no stick, no space, a failing disk), import (the counts New, Already here, No points, Too long, Over the limit; the
 * source file untouched), and a real folder on disk with a load on a thread.
 */
#include "check.hpp"
#include "fake_track_io.hpp"
#include "routes_store.hpp"

#include <algorithm>
#include <cstdlib>
#include <thread>

using namespace atlas;

namespace {

const char *kDir = "/r";
const double kStep = 6371000.0 * 3.14159265358979323846 / 180.0 / 1000.0;

std::int64_t T(const char *iso)
{
    std::int64_t t = 0;
    CHECK(parse_gpx_time(iso, t));
    return t;
}

/* a route of n points on a meridian, 0.001 degree apart; every second point named */
Route mk(const char *name, int n = 3, double lat0 = 12.3)
{
    Route r;
    r.name = name;
    for (int i = 0; i < n; ++i) {
        RoutePoint p;
        p.lat = lat0 + 0.001 * i;
        p.lon = 65.4;
        if (i % 2 == 0) p.name = "P" + std::to_string(i);
        r.pts.push_back(p);
    }
    return r;
}

std::string fixture(const char *name) { return test_read_file(test_app_dir() + "/tests/fixtures/routes/" + name); }

void add_list()
{
    FakeTrackIo io;
    RoutesStore s(kDir, io);
    CHECK(s.load().no_folder);
    const std::int64_t now = T("2026-12-10T14:32:07Z");
    std::string id;
    CHECK(s.add_route(mk("Coast walk", 4), now, &id) == RouteResult::Ok);
    CHECK_EQ(id, "route-20261210-143207");
    CHECK(io.files.count("/r/route-20261210-143207.gpx") == 1);
    CHECK(io.dirs.count("/r") == 1);
    /* the same second again: "-2"; an unnamed route gets the auto name */
    Route unnamed = mk("  ", 2);
    CHECK(s.add_route(unnamed, now, &id) == RouteResult::Ok);
    CHECK_EQ(id, "route-20261210-143207-2");
    CHECK_EQ(s.find(id)->name, "Route 2026-12-10 14:32");
    CHECK(s.add_route(mk("alpha", 2), now + 60, &id) == RouteResult::Ok);
    /* the list: by name, case folded */
    CHECK_EQ(s.size(), 3);
    CHECK_EQ(s.list()[0].name, "alpha");
    CHECK_EQ(s.list()[1].name, "Coast walk");
    CHECK_EQ(s.list()[2].name, "Route 2026-12-10 14:32");
    const RouteInfo *c = s.find("route-20261210-143207");
    CHECK(c != nullptr);
    if (c) {
        CHECK_EQ(c->points, 4);
        CHECK_EQ(c->named, 2);
        CHECK_NEAR(c->length_m, 3 * kStep, 0.001);
        CHECK(c->has_box && !c->too_long);
    }
    /* read again from the folder: the same list and numbers */
    RoutesStore again(kDir, io);
    RoutesLoadReport r = again.load();
    CHECK_EQ(r.listed, 3);
    CHECK_EQ(again.list()[1].name, "Coast walk");
    CHECK_NEAR(again.list()[1].length_m, 3 * kStep, 0.001);
    CHECK_EQ(again.list()[1].shape, s.list()[1].shape);
    Route back;
    CHECK(again.load_route("route-20261210-143207", back) == RouteResult::Ok);
    CHECK_EQ(back.size(), 4);
    CHECK_EQ(back.pts[0].name, "P0");
    CHECK(!back.pts[1].named());
    CHECK(again.load_route("nope", back) == RouteResult::NotFound);
    CHECK(again.load_route("../x", back) == RouteResult::Invalid);
    /* the checks: one point, a bad position, too many points; nothing is written */
    const int writes = io.writes;
    CHECK(s.add_route(mk("One", 1), now) == RouteResult::Invalid);
    Route bad = mk("Bad", 3);
    bad.pts[1].lat = 91;
    CHECK(s.add_route(bad, now) == RouteResult::Invalid);
    CHECK(s.add_route(mk("Huge", kRoutePointsMax + 1), now) == RouteResult::TooLong);
    CHECK_EQ(io.writes, writes);
    CHECK_EQ(s.size(), 3);
    /* names of points are cleaned on the way in; a place id is not written */
    Route dirty = mk("Dirty\tname", 2);
    dirty.pts[0].name = " a\x01" "b ";
    dirty.pts[0].place_id = 5;
    CHECK(s.add_route(dirty, now, &id) == RouteResult::Ok);
    CHECK(s.load_route(id, back) == RouteResult::Ok);
    CHECK_EQ(back.name, "Dirty name");
    CHECK_EQ(back.pts[0].name, "ab");
    CHECK_EQ(back.pts[0].place_id, 0u);
    CHECK(io.files["/r/" + id + ".gpx"].find("place") == std::string::npos);
}

void limits()
{
    FakeTrackIo io;
    RoutesStore s(kDir, io);
    s.load();
    const std::int64_t now = T("2026-12-10T08:00:00Z");
    for (int i = 0; i < kRoutesMax; ++i) CHECK(s.add_route(mk(("R" + std::to_string(i)).c_str(), 2, 10 + i * 0.01), now) == RouteResult::Ok);
    CHECK_EQ(s.size(), kRoutesMax);
    CHECK(s.full());
    CHECK(s.add_route(mk("One more", 2), now) == RouteResult::Full);
    CHECK_EQ(s.size(), kRoutesMax);
    /* the ids stay unique: 100 routes made in the same second */
    std::vector<std::string> ids;
    for (const RouteInfo &i : s.list()) ids.push_back(i.id);
    std::sort(ids.begin(), ids.end());
    CHECK(std::adjacent_find(ids.begin(), ids.end()) == ids.end());
    /* a full list still edits and renames */
    CHECK(s.rename(s.list()[0].id, "Still fine") == RouteResult::Ok);
    /* a route of exactly kRoutePointsMax points is stored and read back whole */
    FakeTrackIo io2;
    RoutesStore b(kDir, io2);
    std::string id;
    CHECK(b.add_route(mk("Max", kRoutePointsMax), now, &id) == RouteResult::Ok);
    Route r;
    CHECK(b.load_route(id, r) == RouteResult::Ok);
    CHECK_EQ(r.size(), kRoutePointsMax);
    /* a file of more points (written by something else) is listed as too long and does not open */
    std::string longer = "<gpx><rte><name>Longer</name>";
    for (int i = 0; i <= kRoutePointsMax; ++i) longer += "<rtept lat='1' lon='" + std::to_string(i * 0.0001) + "'/>";
    longer += "</rte></gpx>";
    io2.files["/r/long.gpx"] = longer;
    RoutesStore c(kDir, io2);
    c.load();
    CHECK(c.find("long") && c.find("long")->too_long);
    CHECK(c.load_route("long", r) == RouteResult::TooLong);
    CHECK(c.rename("long", "x") == RouteResult::TooLong);
}

void foreign_files()
{
    FakeTrackIo io;
    io.dirs.insert(kDir);
    const std::int64_t now = T("2026-12-10T08:00:00Z");
    io.files["/r/good.gpx"] = write_route_gpx(mk("Good"));
    const std::string broken = write_route_gpx(mk("Broken")).substr(0, 150);
    io.files["/r/broken.gpx"] = broken;
    io.files["/r/places.gpx"] = test_read_file(test_app_dir() + "/tests/fixtures/places/golden-write.gpx");   /* waypoints only */
    io.files["/r/track.gpx"] = test_read_file(test_app_dir() + "/tests/fixtures/tracks/walk-basic.gpx");
    io.files["/r/mixed.gpx"] = fixture("mixed.gpx");
    io.files["/r/notes.txt"] = "hello";
    io.files["/r/last-deleted.gpx.bak"] = write_route_gpx(mk("Bak"));
    io.files["/r/x.gpx.damaged"] = "old damage";
    io.files["/r/x.gpx.tmp"] = "a power loss";
    io.files["/r/unreadable.gpx"] = write_route_gpx(mk("Un"));
    io.files["/r/.hidden.gpx"] = write_route_gpx(mk("Hidden"));
    io.fail_read_of = "unreadable";
    RoutesStore s(kDir, io);
    RoutesLoadReport r = s.load();
    CHECK_EQ(r.listed, 2);                                   /* good and mixed */
    CHECK_EQ(static_cast<int>(r.damaged.size()), 1);
    CHECK_EQ(r.damaged[0], "broken");
    CHECK_EQ(r.unreadable, 1);
    CHECK_EQ(r.not_routes, 2);
    CHECK(io.files.count("/r/broken.gpx") == 0);
    CHECK_EQ(io.files["/r/broken.gpx.damaged"], broken);
    CHECK(io.files.count("/r/places.gpx") == 1 && io.files.count("/r/track.gpx") == 1);
    CHECK(io.files.count("/r/unreadable.gpx") == 1 && io.files.count("/r/last-deleted.gpx.bak") == 1);
    /* a file with several routes is listed as its first, and says it holds more */
    const RouteInfo *m = s.find("mixed");
    CHECK(m != nullptr);
    if (m) {
        CHECK_EQ(m->extra_routes, 4);
        CHECK_EQ(m->points, 2);
    }
    /* an edit of such a file keeps the other routes */
    Route first;
    CHECK(s.load_route("mixed", first) == RouteResult::Ok);
    CHECK(route_add(first, first.pts[0]) == EditResult::Ok);
    CHECK(s.update_route("mixed", first, now) == RouteResult::Ok);
    RoutesGpxResult g = parse_routes_gpx(io.files["/r/mixed.gpx"]);
    CHECK_EQ(g.rte_total, 5);
    CHECK_EQ(g.routes[0].points_total, 3);
    CHECK_EQ(g.routes[2].route.name, "With a bad point");
    CHECK_EQ(g.routes[3].route.name, "Route");                /* the unnamed one gets the fallback name when its file is rewritten */
    CHECK_EQ(s.find("mixed")->points, 3);
    /* a file that is too big stays where it is; a folder that cannot be listed */
    FakeTrackIo io2;
    io2.dirs.insert("/b");
    io2.files["/b/huge.gpx"] = std::string(kGpxMaxBytes + 10, ' ');
    RoutesStore s2("/b", io2);
    CHECK_EQ(s2.load().unreadable, 1);
    CHECK_EQ(s2.size(), 0);
    FakeTrackIo io3;
    io3.dirs.insert("/l");
    io3.fail_list = true;
    RoutesStore s3("/l", io3);
    RoutesLoadReport r3 = s3.load();
    CHECK(r3.folder_unreadable && !r3.no_folder);
    /* no home: an empty folder name is an empty store that cannot write */
    RoutesStore none("", io3);
    CHECK(none.load().no_folder);
    CHECK(none.add_route(mk("x"), now) == RouteResult::SaveFailed);
    CHECK(none.last_save_error() == SaveError::CannotWrite);
}

void edit_rename_delete()
{
    FakeTrackIo io;
    RoutesStore s(kDir, io);
    s.load();
    const std::int64_t now = T("2026-12-10T08:00:00Z");
    std::string a, b;
    CHECK(s.add_route(mk("First", 3), now, &a) == RouteResult::Ok);
    CHECK(s.add_route(mk("Second", 3), now, &b) == RouteResult::Ok);
    /* an edit through the editor: undo and all, then written */
    Route r;
    CHECK(s.load_route(a, r) == RouteResult::Ok);
    RouteEditor e(r);
    CHECK(e.remove(1) == EditResult::Ok);
    CHECK(e.move_up(1) == EditResult::Ok);
    CHECK(s.update_route(a, e.route(), now) == RouteResult::Ok);
    CHECK_EQ(s.find(a)->points, 2);
    Route back;
    CHECK(s.load_route(a, back) == RouteResult::Ok);
    CHECK_EQ(back.pts[0].name, "P2");
    /* an edit that breaks the rules is refused and changes nothing */
    const std::string before_a = io.files["/r/" + a + ".gpx"];
    Route one = back;
    one.pts.resize(1);
    CHECK(s.update_route(a, one, now) == RouteResult::Invalid);
    CHECK(s.update_route("zzz", back, now) == RouteResult::NotFound);
    CHECK_EQ(io.files["/r/" + a + ".gpx"], before_a);
    /* rename: the file's <name>, the list re-sorted */
    CHECK(s.rename(a, "  Zebra crossing ") == RouteResult::Ok);
    CHECK_EQ(s.find(a)->name, "Zebra crossing");
    CHECK_EQ(s.list()[1].id, a);
    CHECK(s.rename(a, " \t ") == RouteResult::Invalid);
    CHECK(s.rename("zzz", "x") == RouteResult::NotFound);
    CHECK(s.rename(a, "海辺の散歩道と灯台") == RouteResult::Ok);
    CHECK_EQ(RoutesStore(kDir, io).load().listed, 2);
    /* a write that fails (disk full, no stick, read only) changes nothing and says why */
    const std::string now_a = io.files["/r/" + a + ".gpx"];
    for (IoError why : {IoError::DiskFull, IoError::NoDevice, IoError::ReadOnly, IoError::Other}) {
        io.fail_write_of = a + ".gpx";
        io.fail_with = why;
        CHECK(s.rename(a, "Lost") == RouteResult::SaveFailed);
        CHECK(s.update_route(a, mk("Lost too", 5), now) == RouteResult::SaveFailed);
        CHECK(s.last_save_error() == save_error_of(why));
        CHECK_EQ(s.find(a)->name, "海辺の散歩道と灯台");
        CHECK_EQ(s.find(a)->points, 2);
        CHECK_EQ(io.files["/r/" + a + ".gpx"], now_a);
    }
    io.fail_write_of.clear();
    /* a new route that cannot be written is not listed and leaves no file */
    io.fail_write_of = "route-";
    io.fail_with = IoError::DiskFull;
    std::string c;
    CHECK(s.add_route(mk("Third"), now + 5, &c) == RouteResult::SaveFailed);
    CHECK(s.last_save_error() == SaveError::DiskFull);
    CHECK_EQ(s.size(), 2);
    io.fail_write_of.clear();
    io.fail_make_dirs = true;
    CHECK(s.add_route(mk("Third"), now + 5) == RouteResult::SaveFailed);
    io.fail_make_dirs = false;
    /* a file damaged since the load cannot be renamed, edited or opened */
    io.files["/r/" + b + ".gpx"] = "<gpx><rte>";
    CHECK(s.rename(b, "x") == RouteResult::ReadFailed);
    CHECK(s.load_route(b, back) == RouteResult::ReadFailed);
    io.files["/r/" + b + ".gpx"] = write_route_gpx(mk("Second", 3));
    /* delete: the backup is the file as it was; the next delete replaces it */
    const std::string second = io.files["/r/" + b + ".gpx"];
    CHECK(s.remove(b) == RouteResult::Ok);
    CHECK(s.last_backup_ok());
    CHECK(io.files.count("/r/" + b + ".gpx") == 0);
    CHECK_EQ(io.files["/r/last-deleted.gpx.bak"], second);
    CHECK(s.find(b) == nullptr);
    CHECK(s.remove(b) == RouteResult::NotFound);
    const std::string first = io.files["/r/" + a + ".gpx"];
    CHECK(s.remove(a) == RouteResult::Ok);
    CHECK_EQ(io.files["/r/last-deleted.gpx.bak"], first);
    CHECK_EQ(s.size(), 0);
    /* a delete that cannot remove the file: the route stays */
    CHECK(s.add_route(mk("Stay"), now, &c) == RouteResult::Ok);
    io.fail_remove_of = c + ".gpx";
    CHECK(s.remove(c) == RouteResult::SaveFailed);
    CHECK(s.find(c) != nullptr);
    CHECK(io.files.count("/r/" + c + ".gpx") == 1);
    io.fail_remove_of.clear();
    /* the backup is best effort: a full disk does not stop a delete */
    io.fail_write_of = "last-deleted";
    CHECK(s.remove(c) == RouteResult::Ok);
    CHECK(!s.last_backup_ok());
    CHECK(io.files.count("/r/" + c + ".gpx") == 0);
}

void export_routes()
{
    FakeTrackIo io;
    RoutesStore s(kDir, io);
    s.load();
    const std::int64_t now = T("2026-12-10T08:00:00Z");
    std::string a, b, c;
    CHECK(s.add_route(mk("Harbour loop", 3), now, &a) == RouteResult::Ok);
    CHECK(s.add_route(mk("海辺の散歩", 4), now, &b) == RouteResult::Ok);
    CHECK(s.add_route(mk("Third", 2), now, &c) == RouteResult::Ok);
    const std::int64_t when = T("2026-12-11T09:00:00Z");
    RouteExportOutcome o = s.export_routes({a}, "/stick", when);
    CHECK(o.error == ExportError::NoStick);
    CHECK(o.save_error == SaveError::NoStick);
    CHECK(s.export_routes({}, "/stick", when).error == ExportError::Nothing);
    io.dirs.insert("/stick");
    /* one route: a file named after it */
    o = s.export_routes({a}, "/stick", when);
    CHECK(o.ok());
    CHECK_EQ(o.routes, 1);
    CHECK_EQ(o.files.size(), 1u);
    CHECK_EQ(o.files[0], "harbour-loop.gpx");
    RoutesGpxResult g = parse_routes_gpx(io.files["/stick/harbour-loop.gpx"]);
    CHECK(g.ok());
    CHECK_EQ(g.routes[0].route.name, "Harbour loop");
    CHECK_EQ(g.routes[0].points_total, 3);
    /* again: a new name, the old file is not overwritten */
    o = s.export_routes({a}, "/stick", when);
    CHECK_EQ(o.files[0], "harbour-loop-2.gpx");
    /* all: one file in the list's order */
    o = s.export_all("/stick", when);
    CHECK(o.ok());
    CHECK_EQ(o.routes, 3);
    CHECK_EQ(o.files[0], "routes-2026-12-11.gpx");
    g = parse_routes_gpx(io.files["/stick/routes-2026-12-11.gpx"]);
    CHECK_EQ(g.rte_total, 3);
    CHECK_EQ(g.routes[0].route.name, "Harbour loop");
    CHECK_EQ(g.routes[2].route.name, "海辺の散歩");
    CHECK(io.files["/stick/routes-2026-12-11.gpx"].find("<desc") == std::string::npos);
    /* the Places reader sees no place in it; the tracks reader no track */
    CHECK(parse_gpx(io.files["/stick/routes-2026-12-11.gpx"]).places.empty());
    /* no space: the needed and free bytes */
    io.has_free = true;
    io.free = 100;
    o = s.export_all("/stick", when);
    CHECK(o.error == ExportError::NoSpace);
    CHECK(o.needed > 100u);
    CHECK_EQ(o.free, 100u);
    io.has_free = false;
    /* a write that fails: the reason; a stick pulled mid-export */
    io.fail_write_of = "/stick/";
    io.fail_with = IoError::NoDevice;
    o = s.export_all("/stick", when);
    CHECK(o.error == ExportError::NoStick);
    io.fail_with = IoError::ReadOnly;
    o = s.export_routes({b}, "/stick", when);
    CHECK(o.error == ExportError::CannotWrite);
    CHECK(o.save_error == SaveError::CannotWrite);
    io.fail_with = IoError::DiskFull;
    o = s.export_routes({b}, "/stick", when);
    CHECK(o.error == ExportError::NoSpace);
    io.fail_write_of.clear();
    /* a route file gone since the load */
    io.files.erase("/r/" + c + ".gpx");
    CHECK(s.export_all("/stick", when).error == ExportError::ReadFailed);
}

void import_counts()
{
    FakeTrackIo io;
    io.files["/src/mixed.gpx"] = fixture("mixed.gpx");
    io.files["/src/coast.gpx"] = fixture("coast-walk.gpx");
    io.dirs.insert("/src");
    const std::int64_t now = T("2026-12-10T08:00:00Z");
    RoutesStore s(kDir, io);
    s.load();
    /* the file's answers */
    CHECK(RoutesStore::read_file(io, "/src/none.gpx").error == RoutesFileError::CannotRead);
    io.files["/src/places.gpx"] = test_read_file(test_app_dir() + "/tests/fixtures/places/golden-write.gpx");
    CHECK(RoutesStore::read_file(io, "/src/places.gpx").error == RoutesFileError::NoRoutes);
    RoutesParseOptions small;
    small.max_bytes = 50;
    CHECK(RoutesStore::read_file(io, "/src/mixed.gpx", small).error == RoutesFileError::TooBig);
    /* mixed.gpx: 5 routes; 2 with one point or none, 3 new (one unnamed gets the auto name; 2 bad points skipped) */
    RoutesGpxResult f = RoutesStore::read_file(io, "/src/mixed.gpx");
    CHECK(f.ok());
    RoutesImportPlan p = s.plan_import(f, now);
    CHECK_EQ(p.total, 5);
    CHECK_EQ(static_cast<int>(p.add.size()), 3);
    CHECK_EQ(p.no_points, 2);
    CHECK_EQ(p.already_here, 0);
    CHECK_EQ(p.over_limit, 0);
    CHECK_EQ(p.too_long, 0);
    CHECK_EQ(p.bad_points, 2);
    CHECK_EQ(p.skipped(), 2);
    CHECK_EQ(p.add[2].name, "Route 2026-12-10 08:00");
    CHECK_EQ(io.writes, 0);                                     /* a plan writes nothing */
    int written = -1;
    CHECK(s.apply_import(p, now, &written) == RouteResult::Ok);
    CHECK_EQ(written, 3);
    CHECK_EQ(s.size(), 3);
    CHECK_EQ(io.files["/src/mixed.gpx"], fixture("mixed.gpx"));   /* the source is never changed */
    /* the same file again: all already here (same name case folded, same positions) */
    RoutesImportPlan again = s.plan_import(f, now);
    CHECK(again.add.empty());
    CHECK_EQ(again.already_here, 3);
    /* the same route under a name in another case is still the same; moved by a metre it is a new one */
    RoutesGpxResult g = parse_routes_gpx("<gpx><rte><name>WITH A BAD POINT</name><rtept lat='12.33' lon='65.4'/><rtept lat='12.331' lon='65.4'/></rte>"
                                         "<rte><name>With a bad point</name><rtept lat='12.33001' lon='65.4'/><rtept lat='12.331' lon='65.4'/></rte>"
                                         "<rte><name>Twice</name><rtept lat='1' lon='1'/><rtept lat='1' lon='1.001'/></rte>"
                                         "<rte><name>twice</name><rtept lat='1' lon='1'/><rtept lat='1' lon='1.001'/></rte></gpx>");
    RoutesImportPlan q = s.plan_import(g, now);
    CHECK_EQ(q.already_here, 2);                               /* the first (stored) and the fourth (the third of the file) */
    CHECK_EQ(static_cast<int>(q.add.size()), 2);
    /* over the limit: the room left */
    FakeTrackIo io2;
    RoutesStore full(kDir, io2);
    for (int i = 0; i < kRoutesMax - 1; ++i) CHECK(full.add_route(mk(("F" + std::to_string(i)).c_str(), 2, 20 + i * 0.01), now) == RouteResult::Ok);
    RoutesImportPlan o = full.plan_import(f, now);
    CHECK_EQ(static_cast<int>(o.add.size()), 1);
    CHECK_EQ(o.over_limit, 2);
    CHECK_EQ(o.no_points, 2);
    CHECK(full.apply_import(o, now) == RouteResult::Ok);
    CHECK(full.full());
    /* a route too long for Atlas, and more routes than one read keeps */
    std::string many = "<gpx><rte><name>Long</name>";
    for (int i = 0; i <= kRoutePointsMax; ++i) many += "<rtept lat='2' lon='" + std::to_string(i * 0.0001) + "'/>";
    many += "</rte>";
    for (int i = 0; i < kRoutesParseKeep + 3; ++i) many += "<rte><name>M" + std::to_string(i) + "</name><rtept lat='3' lon='3'/><rtept lat='3' lon='3.1'/></rte>";
    many += "</gpx>";
    FakeTrackIo io3;
    RoutesStore e(kDir, io3);
    RoutesImportPlan m = e.plan_import(parse_routes_gpx(many), now);
    CHECK_EQ(m.too_long, 1);
    CHECK_EQ(static_cast<int>(m.add.size()), kRoutesMax);
    CHECK_EQ(m.over_limit, kRoutesParseKeep - 1 - kRoutesMax + 4);   /* kept beyond the room, plus the 4 the reader did not keep */
    CHECK_EQ(m.total, kRoutesParseKeep + 4);
    /* a disk that fails half way: the routes already written stay, the count says how many */
    FakeTrackIo io4;
    RoutesStore h(kDir, io4);
    RoutesImportPlan two = h.plan_import(f, now);
    io4.fail_write_exact = "/r/route-20261210-080000-2.gpx";
    CHECK(h.apply_import(two, now, &written) == RouteResult::SaveFailed);
    CHECK_EQ(written, 1);
    CHECK_EQ(h.size(), 1);
    /* the tracks and waypoints of a file are counted, not imported */
    RoutesImportPlan c = s.plan_import(RoutesStore::read_file(io, "/src/coast.gpx"), now);
    CHECK_EQ(c.tracks_ignored, 1);
    CHECK_EQ(c.waypoints_ignored, 1);
    CHECK_EQ(static_cast<int>(c.add.size()), 1);
}

void real_folder()
{
    const std::string base = test_temp_dir();
    CHECK(!base.empty());
    const std::string dir = base + "/cyberdeckzero/routes";
    PosixTrackIo io;
    const std::int64_t now = T("2026-12-10T08:00:00Z");
    std::string a, b;
    {
        RoutesStore s(dir, io);
        CHECK(s.load().no_folder);
        CHECK(s.add_route(mk("On disk", 3), now, &a) == RouteResult::Ok);
        CHECK(s.add_route(mk("海辺の散歩", 2), now, &b) == RouteResult::Ok);
        CHECK(io.exists(dir + "/" + a + ".gpx"));
        CHECK(!io.exists(dir + "/" + a + ".gpx.tmp"));
        CHECK(s.rename(a, "Renamed") == RouteResult::Ok);
        CHECK(s.remove(b) == RouteResult::Ok);
        CHECK(io.exists(dir + "/last-deleted.gpx.bak"));
        CHECK(!io.exists(dir + "/" + b + ".gpx"));
        CHECK(io.append(dir + "/broken.gpx", "<gpx><rte>"));
    }
    RoutesStore s(dir, io);
    RoutesLoadReport r = s.load();
    CHECK_EQ(r.listed, 1);
    CHECK_EQ(s.list()[0].name, "Renamed");
    CHECK_EQ(r.damaged.size(), 1u);
    CHECK(io.exists(dir + "/broken.gpx.damaged"));
    /* export into a real folder */
    io.make_dirs(base + "/stick");
    RouteExportOutcome o = s.export_all(base + "/stick", now);
    CHECK(o.ok());
    CHECK(io.exists(base + "/stick/routes-2026-12-10.gpx"));
    /* a load on a thread, then handed over */
    RoutesStore moved(dir, io);
    std::thread th([&] { moved.load(); });
    th.join();
    CHECK_EQ(moved.size(), 1);
    RoutesStore owner = std::move(moved);
    CHECK_EQ(owner.list()[0].name, "Renamed");
    test_remove_tree(base);
    CHECK(!routes_dir().empty() || std::getenv("HOME") == nullptr);
    CHECK(routes_dir() != tracks_dir());
}

} // namespace

void test_routes_store()
{
    add_list();
    limits();
    foreign_files();
    edit_rename_delete();
    export_routes();
    import_counts();
    real_folder();
}
