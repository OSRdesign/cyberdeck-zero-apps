/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas tests: the LNS decoders and LnsTracker, on frames a real T114-GPS sent (tests/lns_fixtures.hpp: the real flags,
 * speeds, headings and times, invented coordinates) and on malformed, short, unknown-flag and invalid-value frames.
 */
#include "check.hpp"
#include "lns.hpp"
#include "lns_fixtures.hpp"

using namespace atlas;
using namespace atlas::lns;

namespace {
template <std::size_t N> Decoded dec(const std::uint8_t (&a)[N], LocationSpeed &o) { return decode_location_speed(a, N, o); }
template <std::size_t N> void feed(LnsTracker &t, const std::uint8_t (&a)[N], std::int64_t ms) { t.on_location_speed(a, N, ms); }
} // namespace

void test_lns()
{
    /* uuids */
    CHECK_EQ(uuid128(0x1819), std::string("00001819-0000-1000-8000-00805f9b34fb"));
    CHECK(uuid_is("00001819-0000-1000-8000-00805F9B34FB", 0x1819));
    CHECK(uuid_is("1819", 0x1819));
    CHECK(!uuid_is("00001818-0000-1000-8000-00805f9b34fb", 0x1819));
    CHECK(!uuid_is("", 0x1819));

    /* a 22 byte frame at a standstill: speed, location, elevation, UTC, status ok, 3D */
    LocationSpeed ls;
    CHECK(dec(fixtures::kStanding, ls) == Decoded::Ok);
    CHECK_EQ(ls.flags, 0x02cd);
    CHECK(ls.has_speed && ls.has_location && ls.has_elevation && ls.has_utc && !ls.has_heading);
    CHECK_NEAR(ls.speed_mps, 0.0, 1e-9);
    CHECK_NEAR(ls.lat, 46.8, 1e-7);
    CHECK_NEAR(ls.lon, 8.2, 1e-7);
    CHECK_NEAR(ls.elevation_m, 412.0, 1e-6);
    CHECK_EQ(ls.utc, std::string("2026-12-05T21:56:22Z"));
    CHECK_EQ(ls.status, kStatusOk);
    CHECK(ls.fix3d);

    /* a 24 byte frame with a heading */
    CHECK(dec(fixtures::kWalkHeading, ls) == Decoded::Ok);
    CHECK_EQ(ls.flags, 0x02dd);
    CHECK(ls.has_heading);
    CHECK_NEAR(ls.speed_mps, 1.79, 1e-9);
    CHECK_NEAR(ls.heading_deg, 39.29, 1e-9);
    CHECK_NEAR(ls.speed_mps * 3.6, 6.444, 1e-3);
    CHECK(dec(fixtures::kFastWalk, ls) == Decoded::Ok);
    CHECK_NEAR(ls.speed_mps, 3.30, 1e-9);
    CHECK_NEAR(ls.heading_deg, 233.14, 1e-9);
    CHECK(dec(fixtures::kSlowStep, ls) == Decoded::Ok);
    CHECK_NEAR(ls.speed_mps, 0.63, 1e-9);
    CHECK(!ls.has_heading);   /* below 3 km/h the T114 sends none */

    /* position quality, feature, battery, software revision */
    PositionQuality q;
    CHECK(decode_position_quality(fixtures::kQuality, sizeof fixtures::kQuality, q) == Decoded::Ok);
    CHECK_EQ(q.sats_used, 6);
    CHECK_EQ(q.sats_view, 14);
    CHECK_NEAR(q.hdop, 2.8, 1e-9);
    CHECK_EQ(q.status, kStatusOk);
    std::uint32_t bits = 0;
    CHECK(decode_feature(fixtures::kFeature, sizeof fixtures::kFeature, bits));
    CHECK_EQ(bits, 0x00108EDDu);
    CHECK(!decode_feature(fixtures::kFeature, 0, bits));
    int pct = -1;
    CHECK(decode_battery(fixtures::kBattery, 1, pct));
    CHECK_EQ(pct, 95);
    const std::uint8_t over[] = {101};
    CHECK(!decode_battery(over, 1, pct));
    CHECK(!decode_battery(over, 0, pct));
    CHECK_EQ(decode_text(fixtures::kSoftware, sizeof fixtures::kSoftware), std::string("0.10.0"));
    const std::uint8_t junk[] = {'a', 0x01, 'b'};
    CHECK_EQ(decode_text(junk, 3), std::string(""));
    const std::uint8_t nul[] = {'1', '.', '2', 0, 'x'};
    CHECK_EQ(decode_text(nul, 5), std::string("1.2"));

    /* short and empty frames: refused, nothing filled in */
    LocationSpeed keep;
    keep.lat = 12.5;
    CHECK(decode_location_speed(nullptr, 0, keep) == Decoded::TooShort);
    CHECK(decode_location_speed(fixtures::kStanding, 0, keep) == Decoded::TooShort);
    CHECK(decode_location_speed(fixtures::kStanding, 1, keep) == Decoded::TooShort);
    for (std::size_t n = 2; n < sizeof fixtures::kStanding; ++n) CHECK(decode_location_speed(fixtures::kStanding, n, keep) == Decoded::TooShort);
    CHECK_NEAR(keep.lat, 12.5, 1e-9);
    CHECK(decode_location_speed(fixtures::kStanding, sizeof fixtures::kStanding, keep) == Decoded::Ok);
    CHECK(decode_position_quality(fixtures::kQuality, 3, q) == Decoded::TooShort);

    /* a longer frame (a later field the decoder does not know) and unknown flag bits are tolerated */
    std::uint8_t longer[40] = {};
    for (std::size_t i = 0; i < sizeof fixtures::kStanding; ++i) longer[i] = fixtures::kStanding[i];
    longer[1] |= 0xFC;   /* bits 10..15 */
    CHECK(decode_location_speed(longer, sizeof longer, ls) == Decoded::Ok);
    CHECK(ls.has_location);
    /* total distance and rolling time are skipped in the right order */
    const std::uint8_t both[] = {0x27, 0x02, 0x10, 0x00, 0x01, 0x02, 0x03, 0x00, 0x1d, 0xe5, 0x1b, 0x80, 0x38, 0xe3, 0x04, 0x07};
    CHECK(decode_location_speed(both, sizeof both, ls) == Decoded::Ok);   /* speed, distance, location, rolling time, status ok */
    CHECK_NEAR(ls.speed_mps, 0.16, 1e-9);
    CHECK_NEAR(ls.lat, 46.8, 1e-7);

    /* invalid values */
    std::uint8_t bad[sizeof fixtures::kStanding];
    for (std::size_t i = 0; i < sizeof bad; ++i) bad[i] = fixtures::kStanding[i];
    bad[4] = 0xFF; bad[5] = 0xFF; bad[6] = 0xFF; bad[7] = 0x7F;   /* latitude 0x7FFFFFFF */
    CHECK(decode_location_speed(bad, sizeof bad, ls) == Decoded::Ok);
    CHECK(!ls.has_location);
    for (std::size_t i = 0; i < sizeof bad; ++i) bad[i] = fixtures::kStanding[i];
    bad[8] = 0x00; bad[9] = 0x00; bad[10] = 0x00; bad[11] = 0x80;  /* longitude 0x80000000 */
    CHECK(decode_location_speed(bad, sizeof bad, ls) == Decoded::Ok);
    CHECK(!ls.has_location);
    for (std::size_t i = 0; i < sizeof bad; ++i) bad[i] = fixtures::kStanding[i];
    bad[4] = 0x00; bad[5] = 0x28; bad[6] = 0x6B; bad[7] = 0x3B;   /* 99.0 degrees north: off the globe */
    CHECK(decode_location_speed(bad, sizeof bad, ls) == Decoded::Ok);
    CHECK(!ls.has_location);
    for (std::size_t i = 0; i < sizeof bad; ++i) bad[i] = fixtures::kStanding[i];
    bad[2] = 0xFF; bad[3] = 0xFF;                                   /* speed 655.35 m/s */
    CHECK(decode_location_speed(bad, sizeof bad, ls) == Decoded::Ok);
    CHECK(!ls.has_speed);
    for (std::size_t i = 0; i < sizeof bad; ++i) bad[i] = fixtures::kStanding[i];
    bad[12] = 0xFF; bad[13] = 0xFF; bad[14] = 0x7F;                 /* elevation 0x7FFFFF */
    CHECK(decode_location_speed(bad, sizeof bad, ls) == Decoded::Ok);
    CHECK(!ls.has_elevation);
    for (std::size_t i = 0; i < sizeof bad; ++i) bad[i] = fixtures::kStanding[i];
    bad[15] = 0; bad[16] = 0; bad[17] = 0;                          /* no date yet: year 0, month 0 */
    CHECK(decode_location_speed(bad, sizeof bad, ls) == Decoded::Ok);
    CHECK(!ls.has_utc && ls.utc.empty());
    for (std::size_t i = 0; i < sizeof bad; ++i) bad[i] = fixtures::kStanding[i];
    bad[17] = 2; bad[18] = 30;                                      /* 30 February */
    CHECK(decode_location_speed(bad, sizeof bad, ls) == Decoded::Ok);
    CHECK(!ls.has_utc);

    /* the tracker: a fix, a walk, no fix, a last known position, malformed frames */
    LnsTracker t;
    CHECK_EQ(t.last_status(), -1);
    CHECK_EQ(t.fix().kind, 0);
    t.on_position_quality(fixtures::kQuality, sizeof fixtures::kQuality, 900);
    CHECK_EQ(t.fix().sats_used, 6);
    CHECK_EQ(t.fix().sats_view, 14);
    CHECK_NEAR(t.fix().hdop, 2.8, 1e-9);
    feed(t, fixtures::kStanding, 1000);
    CHECK_EQ(t.fix().kind, 3);
    CHECK_NEAR(t.fix().lat, 46.8, 1e-7);
    CHECK(t.fix().has_alt);
    CHECK_NEAR(t.fix().alt_m, 412.0, 1e-6);
    CHECK_NEAR(t.fix().speed_mps, 0.0, 1e-9);
    CHECK_NEAR(t.fix().course_deg, -1, 1e-9);
    CHECK_EQ(t.fix().fix_ms, 1000);
    CHECK_EQ(t.fix().utc, std::string("2026-12-05T21:56:22Z"));
    CHECK_EQ(t.fix().sats_used, 6);
    feed(t, fixtures::kWalkHeading, 2000);
    CHECK_NEAR(t.fix().course_deg, 39.29, 1e-9);
    CHECK_EQ(t.fix().fix_ms, 2000);
    CHECK_EQ(t.last_notify_ms(), 2000);
    CHECK_EQ(t.notifications(), 2);
    t.on_location_speed(fixtures::kStanding, 5, 2500);   /* truncated: counted, nothing changes */
    CHECK_EQ(t.decode_errors(), 1);
    CHECK_EQ(t.fix().fix_ms, 2000);
    CHECK_EQ(t.notifications(), 2);
    t.on_location_speed(nullptr, 0, 2600);
    CHECK_EQ(t.decode_errors(), 2);

    /* status 3 (last known): the fix ends, its position is not kept */
    std::uint8_t last_known[sizeof fixtures::kStanding];
    for (std::size_t i = 0; i < sizeof last_known; ++i) last_known[i] = fixtures::kStanding[i];
    last_known[0] = 0x4D | 0x80;   /* bits 7-8 = 3 -> flags 0x03cd */
    last_known[1] = 0x03;
    t.on_location_speed(last_known, sizeof last_known, 3000);
    CHECK_EQ(t.last_status(), kStatusLastKnown);
    CHECK_EQ(t.fix().kind, 0);
    CHECK_EQ(t.last_notify_ms(), 3000);
    CHECK_EQ(t.fix().sats_used, 6);      /* the quality's numbers stay for the page */
    /* status 0 with no position fields at all (flags 0x0000 + nothing) */
    const std::uint8_t none[] = {0x00, 0x00};
    t.on_location_speed(fixtures::kStandingAgain, sizeof fixtures::kStandingAgain, 3500);
    CHECK_EQ(t.fix().kind, 3);
    t.on_location_speed(none, sizeof none, 4000);
    CHECK_EQ(t.last_status(), kStatusNone);
    CHECK_EQ(t.fix().kind, 0);
    /* status 2 (estimated): not a fix either */
    std::uint8_t est[sizeof fixtures::kStanding];
    for (std::size_t i = 0; i < sizeof est; ++i) est[i] = fixtures::kStanding[i];
    est[0] = 0x4D; est[1] = 0x03;   /* flags 0x034d: bit 8 set, bit 7 clear = status 2, bit 9 = 3D */
    t.on_location_speed(est, sizeof est, 4500);
    CHECK_EQ(t.last_status(), kStatusEstimated);
    CHECK_EQ(t.fix().kind, 0);

    /* 2D: status ok, bit 9 clear: no altitude */
    std::uint8_t two_d[sizeof fixtures::kStanding];
    for (std::size_t i = 0; i < sizeof two_d; ++i) two_d[i] = fixtures::kStanding[i];
    two_d[1] = 0x00;   /* flags 0x00cd: location, elevation, UTC, status ok, no 3D */
    two_d[0] = 0xCD;
    t.on_location_speed(two_d, sizeof two_d, 5000);
    CHECK_EQ(t.fix().kind, 2);
    CHECK(!t.fix().has_alt);

    /* rate: one a second */
    LnsTracker r;
    for (int i = 0; i < 6; ++i) feed(r, fixtures::kStanding, 1000 + i * 1000);
    CHECK_NEAR(r.rate(6000), 1.0, 0.05);
    LnsTracker one;
    feed(one, fixtures::kStanding, 1000);
    CHECK_NEAR(one.rate(1200), 0.0, 1e-9);
    r.reset();
    CHECK_EQ(r.notifications(), 0);
    CHECK_EQ(r.fix().kind, 0);
}
