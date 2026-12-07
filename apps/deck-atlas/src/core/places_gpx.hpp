/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Places: GPX 1.0 and 1.1 waypoints in and out. Written fresh for this app (no code of any GPX library): a small
 * XML reader that only looks for what a place needs, and a writer.
 *
 * Read: the top-level <wpt> of the <gpx> element only (a <wpt> deeper in the tree is not a place); lat and lon are required
 * attributes (a number within +-90 and +-180, else the waypoint counts as "No position"); the children name, ele, time, sym,
 * desc (cmt when there is no desc) are kept, every other tag is dropped (decision D4); tracks and routes are not read (they are
 * noted). Names get the text rules of place.hpp (control characters out, 100 characters), a nameless waypoint stays nameless
 * here (the store gives it "Place n").
 *
 * Safe on hostile input: nothing is expanded (no DOCTYPE entity, no external entity: only the five predefined entities and
 * numeric references are read, any other &name; stays as the text it is), the element depth is limited, text is gathered only
 * for the fields that are kept and only up to a limit each, the file size is limited, and an unclosed or mismatched tag is an
 * error (nothing is returned then). Never throws on bad input, never reads outside the text.
 *
 * Write: GPX 1.1, creator "Deck Atlas", one <wpt> per place with ele, time (UTC, Z), name, desc, sym in the schema's order,
 * every text escaped.
 */
#pragma once

#include "place.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace atlas {

constexpr std::size_t kGpxMaxBytes = 16u * 1024u * 1024u; /* a file over this is "too big" (a GPX of 2000 places is about 400 KB) */
constexpr int kGpxMaxDepth = 64;
constexpr int kGpxKeepMax = 20000;                        /* waypoints held in memory at most; the rest only counted */

enum class GpxError { None, TooBig, NotXml, NotGpx, Damaged };

struct GpxResult {
    GpxError error = GpxError::None;
    std::vector<Place> places;        /* the waypoints with a position, in file order (at most kGpxKeepMax) */
    int wpt_total = 0;                /* every top-level <wpt> */
    int no_position = 0;              /* of those: lat or lon missing, not a number, or out of range */
    int not_kept = 0;                 /* of those with a position: more than kGpxKeepMax (counted, not held) */
    bool has_tracks = false;          /* a <trk> or <rte> was seen (not read) */
    bool ok() const { return error == GpxError::None; }
};

/* progress (optional): the number of waypoints read so far, updated while reading (another thread may look at it). */
GpxResult parse_gpx(const std::string &text, std::atomic<int> *progress = nullptr, std::size_t max_bytes = kGpxMaxBytes);

/* The text of a GPX 1.1 file with these places (their id, a number of this run, is not written). */
std::string write_gpx(const std::vector<Place> &places);

/* "2026-12-05T21:56:03Z", also "...03.5Z" and "...03+02:00" and no zone (taken as UTC); false when it is not a date and time. */
bool parse_gpx_time(const std::string &text, std::int64_t &out);
std::string format_gpx_time(std::int64_t t);

/* The XML text of s: & < > " ' escaped, characters XML cannot hold dropped. */
std::string xml_escape(const std::string &s);

} // namespace atlas
