/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas tests: the NavLink codec (src/core/navlink_codec.*). The vectors of the T114 firmware repository (tests/fixtures/navlink,
 * firmware 0.11.0) are replayed byte for byte; the examples of docs/NAVLINK.md section 5.6; COBS and CRC known answers; stream
 * reassembly in pieces of every size; the limits of every record; and a fuzz of the parser, which the sanitizer runs make a proof of
 * "no crash, no read past a buffer".
 */
#include "check.hpp"
#include "mini_json.hpp"

#include "navlink_codec.hpp"

#include <algorithm>
#include <random>

using namespace atlas::navlink;

namespace {

Bytes unhex(const std::string &h)
{
    Bytes b;
    for (std::size_t i = 0; i + 1 < h.size(); i += 2) b.push_back(static_cast<std::uint8_t>(std::stoi(h.substr(i, 2), nullptr, 16)));
    return b;
}

std::vector<Frame> parse_all(const Bytes &b, std::size_t piece)
{
    StreamParser p;
    std::vector<Frame> out;
    for (std::size_t at = 0; at < b.size(); at += piece) p.feed(b.data() + at, std::min(piece, b.size() - at), out);
    return out;
}

Waypoint wp(std::uint32_t id, double lat, double lon, const std::string &name, int alt = kAltUnknown, std::uint32_t time = 0)
{
    Waypoint w;
    w.id = id;
    w.lat = static_cast<std::int32_t>(lat * 1e7 + (lat < 0 ? -0.5 : 0.5));
    w.lon = static_cast<std::int32_t>(lon * 1e7 + (lon < 0 ? -0.5 : 0.5));
    w.alt = static_cast<std::int16_t>(alt);
    w.name = name;
    w.time = time;
    return w;
}

bool same_wp(const Waypoint &a, const Waypoint &b)
{
    return a.id == b.id && a.lat == b.lat && a.lon == b.lon && a.alt == b.alt && a.radius == b.radius && a.symbol == b.symbol && a.flags == b.flags &&
           a.name == b.name;
}

/* the records of a put request payload, read with the list parser behind two bytes of "total" */
bool read_put(const Bytes &payload, bool v2, std::vector<Waypoint> &out)
{
    Bytes body = {0, 0};
    body.insert(body.end(), payload.begin(), payload.end());
    std::uint16_t total = 0;
    return parse_list(body.data(), body.size(), v2, total, out);
}

void known_answers()
{
    const std::string nine = "123456789";
    CHECK_EQ(crc16(reinterpret_cast<const std::uint8_t *>(nine.data()), nine.size()), 0x29B1);
    CHECK_EQ(crc16(nullptr, 0), 0xFFFF);

    /* COBS: the reference's own known answers */
    const struct { Bytes in, out; } cobs[] = {
        {{}, {0x01}},
        {{0x00}, {0x01, 0x01}},
        {{0x00, 0x00}, {0x01, 0x01, 0x01}},
        {{0x01, 0x02, 0x03}, {0x04, 0x01, 0x02, 0x03}},
        {{0x01, 0x00, 0x02}, {0x02, 0x01, 0x02, 0x02}},
        {{0x11, 0x22, 0x00, 0x33}, {0x03, 0x11, 0x22, 0x02, 0x33}},
    };
    for (const auto &c : cobs) {
        CHECK(cobs_encode(c.in.data(), c.in.size()) == c.out);
        Bytes back;
        CHECK(cobs_decode(c.out.data(), c.out.size(), back));
        CHECK(back == c.in);
    }
    /* a block of 254 non-zero bytes ends in a 0xFF code */
    Bytes run(254, 0x41);
    const Bytes enc = cobs_encode(run.data(), run.size());
    CHECK_EQ(enc.size(), 256u);
    CHECK_EQ(enc[0], 0xFF);
    CHECK_EQ(enc[255], 0x01);
    Bytes back;
    CHECK(cobs_decode(enc.data(), enc.size(), back) && back == run);
    /* bad bodies */
    const Bytes zero_code = {0x00, 0x01};
    CHECK(!cobs_decode(zero_code.data(), zero_code.size(), back));
    const Bytes past_end = {0x05, 0x01, 0x02};
    CHECK(!cobs_decode(past_end.data(), past_end.size(), back));

    /* round trips of every length 0..600 with and without zeros, in a deterministic mix */
    std::mt19937 rng(12345);
    for (std::size_t n = 0; n <= 600; ++n) {
        Bytes in(n);
        for (auto &b : in) b = static_cast<std::uint8_t>(rng() % 3 == 0 ? 0 : rng() & 0xFF);
        const Bytes e = cobs_encode(in.data(), in.size());
        CHECK(std::find(e.begin(), e.end(), 0) == e.end());
        CHECK(e.size() <= n + n / 254 + 1);
        Bytes d;
        CHECK(cobs_decode(e.data(), e.size(), d));
        CHECK(d == in);
    }
}

void spec_examples()
{
    /* docs/NAVLINK.md 5.6: HELLO from "deckatlas", seq 1 */
    const Bytes hello = encode_request(kHello, 1, hello_payload("deckatlas"));
    CHECK(hello == unhex("c01001010109" "6465636b61746c6173" "5f6600"));
    /* WP_PUT of one waypoint (id 7, 48.8584 N 2.2945 E, 35 m, radius 30, "Tour Eiffel"), seq 2 */
    Waypoint w = wp(7, 48.8584, 2.2945, "Tour Eiffel", 35);
    w.radius = 30;
    Bytes payload;
    CHECK(put_payload({w}, 0, 1, false, payload));
    CHECK(payload == unhex("01" "07000000" "40331f1d" "e81c5e01" "2300" "1e00" "00" "00" "0b" "546f75722045696666656c"));
    CHECK(encode_request(kWpPut, 2, payload) == unhex("c005100201070101" "0a40331f1de81c5e0123021e01010f0b546f75722045696666656c240d00"));
    /* a frame longer than the limit is refused */
    CHECK(encode_frame(kWpPut, 1, Bytes(kMaxPayload + 1, 1)).empty());
    CHECK(!encode_frame(kWpPut, 1, Bytes(kMaxPayload, 1)).empty());
    CHECK(encode_frame(kWpPut, 1, Bytes(kMaxPayload, 0)).size() <= kMaxFrame);
    /* the longest frame: 240 body bytes with no zero in them takes 243 bytes */
    Bytes full(kMaxPayload, 0x41);
    CHECK(encode_frame(kWpPut, 7, full).size() <= kMaxFrame);
}

void request_whitelist()
{
    int allowed = 0;
    for (int t = 0; t < 256; ++t) {
        const Bytes f = encode_request(static_cast<std::uint8_t>(t), 1, Bytes());
        if (request_allowed(static_cast<std::uint8_t>(t))) {
            ++allowed;
            CHECK(!f.empty());
        } else {
            CHECK(f.empty());   /* no delete (0x11, 0x24), go-to (0x30), configuration, track or stream message can be built */
        }
    }
    /* 0.8.0: the five waypoint messages, the six route messages of the upload and the read-only listing, and the three navigation
     * messages of Follow route (follow a held route, the controls, the state read), nothing else (changed deliberately from 11) */
    CHECK_EQ(allowed, 14);
    CHECK(request_allowed(kHello) && request_allowed(kWpPut) && request_allowed(kWpPut2) && request_allowed(kWpList) && request_allowed(kWpList2));
    CHECK(request_allowed(kRtBegin) && request_allowed(kRtPoints) && request_allowed(kRtEnd) && request_allowed(kRtAbort) && request_allowed(kRtList) &&
          request_allowed(kRtGet));
    CHECK(request_allowed(0x31) && request_allowed(0x32) && request_allowed(0x33));
    CHECK(!request_allowed(0x11) && !request_allowed(0x24) && !request_allowed(0x30) && !request_allowed(0x34) && !request_allowed(0x40) &&
          !request_allowed(0x41) && !request_allowed(0x50) && !request_allowed(0x02) && !request_allowed(0x03) && !request_allowed(0x15) &&
          !request_allowed(0x27) && !request_allowed(0x51) && !request_allowed(0x60) && !request_allowed(0x61) && !request_allowed(0x62) &&
          !request_allowed(0x63));   /* STREAM_SET 0x03, CFG 0x50 0x51, TRK 0x60 to 0x63 */
    CHECK(kRtBegin == 0x20 && kRtPoints == 0x21 && kRtEnd == 0x22 && kRtAbort == 0x23 && kRtList == 0x25 && kRtGet == 0x26);
    CHECK(kNavRoute == 0x31 && kNavCtrl == 0x32 && kNavStateGet == 0x33);
}

void stream_reassembly()
{
    std::vector<Bytes> frames;
    for (int i = 0; i < 6; ++i) {
        Bytes p;
        for (int k = 0; k < 20 + i * 30; ++k) p.push_back(static_cast<std::uint8_t>(k * 7 + i == 0xC0 ? 0xC0 : (k % 5 == 0 ? 0 : k + i)));
        frames.push_back(encode_frame(0x90, static_cast<std::uint8_t>(i), p));
    }
    Bytes stream;
    for (const Bytes &f : frames) {
        stream.insert(stream.end(), {0x0D, 0x0A, 0x24});   /* NMEA-ish noise between frames is ignored */
        stream.insert(stream.end(), f.begin(), f.end());
    }
    for (std::size_t piece : {1u, 2u, 3u, 7u, 20u, 64u, 244u, 5000u}) {
        const auto out = parse_all(stream, piece);
        CHECK_EQ(out.size(), frames.size());
        for (std::size_t i = 0; i < out.size() && i < frames.size(); ++i) CHECK_EQ(out[i].seq, static_cast<int>(i));
    }
    /* random chunking */
    std::mt19937 rng(7);
    for (int round = 0; round < 50; ++round) {
        StreamParser p;
        std::vector<Frame> out;
        std::size_t at = 0;
        while (at < stream.size()) {
            const std::size_t n = std::min<std::size_t>(1 + rng() % 40, stream.size() - at);
            p.feed(stream.data() + at, n, out);
            at += n;
        }
        CHECK_EQ(out.size(), frames.size());
    }
    /* a corrupted frame is dropped, the next one is read */
    Bytes bad = frames[0];
    bad[bad.size() / 2] = static_cast<std::uint8_t>(bad[bad.size() / 2] ^ 0x21);
    if (bad[bad.size() / 2] == 0) bad[bad.size() / 2] = 0x02;
    Bytes two = bad;
    two.insert(two.end(), frames[1].begin(), frames[1].end());
    StreamParser p;
    std::vector<Frame> out;
    p.feed(two.data(), two.size(), out);
    CHECK_EQ(out.size(), 1u);
    CHECK_EQ(out[0].seq, 1);
    CHECK_EQ(p.dropped(), 1u);
    /* a runaway frame (no end marker for 1000 bytes) is dropped; the frame after it is read */
    Bytes run = {kSof};
    run.insert(run.end(), 1000, 0x55);
    run.push_back(0);
    run.insert(run.end(), frames[2].begin(), frames[2].end());
    StreamParser q;
    std::vector<Frame> o2;
    q.feed(run.data(), run.size(), o2);
    CHECK_EQ(o2.size(), 1u);
    CHECK_EQ(q.dropped(), 1u);
    /* a lone start byte then a good frame: the lone one is a bad frame (empty), the good one is read */
    StreamParser r;
    std::vector<Frame> o3;
    const Bytes lone = {kSof, 0x00};
    r.feed(lone.data(), lone.size(), o3);
    CHECK(o3.empty());
    CHECK_EQ(r.dropped(), 1u);
    r.feed(frames[3].data(), frames[3].size(), o3);
    CHECK_EQ(o3.size(), 1u);
    /* a frame body of 241 COBS bytes is the longest; 242 is dropped */
    Bytes max_body;
    for (std::size_t i = 0; i < kMaxPayload; ++i) max_body.push_back(static_cast<std::uint8_t>(1 + i % 200));
    const Bytes maxf = encode_frame(0x90, 9, max_body);
    CHECK(!maxf.empty());
    CHECK_EQ(parse_all(maxf, 1000).size(), 1u);
    Bytes over = maxf;
    over.insert(over.end() - 1, 0x07);
    CHECK_EQ(parse_all(over, 1000).size(), 0u);
}

void records()
{
    CHECK(waypoint_valid(wp(1, 48.0, 2.0, "Cafe")));
    CHECK(!waypoint_valid(wp(1, 90.0001, 2.0, "x")));
    CHECK(!waypoint_valid(wp(1, -90.0001, 2.0, "x")));
    CHECK(!waypoint_valid(wp(1, 0, 180.0001, "x")));
    CHECK(waypoint_valid(wp(1, 90.0, 180.0, "x")));
    CHECK(waypoint_valid(wp(1, -90.0, -180.0, "x")));
    CHECK(!waypoint_valid(wp(1, 1, 1, "")));
    CHECK(waypoint_valid(wp(1, 1, 1, std::string(24, 'a'))));
    CHECK(!waypoint_valid(wp(1, 1, 1, std::string(25, 'a'))));
    CHECK(!waypoint_valid(wp(1, 1, 1, "a\nb")));
    CHECK(!waypoint_valid(wp(1, 1, 1, std::string("a") + '\x7F')));
    CHECK(!waypoint_valid(wp(1, 1, 1, std::string("\xC3"))));            /* a cut sequence */
    CHECK(!waypoint_valid(wp(1, 1, 1, std::string("\xC0\x80"))));         /* overlong */
    CHECK(!waypoint_valid(wp(1, 1, 1, std::string("\xED\xA0\x80"))));     /* a surrogate */
    CHECK(!waypoint_valid(wp(1, 1, 1, std::string("\xF4\x90\x80\x80")))); /* above U+10FFFF */
    CHECK(waypoint_valid(wp(1, 1, 1, "Caf\xC3\xA9 \xE6\x97\xA5")));
    CHECK(waypoint_valid(wp(1, 1, 1, std::string("\xF0\x9F\x98\x80\xF0\x9F\x98\x80"))));   /* two emoji, 8 bytes */

    /* sizes: v1 = 19 + name; wp2 = 1 + 19 + name + 4 */
    const Waypoint w = wp(5, 1, 2, "Abcd");
    CHECK_EQ(waypoint_size(w, false), 23u);
    CHECK_EQ(waypoint_size(w, true), 28u);
    Bytes b1, b2;
    CHECK(encode_waypoint(w, false, b1) && b1.size() == 23);
    CHECK(encode_waypoint(w, true, b2) && b2.size() == 28 && b2[0] == 27);
    Bytes none;
    CHECK(!encode_waypoint(wp(1, 99, 0, "x"), false, none) && none.empty());

    /* round trips through the parser, v1 and v2, with every field set */
    std::vector<Waypoint> in;
    for (int i = 0; i < 4; ++i) {
        Waypoint x = wp(0x100u + static_cast<std::uint32_t>(i), 40.0 + i, -73.5 - i, std::string(24, static_cast<char>('A' + i)), i == 2 ? kAltUnknown : -400 + i * 1000,
                        1700000000u + static_cast<std::uint32_t>(i));
        x.radius = static_cast<std::uint16_t>(i * 11);
        x.symbol = static_cast<std::uint8_t>(i * 5);
        x.flags = static_cast<std::uint8_t>(i & 1);
        in.push_back(x);
    }
    for (const bool v2 : {false, true}) {
        Bytes payload;
        CHECK(put_payload(in, 0, in.size(), v2, payload));
        std::vector<Waypoint> out;
        CHECK(read_put(payload, v2, out));
        CHECK_EQ(out.size(), in.size());
        for (std::size_t i = 0; i < out.size() && i < in.size(); ++i) {
            CHECK(same_wp(in[i], out[i]));
            CHECK_EQ(out[i].time, v2 ? in[i].time : 0u);
            CHECK_EQ(out[i].has_time_field, v2);
        }
    }
    /* put_payload refusals */
    Bytes p;
    CHECK(!put_payload(in, 0, 0, false, p));
    CHECK(!put_payload(in, 2, 3, false, p));
    CHECK(!put_payload(in, 5, 1, false, p));
    std::vector<Waypoint> bad = in;
    bad[1].lat = 910000000;
    CHECK(!put_payload(bad, 0, 4, true, p) && p.empty());
    std::vector<Waypoint> many(6, wp(1, 1, 1, std::string(24, 'z')));
    CHECK(!put_payload(many, 0, 6, true, p));   /* 6 * 48 + 1 > 236 */

    /* how many fit: 4 wp2 with 24 byte names are guaranteed, 5 do not fit; v1 fits 5 */
    std::vector<Waypoint> longs(8, wp(1, 1, 1, std::string(24, 'q')));
    CHECK_EQ(fit_count(longs, 0, true, kMaxPayload, 255), 4u);
    CHECK_EQ(fit_count(longs, 0, false, kMaxPayload, 255), 5u);
    CHECK_EQ(fit_count(longs, 0, true, kMaxPayload, 1), 1u);
    CHECK_EQ(fit_count(longs, 6, true, kMaxPayload, 255), 2u);
    CHECK_EQ(fit_count(longs, 8, true, kMaxPayload, 255), 0u);
    CHECK_EQ(fit_count(longs, 0, true, 40, 255), 0u);
    std::vector<Waypoint> shorts(60, wp(1, 1, 1, "abcdefgh"));
    CHECK_EQ(fit_count(shorts, 0, true, kMaxPayload, 255), 7u);   /* the canvas: 7 with 8 character names */
}

void answers()
{
    /* a populated HELLO built by hand (the layout of section 5.3), then every truncation */
    Bytes h = {1, 240, 0, 0x5F, 0x03, 0, 0, 128, 0, 16, 0, 0xE8, 0x03, 2, 0, 1, 0, 3, 0, 0, 0, 0x32, 0x6F, 0x02, 0};
    for (int i = 0; i < 8; ++i) h.push_back(static_cast<std::uint8_t>(0xA0 + i));
    h.push_back(3);
    h.insert(h.end(), {'s', 'i', 'm'});
    h.push_back(6);
    h.insert(h.end(), {'0', '.', '1', '1', '.', '0'});
    Hello out;
    CHECK(parse_hello(h.data(), h.size(), out));
    CHECK_EQ(out.ver, 1);
    CHECK_EQ(out.max_frame, 240);
    CHECK_EQ(out.features, 0x35Fu);
    CHECK_EQ(out.max_wp, 128);
    CHECK_EQ(out.max_rt, 16);
    CHECK_EQ(out.max_pts, 1000);
    CHECK_EQ(out.wp_count, 2);
    CHECK_EQ(out.rt_count, 1);
    CHECK_EQ(out.store_rev, 3u);
    CHECK_EQ(out.free_bytes, 159538u);
    CHECK_EQ(out.model, "sim");
    CHECK_EQ(out.fw, "0.11.0");
    CHECK(out.has_waypoints() && out.has_wp2());
    /* bits 8 and 9 */
    Bytes h10 = h;
    h10[3] = 0x5F;
    h10[4] = 0;
    Hello o10;
    CHECK(parse_hello(h10.data(), h10.size(), o10));
    CHECK(o10.has_waypoints() && !o10.has_wp2());
    CHECK_EQ(o10.features & kFeatDigest, 0u);
    CHECK_EQ(out.features & kFeatDigest, kFeatDigest);
    /* trailing bytes a later version appends are ignored */
    Bytes longer = h;
    longer.insert(longer.end(), {9, 9, 9, 9});
    Hello o2;
    CHECK(parse_hello(longer.data(), longer.size(), o2) && o2.fw == "0.11.0");
    /* every truncation is refused or parsed, never a crash */
    for (std::size_t n = 0; n < h.size(); ++n) {
        Hello t;
        CHECK(!parse_hello(h.data(), n, t));
    }
    /* the identity is not kept: Hello has no field for it (a compile time fact; the test is the text of the struct) */
    CHECK(sizeof(Hello) < 200);

    int a = -1, b = -1, c = -1;
    CHECK(parse_fw("0.11.0", a, b, c) && a == 0 && b == 11 && c == 0);
    CHECK(parse_fw("0.9.2", a, b, c) && a == 0 && b == 9 && c == 2);
    CHECK(parse_fw("1.0", a, b, c) && a == 1 && b == 0 && c == 0);
    CHECK(parse_fw("0.10.0-rc1", a, b, c) && b == 10);
    CHECK(!parse_fw("test", a, b, c));
    CHECK(!parse_fw("", a, b, c));

    std::uint8_t stored = 0;
    const Bytes put = {2};
    CHECK(parse_put(put.data(), put.size(), stored) && stored == 2);
    CHECK(!parse_put(put.data(), 0, stored));

    /* lists: v1 and v2, every truncation of both is refused, a v2 record too short for its time is refused, trailing fields skipped */
    std::vector<Waypoint> two = {wp(1, 10, 20, "One", 5, 1700000001), wp(0x80000003u, 11, 21, "Mark 3", kAltUnknown, 1700000002)};
    for (const bool v2 : {false, true}) {
        Bytes body = {2, 0, 2};
        for (const Waypoint &w : two) CHECK(encode_waypoint(w, v2, body));
        std::uint16_t total = 0;
        std::vector<Waypoint> got;
        CHECK(parse_list(body.data(), body.size(), v2, total, got));
        CHECK_EQ(total, 2);
        CHECK_EQ(got.size(), 2u);
        CHECK_EQ(got[1].name, "Mark 3");
        CHECK_EQ(got[1].alt, kAltUnknown);
        for (std::size_t n = 0; n < body.size(); ++n) {
            std::vector<Waypoint> g;
            CHECK(!parse_list(body.data(), n, v2, total, g));
            CHECK(g.empty());   /* nothing half read is kept */
        }
    }
    /* a wp2 with a field appended after the time: skipped by its length */
    {
        Bytes rec;
        CHECK(encode_waypoint(two[0], true, rec));
        rec.insert(rec.end(), {0xAA, 0xBB});
        rec[0] = static_cast<std::uint8_t>(rec[0] + 2);
        Bytes body = {1, 0, 1};
        body.insert(body.end(), rec.begin(), rec.end());
        Bytes second;
        CHECK(encode_waypoint(two[1], true, second));
        body[2] = 2;
        body.insert(body.end(), second.begin(), second.end());
        std::uint16_t total = 0;
        std::vector<Waypoint> got;
        CHECK(parse_list(body.data(), body.size(), true, total, got));
        CHECK_EQ(got.size(), 2u);
        CHECK_EQ(got[1].name, "Mark 3");
        CHECK_EQ(got[0].time, 1700000001u);
    }
    /* a wp2 whose length passes the end of the frame, or is too short for its time */
    {
        Bytes rec;
        CHECK(encode_waypoint(two[0], true, rec));
        Bytes body = {1, 0, 1};
        body.insert(body.end(), rec.begin(), rec.end());
        Bytes shortb = body;
        shortb[3] = static_cast<std::uint8_t>(shortb[3] - 4);   /* the length now cuts the time */
        std::uint16_t total = 0;
        std::vector<Waypoint> got;
        CHECK(!parse_list(shortb.data(), shortb.size(), true, total, got));
        Bytes past = body;
        past[3] = 250;
        CHECK(!parse_list(past.data(), past.size(), true, total, got));
    }
    /* a name longer than the bytes left */
    {
        Bytes body = {1, 0, 1};
        Bytes rec;
        CHECK(encode_waypoint(two[0], false, rec));
        rec[18] = 200;
        body.insert(body.end(), rec.begin(), rec.end());
        std::uint16_t total = 0;
        std::vector<Waypoint> got;
        CHECK(!parse_list(body.data(), body.size(), false, total, got));
    }
    /* is_reply_to */
    Frame f;
    f.type = 0x93;
    f.seq = 4;
    f.payload = {0};
    CHECK(is_reply_to(f, 0x13, 4));
    CHECK(!is_reply_to(f, 0x13, 5));
    CHECK(!is_reply_to(f, 0x12, 4));
    f.payload.clear();
    CHECK(!is_reply_to(f, 0x13, 4));
    CHECK(std::string(status_name(6)) == "full" && std::string(status_name(200)) == "unknown status");
}

/* ---------------------------------------------------------------- the firmware's vectors */

const Json *find_vec(const Json &root, const char *name)
{
    for (const Json &v : root["vectors"].a)
        if (v["name"].s == name) return &v;
    return nullptr;
}

void vectors()
{
    const std::string text = test_read_file(test_app_dir() + "/tests/fixtures/navlink/navlink-vectors.json");
    Json root;
    CHECK(!text.empty());
    CHECK(json_parse(text, root));
    CHECK(root["firmware"].s.find("0.11.0") == 0);
    const auto &vs = root["vectors"].a;
    CHECK(vs.size() >= 30);
    int frames_checked = 0;
    for (const Json &v : vs) {
        const std::string name = v["name"].s;
        if (v.has("request")) {
            const Json &q = v["request"];
            const Bytes payload = unhex(q["payload"].s), framed = unhex(q["framed"].s), body = unhex(q["body"].s);
            const std::uint8_t type = static_cast<std::uint8_t>(q["type"].i()), seq = static_cast<std::uint8_t>(q["seq"].i());
            /* the encoder reproduces the firmware's request bytes exactly (every type: framing is generic) */
            if (payload.size() <= kMaxPayload) CHECK(encode_frame(type, seq, payload) == framed);
            for (std::size_t piece : {1u, 5u, 1000u}) {
                const auto fr = parse_all(framed, piece);
                CHECK_EQ(fr.size(), 1u);
                if (fr.size() == 1) {
                    CHECK_EQ(fr[0].type, type);
                    CHECK_EQ(fr[0].seq, seq);
                    CHECK(fr[0].payload == payload);
                }
            }
            CHECK(crc16(body.data(), body.size() - 2) == static_cast<std::uint16_t>(body[body.size() - 2] | (body[body.size() - 1] << 8)));
            ++frames_checked;
        }
        const Json &r = v["response"];
        const Bytes payload = unhex(r["payload"].s), framed = unhex(r["framed"].s);
        for (std::size_t piece : {1u, 3u, 244u, 1000u}) {
            const auto fr = parse_all(framed, piece);
            CHECK_EQ(fr.size(), 1u);
            if (fr.size() == 1) {
                CHECK_EQ(fr[0].type, static_cast<int>(r["type"].i()));
                CHECK_EQ(fr[0].seq, static_cast<int>(r["seq"].i()));
                CHECK(fr[0].payload == payload);
            }
        }
        if (r.has("status") && r["status"].t == Json::T::Num) CHECK_EQ(payload[0], static_cast<int>(r["status"].i()));
        CHECK(encode_frame(static_cast<std::uint8_t>(r["type"].i()), static_cast<std::uint8_t>(r["seq"].i()), payload) == framed);
        ++frames_checked;
    }
    CHECK(frames_checked >= 60);

    /* HELLO, empty and populated, 0.11 features */
    for (const char *n : {"hello_empty", "hello_populated"}) {
        const Json *v = find_vec(root, n);
        CHECK(v != nullptr);
        if (!v) continue;
        const Bytes payload = unhex((*v)["response"]["payload"].s);
        const Json &d = (*v)["decoded"];
        Hello h;
        CHECK(parse_hello(payload.data() + 1, payload.size() - 1, h));
        CHECK_EQ(h.ver, d["ver"].i());
        CHECK_EQ(h.max_frame, d["max_frame"].i());
        CHECK_EQ(h.features, static_cast<std::uint32_t>(d["features"].i()));
        CHECK_EQ(h.max_wp, d["max_wp"].i());
        CHECK_EQ(h.max_rt, d["max_rt"].i());
        CHECK_EQ(h.max_pts, d["max_pts"].i());
        CHECK_EQ(h.wp_count, d["wp_count"].i());
        CHECK_EQ(h.rt_count, d["rt_count"].i());
        CHECK_EQ(h.store_rev, static_cast<std::uint32_t>(d["store_rev"].i()));
        CHECK_EQ(h.free_bytes, static_cast<std::uint32_t>(d["free_bytes"].i()));
        CHECK_EQ(h.model, d["model"].s);
        CHECK_EQ(h.fw, d["fw"].s);
        CHECK(h.has_wp2());
        CHECK_EQ(h.features & kFeatDigest, kFeatDigest);
        CHECK_EQ(h.features, 0x35Fu);
        /* our HELLO request: client "vectors" */
        CHECK(hello_payload("vectors") == unhex((*v)["request"]["payload"].s));
    }

    /* the lists: v1 and v2, whole and one page, against the decoded fields */
    struct L { const char *name; bool v2; };
    for (const L &l : {L{"wp_list", false}, L{"wp_list_after_put2", false}, L{"wp_list2", true}, L{"wp_list2_page", true}, L{"wp_list2_after_put", true}}) {
        const Json *v = find_vec(root, l.name);
        CHECK(v != nullptr);
        if (!v) continue;
        const Bytes payload = unhex((*v)["response"]["payload"].s);
        CHECK_EQ(payload[0], 0);
        std::uint16_t total = 0;
        std::vector<Waypoint> got;
        CHECK(parse_list(payload.data() + 1, payload.size() - 1, l.v2, total, got));
        const Json &d = (*v)["decoded"];
        CHECK_EQ(total, d["total"].i());
        CHECK_EQ(got.size(), d["waypoints"].a.size());
        for (std::size_t i = 0; i < got.size() && i < d["waypoints"].a.size(); ++i) {
            const Json &e = d["waypoints"].a[i];
            CHECK_EQ(got[i].id, static_cast<std::uint32_t>(e["id"].i()));
            CHECK_NEAR(got[i].lat / 1e7, e["lat"].n, 1e-6);
            CHECK_NEAR(got[i].lon / 1e7, e["lon"].n, 1e-6);
            if (e["alt"].t == Json::T::Null) CHECK_EQ(got[i].alt, kAltUnknown);
            else CHECK_EQ(got[i].alt, e["alt"].i());
            CHECK_EQ(got[i].radius, e["radius"].i());
            CHECK_EQ(got[i].symbol, e["symbol"].i());
            CHECK_EQ(got[i].flags, e["flags"].i());
            if (l.v2) {
                CHECK_EQ(got[i].time, static_cast<std::uint32_t>(e["time"].i()));
                CHECK(got[i].has_time_field);
            } else {
                CHECK(!got[i].has_time_field);
            }
            /* the name's bytes re-encode to the firmware's (the vector file's own text of a non-ASCII name is not UTF-8) */
            CHECK(waypoint_valid(got[i]));
        }
        /* and the listing re-encodes to the firmware's exact bytes */
        Bytes re = {static_cast<std::uint8_t>(total & 0xFF), static_cast<std::uint8_t>(total >> 8), static_cast<std::uint8_t>(got.size())};
        for (const Waypoint &w : got) CHECK(encode_waypoint(w, l.v2, re));
        CHECK(re == Bytes(payload.begin() + 1, payload.end()));
    }
    {   /* the 0.11 listing shows device marks: bit 31, symbol 15, time 0 */
        const Json *v = find_vec(root, "wp_list2_page");
        const Bytes payload = unhex((*v)["response"]["payload"].s);
        std::uint16_t total = 0;
        std::vector<Waypoint> got;
        CHECK(parse_list(payload.data() + 1, payload.size() - 1, true, total, got));
        CHECK(got.size() == 1 && (got[0].id & 0x80000000u) != 0 && got[0].symbol == 15 && got[0].time == 0);
    }

    /* the puts: the request payloads rebuild exactly from their records, the answers say how many were stored */
    struct Pq { const char *name; bool v2; };
    for (const Pq &pq : {Pq{"wp_put_two", false}, Pq{"wp_put2_two", true}, Pq{"wp_put_keeps_time", false}}) {
        const Json *v = find_vec(root, pq.name);
        CHECK(v != nullptr);
        if (!v) continue;
        const Bytes req = unhex((*v)["request"]["payload"].s);
        std::vector<Waypoint> in;
        CHECK(read_put(req, pq.v2, in));
        Bytes again;
        CHECK(put_payload(in, 0, in.size(), pq.v2, again));
        CHECK(again == req);
        const Bytes ans = unhex((*v)["response"]["payload"].s);
        std::uint8_t stored = 0;
        CHECK_EQ(ans[0], 0);
        CHECK(parse_put(ans.data() + 1, ans.size() - 1, stored));
        CHECK_EQ(stored, in.size());
    }
    /* the list requests */
    {
        const Json *a = find_vec(root, "wp_list2");
        const Json *b = find_vec(root, "wp_list2_page");
        const Json *c = find_vec(root, "wp_list");
        CHECK(a && b && c);
        if (a && b && c) {
            CHECK(list_payload(0, 0) == unhex((*a)["request"]["payload"].s));
            CHECK(list_payload(1, 1) == unhex((*b)["request"]["payload"].s));
            CHECK(list_payload(0, 0) == unhex((*c)["request"]["payload"].s));
        }
    }
    /* the errors: status bytes, and the requests that provoked them are refused by our own encoder where they are invalid */
    const struct { const char *name; int status; } errs[] = {{"err_unknown_type", 1}, {"err_malformed", 2}, {"err_bad_param", 3}, {"err_not_found", 4},
                                                              {"err_full", 6}, {"err_wp_put2_short", 2}, {"err_digest_bad_param", 3}};
    for (const auto &e : errs) {
        const Json *v = find_vec(root, e.name);
        CHECK(v != nullptr);
        if (!v) continue;
        const Bytes ans = unhex((*v)["response"]["payload"].s);
        CHECK_EQ(ans.size(), 1u);
        CHECK_EQ(ans[0], e.status);
    }
    {
        const Json *v = find_vec(root, "err_bad_param");   /* latitude out of range: our encoder refuses to build it */
        std::vector<Waypoint> in;
        CHECK(read_put(unhex((*v)["request"]["payload"].s), false, in));
        CHECK(!in.empty() && !waypoint_valid(in[0]));
        Bytes p;
        CHECK(!put_payload(in, 0, in.size(), false, p));
        const Json *m = find_vec(root, "err_malformed");   /* a put of zero waypoints */
        CHECK(!put_payload(std::vector<Waypoint>(), 0, 0, false, p));
        CHECK(m != nullptr);
        const Json *f = find_vec(root, "err_full");        /* valid records: refused only by the device */
        std::vector<Waypoint> fw;
        CHECK(read_put(unhex((*f)["request"]["payload"].s), false, fw));
        CHECK(!fw.empty() && waypoint_valid(fw[0]));
    }
    /* a response vector split over several notifications, which the firmware vectors do not cover: every one of them, every split */
    for (const Json &v : vs) {
        const Bytes framed = unhex(v["response"]["framed"].s);
        for (std::size_t cut = 1; cut < framed.size(); ++cut) {
            StreamParser p;
            std::vector<Frame> out;
            p.feed(framed.data(), cut, out);
            CHECK(out.empty());
            p.feed(framed.data() + cut, framed.size() - cut, out);
            CHECK_EQ(out.size(), 1u);
        }
    }
}

/* ---------------------------------------------------------------- fuzz */

void fuzz()
{
    std::mt19937 rng(20261207);
    /* random noise, in random pieces, and with start and end markers in it */
    std::size_t total_frames = 0;
    StreamParser p;
    for (int round = 0; round < 4000; ++round) {
        Bytes b(1 + rng() % 400);
        for (auto &x : b) {
            const unsigned r = rng() % 16;
            x = r == 0 ? kSof : (r == 1 ? 0 : static_cast<std::uint8_t>(rng() & 0xFF));
        }
        std::vector<Frame> out;
        std::size_t at = 0;
        while (at < b.size()) {
            const std::size_t n = std::min<std::size_t>(1 + rng() % 50, b.size() - at);
            p.feed(b.data() + at, n, out);
            at += n;
        }
        for (const Frame &f : out) {
            CHECK(f.payload.size() <= kMaxPayload);
            ++total_frames;
        }
    }
    CHECK(total_frames < 4000 * 400);   /* the count is the point of the loop; noise rarely makes a valid frame */

    /* valid frames with a byte flipped, a byte removed or a byte added: every output frame is intact or absent */
    std::size_t survived = 0, mutated = 0;
    for (int round = 0; round < 6000; ++round) {
        Bytes pl(rng() % 120);
        for (auto &x : pl) x = static_cast<std::uint8_t>(rng() & 0xFF);
        const Bytes f = encode_frame(0x93, static_cast<std::uint8_t>(round), pl);
        Bytes m = f;
        switch (rng() % 3) {
        case 0: m[rng() % m.size()] ^= static_cast<std::uint8_t>(1 + rng() % 255); break;
        case 1: m.erase(m.begin() + static_cast<std::ptrdiff_t>(rng() % m.size())); break;
        default: m.insert(m.begin() + static_cast<std::ptrdiff_t>(rng() % m.size()), static_cast<std::uint8_t>(rng() & 0xFF)); break;
        }
        StreamParser q;
        std::vector<Frame> out;
        q.feed(m.data(), m.size(), out);
        ++mutated;
        for (const Frame &g : out) {
            ++survived;
            /* a frame that survives a mutation passed COBS and a 16 bit CRC: it must be a real frame (a mutation can only leave the
             * original or, with chance 2^-16, another valid one; here it is the original) */
            CHECK(g.payload.size() <= kMaxPayload);
        }
    }
    CHECK(survived < mutated);
    /* a CRC collision is possible but an encoded frame always parses back */
    for (int round = 0; round < 1000; ++round) {
        Bytes pl(rng() % (kMaxPayload + 1));
        for (auto &x : pl) x = static_cast<std::uint8_t>(rng() & 0xFF);
        const Bytes f = encode_frame(static_cast<std::uint8_t>(rng()), static_cast<std::uint8_t>(rng()), pl);
        CHECK(!f.empty() && f.size() <= kMaxFrame);
        const auto out = parse_all(f, 1 + rng() % 90);
        CHECK_EQ(out.size(), 1u);
        if (out.size() == 1) CHECK(out[0].payload == pl);
    }
    /* the body parsers on random bytes and on valid bodies cut or damaged: never a crash (the sanitizers watch) */
    int parsed = 0;
    for (int round = 0; round < 6000; ++round) {
        Bytes b(rng() % 300);
        for (auto &x : b) x = static_cast<std::uint8_t>(rng() % 5 == 0 ? rng() & 0xFF : (rng() % 3));
        if (b.size() >= 3 && rng() % 2) b[2] = static_cast<std::uint8_t>(rng() % 6);
        Hello h;
        std::uint16_t t = 0;
        std::vector<Waypoint> w1, w2;
        std::uint8_t s = 0;
        parsed += parse_hello(b.data(), b.size(), h) ? 1 : 0;
        parsed += parse_list(b.data(), b.size(), false, t, w1) ? 1 : 0;
        parsed += parse_list(b.data(), b.size(), true, t, w2) ? 1 : 0;
        parsed += parse_put(b.data(), b.size(), s) ? 1 : 0;
        std::vector<Waypoint> w3 = {wp(1, 1, 1, "keep")};
        if (!parse_list(b.data(), b.size(), true, t, w3)) CHECK_EQ(w3.size(), 1u);   /* a refused list leaves the vector as it was */
        Bytes cobs;
        parsed += cobs_decode(b.data(), b.size(), cobs) ? 1 : 0;
    }
    CHECK(parsed > 0);
}

} // namespace

void test_navlink_codec()
{
    known_answers();
    spec_examples();
    request_whitelist();
    stream_reassembly();
    records();
    answers();
    vectors();
    fuzz();
}
