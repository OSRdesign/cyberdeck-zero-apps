/*
 * Deck Atlas tests, GPX tracks (phase B): the numbers and the words of the Tracks pages (core/tracks_page.*): distances, times and speeds in both units, the list rows
 * and their detail lines, the track page's card, the Recording page's tiles and status, the chip, the start rules against the recorder's own, the Stop, leave, return
 * and recovery texts, the import preview and notice, the export names and failures, the dialog ring, and the show / hide choices kept in the settings.
 */
#include "check.hpp"
#include "fake_track_io.hpp"
#include "tracks_page.hpp"
#include "tracks_text.hpp"

using namespace atlas;

namespace {

TrackInfo walk()
{
    TrackInfo i;
    i.id = "track-20261208-081412";
    i.name = "Morning walk";
    i.has_start = true;
    i.start_time = 1796717652;   /* 2026-12-08T08:14:12Z */
    i.distance_m = 4203;
    i.has_time = true;
    i.time_s = 3120;
    i.up_m = 38;
    i.down_m = 35;
    i.has_ele = true;
    i.min_ele = 12;
    i.max_ele = 52;
    i.points = 312;
    i.segments = 1;
    return i;
}

} // namespace

void test_tracks_page()
{
    /* ---- numbers */
    CHECK_EQ(trk_distance(420, Units::Km), "420 m");
    CHECK_EQ(trk_distance(3420, Units::Km), "3.42 km");
    CHECK_EQ(trk_distance(4203, Units::Km), "4.20 km");
    CHECK_EQ(trk_distance(11800, Units::Km), "11.8 km");
    CHECK_EQ(trk_distance(32400, Units::Km), "32.4 km");
    CHECK_EQ(trk_distance(132000, Units::Km), "132 km");
    CHECK_EQ(trk_distance(0, Units::Km), "0 m");
    CHECK_EQ(trk_distance(-1, Units::Km), "");
    CHECK_EQ(trk_distance(100, Units::Mi), "328 ft");
    CHECK_EQ(trk_distance(3420, Units::Mi), "2.13 mi");
    CHECK_EQ(trk_distance(32400, Units::Mi), "20.1 mi");
    CHECK_EQ(trk_distance(500000, Units::Mi), "311 mi");
    CHECK_EQ(trk_duration(0), "0 s");
    CHECK_EQ(trk_duration(40), "40 s");
    CHECK_EQ(trk_duration(59), "59 s");
    CHECK_EQ(trk_duration(60), "1 min");
    CHECK_EQ(trk_duration(3120), "52 min");
    CHECK_EQ(trk_duration(3570), "1 h 00");       /* rounded to the minute: 59 min 30 s is the hour */
    CHECK_EQ(trk_duration(9660), "2 h 41");
    CHECK_EQ(trk_duration(7200), "2 h 00");
    CHECK_EQ(trk_duration(-5), "0 s");
    CHECK_EQ(trk_clock(2467), "00:41:07");
    CHECK_EQ(trk_clock(3723), "01:02:03");
    CHECK_EQ(trk_clock(-1), "00:00:00");
    CHECK_EQ(trk_chip_clock(2467), "41:07");
    CHECK_EQ(trk_chip_clock(307), "5:07");
    CHECK_EQ(trk_chip_clock(3723), "1:02:03");
    CHECK_EQ(trk_speed(1.333, Units::Km), "4.8 km/h");
    CHECK_EQ(trk_speed(30.0, Units::Km), "108 km/h");
    CHECK_EQ(trk_speed(1.341, Units::Mi), "3.0 mph");
    CHECK_EQ(trk_speed(-1, Units::Km), "");
    CHECK_EQ(trk_vert(38, Units::Km, 1), "+38 m");
    CHECK_EQ(trk_vert(35, Units::Km, -1), "-35 m");
    CHECK_EQ(trk_vert(0, Units::Km, -1), "0 m");
    CHECK_EQ(trk_vert(12, Units::Km, 0), "12 m");
    CHECK_EQ(trk_vert(-4, Units::Km, 0), "-4 m");
    CHECK_EQ(trk_vert(38, Units::Mi, 1), "+125 ft");
    CHECK_EQ(trk_vert(612, Units::Mi, 1), "+2,008 ft");
    CHECK_EQ(std::string(trk_dist_unit(Units::Mi)), "mi");
    CHECK_EQ(std::string(trk_speed_unit(Units::Km)), "km/h");
    CHECK_EQ(std::string(trk_vert_unit(Units::Mi)), "ft");
    CHECK_EQ(trk_hhmm(1796717652), "08:14");
    CHECK_EQ(trk_date(1796717652), "2026-12-08");
    CHECK_EQ(trk_points(312, 1), "312, 1 segment");
    CHECK_EQ(trk_points(10326, 3), "10,326, 3 segments");
    CHECK_EQ(trk_ago(12000), "Saved 12 s ago");
    CHECK_EQ(trk_ago(180000), "Saved 3 min ago");
    CHECK_EQ(trk_ago(7300000), "Saved 2 h ago");
    CHECK_EQ(trk_ago(-1), "");

    /* ---- the list */
    {
        const TrackInfo i = walk();
        const ListText on = track_list_text(i, true, Units::Km), off = track_list_text(i, false, Units::Km);
        CHECK_EQ(on.label, std::string(txt::kMarkOn) + "Morning walk");
        CHECK_EQ(off.label, std::string(txt::kMarkOff) + "Morning walk");
        CHECK_EQ(on.value, "4.20 km");
        CHECK_EQ(on.detail_full, "2026-12-08   4.20 km   52 min   +38 m");
        CHECK_EQ(on.detail_short, "4.20 km, 52 min, +38 m");
        TrackInfo bare = i;
        bare.has_time = false;
        bare.has_ele = false;
        bare.has_start = false;
        const ListText b = track_list_text(bare, true, Units::Km);
        CHECK_EQ(b.detail_full, "4.20 km");
        CHECK_EQ(b.detail_short, "4.20 km");
        CHECK_EQ(track_list_text(i, true, Units::Mi).detail_short, "2.61 mi, 52 min, +125 ft");
        TrackStats st;
        st.distance_m = 3420;
        st.has_ele = true;
        st.up_m = 86;
        const ListText r = recording_list_text("Track 2026-12-08 14:32", RecState::Recording, st, 2467000, Units::Km);
        CHECK_EQ(r.value, "REC");
        CHECK_EQ(r.detail_full, "Recording   3.42 km   41 min   +86 m");
        CHECK_EQ(r.detail_short, "Recording, 3.42 km, 41 min");
        CHECK_EQ(recording_list_text("x", RecState::Paused, st, 0, Units::Km).value, "Paused");
        CHECK_EQ(recording_list_text("x", RecState::WaitingForFix, st, 0, Units::Km).value, "No fix");
        CHECK_EQ(recording_list_text("x", RecState::WaitingForFix, st, 0, Units::Km).detail_full.substr(0, 15), "Waiting for fix");
        const std::vector<std::string> c = trk_count_variants(6, 1);
        CHECK_EQ(c.size(), static_cast<std::size_t>(3));
        CHECK_EQ(c[0], "6 of 200 tracks, 1 on the map");
        CHECK_EQ(c[1], "6 tracks, 1 shown");
        CHECK_EQ(c[2], "6 tracks");
        CHECK_EQ(trk_count_variants(1, 1)[2], "1 track");
        CHECK_EQ(trk_hint_variants(true).front(), "Space: show or hide   Ctrl+O: options");
        CHECK_EQ(trk_hint_variants(false).back(), "Hold 3 s: options");
        CHECK_EQ(trk_short_name("Morning walk", 22), "Morning walk");
        CHECK_EQ(trk_short_name("abcdefghij", 4), "abcd...");
        CHECK_EQ(trk_short_name("\xE6\x9C\x9D\xE3\x81\xAE\xE6\x95\xA3\xE6\xAD\xA9", 2), "\xE6\x9C\x9D\xE3\x81\xAE...");   /* cut between characters */
    }

    /* ---- the track page */
    {
        const TrackInfo i = walk();
        const std::vector<StatRow> rows = trk_stat_rows(i, Units::Km);
        CHECK_EQ(rows.size(), static_cast<std::size_t>(8));
        CHECK_EQ(rows[0].name, "Distance");
        CHECK_EQ(rows[0].value, "4.20 km");
        CHECK_EQ(rows[1].value, "52 min");
        CHECK_EQ(rows[2].name, "Average speed");
        CHECK_EQ(rows[2].value, "4.8 km/h");
        CHECK_EQ(rows[3].value, "312, 1 segment");
        CHECK_EQ(rows[4].value, "+38 m");
        CHECK_EQ(rows[5].value, "-35 m");
        CHECK_EQ(rows[6].value, "12 m");
        CHECK_EQ(rows[7].value, "52 m");
        TrackInfo none = i;
        none.has_ele = false;
        none.has_time = false;
        const std::vector<StatRow> r2 = trk_stat_rows(none, Units::Km);
        CHECK_EQ(r2[1].value, "-");
        CHECK_EQ(r2[2].value, "-");
        CHECK_EQ(r2[4].value, "-");
        CHECK_EQ(r2[7].value, "-");
        CHECK(!trk_has_elevation(none));
        CHECK_EQ(trk_sub_line(i), "2026-12-08, started 08:14");
        TrackInfo ns = i;
        ns.has_start = false;
        CHECK_EQ(trk_sub_line(ns), "");
        CHECK_EQ(trk_summary(i, Units::Km, true), "4.20 km, 52 min, 312 points, 2026-12-08");
        CHECK_EQ(trk_summary(i, Units::Km, false), "4.20 km, 52 min, 312 points");
        CHECK_EQ(trk_file_name(i.id), "track-20261208-081412.gpx");
    }

    /* ---- the Recording page */
    {
        TrackStats s;
        s.points = 412;
        s.segments = 1;
        s.distance_m = 3420;
        s.has_ele = true;
        s.up_m = 86;
        s.down_m = 41;
        s.min_ele = 61;
        s.max_ele = 152;
        const std::vector<RecTile> t = rec_tiles(s, 2467000, 1.333, true, true, 148, Units::Km, false);
        CHECK_EQ(t.size(), static_cast<std::size_t>(6));
        CHECK_EQ(t[0].value, "3.42");
        CHECK_EQ(t[0].unit, "km");
        CHECK_EQ(t[1].value, "00:41:07");
        CHECK_EQ(t[1].detail, "paused time not counted");
        CHECK_EQ(t[2].value, "4.8");
        CHECK_EQ(t[2].unit, "km/h");
        CHECK_EQ(t[2].detail, "average 5.0");   /* 3420 m over 2467 s is 4.99 km/h */
        CHECK_EQ(t[3].value, "412");
        CHECK_EQ(t[3].detail, "1 segment");
        CHECK_EQ(t[4].value, "+86");
        CHECK_EQ(t[4].detail, "down 41 m");
        CHECK_EQ(t[5].value, "148");
        CHECK_EQ(t[5].detail, "low 61, high 152");
        const std::vector<RecTile> nf = rec_tiles(s, 2467000, -1, false, false, 0, Units::Km, false);
        CHECK_EQ(nf[2].value, "--");
        CHECK_EQ(nf[2].detail, "no fix");
        CHECK_EQ(nf[5].value, "-");
        CHECK_EQ(rec_tiles(s, 2467000, 1.3, true, true, 148, Units::Km, true)[1].detail, "");
        CHECK_EQ(rec_tiles(s, 2467000, 1.333, true, true, 148, Units::Mi, false)[0].unit, "mi");
        const RecStatus a = rec_status(RecState::Recording, PauseReason::None, 0, 12000, SaveError::None);
        CHECK_EQ(a.left, "Recording");
        CHECK(a.dot);
        CHECK(a.left_tone == RecTone::Bad);
        CHECK_EQ(a.right, "Saved 12 s ago");
        const RecStatus p = rec_status(RecState::Paused, PauseReason::User, 0, 4000, SaveError::None);
        CHECK_EQ(p.left, "Paused");
        CHECK(!p.dot);
        CHECK(p.left_tone == RecTone::Warn);
        const RecStatus w = rec_status(RecState::WaitingForFix, PauseReason::None, 14000, 4000, SaveError::None);
        CHECK_EQ(w.left, "Waiting for fix");
        CHECK_EQ(w.right, "GPS: no fix for 14 s");
        const RecStatus e = rec_status(RecState::Recording, PauseReason::None, 0, 4000, SaveError::DiskFull);
        CHECK_EQ(e.right, "Cannot save");
        CHECK(e.right_tone == RecTone::Bad);
        CHECK_EQ(rec_status(RecState::Recording, PauseReason::None, 0, -1, SaveError::None).right, "");
        CHECK_EQ(std::string(rec_note(RecState::Recording)), std::string(txt::kRecNote));
        CHECK(std::string(rec_note(RecState::WaitingForFix)).find("No fix") == 0);
        CHECK(std::string(rec_note(RecState::Paused)).find("Paused") == 0);
        CHECK_EQ(rec_chip_text(RecState::Recording, 2467000, false), "REC 41:07");
        CHECK_EQ(rec_chip_text(RecState::Paused, 2467000, false), "PAUSED 41:07");
        CHECK_EQ(rec_chip_text(RecState::Paused, 2467000, true), "PAUSED");
        CHECK_EQ(rec_chip_text(RecState::WaitingForFix, 2467000, false), "NO FIX");
        CHECK_EQ(rec_menu_label(2467000), "Recording  41:07");
        CHECK_EQ(std::string(rec_state_word(RecState::Paused)), "Paused");
    }

    /* ---- starting: the check is the recorder's own rule, in the same order */
    {
        FakeTrackIo io;
        TracksStore store("/t", io);
        Recorder rec(store);
        RecSample s;
        s.mono_ms = 100000;
        s.gps_on = false;
        CHECK(trk_check_start(s, false, false) == StartRefusal::GpsOff);
        s.gps_on = true;
        CHECK(trk_check_start(s, false, false) == StartRefusal::WaitingForFix);
        s.has_fix = true;
        s.fix_ms = 100000 - 10001;
        CHECK(trk_check_start(s, false, false) == StartRefusal::OldFix);
        s.fix_ms = 100000 - 10000;
        CHECK(trk_check_start(s, false, false) == StartRefusal::None);
        CHECK(trk_check_start(s, true, false) == StartRefusal::TracksFull);
        CHECK(trk_check_start(s, false, true) == StartRefusal::NoFolder);
        s.fix_ms = 90000 - 5;
        CHECK(trk_check_start(s, true, true) == StartRefusal::OldFix);   /* a refusal of the fix comes before the folder and the limit */
        /* the same sample, the same answer from Recorder::start (and no recording is made by a refusal) */
        for (int variant = 0; variant < 6; ++variant) {
            RecSample q;
            q.mono_ms = 100000;
            q.gps_on = variant != 0;
            q.has_fix = variant != 1;
            q.fix_ms = variant == 2 ? 80000 : 99000;
            q.lat = 12.3;
            q.lon = 65.4;
            q.has_utc = true;
            q.utc = 1796724000;
            Recorder fresh(store);
            const StartRefusal want = trk_check_start(q, store.full(), store.dir().empty());
            const StartRefusal got = fresh.start(q);
            CHECK(want == got);
            if (got != StartRefusal::None) CHECK(!fresh.active());
        }
        for (StartRefusal r : {StartRefusal::GpsOff, StartRefusal::WaitingForFix, StartRefusal::OldFix, StartRefusal::TracksFull, StartRefusal::NoFolder, StartRefusal::AlreadyRecording}) {
            const Words w = start_refusal_words(r);
            CHECK(!w.title.empty());
            CHECK(!w.text.empty());
        }
        CHECK_EQ(start_refusal_words(StartRefusal::WaitingForFix).title, "Cannot start yet");
        CHECK_EQ(start_refusal_words(StartRefusal::GpsOff).title, "GPS is off");
        CHECK_EQ(start_refusal_words(StartRefusal::OldFix).title, "Position is old");
        CHECK(start_refusal_words(StartRefusal::None).title.empty());
        const std::vector<std::string> q = start_question_lines("Track 2026-12-08 14:32", "USB receiver (u-blox, ttyACM0)", 3, 6.0, false);
        CHECK_EQ(q.size(), static_cast<std::size_t>(4));
        CHECK_EQ(q[0], "Name: Track 2026-12-08 14:32");
        CHECK_EQ(q[1], "GPS: USB receiver (u-blox, ttyACM0)");
        CHECK_EQ(q[2], "Fix: 3D, accuracy 6 m. A point every 5 s or 10 m moved; nothing while you stand still.");
        CHECK_EQ(q[3], txt::kStartFront);
        const std::vector<std::string> qc = start_question_lines("Track", "Bluetooth GPS (x)", 2, 0, true);
        CHECK_EQ(qc.size(), static_cast<std::size_t>(3));
        CHECK_EQ(qc[1], "Fix: 2D.");
        CHECK_EQ(qc[2], txt::kStartFrontShort);
    }

    /* ---- stop, leave, return, trouble */
    {
        TrackStats s;
        s.points = 412;
        s.distance_m = 3420;
        s.has_time = true;
        s.has_ele = true;
        s.up_m = 86;
        CHECK(!trk_is_short(s));
        TrackStats sh = s;
        sh.points = 3;
        sh.distance_m = 12;
        CHECK(trk_is_short(sh));
        sh.points = 40;
        sh.distance_m = 40;
        CHECK(trk_is_short(sh));
        sh.points = 9;
        sh.distance_m = 5000;
        CHECK(trk_is_short(sh));
        const std::vector<std::string> l = stop_lines("Track 2026-12-08 14:32", s, 2467, Units::Km, false);
        CHECK_EQ(l.size(), static_cast<std::size_t>(3));
        CHECK_EQ(l[0], "Track 2026-12-08 14:32");
        CHECK_EQ(l[1], "3.42 km, 41 min, 412 points, +86 m.");
        CHECK_EQ(l[2], "It is saved as a GPX file in the Tracks folder.");
        CHECK_EQ(stop_lines("x", s, 2467, Units::Km, true).size(), static_cast<std::size_t>(2));
        TrackStats three;
        three.points = 3;
        three.distance_m = 12;
        const std::vector<std::string> ls = stop_lines("x", three, 10, Units::Km, false);
        CHECK_EQ(ls[0], "Only 3 points, 12 m. That is probably not a walk.");
        CHECK_EQ(ls[1], "Save it anyway, or discard it?");
        const std::vector<std::string> d = discard_lines("Track 2026-12-08 14:32", s, 2467, Units::Km, false);
        CHECK_EQ(d.size(), static_cast<std::size_t>(4));
        CHECK_EQ(d[0], "Track 2026-12-08 14:32");
        CHECK_EQ(d[1], "3.42 km, 41 min, 412 points.");
        CHECK(d[2].find("last-deleted.gpx.bak") != std::string::npos);
        CHECK_EQ(discard_lines("x", s, 2467, Units::Km, true).size(), static_cast<std::size_t>(3));
        const std::vector<std::string> lv = leave_lines("Track 2026-12-08 14:32", s, 2467, Units::Km, false);
        CHECK_EQ(lv.size(), static_cast<std::size_t>(4));
        CHECK_EQ(lv[0], "Atlas has no background mode. If you leave, recording stops and the track is saved up to now:");
        CHECK_EQ(lv[1], "Track 2026-12-08 14:32");
        CHECK_EQ(lv[2], "3.42 km, 41 min");
        CHECK_EQ(lv[3], "Stay to keep recording.");
        CHECK_EQ(leave_lines("x", s, 2467, Units::Km, true).size(), static_cast<std::size_t>(1));
        const std::vector<std::string> aw = away_lines(1796741880, 1796742540, 660000, false);   /* 14:58 to 15:09 */
        CHECK_EQ(aw[0], "Atlas was not in front from 14:58 to 15:09 (11 min), so no points were saved. The track has a gap there.");
        CHECK_EQ(aw[1], "Resume recording, or stop and save?");
        CHECK(away_lines(1796741880, 1796742540, 660000, true)[0].find("Atlas was away from 14:58 to 15:09.") == 0);
        CHECK(away_lines(1796741880, 1796741880, 10, false)[0].find("(1 min)") != std::string::npos);   /* never "0 min" */
        RecoverInfo r;
        r.id = "track-20261208-143207";
        r.name = "Track 2026-12-08 14:32";
        r.has_start = true;
        r.start_time = 1796740320;   /* 14:32:00 */
        r.distance_m = 3420;
        r.has_time = true;
        r.time_s = 2467;
        r.points = 412;
        const std::vector<std::string> rl = recover_lines(r, Units::Km);
        CHECK_EQ(rl.size(), static_cast<std::size_t>(3));
        CHECK_EQ(rl[0], "Recovered a track from 2026-12-08 14:32:");
        CHECK_EQ(rl[1], "3.42 km, 41 min, 412 points.");
        CHECK_EQ(rl[2], "Atlas was closed before it was saved. Keep it?");
        const std::vector<std::string> rd = recover_discard_lines(r, Units::Km);
        CHECK_EQ(rd[0], "Recovered track from 2026-12-08 14:32 (3.42 km).");
        CHECK(rd[1].find("last-deleted.gpx.bak") != std::string::npos);
        r.has_start = false;
        CHECK_EQ(recover_lines(r, Units::Km)[0], "Recovered a track:");
        CHECK_EQ(write_failed_words(SaveError::DiskFull).title, "Cannot save the track");
        CHECK_EQ(dialog_ring_step(0, 3, DlgKey::Forward), 1);
        CHECK_EQ(dialog_ring_step(2, 3, DlgKey::Forward), 2);
        CHECK_EQ(dialog_ring_step(0, 3, DlgKey::Back), 0);
        CHECK_EQ(dialog_ring_step(2, 3, DlgKey::Back), 1);
        CHECK_EQ(dialog_ring_step(1, 3, DlgKey::Enter), 1);
        CHECK_EQ(dialog_ring_step(1, 0, DlgKey::Forward), 0);
    }

    /* ---- import */
    {
        ImportPlan pp;
        pp.add.resize(38);
        pp.already_here = 6;
        pp.no_position = 3;
        TracksImportPlan tp;
        tp.add.resize(4);
        tp.already_here = 1;
        tp.no_points = 1;
        const ImportCardText both = import_card(&pp, &tp, false, false);
        CHECK_EQ(both.headline, "38 places, 4 tracks");
        CHECK_EQ(both.sub, "11 skipped");
        CHECK_EQ(both.button, "Import 38 + 4");
        CHECK(both.can_import);
        CHECK(both.has_places && both.has_tracks);
        CHECK_EQ(both.place_rows.size(), static_cast<std::size_t>(3));
        CHECK_EQ(both.track_rows.size(), static_cast<std::size_t>(4));
        CHECK_EQ(both.track_rows[0].first, "New");
        CHECK_EQ(both.track_rows[0].second, "4");
        CHECK_EQ(both.track_rows[3].first, "Too long");
        const ImportCardText tr = import_card(nullptr, &tp, false, false);
        CHECK_EQ(tr.headline, "4 tracks");
        CHECK_EQ(tr.sub, "2 skipped");
        CHECK_EQ(tr.button, "Import 4");
        CHECK(!tr.has_places);
        const ImportCardText pl = import_card(&pp, nullptr, false, false);
        CHECK_EQ(pl.headline, "38 places");
        CHECK_EQ(pl.button, "Import 38");
        tp.over_limit = 2;
        CHECK_EQ(import_card(nullptr, &tp, false, false).track_rows.size(), static_cast<std::size_t>(5));
        TracksImportPlan none;
        none.already_here = 2;
        const ImportCardText nc = import_card(nullptr, &none, false, true);
        CHECK(!nc.can_import);
        CHECK_EQ(nc.button, "Import");
        CHECK_EQ(nc.sub, "2 skipped: the list is full");
        CHECK_EQ(std::string(import_what_label(ImportWhat::Both)), "Places and tracks");
        CHECK_EQ(std::string(import_what_label(ImportWhat::PlacesOnly)), "Places only");
        CHECK_EQ(std::string(import_what_label(ImportWhat::TracksOnly)), "Tracks only");
        CHECK_EQ(import_both_notice(38, 4, 3), "38 places and 4 tracks added, 3 skipped");
        CHECK_EQ(import_both_notice(0, 4, 2), "4 tracks added, 2 skipped");
        CHECK_EQ(import_both_notice(1, 1, 0), "1 place and 1 track added");
        CHECK_EQ(import_both_notice(5, 0, 0), "5 places added");
        CHECK_EQ(tracks_word(1), "1 track");
        CHECK_EQ(tracks_word(0), "0 tracks");
        /* the list of the tracks of a file: new, already here, no points, too long */
        TracksGpxResult file;
        file.error = TracksFileError::None;
        for (int k = 0; k < 4; ++k) {
            ParsedTrack p;
            p.track.name = k == 0 ? "A walk" : k == 1 ? "Same again" : k == 2 ? "Empty" : "Huge";
            p.points_total = k == 2 ? 0 : 5;
            p.too_long = k == 3;
            p.track.stats.distance_m = 4200;
            p.track.segs.resize(1);
            p.track.segs[0].pts.resize(5);
            file.tracks.push_back(p);
        }
        TracksImportPlan plan;
        plan.add.push_back(file.tracks[0].track);
        plan.add[0].name = "A walk";
        plan.already_here = 1;
        plan.no_points = 1;
        plan.too_long = 1;
        const auto lst = import_track_list(file, plan, Units::Km, 10);
        CHECK_EQ(lst.size(), static_cast<std::size_t>(4));
        CHECK_EQ(lst[0].first, "A walk");
        CHECK_EQ(lst[0].second, "4.20 km, new");
        CHECK_EQ(lst[1].second, "4.20 km, already here");
        CHECK_EQ(lst[2].second, "no points");
        CHECK_EQ(lst[3].second, "too long");
        CHECK_EQ(import_track_list(file, plan, Units::Km, 2).size(), static_cast<std::size_t>(2));
    }

    /* ---- export */
    {
        CHECK_EQ(export_tracks_file("Morning walk", false, 1796717652), "morning-walk.gpx");
        CHECK_EQ(export_tracks_file("", true, 1796717652), "tracks-2026-12-08.gpx");
        CHECK_EQ(export_tracks_done(1, "on the USB stick", {"morning-walk.gpx"}), "1 track on the USB stick as morning-walk.gpx.");
        CHECK_EQ(export_tracks_done(6, "in the Home folder", {"tracks-2026-12-08.gpx"}), "6 tracks in the Home folder as tracks-2026-12-08.gpx.");
        CHECK(export_tracks_done(3, "in the Home folder", {"a.gpx", "a-part2.gpx"}).find("and 1 more.") != std::string::npos);
        ExportOutcome o;
        o.error = ExportError::NoStick;
        CHECK_EQ(export_failed_words(o, true).title, "No USB stick found");
        CHECK_EQ(export_failed_words(o, true).text, "Plug in the stick, or choose Where > Home folder.");
        o.error = ExportError::NoSpace;
        o.free = 400 * 1024;
        o.needed = 2200000;
        CHECK_EQ(export_failed_words(o, true).title, "Not enough space");
        CHECK_EQ(export_failed_words(o, true).text, "The stick has 400 KB free; this file needs 2.1 MB. Nothing was written. Choose another place.");
        CHECK(export_failed_words(o, false).text.find("The folder has") == 0);
        o.error = ExportError::CannotWrite;
        CHECK_EQ(export_failed_words(o, true).title, "Cannot save the file");
        o.error = ExportError::ReadFailed;
        CHECK(export_failed_words(o, true).text.find("could not be read") != std::string::npos);
        o.error = ExportError::Nothing;
        CHECK(!export_failed_words(o, true).text.empty());
        CHECK_EQ(damaged_track_notice("walk-old"), "walk-old.gpx was damaged. A copy is kept as walk-old.gpx.damaged");
    }

    /* ---- the show / hide choices in the settings: the newest is shown unless said otherwise; a choice is kept in settings.conf and forgotten with the track */
    {
        Settings s;
        const std::string newest = "track-20261208-081412", older = "track-20261207-100500";
        CHECK(track_shown(s, newest, newest));
        CHECK(!track_shown(s, older, newest));
        CHECK(!track_shown(s, newest, ""));   /* no track at all: nothing is shown by default */
        set_track_shown(s, older, true);
        CHECK(track_shown(s, older, newest));
        set_track_shown(s, newest, false);
        CHECK(!track_shown(s, newest, newest));
        CHECK_EQ(s.tracks_on.size(), static_cast<std::size_t>(1));
        CHECK_EQ(s.tracks_off.size(), static_cast<std::size_t>(1));
        set_track_shown(s, older, false);   /* the lists stay disjoint */
        CHECK(s.tracks_on.empty());
        CHECK_EQ(s.tracks_off.size(), static_cast<std::size_t>(2));
        set_track_shown(s, older, true);
        const std::string text = serialize_settings(s);
        CHECK(text.find("tracks_on=" + older + "\n") != std::string::npos);
        CHECK(text.find("tracks_off=" + newest + "\n") != std::string::npos);
        const Settings back = parse_settings(text);
        CHECK(back.tracks_on == s.tracks_on);
        CHECK(back.tracks_off == s.tracks_off);
        CHECK_EQ(serialize_settings(back), text);
        /* a file that says both keeps the hide; a bad id and a doubled one are dropped; nothing written when nothing was chosen */
        const Settings both = parse_settings("tracks_on=a,b,b,BAD ID,c\ntracks_off=b\n");
        CHECK(both.tracks_on == std::vector<std::string>({"a", "c"}));
        CHECK(both.tracks_off == std::vector<std::string>({"b"}));
        CHECK(serialize_settings(Settings()).find("tracks_") == std::string::npos);
        /* the choices of a track that is gone are forgotten */
        Settings p;
        set_track_shown(p, "keep-1", true);
        set_track_shown(p, "gone-1", true);
        set_track_shown(p, "gone-2", false);
        CHECK(prune_track_choices(p, {"keep-1", "other"}));
        CHECK(p.tracks_on == std::vector<std::string>({"keep-1"}));
        CHECK(p.tracks_off.empty());
        CHECK(!prune_track_choices(p, {"keep-1"}));
        set_track_shown(p, "BAD ID", true);   /* a bad id is not taken */
        CHECK_EQ(p.tracks_on.size(), static_cast<std::size_t>(1));
        /* the number of choices is bounded */
        Settings many;
        for (std::size_t i = 0; i < kTrackChoicesMax + 20; ++i) set_track_shown(many, "t" + std::to_string(1000 + i), true);
        CHECK_EQ(many.tracks_on.size(), kTrackChoicesMax);
    }
}
