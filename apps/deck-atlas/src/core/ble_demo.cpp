/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas: the scripted Bluetooth GPS of the demonstration mode (see ble_demo.hpp).
 */
#include "ble_demo.hpp"

#include "lns.hpp"

#include <cstring>

namespace atlas {
namespace ble {

namespace {
bool has(const std::string &s, const char *w) { return s.find(w) != std::string::npos; }
void put16(Bytes &b, unsigned v)
{
    b.push_back(static_cast<std::uint8_t>(v & 0xFF));
    b.push_back(static_cast<std::uint8_t>(v >> 8));
}
void put32(Bytes &b, std::int32_t v)
{
    const std::uint32_t u = static_cast<std::uint32_t>(v);
    for (int i = 0; i < 4; ++i) b.push_back(static_cast<std::uint8_t>(u >> (8 * i)));
}
} // namespace

Bytes DemoBle::location_frame(int step, int status, bool fix3d, int utc_second)
{
    /* an invented slow walk in a made-up place, 1.1 m/s heading 108 degrees (a heading from 3 km/h up, as the T114 does) */
    unsigned flags = 0x0001 | 0x0004 | 0x0008 | 0x0010 | 0x0040 | (static_cast<unsigned>(status) << 7) | (fix3d ? 0x0200 : 0);
    Bytes b;
    put16(b, flags);
    put16(b, 111);                                  /* 1.11 m/s */
    put32(b, 488896430 + step * 9);                  /* the scenes' invented point (the fixture map's centre), a little north */
    put32(b, 22699950 + step * 26);                  /* a little east */
    const int e = 41200 + step * 3;                 /* 412.0 m */
    b.push_back(static_cast<std::uint8_t>(e & 0xFF));
    b.push_back(static_cast<std::uint8_t>((e >> 8) & 0xFF));
    b.push_back(static_cast<std::uint8_t>((e >> 16) & 0xFF));
    put16(b, 10800);                                /* 108.00 degrees */
    put16(b, 2026);
    b.push_back(12);
    b.push_back(5);
    b.push_back(21);
    b.push_back(56);
    b.push_back(static_cast<std::uint8_t>(utc_second % 60));
    return b;
}

DemoBle::DemoBle(const std::string &scenario) : scenario_(scenario), name_("T114-GPS")
{
    t0_ = std::chrono::steady_clock::now();
    if (has(scenario, "cjk")) name_ = "\xE5\x8D\xAB\xE6\x98\x9F\xE5\xAE\x9A\xE4\xBD\x8D\xE5\x99\xA8";   /* a CJK name (satellite locator) */
}

std::int64_t DemoBle::ms() const
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0_).count();
}

bool DemoBle::start(std::string &why)
{
    const std::string &sc = scenario_;
    const bool held = has(sc, "held");
    if (has(sc, "nobt")) fake_.ready_ok = false;
    if (has(sc, "btoff")) fake_.powered = false;
    if (!has(sc, "empty") && !has(sc, "unpaired")) fake_.add_device(kDemoAddress, name_, true, true, held);
    if (has(sc, "unpaired")) {
        fake_.add_device(kDemoAddress, name_, true, true, false);
        fake_.connect_error = "org.bluez.Error.AuthenticationFailed: Authentication Failed";
    }
    if (has(sc, "connecting")) fake_.auto_answer = false;
    if (has(sc, "two")) fake_.add_device("AA:BB:CC:00:33:44", "GPS-Puck 7", true, true, false);
    if (has(sc, "cjk")) fake_.add_device("AA:BB:CC:00:33:44", "GPS-\xE5\xB0\x8F\xE5\x9E\x8B" "7", true, true, false);   /* GPS-small 7 */
    if (has(sc, "empty")) fake_.add_device("AA:BB:CC:00:55:66", "Headset", true, false, false);
    if (has(sc, "lowbat")) fake_.battery = 18;
    if (has(sc, "nobat")) fake_.battery = -1;
    t0_ = std::chrono::steady_clock::now();
    started_ = true;
    return fake_.start(why);
}

void DemoBle::feed(std::int64_t now)
{
    if (!fake_.gatt_open() || now < next_feed_) return;
    next_feed_ = now + 1000;
    const std::string &sc = scenario_;
    int status = 1;
    bool d3 = true;
    if (has(sc, "search")) status = 0;
    if (has(sc, "lastknown")) status = 3;
    if (has(sc, "weak")) d3 = false;
    fake_.notify(lns::kCharLocationSpeed, location_frame(step_, status, d3, step_));
    if (step_ == 0) fake_.notify(lns::kCharPositionQuality, Bytes{0xA3, 0x00, 0x06, 0x0E, 0x0E});
    ++step_;
}

void DemoBle::poll(std::vector<BleEvent> &out)
{
    const std::int64_t now = ms();
    const std::string &sc = scenario_;
    if (has(sc, "lost") && !dropped_ && now >= 3000) {
        dropped_ = true;
        fake_.auto_answer = false;
        fake_.drop_link(kDemoAddress);
    }
    if (has(sc, "back")) {
        if (!dropped_ && now >= 5000) {
            dropped_ = true;
            fake_.auto_answer = false;
            fake_.drop_link(kDemoAddress);
        }
        if (dropped_ && !returned_ && now >= 11000) {
            returned_ = true;
            fake_.auto_answer = true;
        }
    }
    feed(now);
    fake_.poll(out);
}

} // namespace ble
} // namespace atlas
