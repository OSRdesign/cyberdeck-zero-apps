/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas tests, Places: the store: add, rename, move, delete, the default names, the limit of 2000, saving (the backup, an
 * atomic write that fails and leaves everything as it was, a damaged or unreadable file), the import's plan (the duplicate rule,
 * the limit, nameless waypoints, importing twice), sorting and search, a real folder on disk, and a load on a thread.
 */
#include "check.hpp"
#include "format.hpp"
#include "place.hpp"
#include "places_geo.hpp"
#include "places_store.hpp"

#include <cmath>
#include <cstdlib>
#include <map>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

using namespace atlas;

namespace {

/* a disk in memory; fail_writes: every write to a path containing the text fails (and the old content stays) */
class FakeIo : public FileIo {
public:
    std::map<std::string, std::string> files;
    std::string fail_write_of;
    bool fail_make_dirs = false;
    bool fail_read = false;
    int writes = 0;
    bool read(const std::string &path, std::string &out, std::size_t max_bytes) override
    {
        auto it = files.find(path);
        if (it == files.end() || fail_read || it->second.size() > max_bytes) return false;
        out = it->second;
        return true;
    }
    bool write_atomic(const std::string &path, const std::string &data) override
    {
        ++writes;
        if (!fail_write_of.empty() && path.find(fail_write_of) != std::string::npos) return false;
        files[path] = data;
        return true;
    }
    bool exists(const std::string &path) override { return files.count(path) != 0; }
    bool make_dirs(const std::string &) override { return !fail_make_dirs; }
};

Place P(const char *name, double lat, double lon)
{
    Place p;
    p.name = name;
    p.lat = lat;
    p.lon = lon;
    return p;
}

const char *kDir = "/p";

void basics()
{
    FakeIo io;
    PlacesStore s(kDir, io);
    CHECK(s.load() == LoadState::Missing);
    CHECK_EQ(s.size(), 0);
    CHECK_EQ(s.next_default_name(), "Place 1");
    std::uint32_t id1 = 0, id2 = 0, id3 = 0;
    CHECK(s.add(P("", 12.3456, 65.4321), &id1) == StoreResult::Ok);
    CHECK(id1 != 0);
    CHECK_EQ(s.places()[0].name, "Place 1");
    CHECK(s.add(P("  Cafe\t", 12.35, 65.43), &id2) == StoreResult::Ok);
    CHECK_EQ(s.find(id2)->name, "Cafe");
    CHECK(s.add(P("", 12.36, 65.44), &id3) == StoreResult::Ok);
    CHECK_EQ(s.find(id3)->name, "Place 2");
    CHECK(id1 != id2 && id2 != id3);
    CHECK(io.files.count("/p/places.gpx") == 1);
    CHECK(io.files.count("/p/places.gpx.bak") == 1);
    /* the backup is the file before the last change */
    GpxResult before = parse_gpx(io.files["/p/places.gpx.bak"]);
    CHECK_EQ(static_cast<int>(before.places.size()), 2);
    CHECK_EQ(static_cast<int>(parse_gpx(io.files["/p/places.gpx"]).places.size()), 3);
    /* the next number follows the highest, a deleted number is not filled */
    CHECK(s.remove(id1) == StoreResult::Ok);
    CHECK_EQ(s.next_default_name(), "Place 3");
    CHECK(s.remove(id3) == StoreResult::Ok);
    CHECK_EQ(s.next_default_name(), "Place 1");                                /* none left: 1 again */
    CHECK(s.remove(id3) == StoreResult::NotFound);
    CHECK(s.rename(id2, "  Bakery  ") == StoreResult::Ok);
    CHECK_EQ(s.find(id2)->name, "Bakery");
    CHECK(s.rename(id2, "  \t ") == StoreResult::Invalid);
    CHECK_EQ(s.find(id2)->name, "Bakery");
    CHECK(s.rename(9999, "x") == StoreResult::NotFound);
    CHECK(s.set_position(id2, 1.5, 2.5) == StoreResult::Ok);
    CHECK_NEAR(s.find(id2)->lat, 1.5, 1e-12);
    /* a move clears the elevation unless one is given */
    {
        Place e = P("Elev", 5, 6);
        e.has_ele = true;
        e.ele = 100;
        std::uint32_t ide = 0;
        CHECK(s.add(e, &ide) == StoreResult::Ok);
        CHECK(s.find(ide)->has_ele);
        CHECK(s.set_position(ide, 5.5, 6.5) == StoreResult::Ok);
        CHECK(!s.find(ide)->has_ele);
        CHECK_NEAR(s.find(ide)->ele, 0.0, 1e-12);
        CHECK(s.set_position(ide, 5.6, 6.6, true, 33.3) == StoreResult::Ok);
        CHECK(s.find(ide)->has_ele);
        CHECK_NEAR(s.find(ide)->ele, 33.3, 1e-9);
        CHECK(s.set_position(ide, 5.7, 6.7, true, NAN) == StoreResult::Ok);
        CHECK(!s.find(ide)->has_ele);
        PlacesStore again(kDir, io);
        CHECK(again.load() == LoadState::Ok);
        CHECK(!again.find(again.places().back().id)->has_ele);                  /* saved without it */
        CHECK(s.remove(ide) == StoreResult::Ok);
    }
    CHECK(s.set_position(id2, 91, 0) == StoreResult::Invalid);
    CHECK(s.set_position(id2, 0, 181) == StoreResult::Invalid);
    CHECK(s.set_position(id2, NAN, 0) == StoreResult::Invalid);
    CHECK_NEAR(s.find(id2)->lat, 1.5, 1e-12);
    CHECK(s.add(P("x", 95, 0)) == StoreResult::Invalid);
    CHECK(s.add(P("x", 0, NAN)) == StoreResult::Invalid);
    CHECK_EQ(s.size(), 1);
    /* a text with control characters and a name over 100 characters is cleaned */
    Place d = P("", 3, 4);
    d.name = std::string("Bad\x01 name ") + std::string(200, 'z');
    d.note = std::string("n\x02ote");
    CHECK(s.add(d, &id3) == StoreResult::Ok);
    CHECK_EQ(utf8_chars(s.find(id3)->name), 100);
    CHECK_EQ(s.find(id3)->note, "note");
    /* a new store reads the same places back (ids are new, the order stays) */
    PlacesStore t(kDir, io);
    CHECK(t.load() == LoadState::Ok);
    CHECK_EQ(t.size(), s.size());
    CHECK_EQ(t.places()[0].name, "Bakery");
    CHECK_EQ(t.places()[1].note, "note");
    CHECK(t.places()[0].id != 0);
    CHECK_EQ(t.index_of(0), -1);
    CHECK(t.find(424242) == nullptr);
}

void failures()
{
    FakeIo io;
    PlacesStore s(kDir, io);
    s.load();
    CHECK(s.add(P("Keep", 1, 2)) == StoreResult::Ok);
    const std::string file = io.files["/p/places.gpx"];
    /* the new file cannot be written: nothing changes, in memory or on disk */
    io.fail_write_of = "places.gpx";
    std::uint32_t id = 0;
    CHECK(s.add(P("Lost", 3, 4), &id) == StoreResult::SaveFailed);
    CHECK_EQ(s.size(), 1);
    CHECK_EQ(id, 0u);
    CHECK_EQ(io.files["/p/places.gpx"], file);
    CHECK(s.rename(s.places()[0].id, "Other") == StoreResult::SaveFailed);
    CHECK_EQ(s.places()[0].name, "Keep");
    CHECK(s.set_position(s.places()[0].id, 9, 9) == StoreResult::SaveFailed);
    CHECK_NEAR(s.places()[0].lat, 1.0, 1e-12);
    CHECK(s.remove(s.places()[0].id) == StoreResult::SaveFailed);
    CHECK_EQ(s.size(), 1);
    ImportPlan plan;
    plan.add.push_back(P("New", 5, 6));
    CHECK(s.apply_import(plan) == StoreResult::SaveFailed);
    CHECK_EQ(s.size(), 1);
    CHECK_EQ(io.files["/p/places.gpx"], file);
    /* it works again when the disk does; the failed ids are not burnt in a way that matters */
    io.fail_write_of.clear();
    CHECK(s.add(P("Back", 3, 4)) == StoreResult::Ok);
    CHECK_EQ(s.size(), 2);
    /* the folder cannot be made */
    io.fail_make_dirs = true;
    CHECK(s.add(P("No", 3, 4)) == StoreResult::SaveFailed);
    CHECK_EQ(s.size(), 2);
    io.fail_make_dirs = false;
    /* only the backup fails: the save goes on (best effort) */
    io.fail_write_of = ".bak";
    CHECK(s.add(P("Still", 3, 4)) == StoreResult::Ok);
    CHECK_EQ(s.size(), 3);
    io.fail_write_of.clear();

    /* a damaged file is kept next to the new one; the store starts empty and may save */
    FakeIo io2;
    io2.files["/p/places.gpx"] = "<gpx><wpt lat=\"1\" lon=\"2\"><name>cut";
    PlacesStore d(kDir, io2);
    CHECK(d.load() == LoadState::Damaged);
    CHECK_EQ(d.size(), 0);
    CHECK_EQ(io2.files["/p/places.gpx.damaged"], "<gpx><wpt lat=\"1\" lon=\"2\"><name>cut");
    CHECK(d.add(P("Fresh", 3, 4)) == StoreResult::Ok);
    CHECK_EQ(io2.files["/p/places.gpx.damaged"], "<gpx><wpt lat=\"1\" lon=\"2\"><name>cut");
    CHECK_EQ(io2.files["/p/places.gpx.bak"], "<gpx><wpt lat=\"1\" lon=\"2\"><name>cut");
    /* not GPX at all */
    FakeIo io3;
    io3.files["/p/places.gpx"] = "this is not xml";
    PlacesStore n(kDir, io3);
    CHECK(n.load() == LoadState::Damaged);
    /* a file that cannot be read is never replaced */
    FakeIo io4;
    io4.files["/p/places.gpx"] = "<gpx/>";
    io4.fail_read = true;
    PlacesStore u(kDir, io4);
    CHECK(u.load() == LoadState::Unreadable);
    CHECK(u.add(P("x", 1, 2)) == StoreResult::SaveFailed);
    CHECK_EQ(io4.files["/p/places.gpx"], "<gpx/>");
    CHECK_EQ(io4.writes, 0);
    /* a file over the limit */
    FakeIo io5;
    io5.files["/p/places.gpx"] = std::string(kGpxMaxBytes + 2, ' ');
    PlacesStore b(kDir, io5);
    CHECK(b.load() == LoadState::Unreadable);
    FakeIo io6;
    io6.files["/p/places.gpx"] = std::string(kGpxMaxBytes + 1, ' ');
    PlacesStore b2(kDir, io6);
    CHECK(b2.load() == LoadState::TooBig);
    CHECK(b2.add(P("x", 1, 2)) == StoreResult::SaveFailed);
    /* no folder known */
    FakeIo io7;
    PlacesStore e("", io7);
    CHECK(e.load() == LoadState::Missing);
    CHECK(e.add(P("x", 1, 2)) == StoreResult::SaveFailed);
}

void limits()
{
    FakeIo io;
    PlacesStore s(kDir, io);
    s.load();
    ImportPlan plan;
    for (int i = 0; i < kPlacesMax; ++i) plan.add.push_back(P(("n" + std::to_string(i)).c_str(), 10 + i * 0.001, 20));
    CHECK(s.apply_import(plan) == StoreResult::Ok);
    CHECK_EQ(s.size(), kPlacesMax);
    CHECK(s.full());
    const int writes = io.writes;
    CHECK(s.add(P("one more", 1, 2)) == StoreResult::Full);
    CHECK_EQ(io.writes, writes);                                               /* nothing written */
    CHECK_EQ(s.size(), kPlacesMax);
    CHECK(s.remove(s.places()[5].id) == StoreResult::Ok);
    CHECK(!s.full());
    CHECK(s.add(P("fits", 1, 2)) == StoreResult::Ok);
    CHECK_EQ(s.size(), kPlacesMax);
    /* the file with 2000 places is about 400 KB and loads back whole */
    CHECK(io.files["/p/places.gpx"].size() < 500 * 1024);
    PlacesStore t(kDir, io);
    CHECK(t.load() == LoadState::Ok);
    CHECK_EQ(t.size(), kPlacesMax);
    /* a file with more than 2000 places: the first 2000 are held */
    FakeIo io2;
    std::vector<Place> many;
    for (int i = 0; i < 2500; ++i) many.push_back(P("m", 1, 2 + i * 0.0001));
    io2.files["/p/places.gpx"] = write_gpx(many);
    PlacesStore c(kDir, io2);
    CHECK(c.load() == LoadState::Ok);
    CHECK_EQ(c.size(), kPlacesMax);
    /* an import into a full store: everything is over the limit */
    GpxResult file = parse_gpx(write_gpx({P("Other", 40, 40), P("Other2", 41, 41)}));
    const ImportPlan p2 = c.plan_import(file);
    CHECK_EQ(static_cast<int>(p2.add.size()), 0);
    CHECK_EQ(p2.over_limit, 2);
    CHECK_EQ(p2.skipped(), 2);
}

void duplicates()
{
    FakeIo io;
    PlacesStore s(kDir, io);
    s.load();
    s.add(P("Cafe", 12.3456, 65.4321));
    s.add(P("Home", 12.40, 65.50));
    s.add(P("Place 4", 12.50, 65.60));
    auto plan_of = [&](std::vector<Place> v) {
        GpxResult f;
        f.places = v;
        f.wpt_total = static_cast<int>(v.size());
        return s.plan_import(f);
    };
    /* same name and the same point: already here */
    ImportPlan p = plan_of({P("Cafe", 12.3456, 65.4321)});
    CHECK_EQ(p.already_here, 1);
    CHECK_EQ(static_cast<int>(p.add.size()), 0);
    /* trimmed (the reader does it) and ignoring case */
    p = plan_of({P("CAFE", 12.3456, 65.4321)});
    CHECK_EQ(p.already_here, 1);
    /* within 5 m: 4 m north is the same, 6 m is not */
    const double m = 1.0 / 111195.0;
    p = plan_of({P("Cafe", 12.3456 + 4 * m, 65.4321)});
    CHECK_EQ(p.already_here, 1);
    p = plan_of({P("Cafe", 12.3456 + 6 * m, 65.4321)});
    CHECK_EQ(p.already_here, 0);
    CHECK_EQ(static_cast<int>(p.add.size()), 1);
    /* the same name far away, and the same point under another name: new */
    p = plan_of({P("Cafe", 13.0, 66.0), P("Cafe 2", 12.3456, 65.4321)});
    CHECK_EQ(static_cast<int>(p.add.size()), 2);
    CHECK_EQ(p.already_here, 0);
    /* the same place twice in the file: once */
    p = plan_of({P("Park", 20, 30), P("park", 20, 30.00001), P("Park", 20, 31)});
    CHECK_EQ(static_cast<int>(p.add.size()), 2);
    CHECK_EQ(p.already_here, 1);
    /* a CJK name matches exactly */
    p = plan_of({P("\xE5\x92\x96\xE5\x95\xA1", 20, 30), P("\xE5\x92\x96\xE5\x95\xA1", 20, 30)});
    CHECK_EQ(static_cast<int>(p.add.size()), 1);
    CHECK_EQ(p.already_here, 1);
    /* nameless waypoints get the next free numbers; they match a default-named place at the same point */
    p = plan_of({P("", 30, 30), P("", 31, 31), P("", 12.50, 65.60)});
    CHECK_EQ(static_cast<int>(p.add.size()), 2);
    CHECK_EQ(p.add[0].name, "Place 5");
    CHECK_EQ(p.add[1].name, "Place 6");
    CHECK_EQ(p.already_here, 1);
    /* a named "Place 9" in the file moves the numbers on */
    p = plan_of({P("Place 9", 30, 30), P("", 31, 31)});
    CHECK_EQ(p.add[1].name, "Place 10");
    /* counts of the file are carried */
    GpxResult f;
    f.places = {P("A", 1, 1)};
    f.wpt_total = 5;
    f.no_position = 3;
    f.not_kept = 2;
    p = s.plan_import(f);
    CHECK_EQ(p.total, 5);
    CHECK_EQ(p.no_position, 3);
    CHECK_EQ(p.over_limit, 2);
    CHECK_EQ(p.skipped(), 5);
    /* applying twice adds nothing the second time */
    const GpxResult sample = parse_gpx(test_read_file(test_app_dir() + "/tests/fixtures/places/sample.gpx"));
    FakeIo io2;
    PlacesStore t(kDir, io2);
    t.load();
    ImportPlan a = t.plan_import(sample);
    CHECK_EQ(static_cast<int>(a.add.size()), 10);
    CHECK_EQ(a.already_here, 1);
    CHECK_EQ(a.no_position, 3);
    CHECK_EQ(a.over_limit, 0);
    CHECK_EQ(a.total, 14);
    CHECK_EQ(a.skipped(), 4);
    CHECK(t.apply_import(a) == StoreResult::Ok);
    CHECK_EQ(t.size(), 10);
    bool has_place1 = false;
    for (const Place &q : t.places()) has_place1 = has_place1 || q.name == "Place 1";
    CHECK(has_place1);
    ImportPlan b = t.plan_import(sample);
    CHECK_EQ(static_cast<int>(b.add.size()), 0);
    CHECK_EQ(b.already_here, 11);
    CHECK(t.apply_import(b) == StoreResult::Ok);
    CHECK_EQ(t.size(), 10);
    /* a plan against a store of 1995 places leaves room for five */
    FakeIo io3;
    PlacesStore u(kDir, io3);
    u.load();
    ImportPlan fill;
    for (int i = 0; i < 1995; ++i) fill.add.push_back(P(("f" + std::to_string(i)).c_str(), 10 + i * 0.001, 20));
    u.apply_import(fill);
    std::vector<Place> eight;
    for (int i = 0; i < 8; ++i) eight.push_back(P(("e" + std::to_string(i)).c_str(), -10 - i, 50));
    GpxResult ef;
    ef.places = eight;
    ef.wpt_total = 8;
    const ImportPlan lim = u.plan_import(ef);
    CHECK_EQ(static_cast<int>(lim.add.size()), 5);
    CHECK_EQ(lim.over_limit, 3);
    CHECK(u.apply_import(lim) == StoreResult::Ok);
    CHECK_EQ(u.size(), kPlacesMax);
    /* a larger plan than the room is cut by apply too */
    ImportPlan big;
    for (int i = 0; i < 10; ++i) big.add.push_back(P("z", 1, 1 + i));
    CHECK(u.apply_import(big) == StoreResult::Ok);
    CHECK_EQ(u.size(), kPlacesMax);
}

void ordering()
{
    std::vector<Place> v;
    Place a = P("banana", 0, 0.003); a.has_time = true; a.time = 100;
    Place b = P("Apple", 0, 0.001); b.has_time = true; b.time = 300;
    Place c = P("cherry", 0, 0.002);                                           /* no time */
    Place d = P("apple", 0, 0.001); d.has_time = true; d.time = 300;           /* same name (ignoring case), same distance, same time as b */
    Place e = P("\xE5\x92\x96", 0, 0.004); e.has_time = true; e.time = 200;
    Place f = P("Zed", 0, 0.0035);
    v = {a, b, c, d, e, f};
    auto names = [&](const std::vector<int> &o) {
        std::string s;
        for (int i : o) s += v[static_cast<std::size_t>(i)].name + "|";
        return s;
    };
    CHECK_EQ(names(sort_order(v, SortMode::Name, false, 0, 0)), "Apple|apple|banana|cherry|Zed|\xE5\x92\x96|");
    /* the same name ignoring case: upper case before lower case by code point */
    CHECK_EQ(names(sort_order(v, SortMode::Newest, false, 0, 0)), "apple|Apple|\xE5\x92\x96|banana|Zed|cherry|");
    CHECK_EQ(names(sort_order(v, SortMode::Nearest, true, 0, 0)), "Apple|apple|cherry|banana|Zed|\xE5\x92\x96|");
    /* Nearest without a position is Newest */
    CHECK_EQ(names(sort_order(v, SortMode::Nearest, false, 0, 0)), names(sort_order(v, SortMode::Newest, false, 0, 0)));
    CHECK_EQ(static_cast<int>(sort_order({}, SortMode::Name, false, 0, 0).size()), 0);
    /* the order is a permutation */
    std::vector<int> o = sort_order(v, SortMode::Nearest, true, 5, 5);
    std::vector<int> seen(v.size(), 0);
    for (int i : o) ++seen[static_cast<std::size_t>(i)];
    for (int n : seen) CHECK_EQ(n, 1);
    /* search: name or note, ignoring ASCII case, order kept */
    v[2].note = "Meet at the CAFE";
    const std::vector<int> all = sort_order(v, SortMode::Name, false, 0, 0);
    CHECK_EQ(names(filter_places(v, all, "ap")), "Apple|apple|");
    CHECK_EQ(names(filter_places(v, all, "CAFE")), "cherry|");
    CHECK_EQ(names(filter_places(v, all, "")), names(all));
    CHECK_EQ(names(filter_places(v, all, "\xE5\x92\x96")), "\xE5\x92\x96|");
    CHECK_EQ(static_cast<int>(filter_places(v, all, "nothing like it").size()), 0);
    /* a thousand places sort quickly and consistently */
    std::vector<Place> big;
    for (int i = 0; i < 2000; ++i) big.push_back(P(("p" + std::to_string((i * 7919) % 2000)).c_str(), (i % 50) * 0.01, (i / 50) * 0.01));
    const std::vector<int> nb = sort_order(big, SortMode::Nearest, true, 0.2, 0.2);
    CHECK_EQ(static_cast<int>(nb.size()), 2000);
    double last = -1;
    for (int i : nb) {
        const double dd = distance_m(0.2, 0.2, big[static_cast<std::size_t>(i)].lat, big[static_cast<std::size_t>(i)].lon);
        CHECK(dd >= last);
        last = dd;
    }
}

void on_disk()
{
    const std::string dir = test_temp_dir();
    CHECK(!dir.empty());
    PosixFileIo io;
    const std::string path = dir + "/a/b/places";
    {
        PlacesStore s(path, io);
        CHECK(s.load() == LoadState::Missing);
        CHECK(s.add(P("Disk", 1, 2)) == StoreResult::Ok);
        CHECK(s.add(P("Disk 2", 3, 4)) == StoreResult::Ok);
    }
    std::string text;
    CHECK(io.read(path + "/places.gpx", text, 1 << 20));
    CHECK(text.find("Disk 2") != std::string::npos);
    CHECK(io.read(path + "/places.gpx.bak", text, 1 << 20));
    CHECK(text.find("Disk 2") == std::string::npos);                           /* the file before the last change */
    CHECK(!io.exists(path + "/places.gpx.tmp"));                               /* no temporary file is left */
    {
        PlacesStore s(path, io);
        CHECK(s.load() == LoadState::Ok);
        CHECK_EQ(s.size(), 2);
    }
    /* a folder that cannot be written (not as root: root writes anywhere) */
    if (::geteuid() != 0) {
        ::chmod(path.c_str(), 0500);
        PlacesStore s(path, io);
        CHECK(s.load() == LoadState::Ok);
        CHECK(s.add(P("Nope", 1, 2)) == StoreResult::SaveFailed);
        CHECK_EQ(s.size(), 2);
        ::chmod(path.c_str(), 0700);
        CHECK(s.add(P("Now", 1, 2)) == StoreResult::Ok);
    }
    /* the folder names */
    ::setenv("DECKATLAS_PLACES_DIR", "/x/y", 1);
    CHECK_EQ(places_dir(), "/x/y");
    ::unsetenv("DECKATLAS_PLACES_DIR");
    ::setenv("XDG_DATA_HOME", "/xdg", 1);
    CHECK_EQ(places_dir(), "/xdg/cyberdeckzero/places");
    ::unsetenv("XDG_DATA_HOME");
    const char *old_home = std::getenv("HOME");
    const std::string saved_home = old_home ? old_home : "";
    ::setenv("HOME", "/home/t", 1);
    CHECK_EQ(places_dir(), "/home/t/.local/share/cyberdeckzero/places");
    if (old_home) ::setenv("HOME", saved_home.c_str(), 1);
    else ::unsetenv("HOME");
    test_remove_tree(dir);
}

void on_a_thread()
{
    FakeIo io;
    {
        PlacesStore s(kDir, io);
        s.load();
        ImportPlan plan;
        for (int i = 0; i < 1500; ++i) plan.add.push_back(P(("t" + std::to_string(i)).c_str(), 10 + i * 0.001, 20));
        s.apply_import(plan);
    }
    PlacesStore loaded(kDir, io);
    std::atomic<int> progress{0};
    LoadState st = LoadState::Missing;
    std::thread th([&] { st = loaded.load(&progress); });
    int seen = 0;
    while (progress.load() < 1500 && seen < 1000000) ++seen;                   /* a reader of the progress while it runs */
    th.join();
    CHECK(st == LoadState::Ok);
    CHECK_EQ(loaded.size(), 1500);
    CHECK_EQ(progress.load(), 1500);
    /* handed over by a move, as the app does */
    PlacesStore mine(kDir, io);
    mine = std::move(loaded);
    CHECK_EQ(mine.size(), 1500);
}

} // namespace

void test_places_store()
{
    basics();
    failures();
    limits();
    duplicates();
    ordering();
    on_disk();
    on_a_thread();
}
