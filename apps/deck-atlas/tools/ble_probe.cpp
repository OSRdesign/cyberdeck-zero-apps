// SPDX-License-Identifier: MIT
/*
 * ble_probe: the Bluetooth GPS source of Deck Atlas (src/core: BluezBackend behind BleThread, BleGpsSource, the LNS decoder)
 * against BlueZ, from a terminal: against the mock BlueZ of tests/ble (run_mock.sh) or, on a board, against a GPS the
 * launcher paired. The same code the app runs. It never pairs, scans or writes: it lists what BlueZ knows and subscribes.
 *
 *   ble_probe info                                 the adapter and the devices BlueZ knows; a "*" marks those that send a position
 *   ble_probe listen AA:BB:CC:DD:EE:FF [--seconds N] [--log]
 *        connects by that address (a link bluetoothd already holds is shared), prints the link, the fixes (rounded), the battery
 *        and the notices; at the end lets go of a link it opened itself. Exit 0 when a fix arrived, 1 when not, 2 usage.
 * Run it with Deck Atlas closed.
 */
#include "ble_source.hpp"
#include "ble_thread.hpp"
#include "bluez_backend.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>

using namespace atlas;

namespace {
std::int64_t mono_ms()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
const char *link_name(BleLink l)
{
    switch (l) {
    case BleLink::None: return "none";
    case BleLink::Starting: return "starting";
    case BleLink::Connecting: return "connecting";
    case BleLink::Subscribing: return "subscribing";
    case BleLink::Live: return "live";
    case BleLink::Lost: return "lost";
    case BleLink::NotPaired: return "not-paired";
    case BleLink::BtOff: return "bluetooth-off";
    case BleLink::NoBt: return "no-bluetooth";
    case BleLink::NoAnswer: return "no-answer";
    case BleLink::NoService: return "no-service";
    }
    return "?";
}
void say(void *, const std::string &s) { std::printf("log %s\n", s.c_str()); }
} // namespace

int main(int argc, char **argv)
{
    if (argc < 2) {
        std::fprintf(stderr, "usage: ble_probe info | listen AA:BB:CC:DD:EE:FF [--seconds N] [--log]\n");
        return 2;
    }
    const std::string cmd = argv[1];
    int seconds = 10;
    bool log = false;
    for (int i = 2; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--seconds") && i + 1 < argc) seconds = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--log")) log = true;
    }
    auto real = std::make_unique<ble::BluezBackend>();
    if (log) real->set_log([](const std::string &s) { std::printf("bluez %s\n", s.c_str()); });
    ble::BleThread th(std::move(real));
    BleGpsSource src(th);
    if (log) src.set_log(say, nullptr);

    if (cmd == "info") {
        src.ensure_started();
        for (int i = 0; i < 30; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
        const ble::BleSnapshot s = src.snapshot();
        std::printf("started=%d ready=%d powered=%d error=%s\n", s.started, s.ready, s.powered, s.error.c_str());
        for (const ble::BleDevice &d : s.devices)
            std::printf("%s %s \"%s\" paired=%d connected=%d lns=%d\n", ble::is_position_device(d) ? "*" : " ", d.address.c_str(),
                        d.name.c_str(), d.paired, d.connected, d.lns);
        src.shutdown();
        return 0;
    }
    if (cmd != "listen" || argc < 3 || !ble::valid_address(argv[2])) {
        std::fprintf(stderr, "usage: ble_probe info | listen AA:BB:CC:DD:EE:FF [--seconds N] [--log]\n");
        return 2;
    }
    BleConfig c;
    c.on = true;
    c.address = argv[2];
    c.name = "probe";
    src.configure(c);
    BleLink last = BleLink::None;
    bool got_fix = false;
    std::int64_t last_fix = 0;
    const std::int64_t end = mono_ms() + seconds * 1000LL;
    while (mono_ms() < end) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        const std::int64_t now = mono_ms();
        src.tick(now);
        if (src.link() != last) {
            last = src.link();
            std::printf("link %s\n", link_name(last));
        }
        for (const Notice &n : src.take_notices()) std::printf("notice %s\n", n.text.c_str());
        const GpsStatus s = src.status(now);
        if (s.has_fix() && !s.stale && s.fix.fix_ms != last_fix) {
            last_fix = s.fix.fix_ms;
            got_fix = true;
            std::printf("fix %dD %.4f %.4f speed %.2f battery %d fw %s\n", s.kind == GpsStatus::Kind::Fix3D ? 3 : 2, s.fix.lat, s.fix.lon,
                        s.fix.speed_mps, s.ble.battery, src.firmware().c_str());
        }
    }
    std::printf("opened_by_us=%d\n", src.opened_by_us());
    src.shutdown();
    std::printf("%s\n", got_fix ? "PASS" : "FAIL no fix");
    return got_fix ? 0 : 1;
}
