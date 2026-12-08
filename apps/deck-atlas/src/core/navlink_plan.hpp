/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, T114 waypoints (0.5.0, phase A): the plans. Pure functions that decide, before anything is written anywhere, what a
 * send would put on the T114 and what a receive would add to Places. The preview pages show these counts; the user confirms; only
 * then does the client (navlink_client.hpp) write. No Bluetooth, no LVGL, no file.
 *
 * SEND (design canvas 4a, owner's "I agree with all your recommendations", docs/decisions.md 2026-12-07):
 *   every selected place falls in exactly one group, tested in this order:
 *     Skipped      the same place as an earlier one of the selection: its name cut to 24 bytes (compared ignoring ASCII case) and a
 *                  position within 5 m (kSamePlaceM, the rule of import), whatever group the earlier one fell in;
 *     Already there  the same place as a waypoint the T114 lists (same rule, the device's names compared as they are cut);
 *     No room      the T114 has no room left (its max_wp, and its free_bytes by a safe estimate), counted in list order, so the
 *                  first places that fit are sent and the rest are listed as No room;
 *     New          sent as it is;
 *     Name cut     sent with its name cut to 24 bytes at a character boundary (Atlas keeps the full name in Places).
 *   "to send" = New + Name cut. Counts are exclusive and add up to the selection.
 *
 * THE ID RULE (documented here and in docs/DEVELOPMENT.md): a waypoint's id is deterministic, positive and never 0:
 *     id = crc32("atlas:" + cut name + ":" + round(lat * 1e5) + ":" + round(lon * 1e5)) & 0x7FFFFFFF      (0 becomes 1)
 *   (zlib's CRC-32 over UTF-8; the rounding is about 1.1 m), then, while the id is one the T114 lists or one already given to an
 *   earlier place of this plan, id + 1 (wrapping inside 31 bits, skipping 0). Bit 31 stays clear: ids with bit 31 set are the
 *   device's own marks ("mark here"), ids made from NMEA names ("nmea:" prefix, also bit 31 clear) are other ranges that this rule
 *   only meets by chance, and then avoids because every id on the device is listed first. A put on an id the device holds would
 *   OVERWRITE that waypoint (NavLink puts overwrite), so a plan is only valid against a COMPLETE listing (list_complete).
 *
 * RECEIVE (canvas 6b): every waypoint the T114 lists falls in one group: No position (coordinates out of range or exactly 0, 0),
 * Already here (the same name cut to 24 bytes, ignoring ASCII case, within 5 m of a place in Places or of an earlier waypoint of
 * the list), Marks made on the T114 (id with bit 31 set: name "Mark n" and its time kept, owner ruling D4), New.
 * New and Marks are ticked and can be unticked; the other two cannot be added.
 */
#pragma once

#include "navlink_codec.hpp"
#include "place.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace atlas {
namespace navlink {

constexpr int kDefaultMaxWp = 128;     /* what a T114 holds when its HELLO says nothing */

/* What the plans need from HELLO. */
struct DeviceInfo {
    bool wp2 = false;                  /* feature bit 8: records with time (firmware 0.11); false: v1 messages, no time */
    int max_wp = kDefaultMaxWp;
    int wp_count = 0;
    std::uint32_t free_bytes = 0xFFFFFFFFu;   /* HELLO's free_bytes; the default means "not limited" */
    std::size_t max_frame = kMaxBody;  /* at most 240 */
    std::string fw;
};
DeviceInfo device_info(const Hello &h);
/* True when firmware text "0.9.2" is older than 0.10.0 (NavLink v1 frozen) or HELLO says no waypoints: Atlas then stops. An
 * unreadable text is not old (the features decide). */
bool firmware_too_old(const Hello &h);

/* ---- the mapping ---- */
std::int32_t to_e7(double degrees);                              /* rounded, 1e-7 degrees */
std::int16_t alt_from_ele(bool has_ele, double metres);          /* rounded; -32768 (unknown) when absent or out of the int16 range */
std::uint8_t symbol_for(const std::string &gpx_sym);             /* the 16 registered names and common Garmin / OsmAnd names, case and edge blanks ignored; 0 unknown */
std::string sym_text(std::uint8_t symbol);                       /* "Flag", "Home", ...; "" for 0 and unregistered values */
std::uint32_t time_for(const Place &p);                          /* UTC seconds, 0 when unknown or not in 1..2^32-1 */
std::uint32_t crc32(const std::uint8_t *d, std::size_t n);       /* zlib's */
std::uint32_t base_id(const std::string &cut_name, double lat, double lon);
/* The first free id from base on (see the id rule); taken is a sorted-or-not list of ids to avoid. */
std::uint32_t free_id(std::uint32_t base, const std::vector<std::uint32_t> &taken);

/* ---- send ---- */
enum class SendClass { New, NameCut, AlreadyThere, NoRoom, Skipped, Invalid };

struct SendItem {
    std::size_t place = 0;             /* index into the selection */
    SendClass cls = SendClass::New;
    std::string cut_name;              /* the name as the T114 will get it */
    std::size_t name_bytes = 0;        /* the full name's size (the preview says "was 63 bytes") */
    Waypoint wp;                       /* New and NameCut only: the record, id included */
};

struct SendPlan {
    std::vector<SendItem> items;       /* one per selected place, in the selection's order */
    int total = 0;                     /* places selected */
    int n_new = 0, n_cut = 0, n_there = 0, n_noroom = 0, n_skipped = 0, n_invalid = 0;
    bool wp2 = false;                  /* WP_PUT2 (with time) or WP_PUT (v1, no time) */
    int room = 0;                      /* waypoints the T114 can still take by count (the bytes are checked as well, see plan_send) */
    std::size_t max_frame = kMaxBody;
    bool list_complete = true;         /* the T114's listing was whole; false makes confirm() refuse */
    int to_send() const { return n_new + n_cut; }
    bool nothing_to_send() const { return to_send() == 0; }
};

/* selection: the places in the order they will be sent (the list's order). device: the T114's waypoints, all of them. */
SendPlan plan_send(const std::vector<Place> &selection, const std::vector<Waypoint> &device, const DeviceInfo &dev, bool list_complete = true);

/* What the client takes to write. It can only be made by confirm(), which is called when the user has pressed the final button
 * of the preview: no other way leads to a write. */
class ConfirmedSend {
public:
    const std::vector<Waypoint> &waypoints() const { return wps_; }
    bool wp2() const { return wp2_; }
    std::size_t max_frame() const { return max_frame_; }
private:
    friend std::optional<ConfirmedSend> confirm(const SendPlan &plan);
    std::vector<Waypoint> wps_;
    bool wp2_ = false;
    std::size_t max_frame_ = kMaxBody;
};
/* The waypoints of the plan's New and Name cut items, in order. Nothing (no object) when there is nothing to send, the listing was
 * not complete, an id is 0, has bit 31 or repeats, or a record is not valid. */
std::optional<ConfirmedSend> confirm(const SendPlan &plan);

/* ---- receive ---- */
enum class RecvClass { New, Mark, Here, NoPosition };

struct RecvItem {
    std::size_t dev = 0;               /* index into the T114's list */
    RecvClass cls = RecvClass::New;
    bool ticked = false;               /* New and Mark start ticked */
    Place place;                       /* what would be added (New and Mark); id 0 */
    std::string name;                  /* the device's name as listed (for the rows) */
    bool has_time = false;             /* the Mark / New carries a time (shown as its date) */
    std::int64_t time = 0;
};

struct RecvPlan {
    std::vector<RecvItem> items;       /* in the T114's order */
    int total = 0;
    int n_new = 0, n_mark = 0, n_here = 0, n_nopos = 0;
    int room = 0;                      /* places Places can still take (kPlacesMax - what it holds) */
    bool no_time = false;              /* the device keeps no time (v1 messages): marks have no date */
    int ticked() const;
    bool over_room() const { return ticked() > room; }
};

RecvPlan plan_receive(const std::vector<Waypoint> &device, const std::vector<Place> &existing, bool device_has_time);
/* The places of the ticked items, in order (names as the T114 gave them, symbol text, elevation, time). */
std::vector<Place> places_to_add(const RecvPlan &plan);

} // namespace navlink
} // namespace atlas
