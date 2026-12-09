/*
 * Deck Atlas tests, GPX tracks: the store. Saving and listing (newest first, ids, 200 limit), a folder read again, damaged and foreign
 * files, rename and delete (the one backup, failures that change nothing), export (one, all, no stick, no space, a part per 15 MB),
 * import (the preview counts, the duplicate rule, limits, the source file untouched), recovery of an autosave file, a real folder on
 * disk and a load on a thread.
 */
#include "check.hpp"
#include "fake_track_io.hpp"
#include "tracks_store.hpp"

#include <cmath>
#include <thread>
#include <unistd.h>

using namespace atlas;

namespace {

const char *kDir = "/t";
const double kStep = 6371000.0 * 3.14159265358979323846 / 180.0 / 1000.0;

std::int64_t T(const char *iso)
{
    std::int64_t t = 0;
    CHECK(parse_gpx_time(iso, t));
    return t;
}

/* a track of n points on a meridian, 0.001 degree apart, 10 s apart, from t0 */
Track mk(const char *name, std::int64_t t0, int n = 3, double lat0 = 12.3, bool timed = true)
{
    Track t;
    t.name = name;
    t.segs.resize(1);
    for (int i = 0; i < n; ++i) {
        TrackPoint p;
        p.lat = lat0 + 0.001 * i;
        p.lon = 65.4;
        p.has_time = timed;
        p.time = t0 + 10 * i;
        t.segs[0].pts.push_back(p);
    }
    t.recompute();
    return t;
}

std::string fixture(const char *name) { return test_read_file(test_app_dir() + "/tests/fixtures/tracks/" + name); }

void save_list()
{
    FakeTrackIo io;
    TracksStore s(kDir, io);
    LoadReport r = s.load();
    CHECK(r.no_folder);
    CHECK_EQ(s.size(), 0);
    const std::int64_t t0 = T("2026-12-08T10:00:00Z");
    CHECK_EQ(s.new_id(true, t0), "track-20261208-100000");
    CHECK_EQ(s.new_id(false, 0), "track-untimed");
    CHECK(s.save_track(mk("Old", t0 - 86400), s.new_id(true, t0 - 86400)) == TrackResult::Ok);
    CHECK(s.save_track(mk("New", t0 + 3600), s.new_id(true, t0 + 3600)) == TrackResult::Ok);
    CHECK(s.save_track(mk("Middle", t0), s.new_id(true, t0)) == TrackResult::Ok);
    CHECK_EQ(s.size(), 3);
    CHECK_EQ(s.list()[0].name, "New");
    CHECK_EQ(s.list()[1].name, "Middle");
    CHECK_EQ(s.list()[2].name, "Old");
    CHECK_EQ(s.list()[1].id, "track-20261208-100000");
    CHECK(io.files.count("/t/track-20261208-100000.gpx") == 1);
    CHECK_NEAR(s.list()[1].distance_m, 2 * kStep, 0.01);
    CHECK_EQ(s.list()[1].time_s, 20);
    CHECK_EQ(s.list()[1].points, 3);
    /* an id that is taken gets a number, on disk and as an autosave file */
    io.files["/t/track-20261208-110000.gpx.rec"] = "x";
    CHECK_EQ(s.new_id(true, t0), "track-20261208-100000-2");
    CHECK_EQ(s.new_id(true, t0 + 3600), "track-20261208-110000-2");
    /* a name is cleaned, an empty one becomes the auto name, nothing without points */
    CHECK(s.save_track(mk("  \t ", t0 + 7200), "a-1") == TrackResult::Ok);
    CHECK_EQ(s.find("a-1")->name, "Track 2026-12-08 12:00");
    CHECK(s.save_track(mk("x", t0, 0), "a-2") == TrackResult::Invalid);
    CHECK(s.save_track(mk("x", t0), "../evil") == TrackResult::Invalid);
    CHECK(s.save_track(mk("x", t0), "a-1") == TrackResult::Invalid);        /* the id is taken */
    CHECK(s.save_track(mk("untimed", 0, 2, 12.3, false), "a-3") == TrackResult::Ok);
    CHECK_EQ(s.list().back().name, "untimed");                               /* without a start time: last */
    /* the folder read again gives the same list */
    TracksStore s2(kDir, io);
    LoadReport r2 = s2.load();
    CHECK_EQ(r2.listed, 5);
    CHECK(!r2.no_folder);
    CHECK_EQ(s2.size(), s.size());
    for (int i = 0; i < s.size(); ++i) {
        CHECK_EQ(s2.list()[static_cast<std::size_t>(i)].id, s.list()[static_cast<std::size_t>(i)].id);
        CHECK_EQ(s2.list()[static_cast<std::size_t>(i)].name, s.list()[static_cast<std::size_t>(i)].name);
        CHECK_NEAR(s2.list()[static_cast<std::size_t>(i)].distance_m, s.list()[static_cast<std::size_t>(i)].distance_m, 0.5);
    }
    /* the whole track back, and a missing or a bad id */
    Track back;
    CHECK(s.load_track("track-20261208-100000", back) == TrackResult::Ok);
    CHECK_EQ(back.point_count(), 3);
    CHECK_EQ(back.name, "Middle");
    CHECK(s.load_track("nope", back) == TrackResult::NotFound);
    CHECK(s.load_track("a/b", back) == TrackResult::Invalid);
    /* a write that fails changes nothing, in memory or on disk */
    io.fail_write_of = "new-one";
    io.fail_with = IoError::DiskFull;
    CHECK(s.save_track(mk("Lost", t0), "new-one") == TrackResult::SaveFailed);
    CHECK(s.last_save_error() == SaveError::DiskFull);
    CHECK_EQ(s.size(), 5);
    CHECK(io.files.count("/t/new-one.gpx") == 0);
    io.fail_write_of.clear();
    /* a folder that cannot be made */
    io.fail_make_dirs = true;
    io.fail_with = IoError::NoDevice;
    TracksStore s3("/t3", io);
    CHECK(s3.save_track(mk("x", t0), "x") == TrackResult::SaveFailed);
    CHECK(s3.last_save_error() == SaveError::NoStick);
    /* no folder known at all */
    TracksStore s4("", io);
    CHECK(s4.load().no_folder);
    CHECK(s4.save_track(mk("x", t0), "x") == TrackResult::SaveFailed);
    CHECK(save_error_of(IoError::ReadOnly) == SaveError::CannotWrite);
    CHECK(save_error_of(IoError::None) == SaveError::None);
}

void limits()
{
    FakeTrackIo io;
    TracksStore s(kDir, io);
    s.load();
    const std::int64_t t0 = T("2026-01-01T00:00:00Z");
    for (int i = 0; i < kTracksMax; ++i) {
        Track t = mk("n", t0 + i * 100, 2);
        t.name = "Track " + std::to_string(i);
        CHECK(s.save_track(t, s.new_id(true, t0 + i * 100)) == TrackResult::Ok);
    }
    CHECK(s.full());
    CHECK_EQ(s.size(), 200);
    CHECK(s.save_track(mk("one more", t0), "more") == TrackResult::Full);
    CHECK(io.files.count("/t/more.gpx") == 0);
    /* a finished recording passes the limit: its points must not be lost */
    CHECK(s.save_track(mk("recorded", t0 + 999999), "rec", false) == TrackResult::Ok);
    CHECK_EQ(s.size(), 201);
    CHECK_EQ(s.list()[0].name, "recorded");
    /* a track over 100,000 points is refused */
    Track big;
    big.segs.resize(1);
    big.segs[0].pts.resize(kTrackPointsMax + 1);
    CHECK(s.save_track(big, "big", false) == TrackResult::TooLong);
    /* the list reads all 201 files */
    TracksStore s2(kDir, io);
    CHECK_EQ(s2.load().listed, 201);
    CHECK_EQ(s2.list()[0].name, "recorded");
    CHECK_EQ(s2.list()[1].name, "Track 199");
    /* the list's own cap */
    FakeTrackIo io2;
    io2.dirs.insert("/c");
    for (int i = 0; i < kTracksListCap + 5; ++i) io2.files["/c/f" + std::to_string(100000 + i) + ".gpx"] = write_track_gpx(mk("n", t0 + i, 2));
    TracksStore s3("/c", io2);
    LoadReport r = s3.load();
    CHECK_EQ(r.listed, kTracksListCap);
    CHECK_EQ(r.not_listed, 5);
}

void foreign_files()
{
    FakeTrackIo io;
    io.dirs.insert(kDir);
    const std::int64_t t0 = T("2026-12-08T10:00:00Z");
    io.files["/t/good.gpx"] = write_track_gpx(mk("Good", t0));
    io.files["/t/broken.gpx"] = fixture("damaged.gpx");
    io.files["/t/places.gpx"] = test_read_file(test_app_dir() + "/tests/fixtures/places/golden-write.gpx");   /* waypoints only */
    io.files["/t/routes.gpx"] = fixture("routes-only.gpx");
    io.files["/t/two.gpx"] = fixture("cjk-names.gpx");
    io.files["/t/notes.txt"] = "hello";
    io.files["/t/last-deleted.gpx.bak"] = write_track_gpx(mk("Bak", t0));
    io.files["/t/x.gpx.rec"] = "<gpx>";
    io.files["/t/x.gpx.damaged"] = "old damage";
    io.files["/t/unreadable.gpx"] = write_track_gpx(mk("Un", t0));
    io.fail_read_of = "unreadable";
    TracksStore s(kDir, io);
    LoadReport r = s.load();
    CHECK_EQ(r.listed, 2);                                   /* good and two */
    CHECK_EQ(static_cast<int>(r.damaged.size()), 1);
    CHECK_EQ(r.damaged[0], "broken");
    CHECK_EQ(r.unreadable, 1);
    CHECK_EQ(r.not_tracks, 2);
    /* the damaged file is moved, not deleted: its bytes are kept, the others are untouched */
    CHECK(io.files.count("/t/broken.gpx") == 0);
    CHECK_EQ(io.files["/t/broken.gpx.damaged"], fixture("damaged.gpx"));
    CHECK(io.files.count("/t/places.gpx") == 1);
    CHECK(io.files.count("/t/routes.gpx") == 1);
    CHECK(io.files.count("/t/unreadable.gpx") == 1);
    CHECK(io.files.count("/t/last-deleted.gpx.bak") == 1);
    /* a file with two tracks is listed as its first, and says it holds another */
    const TrackInfo *two = s.find("two");
    CHECK(two != nullptr);
    if (two) {
        CHECK_EQ(two->name, "朝の散歩 公園");
        CHECK_EQ(two->extra_tracks, 1);
    }
    /* a file that is too big stays where it is */
    FakeTrackIo io2;
    io2.dirs.insert("/b");
    io2.files["/b/huge.gpx"] = std::string(kGpxMaxBytes + 10, ' ');
    TracksStore s2("/b", io2);
    CHECK_EQ(s2.load().unreadable, 1);
    CHECK_EQ(s2.size(), 0);
    /* a folder that cannot be listed but exists */
    FakeTrackIo io3;
    io3.dirs.insert("/l");
    io3.fail_list = true;
    TracksStore s3("/l", io3);
    LoadReport r3 = s3.load();
    CHECK(r3.folder_unreadable);
    CHECK(!r3.no_folder);
}

void rename_delete()
{
    FakeTrackIo io;
    TracksStore s(kDir, io);
    s.load();
    const std::int64_t t0 = T("2026-12-08T10:00:00Z");
    CHECK(s.save_track(mk("First", t0), "first") == TrackResult::Ok);
    CHECK(s.save_track(mk("Second", t0 + 100), "second") == TrackResult::Ok);
    CHECK(s.rename("first", "  Morning walk  ") == TrackResult::Ok);
    CHECK_EQ(s.find("first")->name, "Morning walk");
    Track t;
    CHECK(s.load_track("first", t) == TrackResult::Ok);
    CHECK_EQ(t.name, "Morning walk");
    CHECK_EQ(t.point_count(), 3);
    CHECK(s.rename("first", " \t ") == TrackResult::Invalid);
    CHECK(s.rename("zzz", "x") == TrackResult::NotFound);
    CHECK(s.rename("first", "朝の散歩 公園") == TrackResult::Ok);
    CHECK_EQ(TracksStore(kDir, io).load().listed, 2);
    /* a rename that cannot be written changes nothing */
    const std::string before = io.files["/t/first.gpx"];
    io.fail_write_of = "first.gpx";
    CHECK(s.rename("first", "Lost") == TrackResult::SaveFailed);
    CHECK_EQ(s.find("first")->name, "朝の散歩 公園");
    CHECK_EQ(io.files["/t/first.gpx"], before);
    io.fail_write_of.clear();
    /* a file with two tracks keeps both when renamed */
    io.files["/t/pair.gpx"] = fixture("cjk-names.gpx");
    TracksStore p(kDir, io);
    p.load();
    CHECK(p.rename("pair", "Renamed first") == TrackResult::Ok);
    TracksGpxResult g = parse_tracks_gpx(io.files["/t/pair.gpx"]);
    CHECK_EQ(g.trk_total, 2);
    CHECK_EQ(g.tracks[0].track.name, "Renamed first");
    CHECK_EQ(g.tracks[1].track.name, "咖啡馆环线 & 老城区");
    /* delete: the backup is the file as it was; the next delete replaces it */
    const std::string second = io.files["/t/second.gpx"];
    CHECK(s.remove("second") == TrackResult::Ok);
    CHECK(s.last_backup_ok());
    CHECK(io.files.count("/t/second.gpx") == 0);
    CHECK_EQ(io.files["/t/last-deleted.gpx.bak"], second);
    CHECK(s.find("second") == nullptr);
    CHECK(s.remove("second") == TrackResult::NotFound);
    const std::string firstnow = io.files["/t/first.gpx"];
    CHECK(s.remove("first") == TrackResult::Ok);
    CHECK_EQ(io.files["/t/last-deleted.gpx.bak"], firstnow);
    CHECK_EQ(s.size(), 0);
    /* a delete that cannot remove the file: the track stays */
    CHECK(s.save_track(mk("Stay", t0), "stay") == TrackResult::Ok);
    io.fail_remove_of = "stay.gpx";
    CHECK(s.remove("stay") == TrackResult::SaveFailed);
    CHECK(s.find("stay") != nullptr);
    CHECK(io.files.count("/t/stay.gpx") == 1);
    io.fail_remove_of.clear();
    /* a full disk must not stop the user from freeing space: the backup is best effort */
    io.fail_write_of = "last-deleted";
    CHECK(s.remove("stay") == TrackResult::Ok);
    CHECK(!s.last_backup_ok());
    CHECK(io.files.count("/t/stay.gpx") == 0);
    /* the backup of a track that never became a file */
    io.fail_write_of.clear();
    CHECK(s.backup_text("<gpx/>"));
    CHECK_EQ(io.files["/t/last-deleted.gpx.bak"], "<gpx/>");
}

void export_all_and_one()
{
    FakeTrackIo io;
    TracksStore s(kDir, io);
    s.load();
    const std::int64_t t0 = T("2026-12-08T10:00:00Z");
    CHECK(s.save_track(mk("Harbour loop", t0), "a") == TrackResult::Ok);
    CHECK(s.save_track(mk("朝の散歩", t0 + 100), "b") == TrackResult::Ok);
    CHECK(s.save_track(mk("Third", t0 + 200), "c") == TrackResult::Ok);
    const std::int64_t now = T("2026-12-09T08:00:00Z");
    /* no stick */
    ExportOutcome o = s.export_tracks({"a"}, "/stick", now);
    CHECK(o.error == ExportError::NoStick);
    CHECK(o.save_error == SaveError::NoStick);
    CHECK(io.files.count("/stick/harbour-loop.gpx") == 0);
    CHECK(s.export_tracks({}, "/stick", now).error == ExportError::Nothing);
    io.dirs.insert("/stick");
    /* one track: a file named after it, readable as GPX, the same numbers */
    o = s.export_tracks({"a"}, "/stick", now);
    CHECK(o.ok());
    CHECK_EQ(o.tracks, 1);
    CHECK_EQ(static_cast<int>(o.files.size()), 1);
    CHECK_EQ(o.files[0], "harbour-loop.gpx");
    TracksGpxResult g = parse_tracks_gpx(io.files["/stick/harbour-loop.gpx"]);
    CHECK(g.ok());
    CHECK_EQ(g.trk_total, 1);
    CHECK_EQ(g.tracks[0].track.name, "Harbour loop");
    CHECK_NEAR(g.tracks[0].track.stats.distance_m, 2 * kStep, 0.01);
    /* the same again does not overwrite */
    o = s.export_tracks({"a"}, "/stick", now);
    CHECK_EQ(o.files[0], "harbour-loop-2.gpx");
    /* a CJK name stays in the file name */
    o = s.export_tracks({"b"}, "/stick", now);
    CHECK_EQ(o.files[0], "朝の散歩.gpx");
    /* all: one GPX with many trk, the list's order (newest first) */
    o = s.export_all("/stick", now);
    CHECK(o.ok());
    CHECK_EQ(o.tracks, 3);
    CHECK_EQ(o.files[0], "tracks-2026-12-09.gpx");
    g = parse_tracks_gpx(io.files["/stick/tracks-2026-12-09.gpx"]);
    CHECK_EQ(g.trk_total, 3);
    CHECK_EQ(g.tracks[0].track.name, "Third");
    CHECK_EQ(g.tracks[2].track.name, "Harbour loop");
    /* a stick that is full: nothing is written, the page gets the numbers */
    io.has_free = true;
    io.free = 400;
    const int before = static_cast<int>(io.files.size());
    o = s.export_all("/stick", now);
    CHECK(o.error == ExportError::NoSpace);
    CHECK(o.needed > 400);
    CHECK_EQ(o.free, static_cast<std::uint64_t>(400));
    CHECK_EQ(static_cast<int>(io.files.size()), before);
    /* a write that fails with the disk full, with a stick pulled out, or for another reason */
    io.has_free = false;
    io.fail_write_of = "/stick/";
    io.fail_with = IoError::DiskFull;
    CHECK(s.export_all("/stick", now).error == ExportError::NoSpace);
    io.fail_with = IoError::NoDevice;
    o = s.export_all("/stick", now);
    CHECK(o.error == ExportError::NoStick);
    io.fail_with = IoError::ReadOnly;
    o = s.export_all("/stick", now);
    CHECK(o.error == ExportError::CannotWrite);
    CHECK(o.save_error == SaveError::CannotWrite);
    io.fail_write_of.clear();
    /* the source tracks were never touched */
    CHECK_EQ(TracksStore(kDir, io).load().listed, 3);
}

Track long_track(const char *name, std::int64_t t0)
{
    Track t;
    t.name = name;
    t.segs.resize(1);
    for (int i = 0; i < kTrackPointsMax; ++i) {
        TrackPoint p;
        p.lat = 10.0 + 0.00001 * i;
        p.lon = 65.4;
        p.has_ele = true;
        p.ele = 5.0;
        p.has_time = true;
        p.time = t0 + i * 5;
        t.segs[0].pts.push_back(p);
    }
    t.recompute();
    return t;
}

void export_parts()
{
    /* two tracks of 100,000 points are about 10 MB each: one export file would pass the 16 MB the reader takes, so there are two */
    FakeTrackIo io;
    TracksStore s(kDir, io);
    s.load();
    const std::int64_t t0 = T("2026-12-08T10:00:00Z");
    CHECK(s.save_track(long_track("Long one", t0), "l1") == TrackResult::Ok);
    CHECK(s.save_track(long_track("Long two", t0 + 1000000), "l2") == TrackResult::Ok);
    CHECK(io.files["/t/l1.gpx"].size() > 9u * 1024 * 1024);
    CHECK(io.files["/t/l1.gpx"].size() < 12u * 1024 * 1024);
    io.dirs.insert("/stick");
    ExportOutcome o = s.export_all("/stick", T("2026-12-09T08:00:00Z"));
    CHECK(o.ok());
    CHECK_EQ(o.tracks, 2);
    CHECK_EQ(static_cast<int>(o.files.size()), 2);
    CHECK_EQ(o.files[0], "tracks-2026-12-09.gpx");
    CHECK_EQ(o.files[1], "tracks-2026-12-09-part2.gpx");
    for (const std::string &f : o.files) {
        CHECK(io.files["/stick/" + f].size() <= kGpxMaxBytes);
        TracksParseOptions opt;
        opt.keep_points = false;
        CHECK(parse_tracks_gpx(io.files["/stick/" + f], opt).ok());
    }
    /* each track is read back whole by the reader (100,000 points is allowed) */
    Track t;
    CHECK(s.load_track("l1", t) == TrackResult::Ok);
    CHECK_EQ(t.point_count(), kTrackPointsMax);
}

void import_plan()
{
    FakeTrackIo io;
    TracksStore s(kDir, io);
    s.load();
    io.files["/in/preview.gpx"] = fixture("preview.gpx");
    const std::string src = io.files["/in/preview.gpx"];
    const int writes0 = io.writes;
    TracksGpxResult f = TracksStore::read_file(io, "/in/preview.gpx");
    CHECK(f.ok());
    TracksImportPlan plan = s.plan_import(f);
    CHECK_EQ(plan.total, 4);
    CHECK_EQ(static_cast<int>(plan.add.size()), 3);
    CHECK_EQ(plan.no_points, 1);
    CHECK_EQ(plan.already_here, 0);
    CHECK_EQ(plan.too_long, 0);
    CHECK_EQ(plan.over_limit, 0);
    CHECK_EQ(plan.skipped(), 1);
    CHECK_EQ(plan.routes_ignored, 1);
    CHECK_EQ(plan.waypoints_ignored, 1);
    CHECK_EQ(plan.add[0].name, "Preview one");
    /* planning writes nothing */
    CHECK_EQ(static_cast<int>(io.files.size()), 1);
    int written = -1;
    CHECK(s.apply_import(plan, &written) == TrackResult::Ok);
    CHECK_EQ(written, 3);
    CHECK_EQ(s.size(), 3);
    /* the source file is untouched: no write at all happened to it */
    CHECK_EQ(io.files["/in/preview.gpx"], src);
    CHECK_EQ(io.writes - writes0, 3);
    /* the same file again: everything is already here, the track without a time too (same name and point count) */
    TracksImportPlan again = s.plan_import(f);
    CHECK_EQ(static_cast<int>(again.add.size()), 0);
    CHECK_EQ(again.already_here, 3);
    CHECK_EQ(again.no_points, 1);
    /* an exported track comes back as already here */
    io.dirs.insert("/stick");
    CHECK(s.export_all("/stick", T("2026-12-09T08:00:00Z")).ok());
    TracksGpxResult ex = TracksStore::read_file(io, "/stick/tracks-2026-12-09.gpx");
    TracksImportPlan back = s.plan_import(ex);
    CHECK_EQ(back.already_here, 3);
    CHECK_EQ(static_cast<int>(back.add.size()), 0);
    /* same name with another start time is a new track; same start with another name too; the name compares without ASCII case */
    Track a = mk("preview ONE", T("2026-11-01T08:00:00Z"), 2);
    Track b = mk("Preview one", T("2026-11-05T08:00:00Z"), 2);
    Track c = mk("Other name", T("2026-11-01T08:00:00Z"), 2);
    TracksGpxResult three = parse_tracks_gpx(write_tracks_gpx({a, b, c}));
    TracksImportPlan p3 = s.plan_import(three);
    CHECK_EQ(p3.already_here, 1);
    CHECK_EQ(static_cast<int>(p3.add.size()), 2);
    CHECK_EQ(p3.add[0].name, "Preview one");
    /* a duplicate inside the file counts too */
    TracksGpxResult dup = parse_tracks_gpx(write_tracks_gpx({mk("Twin", 1000), mk("Twin", 1000)}));
    TracksImportPlan pd = s.plan_import(dup);
    CHECK_EQ(static_cast<int>(pd.add.size()), 1);
    CHECK_EQ(pd.already_here, 1);
    /* nameless tracks: "Track <start>" or "Track <n>" */
    TracksGpxResult nl = parse_tracks_gpx("<gpx><trk><trkseg><trkpt lat='1' lon='2'><time>2026-12-08T14:32:07Z</time></trkpt></trkseg></trk>"
                                          "<trk><trkseg><trkpt lat='1' lon='2'/></trkseg></trk></gpx>");
    TracksImportPlan pn = s.plan_import(nl);
    CHECK_EQ(pn.add[0].name, "Track 2026-12-08 14:32");
    CHECK_EQ(pn.add[1].name, "Track 2");
    /* a file of foreign kinds */
    TracksGpxResult none = TracksStore::read_file(io, "/in/nothing.gpx");
    CHECK(none.error == TracksFileError::CannotRead);
    io.files["/in/routes.gpx"] = fixture("routes-only.gpx");
    CHECK(TracksStore::read_file(io, "/in/routes.gpx").error == TracksFileError::NoTracks);
    io.files["/in/bad.gpx"] = fixture("damaged.gpx");
    CHECK(TracksStore::read_file(io, "/in/bad.gpx").error == TracksFileError::CannotRead);
    io.files["/in/huge.gpx"] = std::string(kGpxMaxBytes + 1, ' ');
    CHECK(TracksStore::read_file(io, "/in/huge.gpx").error == TracksFileError::TooBig);
    CHECK_EQ(io.files["/in/huge.gpx"].size(), kGpxMaxBytes + 1);
    /* a track over 100,000 points: Too long */
    Track lg = long_track("Huge", T("2026-12-01T00:00:00Z"));
    lg.segs[0].pts.push_back(lg.segs[0].pts.back());
    io.files["/in/long.gpx"] = write_track_gpx(lg);
    TracksImportPlan pl = s.plan_import(TracksStore::read_file(io, "/in/long.gpx"));
    CHECK_EQ(pl.too_long, 1);
    CHECK_EQ(static_cast<int>(pl.add.size()), 0);
}

void import_limits()
{
    FakeTrackIo io;
    TracksStore s(kDir, io);
    s.load();
    const std::int64_t t0 = T("2026-01-01T00:00:00Z");
    for (int i = 0; i < kTracksMax - 1; ++i) {
        Track t = mk("n", t0 + i * 100, 2);
        t.name = "Own " + std::to_string(i);
        CHECK(s.save_track(t, s.new_id(true, t0 + i * 100)) == TrackResult::Ok);
    }
    CHECK_EQ(s.size(), 199);
    TracksGpxResult f = parse_tracks_gpx(write_tracks_gpx({mk("In 1", 5000000), mk("In 2", 5000100), mk("In 3", 5000200)}));
    TracksImportPlan plan = s.plan_import(f);
    CHECK_EQ(static_cast<int>(plan.add.size()), 1);
    CHECK_EQ(plan.over_limit, 2);
    int written = 0;
    CHECK(s.apply_import(plan, &written) == TrackResult::Ok);
    CHECK_EQ(written, 1);
    CHECK(s.full());
    TracksImportPlan none = s.plan_import(f);
    CHECK_EQ(static_cast<int>(none.add.size()), 0);
    CHECK_EQ(none.already_here, 1);
    CHECK_EQ(none.over_limit, 2);
    /* the tracks beyond what a read keeps count as over the limit */
    std::string many = "<gpx>";
    for (int i = 0; i < kTracksParseKeep + 7; ++i) many += "<trk><name>t" + std::to_string(i) + "</name><trkseg><trkpt lat='1' lon='2'/></trkseg></trk>";
    many += "</gpx>";
    FakeTrackIo io2;
    TracksStore e("/e", io2);
    e.load();
    TracksImportPlan pm = e.plan_import(parse_tracks_gpx(many));
    CHECK_EQ(static_cast<int>(pm.add.size()), kTracksMax);
    CHECK_EQ(pm.over_limit, kTracksParseKeep + 7 - kTracksMax);
    /* a save that fails half way: the ones written stay, the count says how many */
    FakeTrackIo io3;
    TracksStore h("/h", io3);
    h.load();
    TracksGpxResult three = parse_tracks_gpx(write_tracks_gpx({mk("H1", 1000), mk("H2", 2000), mk("H3", 3000)}));
    TracksImportPlan ph = h.plan_import(three);
    io3.fail_write_of = "19700101-003320";   /* the second track's id */
    io3.fail_with = IoError::DiskFull;
    written = -1;
    CHECK(h.apply_import(ph, &written) == TrackResult::SaveFailed);
    CHECK_EQ(written, 1);
    CHECK_EQ(h.size(), 1);
    CHECK(h.last_save_error() == SaveError::DiskFull);
}

void recovery_rules()
{
    FakeTrackIo io;
    io.dirs.insert(kDir);
    const std::int64_t t0 = T("2026-12-08T10:00:00Z");
    Track t = mk("Recovered one", t0, 4);
    const std::string full = write_track_gpx(t);
    const std::string rec_text = full.substr(0, full.rfind("    </trkseg>"));            /* the autosave file: never closed */
    io.files["/t/r1.gpx.rec"] = rec_text;
    io.files["/t/r2.gpx.rec"] = tracks_gpx_head() + track_open_xml("No points yet") + "    <trkseg>\n";
    io.files["/t/r3.gpx.rec"] = "<?xml version=\"1.0\" enc";                              /* cut in the header */
    io.files["/t/r4.gpx.rec"] = rec_text;                                                 /* its track file exists: the save finished */
    io.files["/t/r4.gpx"] = full;
    io.files["/t/r5.gpx.rec"] = rec_text;
    io.fail_read_of = "r5";                                                               /* cannot be read: left alone */
    TracksStore s(kDir, io);
    s.load();
    std::vector<RecoverInfo> rec = s.recoverable();
    CHECK_EQ(static_cast<int>(rec.size()), 1);
    CHECK_EQ(rec[0].id, "r1");
    CHECK_EQ(rec[0].name, "Recovered one");
    CHECK_EQ(rec[0].points, 4);
    CHECK_NEAR(rec[0].distance_m, 3 * kStep, 0.01);
    CHECK_EQ(rec[0].time_s, 30);
    CHECK_EQ(rec[0].start_time, t0);
    CHECK(io.files.count("/t/r2.gpx.rec") == 0);        /* nothing in it: removed */
    CHECK(io.files.count("/t/r3.gpx.rec") == 0);
    CHECK(io.files.count("/t/r4.gpx.rec") == 0);        /* already saved: removed */
    CHECK(io.files.count("/t/r5.gpx.rec") == 1);
    CHECK(s.recoverable("r1").empty());                  /* the recording of this run is not offered */
    io.fail_read_of.clear();
    /* keep: it becomes a real track, the autosave file goes */
    CHECK(s.keep_recovered("r1") == TrackResult::Ok);
    CHECK(io.files.count("/t/r1.gpx.rec") == 0);
    CHECK(io.files.count("/t/r1.gpx") == 1);
    CHECK(s.find("r1") != nullptr);
    CHECK_EQ(s.find("r1")->points, 4);
    CHECK(parse_tracks_gpx(io.files["/t/r1.gpx"]).ok());
    CHECK(s.keep_recovered("r1") == TrackResult::Ok);    /* again: nothing to do */
    CHECK(s.keep_recovered("none") == TrackResult::NotFound);
    /* discard: the one backup, then it is gone */
    CHECK(s.discard_recovered("r5") == TrackResult::Ok);
    CHECK(io.files.count("/t/r5.gpx.rec") == 0);
    TracksGpxResult bak = parse_tracks_gpx(io.files["/t/last-deleted.gpx.bak"]);
    CHECK(bak.ok());
    CHECK_EQ(bak.tracks[0].points_total, 4);
    CHECK_EQ(bak.tracks[0].track.name, "Recovered one");
    CHECK(s.discard_recovered("r5") == TrackResult::NotFound);
    /* keep when the list is full: the autosave file stays */
    FakeTrackIo io2;
    io2.dirs.insert(kDir);
    TracksStore f(kDir, io2);
    f.load();
    for (int i = 0; i < kTracksMax; ++i) CHECK(f.save_track(mk("n", t0 + i * 100, 2), "f" + std::to_string(i)) == TrackResult::Ok);
    io2.files["/t/late.gpx.rec"] = rec_text;
    CHECK(f.keep_recovered("late") == TrackResult::Full);
    CHECK(io2.files.count("/t/late.gpx.rec") == 1);
    /* newest first */
    FakeTrackIo io3;
    io3.dirs.insert(kDir);
    io3.files["/t/o.gpx.rec"] = write_track_gpx(mk("Older", t0, 2));
    io3.files["/t/n.gpx.rec"] = write_track_gpx(mk("Newer", t0 + 9999, 2));
    TracksStore g(kDir, io3);
    std::vector<RecoverInfo> two = g.recoverable();
    CHECK_EQ(static_cast<int>(two.size()), 2);
    CHECK_EQ(two[0].name, "Newer");
}

void real_folder()
{
    const std::string base = test_temp_dir();
    CHECK(!base.empty());
    const std::string dir = base + "/cyberdeckzero/tracks";
    PosixTrackIo io;
    const std::int64_t t0 = T("2026-12-08T10:00:00Z");
    {
        TracksStore s(dir, io);
        CHECK(s.load().no_folder);
        CHECK(s.save_track(mk("On disk", t0), "disk-1") == TrackResult::Ok);
        CHECK(s.save_track(mk("朝の散歩", t0 + 50), "disk-2") == TrackResult::Ok);
        CHECK(io.exists(dir + "/disk-1.gpx"));
        CHECK(!io.exists(dir + "/disk-1.gpx.tmp"));
        CHECK(s.rename("disk-1", "Renamed") == TrackResult::Ok);
        CHECK(s.remove("disk-2") == TrackResult::Ok);
        CHECK(io.exists(dir + "/last-deleted.gpx.bak"));
        CHECK(!io.exists(dir + "/disk-2.gpx"));
    }
    TracksStore s(dir, io);
    LoadReport r = s.load();
    CHECK_EQ(r.listed, 1);
    CHECK_EQ(s.list()[0].name, "Renamed");
    /* append, size, remove, rename, free space, a missing folder */
    CHECK(io.append(dir + "/x.gpx.rec", "ab"));
    CHECK(io.append(dir + "/x.gpx.rec", "cd"));
    std::string text;
    CHECK(io.read(dir + "/x.gpx.rec", text, 100));
    CHECK_EQ(text, "abcd");
    std::uint64_t n = 0;
    CHECK(io.file_size(dir + "/x.gpx.rec", n));
    CHECK_EQ(n, static_cast<std::uint64_t>(4));
    CHECK(!io.file_size(dir + "/nope", n));
    CHECK(io.rename_file(dir + "/x.gpx.rec", dir + "/y.gpx.rec"));
    CHECK(!io.exists(dir + "/x.gpx.rec"));
    std::vector<std::string> names;
    CHECK(io.list(dir, names));
    CHECK(std::find(names.begin(), names.end(), "y.gpx.rec") != names.end());
    CHECK(io.remove(dir + "/y.gpx.rec"));
    CHECK(io.remove(dir + "/y.gpx.rec"));                  /* already gone is fine */
    std::uint64_t fb = 0;
    CHECK(io.free_bytes(dir, fb));
    CHECK(fb > 0);
    CHECK(!io.list(dir + "/missing", names));
    CHECK(io.last_error() == IoError::NoDevice);           /* ENOENT: the folder (a stick) is not there */
    CHECK(!io.write_atomic("/proc/deck-atlas-nope/x.gpx", "x"));
    CHECK(save_error_of(io.last_error()) != SaveError::None);
    /* a power loss: a temporary file left behind is no track */
    CHECK(io.append(dir + "/left.gpx.tmp", "junk"));
    TracksStore s2(dir, io);
    CHECK_EQ(s2.load().listed, 1);
    /* a load on a thread, then handed over */
    TracksStore moved(dir, io);
    std::thread th([&] { moved.load(); });
    th.join();
    CHECK_EQ(moved.size(), 1);
    TracksStore owner = std::move(moved);
    CHECK_EQ(owner.list()[0].name, "Renamed");
    test_remove_tree(base);
    CHECK(!tracks_dir().empty() || std::getenv("HOME") == nullptr);
}

} // namespace

void test_tracks_store()
{
    save_list();
    limits();
    foreign_files();
    rename_delete();
    export_all_and_one();
    export_parts();
    import_plan();
    import_limits();
    recovery_rules();
    real_folder();
}
