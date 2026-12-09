/*
 * Deck Atlas tests, GPX tracks: the recorder. Start and its refusals, the point policy (walking, driving, standing still), the fix gap
 * and the new segment, pause, resume and leaving the front, the 30 s autosave file, a save that fails and works again, Stop (save,
 * discard, a save that fails), the 100,000 point end, a power loss cut at every byte of the autosave file, and the sample from the
 * position source's status.
 */
#include "check.hpp"
#include "fake_track_io.hpp"
#include "tracks_recorder.hpp"

#include <cmath>

using namespace atlas;

namespace {

const char *kDir = "/t";
const double kMPerDeg = 6371000.0 * 3.14159265358979323846 / 180.0; /* 111194.9266 m per degree of latitude */
const std::int64_t kUtc0 = 1796724000;                               /* 2026-12-08T10:00:00Z */

std::int64_t T(const char *iso)
{
    std::int64_t t = 0;
    CHECK(parse_gpx_time(iso, t));
    return t;
}

/* a fix at second `s` of the run, `north` metres north of the start, arriving when the clock says s * 1000 + 100000 */
RecSample S(double s, double north = 0, double east = 0)
{
    RecSample r;
    r.mono_ms = static_cast<std::int64_t>(s * 1000) + 100000;
    r.gps_on = true;
    r.has_fix = true;
    r.fix_ms = r.mono_ms;
    r.lat = 12.3 + north / kMPerDeg;
    r.lon = 65.4 + east / (kMPerDeg * std::cos(12.3 * 3.14159265358979323846 / 180.0));
    r.has_alt = true;
    r.alt = 50.0;
    r.has_utc = true;
    r.utc = kUtc0 + static_cast<std::int64_t>(s);
    return r;
}

/* no new fix: the clock moves, the position source still holds the fix of second `fix_s` */
RecSample Stale(double now_s, double fix_s, double north = 0)
{
    RecSample r = S(fix_s, north);
    r.mono_ms = static_cast<std::int64_t>(now_s * 1000) + 100000;
    return r;
}

struct Rig {
    FakeTrackIo io;
    TracksStore store;
    Recorder rec;
    Rig() : store(kDir, io), rec(store) { store.load(); }
    /* one fix per second from `from` to `to` (inclusive), moving `mps` metres per second north */
    void walk(int from, int to, double mps, double north0 = 0)
    {
        for (int s = from; s <= to; ++s) rec.feed(S(s, north0 + mps * (s - from)));
    }
};

int count_kind(const std::vector<RecEvent> &ev, RecEventKind k)
{
    int n = 0;
    for (const RecEvent &e : ev)
        if (e.kind == k) ++n;
    return n;
}

void start_and_refusals()
{
    Rig r;
    RecSample s = S(0);
    s.gps_on = false;
    CHECK(r.rec.start(s) == StartRefusal::GpsOff);
    s = S(0);
    s.has_fix = false;
    CHECK(r.rec.start(s) == StartRefusal::WaitingForFix);
    s = Stale(11, 0);                                       /* the fix is 11 s old */
    CHECK(r.rec.start(s) == StartRefusal::OldFix);
    CHECK(!r.rec.active());
    CHECK(r.rec.state() == RecState::Idle);
    CHECK(r.io.files.empty());
    /* a store without a folder, and a full one */
    FakeTrackIo io2;
    TracksStore nodir("", io2);
    Recorder rn(nodir);
    CHECK(rn.start(S(0)) == StartRefusal::NoFolder);
    Rig full;
    for (int i = 0; i < kTracksMax; ++i) {
        Track t;
        t.name = "n";
        t.segs.resize(1);
        t.segs[0].pts.resize(1);
        CHECK(full.store.save_track(t, "t" + std::to_string(i)) == TrackResult::Ok);
    }
    CHECK(full.rec.start(S(0)) == StartRefusal::TracksFull);
    /* a start */
    CHECK(r.rec.start(Stale(10, 0)) == StartRefusal::None);
    CHECK(r.rec.state() == RecState::Recording);
    CHECK(r.rec.start(S(1)) == StartRefusal::AlreadyRecording);
    CHECK_EQ(r.rec.track().name, "Track 2026-12-08 10:00");
    CHECK_EQ(r.rec.id(), "track-20261208-100000");
    CHECK_EQ(r.rec.track().point_count(), 1);
    CHECK_EQ(count_kind(r.rec.take_events(), RecEventKind::Started), 1);
    /* the first point is on disk at once: a valid prefix of a GPX file */
    const std::string rec = r.io.files["/t/track-20261208-100000.gpx.rec"];
    CHECK(!rec.empty());
    TracksParseOptions o;
    o.salvage = true;
    TracksGpxResult g = parse_tracks_gpx(rec, o);
    CHECK(g.ok());
    CHECK_EQ(g.tracks[0].points_total, 1);
    CHECK_EQ(g.tracks[0].track.name, "Track 2026-12-08 10:00");
    CHECK_EQ(r.rec.unsaved_points(), 0);
    CHECK(r.rec.since_save_ms(100000) == 0);
    /* a source that gave no date: the wall clock less the fix's age */
    GpsStatus st;
    st.kind = GpsStatus::Kind::Fix3D;
    st.fix.kind = 3;
    st.fix.lat = 12.31;
    st.fix.lon = 65.41;
    st.fix.has_alt = true;
    st.fix.alt_m = 7;
    st.fix.fix_ms = 98000;
    RecSample a = sample_from_status(st, 100000, kUtc0);
    CHECK(a.gps_on && a.has_fix && a.has_utc);
    CHECK_EQ(a.utc, kUtc0 - 2);
    CHECK_EQ(a.fix_ms, 98000);
    CHECK_NEAR(a.alt, 7, 0);
    st.fix.utc = "2026-12-08T10:00:05Z";
    CHECK_EQ(sample_from_status(st, 100000, kUtc0).utc, T("2026-12-08T10:00:05Z"));
    st.fix.utc.clear();
    st.kind = GpsStatus::Kind::Searching;
    CHECK(!sample_from_status(st, 100000, kUtc0).has_fix);
    CHECK(sample_from_status(st, 100000, kUtc0).gps_on);
    st.kind = GpsStatus::Kind::Off;
    CHECK(!sample_from_status(st, 100000, kUtc0).gps_on);
    st.kind = GpsStatus::Kind::Fix2D;
    st.stale = true;
    CHECK(sample_from_status(st, 100000, 0).has_fix);       /* stale: still a fix, the age says it is old */
    CHECK(!sample_from_status(st, 100000, 0).has_utc);
}

void point_policy()
{
    /* walking at 1.5 m/s with a fix every second: 7.5 m in 5 s is above the 3 m floor, so a point every 5 s */
    {
        Rig r;
        CHECK(r.rec.start(S(0, 0)) == StartRefusal::None);
        r.walk(1, 60, 1.5, 1.5);
        CHECK_EQ(r.rec.track().point_count(), 13);          /* 0, 5, 10 ... 60 */
        const TrackPoint &p = r.rec.track().segs[0].pts[1];
        CHECK_EQ(p.time - kUtc0, 5);
        CHECK(p.has_ele);
        CHECK_NEAR(r.rec.stats().distance_m, 90.0, 0.5);
        CHECK_EQ(r.rec.stats().segments, 1);
    }
    /* driving at 15 m/s: 10 m is passed at the next fix, a point at every fix */
    {
        Rig r;
        CHECK(r.rec.start(S(0, 0)) == StartRefusal::None);
        r.walk(1, 60, 15, 15);
        CHECK_EQ(r.rec.track().point_count(), 61);
    }
    /* 7 m/s: 7 m after 1 s is under 10, 14 m after 2 s is over: a point every 2 s */
    {
        Rig r;
        CHECK(r.rec.start(S(0, 0)) == StartRefusal::None);
        r.walk(1, 60, 7, 7);
        CHECK_EQ(r.rec.track().point_count(), 31);
    }
    /* 0.51 m/s: 3 m is reached after 6 s */
    {
        Rig r;
        CHECK(r.rec.start(S(0, 0)) == StartRefusal::None);
        r.walk(1, 60, 0.51, 0.51);
        CHECK_EQ(r.rec.track().point_count(), 11);          /* 0, 6, 12 ... 60 */
    }
    /* standing still: a metre of jitter for a minute writes nothing; the first step after the rest is a point at once */
    {
        Rig r;
        CHECK(r.rec.start(S(0, 0)) == StartRefusal::None);
        for (int s = 1; s <= 60; ++s) r.rec.feed(S(s, (s % 2) ? 1.0 : -1.0, (s % 3) ? 0.8 : -0.8));
        CHECK_EQ(r.rec.track().point_count(), 1);
        CHECK(r.rec.state() == RecState::Recording);
        CHECK_EQ(r.rec.elapsed_ms(160000), 60000);          /* the clock runs while standing */
        r.rec.feed(S(61, 4.0));
        CHECK_EQ(r.rec.track().point_count(), 2);
        CHECK_EQ(r.rec.track().segs[0].pts[1].time - kUtc0, 61);
    }
    /* the same fix repeated is not a new fix */
    {
        Rig r;
        CHECK(r.rec.start(S(0, 0)) == StartRefusal::None);
        for (int k = 0; k < 20; ++k) r.rec.feed(Stale(1 + k * 0.1, 0.0, 50));   /* a position 50 m away, the old fix_ms of second 0 */
        CHECK_EQ(r.rec.track().point_count(), 1);
    }
}

void gap()
{
    Rig r;
    CHECK(r.rec.start(S(0, 0)) == StartRefusal::None);
    r.walk(1, 20, 2, 2);
    CHECK_EQ(r.rec.track().point_count(), 5);               /* 0, 5, 10, 15, 20: the 5 s rule at 2 m/s */
    r.rec.take_events();
    /* the receiver stops: after 10 s without a fix the segment ends and the state is WaitingForFix */
    for (int k = 1; k <= 9; ++k) r.rec.feed(Stale(20 + k, 20, 40));
    CHECK(r.rec.state() == RecState::Recording);            /* 9 s: only a longer step */
    r.rec.feed(Stale(30, 20, 40));
    CHECK(r.rec.state() == RecState::Recording);            /* exactly 10 s: not yet */
    r.rec.feed(Stale(30.5, 20, 40));
    CHECK(r.rec.state() == RecState::WaitingForFix);
    CHECK_EQ(count_kind(r.rec.take_events(), RecEventKind::WaitingForFix), 1);
    CHECK_EQ(r.rec.since_fix_ms(130500), 10500);
    r.rec.feed(Stale(40, 20, 40));
    CHECK(r.rec.take_events().empty());                     /* said once */
    CHECK_EQ(r.rec.elapsed_ms(131000), 20000);              /* the time ends with the last fix */
    CHECK_EQ(r.rec.elapsed_ms(140000), 20000);              /* the wait is not recorded time */
    /* the fix comes back 600 m away: a new segment, no line across */
    r.rec.feed(S(45, 600));
    CHECK(r.rec.state() == RecState::Recording);
    CHECK_EQ(count_kind(r.rec.take_events(), RecEventKind::FixBack), 1);
    CHECK_EQ(static_cast<int>(r.rec.track().segs.size()), 2);
    CHECK_EQ(static_cast<int>(r.rec.track().segs[1].pts.size()), 1);
    CHECK_EQ(r.rec.stats().segments, 2);
    CHECK(r.rec.stats().distance_m < 200);                  /* the 560 m jump is not in it */
    r.walk(46, 60, 2, 602);
    CHECK_EQ(static_cast<int>(r.rec.track().segs.size()), 2);
    /* in the file: two <trkseg> */
    r.rec.feed(S(70, 700));
    StopResult sr = r.rec.stop(StopAction::Save, 170000);
    CHECK(sr.ok);
    TracksGpxResult g = parse_tracks_gpx(r.io.files["/t/" + sr.id + ".gpx"]);
    CHECK(g.ok());
    CHECK_EQ(g.tracks[0].track.stats.segments, 2);
    /* a loss shorter than the gap: the same segment, a longer step */
    Rig q;
    CHECK(q.rec.start(S(0, 0)) == StartRefusal::None);
    q.rec.feed(Stale(8, 0, 0));
    q.rec.feed(S(9, 30));
    CHECK_EQ(static_cast<int>(q.rec.track().segs.size()), 1);
    CHECK_EQ(q.rec.track().point_count(), 2);
    /* the GPS switched off or a source that lost its fix counts as no fix */
    Rig w;
    CHECK(w.rec.start(S(0, 0)) == StartRefusal::None);
    RecSample off = S(5);
    off.gps_on = false;
    off.has_fix = false;
    off.mono_ms = 111000;
    w.rec.feed(off);
    CHECK(w.rec.state() == RecState::WaitingForFix);
    /* a fix that returns older than the gap threshold is no fix */
    RecSample old = S(11);
    old.mono_ms += 20000;
    w.rec.feed(old);
    CHECK(w.rec.state() == RecState::WaitingForFix);
    /* the loop was not called for a while (a busy app): the gap is found when the next fix comes */
    Rig b;
    CHECK(b.rec.start(S(0, 0)) == StartRefusal::None);
    b.rec.feed(S(30, 500));
    CHECK_EQ(static_cast<int>(b.rec.track().segs.size()), 2);
}

void pause_resume_away()
{
    Rig r;
    CHECK(r.rec.start(S(0, 0)) == StartRefusal::None);
    r.walk(1, 20, 2, 2);
    const int n = r.rec.track().point_count();
    CHECK(r.rec.pause(120000));
    CHECK(r.rec.state() == RecState::Paused);
    CHECK(r.rec.pause_reason() == PauseReason::User);
    CHECK(!r.rec.pause(120000));
    CHECK_EQ(r.rec.elapsed_ms(120000), 20000);
    /* fixes while paused are not recorded, and the time does not run */
    r.walk(21, 40, 2, 42);
    CHECK_EQ(r.rec.track().point_count(), n);
    CHECK_EQ(r.rec.elapsed_ms(140000), 20000);
    CHECK(r.rec.resume(140000));
    CHECK(r.rec.state() == RecState::Recording);
    CHECK(!r.rec.resume(140000));
    r.rec.feed(S(41, 84));
    CHECK_EQ(static_cast<int>(r.rec.track().segs.size()), 2);   /* a gap, a new segment */
    CHECK_EQ(r.rec.elapsed_ms(145000), 25000);
    /* resume with no fix at all: ten seconds of grace, then waiting */
    CHECK(r.rec.pause(145000));
    CHECK(r.rec.resume(150000));
    r.rec.feed(Stale(55, 41, 84));
    CHECK(r.rec.state() == RecState::Recording);
    r.rec.feed(Stale(60.5, 41, 84));
    CHECK(r.rec.state() == RecState::WaitingForFix);
    /* paused while waiting for a fix is a pause */
    CHECK(r.rec.pause(170000));
    CHECK(r.rec.state() == RecState::Paused);
    CHECK(r.rec.resume(171000));
    r.rec.take_events();
    /* Atlas goes to the back: paused with a gap, nothing recorded, the page asks on return */
    Rig a;
    CHECK(a.rec.start(S(0, 0)) == StartRefusal::None);
    a.walk(1, 10, 2, 2);
    a.rec.take_events();
    a.rec.leave_front(110000);
    CHECK(a.rec.state() == RecState::Paused);
    CHECK(a.rec.pause_reason() == PauseReason::Away);
    CHECK_EQ(count_kind(a.rec.take_events(), RecEventKind::AwayPaused), 1);
    const int na = a.rec.track().point_count();
    a.walk(11, 300, 2, 22);
    CHECK_EQ(a.rec.track().point_count(), na);
    a.rec.leave_front(400000);                              /* again: nothing changes */
    CHECK(a.rec.pause_reason() == PauseReason::Away);
    CHECK(a.rec.resume(400000));
    CHECK(a.rec.pause_reason() == PauseReason::None);
    Rig i;
    i.rec.leave_front(0);                                   /* idle: nothing */
    CHECK(i.rec.state() == RecState::Idle);
    /* or Stop and save from the question */
    CHECK(a.rec.pause(401000));
    StopResult s = a.rec.stop(StopAction::Save, 401000);
    CHECK(s.ok);
}

void autosave_rhythm()
{
    Rig r;
    CHECK(r.rec.start(S(0, 0)) == StartRefusal::None);
    const std::string path = "/t/track-20261208-100000.gpx.rec";
    CHECK_EQ(r.io.writes, 1);                               /* the first save, at once */
    CHECK_EQ(r.io.appends, 0);
    std::vector<int> save_secs;
    int appends = 0;
    for (int s = 1; s <= 100; ++s) {
        r.rec.feed(S(s, 2.0 * s));
        if (r.io.appends != appends) {
            appends = r.io.appends;
            save_secs.push_back(s);
            /* what is on disk is the track so far, every point of it */
            TracksParseOptions o;
            o.salvage = true;
            TracksGpxResult g = parse_tracks_gpx(r.io.files[path], o);
            CHECK(g.ok());
            CHECK_EQ(g.tracks[0].points_total, r.rec.track().point_count());
            CHECK_EQ(r.rec.unsaved_points(), 0);
        }
    }
    CHECK_EQ(static_cast<int>(save_secs.size()), 3);
    CHECK_EQ(save_secs[0], 30);                             /* every 30 s */
    CHECK_EQ(save_secs[1], 60);
    CHECK_EQ(save_secs[2], 90);
    CHECK_EQ(r.io.writes, 1);                               /* no rewrite while the appends work */
    CHECK(r.rec.unsaved_points() > 0);                      /* the points since second 90 */
    CHECK_EQ(r.rec.since_save_ms(200000), 10000);
    /* nothing new: no write at all */
    Rig q;
    CHECK(q.rec.start(S(0, 0)) == StartRefusal::None);
    for (int s = 1; s <= 120; ++s) q.rec.feed(S(s, s % 2 ? 0.5 : -0.5));
    CHECK_EQ(q.io.appends, 0);
    CHECK_EQ(q.io.writes, 1);
}

void save_failures()
{
    Rig r;
    CHECK(r.rec.start(S(0, 0)) == StartRefusal::None);
    r.rec.take_events();
    r.io.fail_write_of = ".rec";
    r.io.fail_with = IoError::DiskFull;
    std::vector<int> tries;
    int attempts = r.io.appends + r.io.writes;
    for (int s = 1; s <= 100; ++s) {
        r.rec.feed(S(s, 2.0 * s));
        if (r.io.appends + r.io.writes != attempts) {
            attempts = r.io.appends + r.io.writes;
            tries.push_back(s);
        }
    }
    CHECK_EQ(static_cast<int>(tries.size()), 3);            /* a retry every 30 s, not every tick */
    CHECK(r.rec.save_error() == SaveError::DiskFull);
    std::vector<RecEvent> ev = r.rec.take_events();
    CHECK_EQ(static_cast<int>(ev.size()), 1);               /* reported once */
    CHECK(ev[0].kind == RecEventKind::SaveFailed);
    CHECK(ev[0].error == SaveError::DiskFull);
    CHECK_EQ(r.rec.track().point_count(), 21);              /* every point is still in memory (a point every 5 s at 2 m/s) */
    CHECK_EQ(r.rec.unsaved_points(), 20);
    CHECK(r.rec.state() == RecState::Recording);
    /* the disk works again: the file is written whole, the page is told once */
    r.io.fail_write_of.clear();
    int s = 101;
    for (; s <= 140; ++s) r.rec.feed(S(s, 2.0 * s));
    ev = r.rec.take_events();
    CHECK_EQ(static_cast<int>(ev.size()), 1);
    CHECK(ev[0].kind == RecEventKind::SaveRecovered);
    CHECK(r.rec.save_error() == SaveError::None);
    TracksParseOptions o;
    o.salvage = true;
    TracksGpxResult g = parse_tracks_gpx(r.io.files["/t/track-20261208-100000.gpx.rec"], o);
    CHECK(g.ok());
    CHECK(g.tracks[0].points_total >= 21);
    /* a first save that fails (no stick): the recording starts anyway and says so */
    Rig f;
    f.io.fail_make_dirs = true;
    f.io.fail_with = IoError::NoDevice;
    CHECK(f.rec.start(S(0, 0)) == StartRefusal::None);
    ev = f.rec.take_events();
    CHECK_EQ(static_cast<int>(ev.size()), 2);               /* Started, SaveFailed */
    CHECK(ev[1].kind == RecEventKind::SaveFailed);
    CHECK(ev[1].error == SaveError::NoStick);
    f.io.fail_make_dirs = false;
    f.walk(1, 30, 2, 2);
    CHECK(f.rec.save_error() == SaveError::None);
    CHECK_EQ(f.rec.unsaved_points(), 0);
    /* a half written append: the next save writes everything again */
    Rig h;
    CHECK(h.rec.start(S(0, 0)) == StartRefusal::None);
    h.io.fail_write_of = ".rec";
    h.io.fail_with = IoError::Other;
    h.walk(1, 35, 2, 2);
    CHECK(h.rec.save_error() == SaveError::CannotWrite);
    h.io.fail_write_of.clear();
    h.walk(36, 70, 2, 72);
    CHECK(h.rec.save_error() == SaveError::None);
    TracksGpxResult hg = parse_tracks_gpx(h.io.files["/t/track-20261208-100000.gpx.rec"], o);
    CHECK_EQ(hg.tracks[0].points_total, h.rec.track().point_count() - h.rec.unsaved_points());
}

void stop_save_discard()
{
    Rig r;
    CHECK(r.rec.start(S(0, 0)) == StartRefusal::None);
    r.walk(1, 60, 2, 2);
    r.rec.take_events();
    const int n = r.rec.track().point_count();
    StopResult s = r.rec.stop(StopAction::Save, 160000);
    CHECK(s.ok);
    CHECK_EQ(s.id, "track-20261208-100000");
    CHECK_EQ(s.track.point_count(), n);
    CHECK(r.rec.state() == RecState::Idle);
    CHECK(!r.rec.active());
    CHECK(r.io.files.count("/t/track-20261208-100000.gpx.rec") == 0);
    CHECK(r.io.files.count("/t/track-20261208-100000.gpx") == 1);
    CHECK_EQ(r.store.size(), 1);
    CHECK_EQ(r.store.list()[0].points, n);
    CHECK_EQ(r.store.list()[0].name, "Track 2026-12-08 10:00");
    CHECK_EQ(r.store.list()[0].time_s, 60);
    CHECK_NEAR(r.store.list()[0].distance_m, 120.0, 0.5);
    TracksGpxResult g = parse_tracks_gpx(r.io.files["/t/track-20261208-100000.gpx"]);
    CHECK(g.ok());                                          /* a whole, closed GPX file */
    CHECK_EQ(g.tracks[0].points_total, n);
    std::vector<RecEvent> ev = r.rec.take_events();
    CHECK_EQ(count_kind(ev, RecEventKind::Stopped), 1);
    CHECK(ev.back().saved);
    /* a second recording in the same second gets a new id */
    CHECK(r.rec.start(S(0, 0)) == StartRefusal::None);
    CHECK_EQ(r.rec.id(), "track-20261208-100000-2");
    /* Stop that cannot save: nothing changes, the recording goes on */
    r.walk(1, 30, 2, 2);
    r.io.fail_write_exact = "/t/track-20261208-100000-2.gpx";   /* the final file, not the autosave file */
    r.io.fail_with = IoError::DiskFull;
    const int m = r.rec.track().point_count();
    StopResult bad = r.rec.stop(StopAction::Save, 140000);
    CHECK(!bad.ok);
    CHECK(bad.error == SaveError::DiskFull);
    CHECK(r.rec.state() == RecState::Recording);
    CHECK_EQ(r.rec.track().point_count(), m);
    CHECK_EQ(r.store.size(), 1);
    CHECK(r.io.files.count("/t/track-20261208-100000-2.gpx.rec") == 1);
    r.rec.feed(S(31, 62));                                  /* it still records */
    r.io.fail_write_exact.clear();
    StopResult good = r.rec.stop(StopAction::Save, 141000);
    CHECK(good.ok);
    CHECK_EQ(r.store.size(), 2);
    /* Discard: no track file, the one backup, the autosave file gone */
    CHECK(r.rec.start(S(100, 0)) == StartRefusal::None);
    r.walk(101, 130, 2, 2);
    const int dn = r.rec.track().point_count();
    StopResult d = r.rec.stop(StopAction::Discard, 230000);
    CHECK(d.ok);
    CHECK(r.rec.state() == RecState::Idle);
    CHECK_EQ(r.store.size(), 2);
    CHECK(r.io.files.count("/t/track-20261208-100140.gpx.rec") == 0);
    CHECK(r.io.files.count("/t/track-20261208-100140.gpx") == 0);
    TracksGpxResult bak = parse_tracks_gpx(r.io.files["/t/last-deleted.gpx.bak"]);
    CHECK(bak.ok());
    CHECK_EQ(bak.tracks[0].points_total, dn);
    /* Stop with nothing recorded (a track of no point cannot exist: Start records the first) and Stop when idle */
    CHECK(!r.rec.stop(StopAction::Save, 0).ok);
    /* a pause then Stop(Save): the segments are those of the recording */
    Rig p;
    CHECK(p.rec.start(S(0, 0)) == StartRefusal::None);
    p.walk(1, 20, 2, 2);
    CHECK(p.rec.pause(120000));
    CHECK(p.rec.resume(130000));
    p.walk(31, 50, 2, 62);
    StopResult ps = p.rec.stop(StopAction::Save, 150000);
    CHECK(ps.ok);
    CHECK_EQ(p.store.list()[0].segments, 2);
}

void points_full()
{
    Rig r;
    CHECK(r.rec.start(S(0, 0)) == StartRefusal::None);
    r.rec.take_events();
    int fed = 0;
    for (int s = 1; s < 100000 && r.rec.active(); ++s) {
        r.rec.feed(S(s, 15.0 * s));                         /* 15 m/s: a point at every fix */
        ++fed;
    }
    CHECK(!r.rec.active());
    CHECK_EQ(fed, kTrackPointsMax - 1);
    std::vector<RecEvent> ev = r.rec.take_events();
    CHECK_EQ(count_kind(ev, RecEventKind::PointsFull), 1);
    bool saved = false;
    for (const RecEvent &e : ev)
        if (e.kind == RecEventKind::PointsFull) saved = e.saved;
    CHECK(saved);
    CHECK_EQ(r.store.size(), 1);
    CHECK_EQ(r.store.list()[0].points, kTrackPointsMax);
    CHECK(r.io.files.count("/t/track-20261208-100000.gpx.rec") == 0);
    Track t;
    CHECK(r.store.load_track("track-20261208-100000", t) == TrackResult::Ok);
    CHECK_EQ(t.point_count(), kTrackPointsMax);
    /* a disk that refuses at the limit: the track waits in memory, retried every 30 s */
    Rig f;
    f.io.fail_with = IoError::DiskFull;
    CHECK(f.rec.start(S(0, 0)) == StartRefusal::None);
    f.rec.take_events();
    f.io.fail_write_exact = "/t/track-20261208-100000.gpx";   /* the final file only: the autosave file works */
    for (int s = 1; s < 100000; ++s) f.rec.feed(S(s, 15.0 * s));
    CHECK(f.rec.active());
    CHECK(f.rec.full());
    CHECK_EQ(f.rec.track().point_count(), kTrackPointsMax);
    ev = f.rec.take_events();
    CHECK_EQ(count_kind(ev, RecEventKind::PointsFull), 1);
    f.io.fail_write_exact.clear();
    f.rec.feed(S(100000, 0));
    f.rec.feed(S(100031, 0));
    CHECK(!f.rec.active());
    CHECK_EQ(f.store.size(), 1);
}

void power_loss_every_byte()
{
    /* a recording with two segments, saved by the real rhythm (a whole write, then appends) */
    Rig r;
    CHECK(r.rec.start(S(0, 0)) == StartRefusal::None);
    r.walk(1, 50, 2, 2);
    for (int k = 1; k <= 12; ++k) r.rec.feed(Stale(50 + k, 50, 100));  /* a gap */
    r.walk(70, 130, 2, 400);
    r.rec.feed(S(131, 530));
    const std::string path = "/t/track-20261208-100000.gpx.rec";
    CHECK(r.io.appends >= 2);
    const std::string rec = r.io.files[path];
    CHECK(!rec.empty());
    /* the points on disk, counted in the text (the last second's points may still be unsaved) */
    TracksParseOptions o;
    o.salvage = true;
    TracksGpxResult whole = parse_tracks_gpx(rec, o);
    CHECK(whole.ok());
    CHECK_EQ(whole.tracks[0].points_total, r.rec.track().point_count() - r.rec.unsaved_points());
    int last = 0;
    int lastsegs = 1;
    for (std::size_t cut = 0; cut <= rec.size(); ++cut) {
        const std::string part = rec.substr(0, cut);
        std::size_t complete = 0;
        for (std::size_t at = part.find("</trkpt>"); at != std::string::npos; at = part.find("</trkpt>", at + 1)) ++complete;
        FakeTrackIo io;
        io.dirs.insert(kDir);
        io.files[path] = part;
        TracksStore s(kDir, io);
        std::vector<RecoverInfo> found = s.recoverable();
        if (complete == 0) {
            CHECK(found.empty());
            CHECK(io.files.count(path) == 0);               /* nothing to keep: dropped */
            continue;
        }
        CHECK_EQ(static_cast<int>(found.size()), 1);
        if (found.empty()) continue;
        CHECK_EQ(static_cast<std::size_t>(found[0].points), complete);
        CHECK(static_cast<int>(complete) >= last);
        last = static_cast<int>(complete);
        CHECK_EQ(found[0].name, "Track 2026-12-08 10:00");
        CHECK(std::isfinite(found[0].distance_m));
        /* keep: a closed, valid GPX file of exactly these points */
        CHECK(s.keep_recovered(found[0].id) == TrackResult::Ok);
        TracksGpxResult g = parse_tracks_gpx(io.files["/t/" + found[0].id + ".gpx"]);
        CHECK(g.ok());
        CHECK_EQ(static_cast<std::size_t>(g.tracks[0].points_total), complete);
        lastsegs = g.tracks[0].track.stats.segments;
        CHECK(io.files.count(path) == 0);
    }
    CHECK_EQ(last, whole.tracks[0].points_total);
    CHECK_EQ(lastsegs, 2);
    /* the same with a CJK name, cut inside the characters too */
    const std::string cjk = tracks_gpx_head() + track_open_xml("朝の散歩 公園") + "    <trkseg>\n" + trkpt_xml(r.rec.track().segs[0].pts[0]) + trkpt_xml(r.rec.track().segs[0].pts[1]);
    for (std::size_t cut = 0; cut <= cjk.size(); ++cut) {
        FakeTrackIo io;
        io.dirs.insert(kDir);
        io.files["/t/c.gpx.rec"] = cjk.substr(0, cut);
        TracksStore s(kDir, io);
        std::vector<RecoverInfo> found = s.recoverable();
        if (!found.empty()) {
            CHECK_EQ(found[0].name, "朝の散歩 公園");
            CHECK(s.keep_recovered("c") == TrackResult::Ok);
            CHECK(parse_tracks_gpx(io.files["/t/c.gpx"]).ok());
        }
    }
    /* the end of a save that was cut between the final file and the removal of the autosave file */
    FakeTrackIo io;
    io.dirs.insert(kDir);
    io.files[path] = rec;
    io.files["/t/track-20261208-100000.gpx"] = write_track_gpx(r.rec.track());
    TracksStore s(kDir, io);
    CHECK(s.recoverable().empty());
    CHECK(io.files.count(path) == 0);
    CHECK_EQ(s.load().listed, 1);
}

void a_restart_finds_the_recording()
{
    /* the whole story: record, the app dies (no Stop), the next run offers the track and keeps it */
    FakeTrackIo io;
    {
        TracksStore s(kDir, io);
        s.load();
        Recorder rec(s);
        CHECK(rec.start(S(0, 0)) == StartRefusal::None);
        for (int k = 1; k <= 95; ++k) rec.feed(S(k, 2.0 * k));
    }
    TracksStore s(kDir, io);
    LoadReport lr = s.load();
    CHECK_EQ(lr.listed, 0);
    std::vector<RecoverInfo> found = s.recoverable();
    CHECK_EQ(static_cast<int>(found.size()), 1);
    CHECK_EQ(found[0].points, 19);                          /* up to the save at second 90: a point every 5 s */
    CHECK_EQ(found[0].start_time, kUtc0);
    CHECK(s.keep_recovered(found[0].id) == TrackResult::Ok);
    CHECK_EQ(s.size(), 1);
    /* a new recording is not confused by the leftovers */
    Recorder rec(s);
    CHECK(rec.start(S(200, 0)) == StartRefusal::None);
    CHECK(s.recoverable(rec.id()).empty());
}

} // namespace

void test_tracks_recorder()
{
    start_and_refusals();
    point_policy();
    gap();
    pause_resume_away();
    autosave_rhythm();
    save_failures();
    stop_save_discard();
    points_full();
    power_loss_every_byte();
    a_restart_finds_the_recording();
}
