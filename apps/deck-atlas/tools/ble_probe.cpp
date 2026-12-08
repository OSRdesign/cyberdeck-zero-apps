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
 *   ble_probe navlink AA:BB:CC:DD:EE:FF [--seconds N] [--log] [--keep]
 *        (0.5.0, T114 waypoints) the NavLink transport and client of src/core on a BlueZ of its own: waits for the link, HELLO, reads the
 *        waypoint list, sends three places (a plan, confirmed, as the pages will), reads the list again and checks the three are there;
 *        lets go. This is the only command that writes to a device (the NavLink RX characteristic), and only on the mock or a T114
 *        the operator chose. Exit 0 when all of it worked, 1 when not, 2 usage.
 * Run it with Deck Atlas closed.
 */
#include "ble_source.hpp"
#include "ble_thread.hpp"
#include "bluez_backend.hpp"
#include "navlink_bt.hpp"
#include "navlink_client.hpp"
#include "navlink_plan.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <optional>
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

/* ble_probe navlink: everything on this thread, the way a page ticks it */
int run_navlink(const std::string &address, int seconds, bool log, bool keep)
{
    auto real = std::make_unique<ble::BluezBackend>();
    if (log) real->set_log([](const std::string &s) { std::printf("bluez %s\n", s.c_str()); });
    ble::BleThread th(std::move(real));
    NavlinkBt bt(th);
    if (log) bt.set_log([](const std::string &s) { std::printf("log %s\n", s.c_str()); });
    navlink::Client client(bt);
    bt.open(address, keep, mono_ms());
    const std::int64_t end = mono_ms() + seconds * 1000LL;
    LinkState last = LinkState::NoDevice;
    auto spin = [&](const std::function<bool()> &done) {
        while (mono_ms() < end && !done()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            bt.tick(mono_ms());
            client.tick();
            if (bt.state() != last) {
                last = bt.state();
                std::printf("link %s\n", link_state_name(last));
            }
        }
        return done();
    };
    auto report = [&](const char *what) {
        std::printf("FAIL %s (link %s)\n", what, link_state_name(bt.state()));
        bt.close();
        return 1;
    };
    if (!spin([&] { return bt.state() == LinkState::Connected || bt.state() == LinkState::FirmwareOld || bt.state() == LinkState::NotPaired ||
                           bt.state() == LinkState::BluetoothOff; }) ||
        bt.state() != LinkState::Connected)
        return report("no link");
    std::printf("mtu %d opened_by_us=%d\n", bt.mtu(), bt.opened_by_us());
    std::optional<navlink::HelloResult> h;
    client.hello([&](const navlink::HelloResult &x) { h = x; });
    if (!spin([&] { return h.has_value(); }) || h->outcome != navlink::Outcome::Ok) return report("hello");
    std::printf("hello fw %s wp2 %d wp %d of %d\n", h->hello.fw.c_str(), h->wp2, h->hello.wp_count, h->info.max_wp);
    std::optional<navlink::ListResult> l1;
    client.list_all(nullptr, [&](const navlink::ListResult &x) { l1 = x; });
    if (!spin([&] { return l1.has_value(); }) || !l1->complete()) return report("list");
    std::printf("list %zu\n", l1->items.size());
    std::vector<Place> sel;
    for (int i = 0; i < 3; ++i) {
        Place p;
        p.name = "Probe place " + std::to_string(i);
        p.lat = 46.80 + i * 0.01;
        p.lon = 8.20;
        p.has_time = true;
        p.time = 1764944700 + i;
        sel.push_back(p);
    }
    const navlink::SendPlan plan = navlink::plan_send(sel, l1->items, client.hello_info().info, l1->complete());
    std::printf("plan new %d there %d noroom %d\n", plan.n_new + plan.n_cut, plan.n_there, plan.n_noroom);
    const auto confirmed = navlink::confirm(plan);
    if (!confirmed) {   /* everything is already there (a second run): nothing to write, the check below still holds */
        std::printf("nothing to send\n");
    } else {
        std::optional<navlink::SendResult> sr;
        client.send(*confirmed, nullptr, [&](const navlink::SendResult &x) { sr = x; });
        if (!spin([&] { return sr.has_value(); }) || sr->outcome != navlink::Outcome::Ok) return report("send");
        std::printf("sent %zu of %zu\n", sr->stored, sr->total);
    }
    std::optional<navlink::ListResult> l2;
    client.list_all(nullptr, [&](const navlink::ListResult &x) { l2 = x; });
    if (!spin([&] { return l2.has_value(); }) || !l2->complete()) return report("list again");
    std::printf("list %zu\n", l2->items.size());
    int found = 0;
    for (const navlink::Waypoint &w : l2->items)
        if (w.name.rfind("Probe place ", 0) == 0 && w.time >= 1764944700u) ++found;
    bt.close();
    std::printf("found %d\n", found);
    std::printf("%s\n", found == 3 ? "PASS" : "FAIL probe places missing");
    return found == 3 ? 0 : 1;
}
} // namespace

int main(int argc, char **argv)
{
    if (argc < 2) {
        std::fprintf(stderr, "usage: ble_probe info | listen AA:BB:CC:DD:EE:FF [--seconds N] [--log] | navlink AA:BB:CC:DD:EE:FF [--seconds N] [--log] [--keep]\n");
        return 2;
    }
    const std::string cmd = argv[1];
    int seconds = 10;
    bool log = false, keep = false;
    for (int i = 2; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--seconds") && i + 1 < argc) seconds = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--log")) log = true;
        else if (!std::strcmp(argv[i], "--keep")) keep = true;
    }
    if (cmd == "navlink") {
        if (argc < 3 || !ble::valid_address(argv[2])) {
            std::fprintf(stderr, "usage: ble_probe navlink AA:BB:CC:DD:EE:FF [--seconds N] [--log] [--keep]\n");
            return 2;
        }
        return run_navlink(argv[2], seconds, log, keep);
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
