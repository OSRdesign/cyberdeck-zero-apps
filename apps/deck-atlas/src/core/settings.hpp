/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas: the user's settings and where the app keeps its files. Pure text in and out (no LVGL, no map engine);
 * the file operations are plain POSIX and never throw.
 *
 * settings.conf (key=value lines, the launcher's state-file style; unknown keys and bad values keep the defaults):
 *   units=km|mi             the scale bar
 *   scale=auto|1x|1.5x|2x   the map's display scale (auto: the engine's choice from the panel density)
 *   cache=auto|128|256|512|1024   the viewing cache cap in MB (auto: the smaller of 512 MB and 10 % of free space)
 *   offline=on|off          no tile request at all (the engine's network switch)
 *   source=<id>             what the map shows: "" (absent) = every imported map file, else an archive or source id
 *   view=<lat>,<lon>,<zoom> the last view (absent before the first run ends)
 *   terms=<id>,<id>         the online sources whose terms the user accepted (asked once per source)
 *   gps=off|auto            the GPS receiver (off: no port is ever opened)
 *   gps_port=auto|/dev/ttyXXX   which serial port (auto: the first that talks NMEA)
 *   gps_speed=auto|4800|9600|38400|115200   the receiver's speed (auto: tried in turn)
 *   gps_source=auto|usb|ble  the position source (auto, the default, is not written: a USB receiver when one is there,
 *                           else the Bluetooth GPS chosen)
 *   gps_ble=AA:BB:CC:DD:EE:FF   the Bluetooth GPS chosen (a device paired in the launcher); private, only in this file
 *   gps_ble_name=<text>     its name as chosen (1..48 bytes of UTF-8, no control characters)
 *   ble_hint=1              the first-use hint of the Bluetooth GPS page was shown
 *   tracks_on=<id>,<id>     saved tracks the user chose to show on the map (a track is shown by default only when it is the newest)
 *   tracks_off=<id>,<id>    saved tracks the user chose to hide (the newest included)
 *   routes_on=<id>,<id>     saved routes shown on the map (a route is hidden unless the user showed it; a route made in the editor is shown)
 *   routes_sent=<id>:<yyyymmdd>:<shape>,...   the last send of a route from this deck to the BLE GPS (the day, UTC, and the positions'
 *                           hash then: the route page says "sent 2026-12-10" or "changed since"); a record, nothing is asked of the device
 *   routes_sent_gps=<id>:<hex>,...   (0.8.0) the id that send got on the BLE GPS (the upload's id, 1 to 8 hex digits), for Follow
 *                           route; only for a route with a routes_sent record. Its own line, not a 4th field of routes_sent: 0.7.0 reads
 *                           routes_sent records of exactly three fields and ignores unknown keys, so a 0.7.0 that reads this file keeps
 *                           every record it knows (it drops this line when it saves; Follow then matches by name and size)
 * API keys are never in this file: the engine keeps them in its store, mode 0600.
 *
 * The folder is $DECKATLAS_CONFIG_DIR when set (tests), else $XDG_CONFIG_HOME/deck-atlas, else ~/.config/deck-atlas.
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace atlas {

enum class Units { Km, Mi };
enum class GpsSourceMode { Auto, Usb, Ble };

struct View {
    bool set = false;
    double lat = 0, lon = 0;
    int zoom = 0;
};

/* The record of a route's last send from this deck (Routes, 0.7.0). */
struct RouteSent {
    std::string id;
    std::string date;                   /* "20261210" (UTC) */
    std::uint64_t shape = 0;            /* RouteInfo::shape when it was sent */
    std::uint32_t gps_id = 0;           /* the id it got on the BLE GPS (0.8.0); 0 unknown (sent by 0.7.0, or the line was lost) */
};

struct Settings {
    Units units = Units::Km;
    float scale = 0.0f;                 /* 0 = Auto, else 1, 1.5 or 2 */
    int cache_mb = 0;                   /* 0 = Auto, else 128, 256, 512 or 1024 */
    bool offline = false;
    std::string source;                 /* "" = every map file */
    View view;
    std::vector<std::string> terms;     /* accepted, sorted, unique */
    bool gps = false;                   /* "Auto" when true: read the receiver; the default is Off */
    std::string gps_port;               /* "" = Auto, else "/dev/tty..." (valid_gps_port) */
    int gps_baud = 0;                   /* 0 = Auto, else 4800, 9600, 38400 or 115200 */
    GpsSourceMode gps_source = GpsSourceMode::Auto;
    std::string gps_ble;                /* "" = none chosen, else "AA:BB:CC:DD:EE:FF" */
    std::string gps_ble_name;           /* "" unknown */
    bool ble_hint = false;              /* the first-use hint was shown */
    std::vector<std::string> tracks_on, tracks_off;   /* the user's show / hide choices of the saved tracks (ids, sorted, unique, disjoint) */
    std::vector<std::string> routes_on;               /* the saved routes shown on the map (ids, sorted, unique) */
    std::vector<RouteSent> routes_sent;               /* sorted by id, unique */
};

std::string serialize_settings(const Settings &s);
Settings parse_settings(const std::string &text);

/* The choices of each setting, in the order a tap or Enter cycles them. */
Units next_units(Units u);
float next_scale(float s);              /* Auto -> 1x -> 1.5x -> 2x -> Auto */
int next_cache_mb(int mb);              /* Auto -> 128 -> 256 -> 512 -> 1024 -> Auto */
bool valid_cache_mb(int mb);
float snap_scale(float s);              /* 0 stays 0 (Auto); anything else to the nearest of 1, 1.5, 2 */

/* The GPS settings: a device path is "/dev/tty" and 1..24 characters of [A-Za-z0-9_.-]; the speeds are the four the
 * reader offers. */
bool valid_gps_port(const std::string &path);
bool valid_gps_baud(int baud);                    /* 0 (Auto), 4800, 9600, 38400, 115200 */
int next_gps_baud(int baud);                      /* Auto -> 9600 -> 4800 -> 38400 -> 115200 -> Auto */
/* The next value of the Port row: Auto, then each present port in the order given, then Auto again. A chosen port that
 * is not present goes back to Auto. */
std::string next_gps_port(const std::string &current, const std::vector<std::string> &present);

/* The Bluetooth GPS settings. A name is 1..48 bytes of UTF-8 without control characters (a CJK name is fine). */
bool valid_ble_name(const std::string &name);
GpsSourceMode next_gps_source(GpsSourceMode m);   /* Auto -> USB GPS -> Bluetooth GPS -> Auto */
const char *gps_source_key(GpsSourceMode m);      /* "auto" "usb" "ble" */

/* Terms: accepted once per source id (switching a source off and on again does not ask again). */
bool terms_accepted(const Settings &s, const std::string &id);
void accept_terms(Settings &s, const std::string &id);

/* Saved tracks on the map: a track is shown when the user said so, hidden when the user said so, else shown only when it is the newest of the list. */
bool track_shown(const Settings &s, const std::string &id, const std::string &newest_id);
void set_track_shown(Settings &s, const std::string &id, bool shown);   /* an explicit choice (the lists stay disjoint) */
/* Forgets the choices of tracks that are not in `ids` (deleted or gone); true when something was dropped. */
bool prune_track_choices(Settings &s, const std::vector<std::string> &ids);
constexpr std::size_t kTrackChoicesMax = 400;

/* Saved routes on the map: shown only when the user said so (Routes, 0.7.0). */
bool route_shown(const Settings &s, const std::string &id);
void set_route_shown(Settings &s, const std::string &id, bool shown);
/* The last send of a route from this deck: nullptr when there was none. date: "YYYYMMDD". */
const RouteSent *route_sent(const Settings &s, const std::string &id);
/* gps_id: the id the send got on the BLE GPS (RouteSendResult::id of a committed send); 0 unknown. A new send replaces the record. */
void note_route_sent(Settings &s, const std::string &id, const std::string &date, std::uint64_t shape, std::uint32_t gps_id = 0);
/* The id the last send of a route from this deck got on the BLE GPS (Follow route matches it first); 0 when unknown. */
std::uint32_t sent_route_gps_id(const Settings &s, const std::string &id);
/* Forgets the shown choices and send records of routes that are not in `ids`; true when something was dropped. */
bool prune_route_choices(Settings &s, const std::vector<std::string> &ids);
constexpr std::size_t kRouteChoicesMax = 200;

/* A source / archive id as the engine spells them: [a-z0-9._-], 1..63 characters. */
bool valid_id(const std::string &id);

/* The folder of the app's files (see above; "" when no home is known). */
std::string config_dir();
/* mkdir -p with mode 0700. */
bool make_dirs(const std::string &path);
/* The whole file, at most max_bytes (false when missing or larger). */
bool read_small_file(const std::string &path, std::string &out, std::size_t max_bytes = 64 * 1024);
/* Temp file (mode 0600), fsync, rename, fsync of the folder. */
bool write_file_atomic(const std::string &path, const std::string &data);

} // namespace atlas
