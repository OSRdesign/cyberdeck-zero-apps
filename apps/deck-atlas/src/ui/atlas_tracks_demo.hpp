/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, GPX tracks: the scenes' made-up tracks and walk. HARNESS ONLY: compiled only where CDK_APP_DIR is defined (the headless and unit builds, never the scons
 * device build), so none of it, and none of its environment variables, is in a package. DECKATLAS_TRACKS names a scenario of tokens joined by '+':
 *   data:      sample (6 tracks, one of them CJK), many (60), cjk, long, full (200), one, noele, notime, near (three short walks round the demonstration GPS's point),
 *              import (GPX files to pick in Import: places and tracks, tracks only, places only, routes only, damaged),
 *              damaged (a file that is no GPX), recover (an autosave file a power loss left), recover2 (two), none
 *   recording: rec (a recording that has run 41 min), rec-paused, rec-nofix (no fix for 14 s), rec-gap, rec-short (3 points), rec-limit (99,997 points), walkon (it goes on
 *              walking after the pre-run), late-fail (the disk starts to refuse its writes 40 s before the end of the pre-run), lost (the USB receiver is gone), old-fix (a fix that is 15 s old, for the start refusal)
 * DECKATLAS_TRACKS_FAIL: diskfull | readonly (every write in the Tracks folder fails from the start), nospace (the stick has 2 KB free).
 * The positions are computed from the demonstration GPS's invented point (no real place); the recording's clock runs ahead of the real one (the "skew") so that a
 * scene shows 41:07 without waiting for it. The scripted fixes replace the GPS's for the recorder only.
 */
#pragma once

#ifdef CDK_APP_DIR

#include "tracks_recorder.hpp"
#include "tracks_store.hpp"

#include <cstdint>
#include <memory>
#include <string>

namespace atlasui {

class DemoFaultIo;

struct DemoTracks {
    std::string scenario;
    double lat = 0, lon = 0;           /* where the scripted walk ends */
    bool old_fix = false;
    bool rec = false, paused = false, nofix = false, gap = false, is_short = false, limit = false, walk_on = false, late_fail = false;
    bool script_feed = false;
    std::string import_dir;            /* the folder of the files an Import scene picks from (token import) */
    DemoFaultIo *fault = nullptr;
    std::int64_t base_utc = 0;         /* UTC of the walk's first fix */
    std::int64_t v0 = 0;               /* the virtual clock at the first fix */
    std::int64_t last_fix_ms = 0;
    double cur_lat = 0, cur_lon = 0, heading = 70, speed_mps = 1.4;
    bool token(const char *t) const;
};

/* the disk of the scenes: the real one that fails when the scenario says so */
std::unique_ptr<atlas::TrackFileIo> demo_tracks_io(std::unique_ptr<atlas::TrackFileIo> inner);
/* clears the folder, writes the scenario's files; the state of the walk */
std::shared_ptr<DemoTracks> demo_tracks_start(const std::string &dir, atlas::TrackFileIo &io, double lat, double lon);
/* after the first read: the pre-run of a recording (the recorder is started and fed a walk of the length the scenario names) */
void demo_tracks_ready(DemoTracks &d, atlas::Recorder &rec, std::int64_t real_now_ms, std::int64_t &skew_ms);
/* the scripted sample at the recorder's clock; false: this scenario has none, the GPS's own is used */
bool demo_tracks_sample(DemoTracks &d, std::int64_t rec_now_ms, atlas::RecSample &out);

} // namespace atlasui

#endif
