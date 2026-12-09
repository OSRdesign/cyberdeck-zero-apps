/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, GPX tracks: the reader and the writer of <trk>, <trkseg>, <trkpt> (with <ele> and <time>) and the track <name>. It is
 * a second reader next to the Places one (places_gpx.hpp), which keeps ignoring tracks exactly as before; the XML helpers (numbers,
 * entities, names) are shared through gpx_xml.hpp, the same safety rules apply: nothing is expanded, depth and field sizes are
 * limited, an unclosed or mismatched tag is an error, never a throw, never a read outside the text.
 *
 * Read: the top-level <trk> elements of <gpx> (a <trk> deeper in the tree is not a track); lat and lon of a <trkpt> are required
 * (a number within +-90 and +-180, else the point is "bad" and skipped); <ele> and <time> are kept when valid; waypoints and routes
 * are only counted. A track with no point is kept as such ("No points" in the import preview); a track over kTrackPointsMax valid
 * points is flagged too_long and its points are dropped. File-level answers (the canvas' dialogs): CannotRead (not GPX, damaged,
 * cut short), TooBig (over 16 MB), NoTracks (no <trk> at all, e.g. routes only). The source text is never changed (it is a const
 * parameter; the caller never writes to the file it reads).
 *
 * Salvage mode (`salvage = true`, for the autosave file of a recording that was cut by a power loss): any cut or damage ends the read
 * quietly at that place and the points completed so far are returned; the track being read is returned with them.
 *
 * Write: GPX 1.1, creator "Deck Atlas", one <trk> per track, one <trkseg> per segment, one line per point.
 */
#pragma once

#include "places_gpx.hpp"
#include "tracks_model.hpp"

#include <atomic>
#include <cstddef>
#include <string>
#include <vector>

namespace atlas {

constexpr int kTracksParseKeep = 1000;       /* <trk> elements held at most when reading one file; the rest are only counted */

enum class TracksFileError { None, CannotRead, TooBig, NoTracks };

struct ParsedTrack {
    Track track;                             /* name cleaned ("" when the file gave none); segs empty when points are not kept */
    int points_total = 0;                    /* valid points seen (also past the limit) */
    int bad_points = 0;                      /* <trkpt> without a usable position */
    bool too_long = false;                   /* more than kTrackPointsMax valid points: the points were dropped */
    bool no_points() const { return points_total == 0; }
};

struct TracksGpxResult {
    TracksFileError error = TracksFileError::None;
    GpxError detail = GpxError::None;        /* the XML reason behind CannotRead / TooBig */
    std::vector<ParsedTrack> tracks;         /* in file order, at most kTracksParseKeep */
    int trk_total = 0;                       /* every top-level <trk> */
    int not_kept = 0;                        /* of those: beyond kTracksParseKeep (counted, not held) */
    int wpt_count = 0;                       /* top-level <wpt> (ignored here) */
    int rte_count = 0;                       /* top-level <rte> (ignored) */
    bool salvaged = false;                   /* salvage mode: the text ended early or was damaged */
    bool ok() const { return error == TracksFileError::None; }
};

struct TracksParseOptions {
    bool keep_points = true;                 /* false: only the numbers (the list reads every file this way) */
    bool salvage = false;
    std::size_t max_bytes = kGpxMaxBytes;
    std::atomic<int> *progress = nullptr;    /* valid points read so far */
};

TracksGpxResult parse_tracks_gpx(const std::string &text, const TracksParseOptions &opt = TracksParseOptions());

/* ---------------------------------------------------------------------------------------------- the writer */

/* "<?xml ...?>" and the opening <gpx> line, and the closing </gpx> */
std::string tracks_gpx_head();
std::string tracks_gpx_tail();
/* one whole <trk> with its segments (a segment without points is not written) */
std::string track_xml(const Track &t);
/* one <trkpt> line (indented as inside a <trkseg>) */
std::string trkpt_xml(const TrackPoint &p);
/* the start of a <trk>: "<trk>", its name, and no <trkseg> yet (the autosave file continues with <trkseg> and points) */
std::string track_open_xml(const std::string &name);
/* a whole file with one or more tracks */
std::string write_track_gpx(const Track &t);
std::string write_tracks_gpx(const std::vector<Track> &tracks);

} // namespace atlas
