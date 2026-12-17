/*
 * SPDX-License-Identifier: MIT
 *
 * VHS tests, group net (report 066 9.1, task V1): the pure parts of the network camera. The /av record parser (every
 * record type, split reads at every byte, garbage and resync, a long header, the 4 MiB limit), the payloads (HELLO,
 * STATS, EVENT, END, PCM, error bodies), the request path, StreamCheck, ClockMap (jitter, drift, a stall and its
 * burst, a restart, the settle and the slew), and the HTTP client's pure parts (the head, chunked bodies, redaction).
 */
#include "check.hpp"

#include "net/clock_map.hpp"
#include "net/http_client.hpp"
#include "net/proto.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>

using namespace vhs;
using namespace vhs::net;

namespace {

std::int64_t iabs(std::int64_t v) { return v < 0 ? -v : v; }

std::uint8_t ty(RecType t) { return static_cast<std::uint8_t>(t); }

const char *kHello =
    "{\"proto\":1,\"id\":\"a1b2c3\",\"name\":\"VHS camera b2c3\",\"fw\":\"0.1.0\",\"sensor\":\"OV3660\",\"boot_id\":\"b1\","
    "\"video\":{\"on\":true,\"size\":\"XGA\",\"w\":1024,\"h\":768,\"quality\":12,\"fps_cap\":20,\"fps_max\":27.8,"
    "\"video_bias_us\":-1500},\"audio\":{\"on\":true,\"rate\":16000,\"channels\":1,\"format\":\"S16LE\",\"block\":512},"
    "\"clock\":{\"unit\":\"us\",\"source\":\"esp_timer\",\"now\":123456789}}";

/* a stream with every record type, a type this reader does not know, and a long header */
std::string sample_stream(std::vector<Record> &want)
{
    std::string s;
    auto add = [&](std::uint8_t type, std::uint8_t flags, std::uint32_t seq, std::uint64_t t, const std::string &p,
                   std::size_t extra = 0) {
        s += encode_record(type, flags, seq, t, p, extra);
        Record r;
        r.h.type = type;
        r.h.flags = flags;
        r.h.seq = seq;
        r.h.t_us = t;
        r.h.len = static_cast<std::uint32_t>(p.size());
        r.h.hdr_len = static_cast<std::uint16_t>(kRecHeaderLen + extra);
        r.payload = p;
        want.push_back(r);
    };
    add(ty(RecType::Hello), 0, 0, 1000, kHello);
    std::string jpeg = "\xFF\xD8";
    for (int i = 0; i < 3000; ++i) jpeg += static_cast<char>(i * 7);
    jpeg += "\xFF\xD9";
    add(ty(RecType::Jpeg), kFlagSizeChanged, 0, 2000, jpeg);
    std::vector<std::int16_t> pcm = {0, 1, -1, 32767, -32768, 1234};
    add(ty(RecType::Pcm), 0, 0, 2100, pcm_payload(0, pcm.data(), pcm.size()));
    add(ty(RecType::Clock), 0, 0, 1000000, "");
    add(ty(RecType::Stats), 0, 0, 1000001, "{\"up\":3,\"fps\":18.5}");
    add(ty(RecType::Event), 0, 0, 1000002, "{\"event\":\"thermal\",\"state\":\"throttled\",\"temp\":66.5}");
    add(42, 0, 0, 1000003, "a later type");
    add(ty(RecType::Pcm), kFlagLost, 1, 1000100, pcm_payload(1000, pcm.data(), 2), 8); /* a longer header */
    add(ty(RecType::End), 0, 0, 1000200, "{\"reason\":\"stop\"}");
    return s;
}

bool same(const Record &a, const Record &b)
{
    return a.h.type == b.h.type && a.h.flags == b.h.flags && a.h.seq == b.h.seq && a.h.t_us == b.h.t_us &&
           a.h.len == b.h.len && a.h.hdr_len == b.h.hdr_len && a.payload == b.payload;
}

/* feeds the stream in pieces of the given sizes (cycled) and collects the records */
std::vector<Record> parse_in(const std::string &s, const std::vector<std::size_t> &pieces, RecordParser &p)
{
    std::vector<Record> got;
    std::size_t off = 0, k = 0;
    while (off < s.size()) {
        const std::size_t n = std::min(pieces[k++ % pieces.size()], s.size() - off);
        p.feed(s.data() + off, n);
        off += n;
        Record r;
        while (p.next(r)) got.push_back(r);
    }
    return got;
}

void headers()
{
    std::uint8_t b[24];
    const std::string one = encode_record(ty(RecType::Jpeg), 1, 7, 0x0102030405060708ull, "xyz");
    CHECK_EQ(one.size(), static_cast<std::size_t>(27));
    std::memcpy(b, one.data(), 24);
    CHECK_EQ(std::string(one, 0, 4), std::string("VHS1"));
    CHECK_EQ(static_cast<int>(b[6]), 24); /* header length, little-endian */
    CHECK_EQ(static_cast<int>(b[8]), 3);
    CHECK_EQ(static_cast<int>(b[12]), 7);
    CHECK_EQ(static_cast<int>(b[16]), 8); /* time LSB first */
    RecHeader h;
    CHECK_EQ(decode_rec_header(b, 24, h), 1);
    CHECK_EQ(static_cast<int>(h.type), 2);
    CHECK_EQ(static_cast<int>(h.flags), 1);
    CHECK_EQ(h.len, 3u);
    CHECK_EQ(h.seq, 7u);
    CHECK_EQ(static_cast<unsigned long long>(h.t_us), 0x0102030405060708ull);
    for (std::size_t n = 0; n < 24; ++n) CHECK_EQ(decode_rec_header(b, n, h), 0); /* a header's beginning */
    const std::uint8_t bad[] = {'V', 'H', 'X'};
    CHECK_EQ(decode_rec_header(bad, 3, h), -1); /* the magic fails early */
    std::uint8_t c[24];
    std::memcpy(c, b, 24);
    c[6] = 23;
    CHECK_EQ(decode_rec_header(c, 24, h), -1); /* header length under 24 */
    c[6] = 0x01;
    c[7] = 0x10; /* 4097 */
    CHECK_EQ(decode_rec_header(c, 24, h), -1);
    std::memcpy(c, b, 24);
    const std::uint32_t big = kRecMaxPayload + 1;
    std::memcpy(c + 8, &big, 4); /* the tests run little-endian */
    CHECK_EQ(decode_rec_header(c, 24, h), -1);
    const std::uint32_t max = kRecMaxPayload;
    std::memcpy(c + 8, &max, 4);
    CHECK_EQ(decode_rec_header(c, 24, h), 1); /* 4 MiB itself is allowed */
    CHECK_EQ(std::string(rec_type_name(4)), std::string("CLOCK"));
    CHECK_EQ(std::string(rec_type_name(9)), std::string("?"));
    std::uint8_t le[8];
    put_le64(le, 0x1122334455667788ull);
    CHECK_EQ(static_cast<int>(le[0]), 0x88);
    CHECK_EQ(static_cast<unsigned long long>(get_le64(le)), 0x1122334455667788ull);
}

void parser_split()
{
    std::vector<Record> want;
    const std::string s = sample_stream(want);
    const std::vector<std::vector<std::size_t>> plans = {{s.size()}, {1}, {2}, {3}, {7}, {23, 24, 25}, {4096}, {5, 1, 100}};
    for (const auto &plan : plans) {
        RecordParser p;
        const std::vector<Record> got = parse_in(s, plan, p);
        CHECK_EQ(got.size(), want.size());
        bool all = got.size() == want.size();
        for (std::size_t i = 0; all && i < got.size(); ++i) all = same(got[i], want[i]);
        CHECK(all);
        CHECK_EQ(p.resyncs(), 0ull);
        CHECK_EQ(p.skipped_bytes(), 0ull);
        CHECK_EQ(p.buffered(), static_cast<std::size_t>(0));
        CHECK_EQ(p.bytes(), static_cast<unsigned long long>(s.size()));
        CHECK_EQ(p.records(), static_cast<unsigned long long>(want.size()));
    }
    /* a frame of 1 MB over many reads, and an empty buffer between records */
    std::string big(1 << 20, 'j');
    const std::string rec = encode_record(ty(RecType::Jpeg), 0, 0, 5, big);
    RecordParser p;
    const std::vector<Record> got = parse_in(rec + rec, {65536, 1460, 17}, p);
    CHECK_EQ(got.size(), static_cast<std::size_t>(2));
    CHECK(got.size() == 2 && got[1].payload == big);
    Record r;
    CHECK(!p.next(r));
    p.reset();
    CHECK_EQ(p.records(), 0ull);
}

void parser_garbage()
{
    std::vector<Record> want;
    const std::string s = sample_stream(want);
    /* garbage first, between records, with magics' beginnings, a false magic with a bad header */
    std::string junk1 = "HTTP/1.1 200 OK junk VH VHS VHS0";
    std::string junk2 = std::string("VHS1") + std::string(20, '\x00'); /* header length 0: not a record */
    std::string junk3 = "\x01\x02VVVHHHSSS";
    const std::string rec_a = encode_record(ty(RecType::Clock), 0, 0, 10, "");
    const std::string rec_b = encode_record(ty(RecType::Clock), 0, 1, 20, "");
    const std::string all = junk1 + rec_a + junk2 + junk3 + rec_b + s + "VHS";
    for (std::size_t piece : {static_cast<std::size_t>(1), static_cast<std::size_t>(3), all.size()}) {
        RecordParser p;
        const std::vector<Record> got = parse_in(all, {piece}, p);
        CHECK_EQ(got.size(), want.size() + 2);
        CHECK(got.size() >= 2 && got[0].h.t_us == 10 && got[1].h.t_us == 20);
        bool all_same = got.size() == want.size() + 2;
        for (std::size_t i = 0; all_same && i < want.size(); ++i) all_same = same(got[i + 2], want[i]);
        CHECK(all_same);
        CHECK_EQ(p.resyncs(), 2ull); /* junk1, then junk2 + junk3 */
        CHECK_EQ(p.skipped_bytes(), static_cast<unsigned long long>(junk1.size() + junk2.size() + junk3.size()));
        CHECK_EQ(p.buffered(), static_cast<std::size_t>(3)); /* "VHS" may still begin a record */
    }
    /* a header claiming more than 4 MiB is skipped like garbage, the next record is found */
    std::string over = encode_record(ty(RecType::Jpeg), 0, 0, 1, "abc");
    const std::uint32_t big = kRecMaxPayload + 10;
    std::memcpy(&over[8], &big, 4);
    RecordParser p;
    const std::vector<Record> got = parse_in(over + rec_a, {1}, p);
    CHECK_EQ(got.size(), static_cast<std::size_t>(1));
    CHECK_EQ(p.skipped_bytes(), static_cast<unsigned long long>(over.size()));
}

void payloads()
{
    Record r;
    std::vector<std::int16_t> v = {0, 1, -1, 32767, -32768};
    r.h.type = ty(RecType::Pcm);
    r.h.flags = kFlagLost;
    r.h.t_us = 77;
    r.payload = pcm_payload(123456789012ull, v.data(), v.size());
    PcmChunk c;
    CHECK(parse_pcm(r, c));
    CHECK_EQ(static_cast<unsigned long long>(c.pos), 123456789012ull);
    CHECK_EQ(static_cast<unsigned long long>(c.t_us), 77ull);
    CHECK(c.lost);
    CHECK(c.samples == v);
    r.payload.pop_back();
    CHECK(!parse_pcm(r, c)); /* an odd sample byte */
    r.payload = "1234567";
    CHECK(!parse_pcm(r, c));
    r.payload = pcm_payload(5, v.data(), 0);
    CHECK(parse_pcm(r, c) && c.samples.empty() && c.pos == 5);

    Hello h;
    CHECK(parse_hello(kHello, h));
    CHECK_EQ(h.proto, 1);
    CHECK_EQ(h.id, std::string("a1b2c3"));
    CHECK_EQ(h.name, std::string("VHS camera b2c3"));
    CHECK_EQ(h.boot_id, std::string("b1"));
    CHECK_EQ(h.sensor, std::string("OV3660"));
    CHECK(h.video_on);
    CHECK_EQ(h.size, std::string("XGA"));
    CHECK_EQ(h.w, 1024);
    CHECK_EQ(h.h, 768);
    CHECK_EQ(h.quality, 12);
    CHECK_EQ(h.fps_cap, 20);
    CHECK_NEAR(h.fps_max, 27.8, 1e-9);
    CHECK_EQ(h.video_bias_us, -1500);
    CHECK(h.audio_on);
    CHECK_EQ(h.rate, 16000);
    CHECK_EQ(h.channels, 1);
    CHECK_EQ(h.block, 512);
    CHECK_EQ(h.format, std::string("S16LE"));
    CHECK_EQ(static_cast<unsigned long long>(h.clock_now), 123456789ull);
    CHECK(!parse_hello("{\"proto\":1}", h));   /* no boot id */
    CHECK(!parse_hello("{\"boot_id\":\"x\"}", h)); /* no proto */
    CHECK(!parse_hello("not json", h));
    CHECK(!parse_hello("[1,2]", h));
    CHECK(parse_hello("{\"proto\":2,\"boot_id\":\"x\",\"video\":{\"on\":false},\"new\":{\"a\":1}}", h)); /* later */
    CHECK_EQ(h.proto, 2);
    CHECK(!h.video_on && !h.audio_on);

    AvStats st;
    CHECK(parse_stats("{\"up\":12,\"rssi\":-46,\"frames\":200,\"skipped\":3,\"fps\":18.6,\"mbps\":4.5,"
                      "\"camera\":\"running\",\"cam_fps\":27.8,\"cam_dropped\":1,\"audio_chunks\":375,"
                      "\"audio_dropped\":0,\"audio_lost_samples\":0,\"queue\":1,\"heap_int\":100000,"
                      "\"heap_int_low\":95000,\"psram\":4000000,\"temp\":58.5,\"thermal\":\"ok\",\"recording\":true}",
                      st));
    CHECK_EQ(st.up, 12ll);
    CHECK_EQ(st.rssi, -46ll);
    CHECK_EQ(st.skipped, 3ll);
    CHECK_NEAR(st.fps, 18.6, 1e-9);
    CHECK_EQ(st.camera, std::string("running"));
    CHECK_NEAR(st.temp, 58.5, 1e-9);
    CHECK(st.recording);
    CHECK_EQ(st.heap_int_low, 95000ll);
    CHECK(parse_stats("{}", st));
    CHECK_EQ(st.up, -1ll);
    CHECK(!parse_stats("", st));

    AvEvent e;
    CHECK(parse_event("{\"event\":\"size\",\"size\":\"HD\",\"w\":1280,\"h\":720,\"quality\":10}", e));
    CHECK_EQ(e.event, std::string("size"));
    CHECK_EQ(e.size, std::string("HD"));
    CHECK_EQ(e.w, 1280);
    CHECK_EQ(e.quality, 10);
    CHECK(parse_event("{\"event\":\"control\",\"id\":\"vflip\",\"value\":1}", e));
    CHECK_EQ(e.id, std::string("vflip"));
    CHECK_EQ(e.value, 1ll);
    CHECK(parse_event("{\"event\":\"thermal\",\"state\":\"paused\",\"temp\":70.2}", e));
    CHECK_EQ(e.state, std::string("paused"));
    CHECK_NEAR(e.temp, 70.2, 1e-9);
    CHECK(parse_event("{\"event\":\"camera\",\"state\":\"restarting\",\"reason\":\"no_frames\"}", e));
    CHECK_EQ(e.reason, std::string("no_frames"));
    CHECK(parse_event("{\"event\":\"recording\",\"state\":\"started\",\"name\":\"rec-0001.vrec\"}", e));
    CHECK_EQ(e.name, std::string("rec-0001.vrec"));
    CHECK(!parse_event("{\"state\":\"x\"}", e));
    CHECK_EQ(parse_end_reason("{\"reason\":\"token_changed\"}"), std::string("token_changed"));
    CHECK_EQ(parse_end_reason("{}"), std::string(""));
    CHECK_EQ(parse_end_reason("x"), std::string(""));
    std::string code, msg;
    CHECK(parse_error_body("{\"error\":\"busy\",\"message\":\"Another stream runs (one at a time).\"}", code, msg));
    CHECK_EQ(code, std::string("busy"));
    CHECK_EQ(msg, std::string("Another stream runs (one at a time)."));
    CHECK(!parse_error_body("{\"message\":\"x\"}", code, msg));
}

void requests()
{
    AvRequest r;
    CHECK_EQ(av_path(r), std::string("/av?video=1&audio=1"));
    r.size = "XGA";
    r.quality = 12;
    r.fps = 0;
    CHECK_EQ(av_path(r), std::string("/av?size=XGA&q=12&fps=0&video=1&audio=1"));
    r.size = "HD&t=x y";
    r.video = false;
    r.fps = -1;
    CHECK_EQ(av_path(r), std::string("/av?size=HDtxy&q=12&video=0&audio=1")); /* no injection */
    int w = 0, h = 0;
    CHECK(av_size_dims("QXGA", w, h) && w == 2048 && h == 1536);
    CHECK(av_size_dims("HD", w, h) && w == 1280 && h == 720);
    CHECK(!av_size_dims("4K", w, h));
}

void stream_check()
{
    StreamCheck sc;
    std::int16_t s[4] = {};
    auto pcm = [&](std::uint32_t seq, std::uint64_t pos, std::size_t n, std::uint8_t flags, std::uint64_t t) {
        Record r;
        r.h.type = ty(RecType::Pcm);
        r.h.seq = seq;
        r.h.flags = flags;
        r.h.t_us = t;
        r.payload = pcm_payload(pos, s, n);
        return sc.add(r);
    };
    Record hello;
    hello.h.type = ty(RecType::Hello);
    sc.add(hello);
    CHECK(sc.hello_first());
    CHECK_EQ(pcm(0, 0, 4, 0, 100).pcm_gap, 0ll);
    CHECK_EQ(pcm(1, 4, 4, 0, 200).pcm_gap, 0ll);
    StreamCheck::Result res = pcm(2, 20, 4, kFlagLost, 300);
    CHECK_EQ(res.pcm_gap, 12ll);
    CHECK(!res.seq_gap);
    res = pcm(4, 30, 4, 0, 250); /* seq skipped, no lost flag, time back */
    CHECK(res.seq_gap);
    CHECK(res.time_back);
    CHECK_EQ(res.pcm_gap, 6ll);
    CHECK_EQ(pcm(5, 30, 4, 0, 400).pcm_gap, -1ll); /* position went back */
    CHECK_EQ(sc.pcm_gaps(), 2ull);
    CHECK_EQ(sc.pcm_missing(), 18ull);
    CHECK_EQ(sc.unflagged_gaps(), 1ull);
    CHECK_EQ(sc.seq_gaps(), 1ull);
    CHECK_EQ(sc.time_backs(), 1ull);
    CHECK_EQ(sc.count(RecType::Pcm), 5ull);
    Record other;
    other.h.type = 200;
    sc.add(other); /* unknown: ignored */
    CHECK_EQ(sc.seq_gaps(), 1ull);
    StreamCheck sc2;
    Record clk;
    clk.h.type = ty(RecType::Clock);
    sc2.add(clk);
    CHECK(!sc2.hello_first());
}

/* ---- ClockMap ---------------------------------------------------------------------------------------------------- */

struct Link {
    double drift_ppm = 0;
    std::int64_t h0 = 1000000000; /* deck time at dev d0 */
    std::uint64_t d0 = 5000000;
    std::int64_t base = 2000;     /* the smallest one-way delay */
    std::uint32_t seed = 99;
    std::int64_t host_at(std::uint64_t dev) const
    {
        return h0 + static_cast<std::int64_t>(static_cast<double>(dev - d0) * (1 + drift_ppm * 1e-6));
    }
    /* a Wi-Fi LAN: 0-5 ms most of the time, one record in five 20-60 ms late (retries), one in 17 300 ms (a stall) */
    std::int64_t jitter()
    {
        seed = seed * 1664525u + 1013904223u;
        std::int64_t j = static_cast<std::int64_t>((seed >> 8) % 5000);
        if ((seed >> 4) % 5 == 0) j += 20000 + static_cast<std::int64_t>((seed >> 12) % 40000);
        if ((seed >> 4) % 17 == 0) j += 300000;
        return j;
    }
};

void clock_basic()
{
    ClockMap m;
    CHECK(!m.ready());
    CHECK_EQ(m.to_host(123), 123ll);
    CHECK(!m.begin("boot-a"));
    Link l;
    std::int64_t worst = 0, worst_slew = 0;
    for (int s = 0; s <= 120; ++s) {
        const std::uint64_t dev = l.d0 + static_cast<std::uint64_t>(s) * 1000000;
        const std::int64_t before = m.to_host(dev);
        const std::int64_t arrive = l.host_at(dev) + l.base + l.jitter();
        CHECK(m.observe(dev, arrive) == ClockMap::Seen::Ok);
        const std::int64_t after = m.to_host(dev);
        if (s >= 3) worst_slew = std::max(worst_slew, iabs(after - before));
        if (s >= 10) worst = std::max(worst, iabs(after - (l.host_at(dev) + l.base)));
    }
    CHECK(m.ready());
    CHECK(worst < 5000);          /* within 5 ms of the true map plus the smallest delay */
    CHECK(worst_slew <= 1001);    /* never more than 1 ms a second after the settle */
    CHECK(m.jitter_us() > 1000 && m.jitter_us() < 40000);
    CHECK(!m.drift_known() || std::fabs(m.drift_ppm()) < 60); /* none, within the jitter's noise */
    /* the inverse */
    const std::uint64_t probe = l.d0 + 77777777;
    CHECK_NEAR(static_cast<double>(m.to_dev(m.to_host(probe))), static_cast<double>(probe), 2);
    CHECK_EQ(m.observed(), 121ull);
}

void clock_drift()
{
    for (double ppm : {80.0, -120.0}) {
        ClockMap m;
        Link l;
        l.drift_ppm = ppm;
        l.seed = 7;
        std::int64_t worst = 0;
        for (int s = 0; s <= 900; ++s) {
            const std::uint64_t dev = l.d0 + static_cast<std::uint64_t>(s) * 1000000;
            m.observe(dev, l.host_at(dev) + l.base + l.jitter());
            if (s >= 30) worst = std::max(worst, iabs(m.to_host(dev) - (l.host_at(dev) + l.base)));
            /* between updates too: a frame half a second later */
            if (s >= 30) worst = std::max(worst, iabs(m.to_host(dev + 500000) - (l.host_at(dev + 500000) + l.base)));
        }
        CHECK(m.drift_known());
        CHECK_NEAR(m.drift_ppm(), ppm, 5);
        CHECK(worst < 5000);
        if (worst >= 5000) std::fprintf(stderr, "drift %g: worst %lld us\n", ppm, static_cast<long long>(worst));
    }
    /* a wild drift is clamped */
    ClockMapConfig cfg;
    ClockMap m(cfg);
    Link l;
    l.drift_ppm = 5000;
    for (int s = 0; s <= 60; ++s) {
        const std::uint64_t dev = l.d0 + static_cast<std::uint64_t>(s) * 1000000;
        m.observe(dev, l.host_at(dev) + l.base);
    }
    CHECK_NEAR(m.drift_ppm(), cfg.max_drift_ppm, 1e-6);
}

void clock_stall()
{
    ClockMapConfig cfg;
    ClockMap m(cfg);
    Link l;
    std::uint64_t dev = l.d0;
    for (int s = 0; s < 60; ++s, dev += 1000000) m.observe(dev, l.host_at(dev) + l.base + l.jitter());
    const std::int64_t last_arrival = l.host_at(dev) + l.base + 5000;
    m.observe(dev, last_arrival);
    dev += 1000000;
    CHECK(!m.stalled(last_arrival + 1000000));
    CHECK(m.stalled(last_arrival + cfg.stall_us + 1));
    const std::int64_t off = m.offset_us();
    /* 10 s without a record, then a burst: the first records arrive very late, then the link settles */
    dev += 10000000;
    std::int64_t worst = 0;
    for (int k = 0; k < 20; ++k, dev += 1000000) {
        const std::int64_t late = k < 6 ? 3000000 - k * 500000 : 0;
        m.observe(dev, l.host_at(dev) + l.base + late + l.jitter());
        worst = std::max(worst, iabs(m.to_host(dev) - (l.host_at(dev) + l.base)));
    }
    CHECK(worst < 5000); /* late records never pull the map */
    CHECK(iabs(m.offset_us() - off) < 5000);
    CHECK(!m.stalled(l.host_at(dev)));
}

void clock_restart()
{
    ClockMap m;
    Link l;
    CHECK(!m.begin("A"));
    for (int s = 0; s < 10; ++s) m.observe(l.d0 + s * 1000000ull, l.host_at(l.d0 + s * 1000000ull) + l.base);
    const std::int64_t off = m.offset_us();
    /* a reconnect to the same boot keeps the map */
    CHECK(!m.begin("A"));
    CHECK(m.ready());
    CHECK_EQ(m.offset_us(), off);
    CHECK_EQ(m.restarts(), 0ull);
    /* another boot forgets it */
    CHECK(m.begin("B"));
    CHECK(!m.ready());
    CHECK_EQ(m.restarts(), 1ull);
    CHECK_EQ(m.boot_id(), std::string("B"));
    m.observe(300000, 2000000000);
    CHECK_EQ(m.to_host(300000), 2000000000ll);
    m.observe(1300000, 2001000000);
    /* the same boot id, the time going back by more than the tolerance: a restart */
    CHECK(m.observe(100000, 2001500000) == ClockMap::Seen::Restart);
    CHECK_EQ(m.restarts(), 2ull);
    CHECK_EQ(m.to_host(100000), 2001500000ll);
    /* a little back (within 1 s): held, not a restart */
    CHECK(m.observe(50000, 2001600000) == ClockMap::Seen::Ok);
    m.reset();
    CHECK(!m.ready());
    CHECK(m.boot_id().empty());
}

void clock_settle_slew()
{
    ClockMapConfig cfg;
    cfg.drift_min_buckets = 1000; /* no drift line here: the offset alone */
    ClockMap m(cfg);
    /* the first record late by 200 ms (a slow first answer), the next ones on time: in the settle time the map steps */
    m.observe(1000000, 10000000 + 200000);
    m.observe(1500000, 10500000 + 2000);
    CHECK_EQ(m.offset_us(), 9000000ll + 2000);
    CHECK_EQ(m.last_delay_us(), 0ll);
    for (int s = 2; s <= 20; ++s) m.observe(1000000ull * s, 9000000 + 1000000ll * s + 2000 + 3000);
    CHECK_EQ(m.offset_us(), 9002000ll);
    CHECK_EQ(m.last_delay_us(), 3000ll);
    /* after the settle a much better record moves the map 1 ms a second, not at once */
    m.observe(21000000, 9000000 + 21000000 - 40000);
    CHECK_EQ(m.offset_us(), 9002000ll - 1000);
    for (int s = 22; s <= 30; ++s) m.observe(1000000ull * s, 9000000 + 1000000ll * s);
    CHECK_EQ(m.offset_us(), 9002000ll - 10000);
}

/* ---- HTTP, pure ------------------------------------------------------------------------------------------------- */

void http_head()
{
    const std::string a = "HTTP/1.1 409 Conflict\r\nContent-Type: application/json\r\ncontent-length: 54\r\n"
                          "X-A:  spaced  \r\n\r\n{\"error\"";
    for (std::size_t n = 0; n < a.size(); ++n) {
        HttpHead h;
        std::size_t hl = 0;
        const int r = parse_http_head(a.data(), n, h, hl);
        if (n < a.size() - 8) CHECK_EQ(r, 0);
        else {
            CHECK_EQ(r, 1);
            CHECK_EQ(hl, a.size() - 8);
        }
    }
    HttpHead h;
    std::size_t hl = 0;
    CHECK_EQ(parse_http_head(a.data(), a.size(), h, hl), 1);
    CHECK_EQ(h.status, 409);
    CHECK_EQ(h.reason, std::string("Conflict"));
    CHECK_EQ(h.content_length, 54ll);
    CHECK(!h.chunked);
    CHECK_EQ(header_value(h.headers, "CONTENT-TYPE"), std::string("application/json"));
    CHECK_EQ(header_value(h.headers, "x-a"), std::string("spaced"));
    CHECK(!has_header(h.headers, "x-b"));
    const std::string b = "HTTP/1.1 200 OK\nTransfer-Encoding: Chunked\nContent-Length: 5\n\nbody";
    CHECK_EQ(parse_http_head(b.data(), b.size(), h, hl), 1); /* bare LF lines */
    CHECK(h.chunked);
    CHECK_EQ(h.content_length, -1ll); /* chunked wins */
    CHECK_EQ(hl, b.size() - 4);
    const std::string c = "HTTP/1.0 204\r\n\r\n";
    CHECK_EQ(parse_http_head(c.data(), c.size(), h, hl), 1);
    CHECK_EQ(h.status, 204);
    CHECK(h.reason.empty());
    for (const char *bad : {"VHS1....", "HTTP/1.1 2x0 OK\r\n\r\n", "HTTP/1.1 200OK\r\n\r\n", "HTTP/1.1 200 OK\r\nNoColon\r\n\r\n",
                            "HTTP/1.1 200 OK\r\nContent-Length: 1x\r\n\r\n", "HTTP/2 200\r\n\r\n"}) {
        CHECK_EQ(parse_http_head(bad, std::strlen(bad), h, hl), -1);
    }
    const std::string huge = "HTTP/1.1 200 OK\r\nX: " + std::string(kHttpMaxHead, 'a');
    CHECK_EQ(parse_http_head(huge.data(), huge.size(), h, hl), -1);
}

void http_chunked()
{
    const std::string wire = "5\r\nhello\r\n1;name=v\r\n \r\nA\r\n0123456789\r\n0\r\nX-T: 1\r\nY: 2\r\n\r\nNEXT";
    for (std::size_t piece : {static_cast<std::size_t>(1), static_cast<std::size_t>(2), static_cast<std::size_t>(5),
                              wire.size()}) {
        ChunkedDecoder d;
        std::string out;
        std::size_t off = 0;
        ChunkedDecoder::State st = ChunkedDecoder::State::More;
        while (off < wire.size() && st == ChunkedDecoder::State::More) {
            std::size_t used = 0;
            const std::size_t n = std::min(piece, wire.size() - off);
            st = d.feed(wire.data() + off, n, out, used);
            off += used;
        }
        CHECK(st == ChunkedDecoder::State::Done);
        CHECK_EQ(out, std::string("hello 0123456789"));
        CHECK_EQ(wire.substr(off), std::string("NEXT")); /* the bytes after the body are left */
        CHECK(d.done());
    }
    /* bare LF, no trailer */
    {
        ChunkedDecoder d;
        std::string out;
        std::size_t used = 0;
        const char *lf = "3\nabc\n0\n\n";
        CHECK(d.feed(lf, std::strlen(lf), out, used) == ChunkedDecoder::State::Done);
        CHECK_EQ(out, std::string("abc"));
    }
    for (const char *bad : {"x\r\n", "\r\n", "3\r\nabcX", "3\rx", "1234567890abcdef0\r\n", "0\r\n\rX"}) {
        ChunkedDecoder d;
        std::string out;
        std::size_t used = 0;
        CHECK(d.feed(bad, std::strlen(bad), out, used) == ChunkedDecoder::State::Bad);
    }
}

void http_redact()
{
    const std::string tok = "00112233445566778899aabbccddeeff";
    CHECK_EQ(redact("/av?t=" + tok + "&size=XGA"), std::string("/av?t=***&size=XGA"));
    CHECK_EQ(redact("/av?size=XGA&t=" + tok), std::string("/av?size=XGA&t=***"));
    CHECK_EQ(redact("/x?at=keep"), std::string("/x?at=keep"));
    CHECK_EQ(redact("Authorization: Bearer " + tok + "\r\nHost: x"), std::string("Authorization: Bearer ***\r\nHost: x"));
    CHECK_EQ(redact("got " + tok + " twice " + tok, tok), std::string("got *** twice ***"));
    HttpRequest r;
    r.host = "10.44.0.1";
    r.path = "/av?t=" + tok;
    r.token = tok;
    const std::string d = r.describe();
    CHECK(d.find(tok) == std::string::npos);
    CHECK_EQ(d, std::string("GET 10.44.0.1:80 /av?t=*** (token)"));
    std::string w = tok;
    wipe(w);
    CHECK(w.empty());
    CHECK_EQ(std::string(http_error_text(HttpError::Timeout)), std::string("timed out"));
}

} // namespace

void test_net()
{
    headers();
    parser_split();
    parser_garbage();
    payloads();
    requests();
    stream_check();
    clock_basic();
    clock_drift();
    clock_stall();
    clock_restart();
    clock_settle_slew();
    http_head();
    http_chunked();
    http_redact();
}
