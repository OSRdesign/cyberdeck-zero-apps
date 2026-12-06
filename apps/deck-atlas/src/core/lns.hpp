/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas: the Bluetooth Location and Navigation Service (LNS 0x1819) as bytes: the decoders of the values a Bluetooth
 * GPS notifies, and LnsTracker, which folds them into a Fix the way FixTracker folds NMEA sentences. Pure: no Bluetooth, no
 * LVGL, the clock is a parameter (CLOCK_MONOTONIC in ms).
 *
 * What is decoded (Bluetooth SIG, Location and Navigation Service 1.0; the layouts were checked against a real T114-GPS,
 * docs/decisions.md):
 *   Location and Speed 0x2A67  flags u16 (bit 0 speed, 1 total distance, 2 location, 3 elevation, 4 heading, 5 rolling
 *                              time, 6 UTC time, 7-8 position status 0 none / 1 ok / 2 estimated / 3 last known, 9 the
 *                              speed and distance are 3D); then the fields the flags announce, in that order: speed u16
 *                              0.01 m/s, total distance u24 0.1 m, latitude and longitude s32 1e-7 degrees, elevation s24
 *                              0.01 m, heading u16 0.01 degrees, rolling time u8 s, UTC year u16 month day hour minute second.
 *   Position Quality 0x2A69    flags u16 (bit 0 satellites in the solution, 1 in view, 2 time to first fix, 3 EHPE, 4 EVPE,
 *                              5 HDOP, 6 VDOP, 7-8 position status), then u8, u8, u16, u32, u32, u8 (0.2 steps), u8.
 *   LN Feature 0x2A6A          u32 of feature bits (read once).
 *   Battery Level 0x2A19       u8 percent.   Device Information, Software Revision 0x2A28: text.
 * The decoders trust nothing: a frame shorter than its flags announce is refused, a field with the "not known" value is
 * dropped, unknown flag bits are ignored, a position outside the globe is not a position.
 *
 * Only a position status of 1 (ok) is a fix. A last known position (3), an estimated one (2) and no position (0) are "the
 * GPS has no fix": the map never draws them as the current position.
 */
#pragma once

#include "gps_fix.hpp"

#include <cstddef>
#include <cstdint>
#include <string>

namespace atlas {
namespace lns {

constexpr std::uint16_t kServiceLns = 0x1819;
constexpr std::uint16_t kCharLocationSpeed = 0x2A67;
constexpr std::uint16_t kCharPositionQuality = 0x2A69;
constexpr std::uint16_t kCharFeature = 0x2A6A;
constexpr std::uint16_t kServiceBattery = 0x180F;
constexpr std::uint16_t kCharBatteryLevel = 0x2A19;
constexpr std::uint16_t kServiceDeviceInfo = 0x180A;
constexpr std::uint16_t kCharSoftwareRev = 0x2A28;

/* "00001819-0000-1000-8000-00805f9b34fb" for 0x1819 (lower case, as BlueZ spells it). */
std::string uuid128(std::uint16_t short_uuid);
/* True when a UUID text names that 16-bit UUID (the long form or "1819", either case). */
bool uuid_is(const std::string &uuid, std::uint16_t short_uuid);

constexpr int kStatusNone = 0, kStatusOk = 1, kStatusEstimated = 2, kStatusLastKnown = 3;

struct LocationSpeed {
    std::uint16_t flags = 0;
    bool has_speed = false, has_location = false, has_elevation = false, has_heading = false, has_utc = false;
    double speed_mps = 0, lat = 0, lon = 0, elevation_m = 0, heading_deg = 0;
    std::string utc;              /* "2026-12-05T21:56:22Z", "" when absent or not a date */
    int status = kStatusNone;     /* bits 7-8 */
    bool fix3d = false;           /* bit 9 */
};

enum class Decoded { Ok, TooShort };

/* Decodes one notification. TooShort: fewer than 2 bytes, or fewer than the flags announce (nothing is filled in then). */
Decoded decode_location_speed(const std::uint8_t *data, std::size_t len, LocationSpeed &out);

struct PositionQuality {
    std::uint16_t flags = 0;
    int sats_used = -1, sats_view = -1;     /* < 0 unknown */
    double hdop = -1;                       /* < 0 unknown */
    int status = kStatusNone;
};
Decoded decode_position_quality(const std::uint8_t *data, std::size_t len, PositionQuality &out);

/* LN Feature: the u32 of feature bits (a shorter value is padded with zeros, none at all is refused). */
bool decode_feature(const std::uint8_t *data, std::size_t len, std::uint32_t &bits);
/* Battery Level: 0..100, false for anything else (an empty value, above 100). */
bool decode_battery(const std::uint8_t *data, std::size_t len, int &percent);
/* The software revision text: printable ASCII only, at most 24 characters; "" when there is nothing usable. */
std::string decode_text(const std::uint8_t *data, std::size_t len);

/* Folds the notifications into a Fix. A notification with a fix (status 1, a valid position) makes it current: kind 2D, or 3D
 * with the flag of bit 9, fix_ms the arrival time (the device's clock is never used for ages: a radio link has jitter). One
 * without ends the fix (kind 0): the last known position of a GPS that lost its satellites is not shown. A frame that does not
 * decode is counted and changes nothing. */
class LnsTracker {
public:
    void on_location_speed(const std::uint8_t *data, std::size_t len, std::int64_t now_ms);
    void on_position_quality(const std::uint8_t *data, std::size_t len, std::int64_t now_ms);
    void reset();

    const Fix &fix() const { return fix_; }
    const PositionQuality &quality() const { return quality_; }
    int last_status() const { return last_status_; }                 /* of the newest Location and Speed, -1 none yet */
    std::int64_t last_notify_ms() const { return last_notify_ms_; }  /* arrival of the newest Location and Speed that decoded, 0 none */
    std::int64_t last_fix_ms() const { return fix_.fix_ms; }
    int notifications() const { return notifications_; }
    int decode_errors() const { return decode_errors_; }
    /* Location and Speed notifications per second over the last 5 s. */
    double rate(std::int64_t now_ms) const;

private:
    Fix fix_;
    PositionQuality quality_;
    bool have_quality_ = false;
    int last_status_ = -1;
    std::int64_t last_notify_ms_ = 0;
    int notifications_ = 0, decode_errors_ = 0;
    std::int64_t arrivals_[8] = {};
    int arrival_next_ = 0;
};

} // namespace lns
} // namespace atlas
