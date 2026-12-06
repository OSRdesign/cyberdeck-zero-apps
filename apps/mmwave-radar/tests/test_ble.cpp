/*
 * SPDX-License-Identifier: MIT
 *
 * mmWave Radar tests: the Bluetooth LE transport, all on a scripted backend (fake_ble.hpp), no radio. The owner's real
 * HLK-LD2451 notifications (tests/data/ble-ld2451-notify-75s.csv) through BleSys, the detector, the link and the
 * tracker, against the UART stream recorded at the same time (ld2451-combo-uart-75s.bin), the malformed frame included;
 * one frame per notification and frames split over notifications; the name filter, the discovery windows, the
 * remembered radar, the connect timeout, the retry waits, a lost link and the reconnection, the clean disconnection,
 * the adapter off / absent / BlueZ missing messages, the Connection setting and the remembered file, the Auto rule, the
 * diagnostic line and the scripted demo backend; and the CYD radar's full-resolution 0xfff3 (the characteristic choice and
 * its fallback, raw LD2450-family frames in any cutting, the Sensor type).
 */
#include "check.hpp"

#include "ble_sys.hpp"
#include "demo_ble.hpp"
#include "detect.hpp"
#include "diag.hpp"
#include "fake_ble.hpp"
#include "fake_sys.hpp"
#include "ld2450.hpp"
#include "ld2451.hpp"
#include "link.hpp"
#include "mux_sys.hpp"
#include "settings.hpp"

#include <algorithm>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

using namespace mmw;

namespace {

using Bytes = std::vector<std::uint8_t>;

const char *const kAddr = "ED:2F:90:B4:49:F0";
const char *const kName = "HLK-LD2451_49F0";

Bytes hex_bytes(const std::string &h)
{
    Bytes b;
    for (std::size_t i = 0; i + 1 < h.size(); i += 2) b.push_back(static_cast<std::uint8_t>(std::strtoul(h.substr(i, 2).c_str(), nullptr, 16)));
    return b;
}

struct Note {
    Ms t;
    Bytes data;
};

/* the fixture: "t_s,hex" per notification, t in seconds from the subscription request */
std::vector<Note> notes()
{
    std::vector<Note> v;
    std::istringstream in(test_read_file(test_data_dir() + "ble-ld2451-notify-75s.csv"));
    std::string line;
    std::getline(in, line);
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::size_t c = line.find(',');
        if (c == std::string::npos) continue;
        v.push_back({static_cast<Ms>(std::atof(line.c_str()) * 1000.0 + 0.5), hex_bytes(line.substr(c + 1))});
    }
    return v;
}

Bytes uart_bytes()
{
    const std::string s = test_read_file(test_data_dir() + "ld2451-combo-uart-75s.bin");
    return Bytes(s.begin(), s.end());
}

std::vector<Frame> decode(const Bytes &d, DecoderStats *st = nullptr)
{
    Ld2451Decoder dec;
    std::vector<Frame> f;
    dec.feed(d.data(), d.size(), &f);
    if (st) *st = dec.stats();
    return f;
}

bool same_frames(const std::vector<Frame> &a, const std::vector<Frame> &b)
{
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        for (int k = 0; k < 30; ++k)
            if (a[i].raw[k] != b[i].raw[k]) return false;
        for (int s = 0; s < 3; ++s) {
            const Target &x = a[i].target[s], &y = b[i].target[s];
            if (x.present != y.present || x.x_mm != y.x_mm || x.y_mm != y.y_mm || x.speed_cm_s != y.speed_cm_s ||
                x.distance_mm != y.distance_mm || x.angle_deg != y.angle_deg || x.snr != y.snr)
                return false;
        }
    }
    return true;
}

/* A Sys in front of another that records what the readers do: the bytes read per handle, configure / flush calls. */
class TapSys : public Sys {
public:
    explicit TapSys(Sys &s) : s_(s) {}
    std::map<int, Bytes> read_bytes;
    int configures = 0, flushes = 0;
    Bytes all_ble() const
    {
        Bytes b;
        for (const auto &kv : read_bytes)
            if (kv.first >= kBleHandleBase) b.insert(b.end(), kv.second.begin(), kv.second.end());
        return b;
    }
    std::vector<PortMeta> list_ports() override { return s_.list_ports(); }
    bool held_by_other(const std::string &p) override { return s_.held_by_other(p); }
    int open(const std::string &p, OpenErr &e) override { return s_.open(p, e); }
    bool configure(int h, int b) override
    {
        if (h >= kBleHandleBase) ++configures;
        return s_.configure(h, b);
    }
    void flush_input(int h) override
    {
        if (h >= kBleHandleBase) ++flushes;
        s_.flush_input(h);
    }
    long read(int h, std::uint8_t *buf, std::size_t n) override
    {
        const long r = s_.read(h, buf, n);
        if (r > 0) read_bytes[h].insert(read_bytes[h].end(), buf, buf + r);
        return r;
    }
    void restore(int h) override { s_.restore(h); }
    void close(int h) override { s_.close(h); }
    std::string describe(int h) override { return s_.describe(h); }
    std::uint64_t ports_generation() override { return s_.ports_generation(); }

private:
    Sys &s_;
};

/* The app's arrangement: serial ports (fake), BleSys over a FakeBle, MuxSys, the Link; one tick = 30 ms. */
struct Rig {
    FakeSys serial;
    FakeBle *fake = new FakeBle;
    BleSys ble;
    MuxSys mux;
    TapSys tap;
    Link link;
    Ms now = 0;
    bool active = true;
    explicit Rig(Connection c, const BleTimings &t = BleTimings())
        : ble(std::unique_ptr<BleBackend>(fake), t), mux(serial, &ble), tap(mux), link(tap)
    {
        mux.set_mode(c);
    }
    void start(const Remembered &r = Remembered())
    {
        if (!r.ble_empty()) ble.set_remembered(r.ble_address, r.ble_name);
        link.start(now, r);
    }
    void tick()
    {
        now += 30;
        serial.now_ms = now;
        link.poll(now);
        mux.update(link, active, now);
    }
    void run(Ms ms)
    {
        const Ms end = now + ms;
        while (now < end) tick();
    }
    /* runs until cond() or the time is out; true when cond() came */
    template <typename F> bool until(F cond, Ms max_ms)
    {
        const Ms end = now + max_ms;
        while (now < end) {
            tick();
            if (cond()) return true;
        }
        return false;
    }
};

Remembered remembered_ble()
{
    Remembered r;
    r.ble_address = kAddr;
    r.ble_name = kName;
    return r;
}

/* ------------------------------------------------------------------------------------------ names, settings, files */

void test_names_and_settings()
{
    CHECK(hlk_candidate("HLK-LD2451_49F0"));
    CHECK(hlk_candidate("hlk-ld2450_c3a1"));
    CHECK(hlk_candidate("HLK-LD"));
    CHECK(!hlk_candidate("HLK-2410"));
    CHECK(!hlk_candidate("Meshtastic_1eec"));
    CHECK(!hlk_candidate(""));
    CHECK(!hlk_candidate(" HLK-LD2451"));
    CHECK_EQ(address_tail(kAddr), "49:F0");
    CHECK_EQ(address_tail("ed:2f:90:b4:49:f0"), "49:F0");
    CHECK_EQ(address_tail("nonsense"), "");
    CHECK(valid_ble_address(kAddr));
    CHECK(!valid_ble_address("ED:2F:90:B4:49"));
    CHECK(!valid_ble_address("ED-2F-90-B4-49-F0"));
    CHECK(!valid_ble_address("GG:2F:90:B4:49:F0"));

    /* the Connection setting: default USB, written only when not USB, an older file reads as USB */
    Settings d;
    CHECK(d.connection == Connection::Usb);
    CHECK_EQ(serialize_settings(d), "units=metres\norientation=normal\nrange=auto\ntrails=on\nhide_held=off\n");
    CHECK(parse_settings("units=metres\norientation=mirror\nrange=4\ntrails=off\nhide_held=on\n").connection == Connection::Usb);
    CHECK(parse_settings("units=mm\nsensor=ld2451\n").connection == Connection::Usb);
    for (Connection c : {Connection::Usb, Connection::Bluetooth, Connection::Auto}) {
        Settings s;
        s.connection = c;
        s.sensor = "ld2451";
        const Settings r = parse_settings(serialize_settings(s));
        CHECK(r.connection == c);
        CHECK_EQ(r.sensor, "ld2451");
        CHECK_EQ(serialize_settings(r), serialize_settings(s));
    }
    Settings b;
    b.connection = Connection::Bluetooth;
    CHECK(serialize_settings(b).find("connection=bluetooth\n") != std::string::npos);
    b.connection = Connection::Auto;
    CHECK(serialize_settings(b).find("connection=auto\n") != std::string::npos);
    CHECK(parse_settings("connection=bogus\n").connection == Connection::Usb);
    CHECK(parse_settings("connection=bluetooth\r\n").connection == Connection::Bluetooth);
    CHECK_EQ(std::string(connection_label(Connection::Usb)), "USB");
    CHECK_EQ(std::string(connection_label(Connection::Bluetooth)), "Bluetooth");
    CHECK_EQ(std::string(connection_label(Connection::Auto)), "Auto");
    CHECK(next_connection(Connection::Auto) == Connection::Usb);
    CHECK(next_connection(Connection::Usb) == Connection::Bluetooth);
    CHECK(next_connection(Connection::Bluetooth) == Connection::Auto);

    /* remembered.conf: the serial part as before, the Bluetooth radar beside it */
    Remembered r;
    r.port_id = "usb-1a86:7523";
    r.baud = 115200;
    r.ble_address = kAddr;
    r.ble_name = kName;
    CHECK_EQ(r.serialize(), std::string("port=usb-1a86:7523\nbaud=115200\nble=") + kAddr + "\nble_name=" + kName + "\n");
    const Remembered p = Remembered::parse(r.serialize());
    CHECK_EQ(p.port_id, r.port_id);
    CHECK_EQ(p.baud, 115200);
    CHECK_EQ(p.ble_address, kAddr);
    CHECK_EQ(p.ble_name, kName);
    const Remembered only = Remembered::parse(std::string("ble=") + kAddr + "\nble_name=" + kName + "\n");
    CHECK(only.empty());
    CHECK(!only.ble_empty());
    CHECK_EQ(only.serialize(), std::string("ble=") + kAddr + "\nble_name=" + kName + "\n");
    const Remembered old = Remembered::parse("port=usb-1a86:7523\nbaud=9600\n"); /* an older file */
    CHECK(!old.empty());
    CHECK(old.ble_empty());
    CHECK_EQ(old.serialize(), "port=usb-1a86:7523\nbaud=9600\n");
    CHECK(Remembered::parse("ble=nonsense\nble_name=x\n").ble_empty());
    const Remembered half = Remembered::parse(std::string("port=x\nbaud=5\nble=") + kAddr + "\n");
    CHECK(half.empty());
    CHECK_EQ(half.ble_address, kAddr);
    CHECK(Remembered().serialize().empty());
}

void test_backoff()
{
    CHECK_EQ(ble_backoff_ms(1), 2000);
    CHECK_EQ(ble_backoff_ms(2), 4000);
    CHECK_EQ(ble_backoff_ms(3), 8000);
    CHECK_EQ(ble_backoff_ms(4), 15000);
    CHECK_EQ(ble_backoff_ms(5), 30000);
    CHECK_EQ(ble_backoff_ms(6), 30000);
    CHECK_EQ(ble_backoff_ms(40), 30000);
    CHECK_EQ(ble_backoff_ms(0), 2000);
}

/* ------------------------------------------------------------------------------------------ discovery */

void test_discovery()
{
    Rig r(Connection::Bluetooth);
    r.fake->add("34:B7:DA:62:1E:ED", "Meshtastic_1eec", -50);
    r.fake->add(kAddr, kName, -58);
    r.fake->add("79:1E:3F:23:EC:7D", "", -40);
    r.fake->add("C4:3A:1C:7E:A1:C3", "hlk-ld2450_a1c3", -71);
    r.fake->add("EC:EB:45:39:28:2D", "MeshCore-OSR T1000", -45);
    r.start();
    r.run(90);
    CHECK(r.ble.enabled());
    CHECK_EQ(r.fake->starts, 1);
    CHECK_EQ(r.fake->scans_on, 1); /* nothing remembered: a window for the list at once */
    CHECK(r.ble.state() == BleState::Scanning);
    CHECK_EQ(r.ble.title(), "Searching for radars over Bluetooth...");
    r.run(300);
    std::vector<BleCandidate> c = r.ble.candidates();
    CHECK_EQ(c.size(), 2u); /* HLK-LD names only, any case */
    if (c.size() == 2) {
        CHECK_EQ(c[0].address, kAddr); /* the strongest first */
        CHECK_EQ(c[0].rssi, -58);
        CHECK_EQ(c[1].name, "hlk-ld2450_a1c3");
    }
    CHECK_EQ(r.fake->connects, 0); /* nothing is connected without the user's choice */
    /* the window lasts 10 s, then 20 s without discovery */
    const Ms t0 = r.now;
    CHECK(r.until([&] { return !r.fake->scanning; }, 11000));
    CHECK(r.now - t0 >= 9500 && r.now - t0 <= 10100);
    CHECK_EQ(r.fake->scans_off, 1);
    CHECK(r.ble.state() == BleState::Idle);
    CHECK_EQ(r.ble.title(), "Choose a radar");
    CHECK_EQ(r.ble.candidates().size(), 2u); /* the list stays between windows, with the last RSSI */
    CHECK(r.ble.candidates()[0].has_rssi);
    r.run(19000);
    CHECK_EQ(r.fake->scans_on, 1);
    r.run(1200);
    CHECK_EQ(r.fake->scans_on, 2);
    /* hidden page: the window stops, none starts; shown again: one at once */
    r.active = false;
    r.run(60);
    CHECK(!r.fake->scanning);
    CHECK_EQ(r.fake->scans_off, 2);
    r.run(40000);
    CHECK_EQ(r.fake->scans_on, 2);
    r.active = true;
    r.run(60);
    CHECK_EQ(r.fake->scans_on, 3);
    CHECK_EQ(r.fake->count("connect " + std::string(kAddr)), 0);
    /* the user chooses: discovery stops before the connection, the choice is reported once */
    r.ble.choose(kAddr, r.now);
    CHECK(!r.fake->scanning);
    CHECK_EQ(r.fake->connects, 1);
    std::size_t off = 0, con = 0;
    for (std::size_t i = 0; i < r.fake->calls.size(); ++i) {
        if (r.fake->calls[i] == "scan off") off = i;
        if (r.fake->calls[i] == "connect " + std::string(kAddr)) con = i;
    }
    CHECK(off < con);
    std::string a, n;
    CHECK(r.ble.take_chosen(a, n));
    CHECK_EQ(a, kAddr);
    CHECK_EQ(n, kName);
    CHECK(!r.ble.take_chosen(a, n));
    CHECK(r.until([&] { return r.ble.state() == BleState::Connected; }, 1000));
    CHECK_EQ(r.ble.title(), std::string("Connected to ") + kName);
    const std::vector<PortMeta> ports = r.mux.list_ports();
    CHECK_EQ(ports.size(), 1u);
    if (!ports.empty()) {
        CHECK(ports[0].transport == Transport::Ble);
        CHECK_EQ(ports[0].path, std::string("ble:") + kAddr);
        CHECK_EQ(port_title(ports[0]), std::string(kName) + " (Bluetooth)");
        CHECK_EQ(port_id(ports[0]), std::string("ble:") + kAddr);
    }
    CHECK_EQ(r.fake->subscribes, 1);
}

void test_remembered_flow()
{
    /* known to BlueZ: connected without any discovery */
    {
        Rig r(Connection::Bluetooth);
        r.fake->add(kAddr, kName, -60, true);
        r.start(remembered_ble());
        CHECK(r.until([&] { return r.ble.state() == BleState::Connected; }, 2000));
        CHECK_EQ(r.fake->scans_on, 0);
        CHECK_EQ(r.fake->connects, 1);
        CHECK_EQ(r.fake->count(std::string("subscribe ") + kAddr), 1);
    }
    /* not known: a window looks for it, it is connected as soon as it is seen */
    {
        Rig r(Connection::Bluetooth);
        r.fake->add("C4:3A:1C:7E:A1:C3", "HLK-LD2450_A1C3", -50);
        r.fake->add(kAddr, kName, -60, false);
        r.start(remembered_ble());
        r.run(30);
        CHECK_EQ(r.fake->scans_on, 1);
        CHECK_EQ(r.ble.title(), std::string("Looking for ") + kName);
        CHECK(r.until([&] { return r.ble.state() == BleState::Connected; }, 2000));
        CHECK_EQ(r.fake->scans_off, 1);
        CHECK_EQ(r.fake->connects, 1);
        CHECK_EQ(r.fake->count(std::string("connect ") + kAddr), 1);
    }
    /* not in range: the window ends, the next one comes 20 s later, nothing else is tried */
    {
        Rig r(Connection::Bluetooth);
        r.fake->add(kAddr, kName, -60, false).in_range = false;
        r.start(remembered_ble());
        r.run(10500);
        CHECK(r.ble.state() == BleState::Idle);
        CHECK_EQ(r.fake->scans_on, 1);
        CHECK_EQ(r.fake->scans_off, 1);
        CHECK_EQ(r.fake->connects, 0);
        r.run(20000);
        CHECK_EQ(r.fake->scans_on, 2);
    }
}

/* ------------------------------------------------------------------------------------------ connection lifecycle */

void test_connect_timeout_and_backoff()
{
    Rig r(Connection::Bluetooth);
    r.fake->add(kAddr, kName, -60, true);
    r.fake->auto_connect = false; /* BlueZ never answers */
    r.start(remembered_ble());
    std::vector<Ms> connect_times, disconnect_times;
    int seen_c = 0, seen_d = 0;
    for (int i = 0; i < 6000 && connect_times.size() < 7; ++i) {
        r.tick();
        if (r.fake->connects > seen_c) connect_times.push_back(r.now), seen_c = r.fake->connects;
        if (r.fake->disconnects > seen_d) disconnect_times.push_back(r.now), seen_d = r.fake->disconnects;
    }
    CHECK_EQ(connect_times.size(), 7u);
    CHECK(disconnect_times.size() >= 6u);
    /* each try: 10 s, then the cancelling disconnection, then the wait: 2, 4, 8, 15, 30, 30 s */
    const Ms waits[] = {2000, 4000, 8000, 15000, 30000, 30000};
    for (std::size_t i = 0; i + 1 < connect_times.size() && i < 6; ++i) {
        const Ms timeout = disconnect_times[i] - connect_times[i];
        const Ms wait = connect_times[i + 1] - disconnect_times[i];
        CHECK(timeout >= 9990 && timeout <= 10060);
        CHECK(wait >= waits[i] - 30 && wait <= waits[i] + 60);
    }
    CHECK(r.ble.attempt() >= 6);
    /* a hidden page: no retry; shown: the wait goes on */
    Rig h(Connection::Bluetooth);
    h.fake->add(kAddr, kName, -60, true);
    h.fake->connect_error = "org.bluez.Error.Failed: Software caused connection abort";
    h.start(remembered_ble());
    h.run(200);
    CHECK(h.ble.state() == BleState::Waiting);
    CHECK_EQ(h.ble.title(), std::string("Could not connect to ") + kName);
    CHECK(h.ble.detail(h.now).find("Software caused connection abort") != std::string::npos);
    h.active = false;
    h.run(60000);
    CHECK_EQ(h.fake->connects, 1);
    CHECK_EQ(h.ble.detail(h.now), "Paused while the Radar page is hidden.");
    h.active = true;
    h.run(90);
    CHECK_EQ(h.fake->connects, 2);
    /* Rescan while waiting: the next try now */
    h.run(200);
    const int before = h.fake->connects;
    h.ble.rescan(h.now);
    h.run(60);
    CHECK_EQ(h.fake->connects, before + 1);
}

void test_subscribe_failure()
{
    Rig r(Connection::Bluetooth);
    r.fake->add(kAddr, kName, -60, true);
    r.fake->subscribe_ok = false;
    r.start(remembered_ble());
    r.run(300);
    CHECK(r.ble.state() == BleState::Waiting);
    CHECK(r.ble.last_error().find("0xfff1") != std::string::npos);
    CHECK_EQ(r.fake->count(std::string("disconnect ") + kAddr), 1); /* a half-open link is not kept */
    CHECK(r.mux.list_ports().empty());
}

/* LD2451 frames for the scripted radar */
Bytes ld_frame(int angle, int dist, int dir, int speed)
{
    Bytes b = {0xF4, 0xF3, 0xF2, 0xF1, 7, 0, 1, static_cast<std::uint8_t>(dir), static_cast<std::uint8_t>(angle + 0x80),
               static_cast<std::uint8_t>(dist), static_cast<std::uint8_t>(dir), static_cast<std::uint8_t>(speed), 200,
               0xF8, 0xF7, 0xF6, 0xF5};
    return b;
}

/* runs the rig, the radar sending a target frame every 150 ms while `sending` */
void run_radar(Rig &r, Ms ms, bool sending = true)
{
    const Ms end = r.now + ms;
    Ms next = r.now;
    int k = 0;
    while (r.now < end) {
        if (sending && r.now >= next) {
            r.fake->notify(ld_frame(5 + (k % 7), 3 + (k / 10) % 4, 1, 4));
            ++k;
            next += 150;
        }
        r.tick();
    }
}

void test_loss_and_reconnect()
{
    Rig r(Connection::Bluetooth);
    r.fake->add(kAddr, kName, -60, true);
    r.start(remembered_ble());
    run_radar(r, 3000);
    CHECK(r.link.state() == LinkState::Found);
    CHECK(r.link.port().transport == Transport::Ble);
    CHECK_EQ(r.link.baud(), 0);
    CHECK(r.link.driver() == find_driver("ld2451"));
    CHECK_EQ(r.tap.configures, 0); /* no speed is ever set on a Bluetooth radar */
    CHECK_EQ(r.tap.flushes, 0);
    CHECK(r.link.tracker().slot(0).active);
    CHECK(!r.link.take_remembered_changed()); /* a Bluetooth radar is not remembered as the serial port */
    CHECK(r.link.remembered().empty());
    /* the radio link drops: the reader sees the port gone, the link is Lost, the retry comes 2 s later (data flowed) */
    r.fake->drop();
    run_radar(r, 90, false);
    CHECK(r.link.state() == LinkState::Lost);
    CHECK(r.ble.state() == BleState::Waiting);
    CHECK_EQ(r.ble.title(), "Signal lost, reconnecting");
    const int c0 = r.fake->connects;
    run_radar(r, 1800, false);
    CHECK_EQ(r.fake->connects, c0);
    run_radar(r, 400, false);
    CHECK_EQ(r.fake->connects, c0 + 1);
    run_radar(r, 2500);
    CHECK(r.link.state() == LinkState::Found);
    CHECK(r.ble.state() == BleState::Connected);
    /* the radar goes quiet (link up, no frame): the link's Lost after the LD2451's 5 s, then the disconnection */
    const int d0 = r.fake->disconnects;
    run_radar(r, 4800, false);
    CHECK(r.link.state() == LinkState::Found);
    CHECK_EQ(r.fake->disconnects, d0);
    run_radar(r, 400, false);
    CHECK(r.link.state() != LinkState::Found);
    CHECK_EQ(r.fake->disconnects, d0 + 1);
    CHECK_EQ(r.fake->count(std::string("disconnect ") + kAddr), d0 + 1);
    CHECK(r.ble.state() == BleState::Waiting);
    CHECK(r.mux.list_ports().empty());
}

void test_clean_disconnect()
{
    /* set_enabled(false) (Connection back to USB): unsubscribe, disconnect, BlueZ closed */
    {
        Rig r(Connection::Bluetooth);
        r.fake->add(kAddr, kName, -60, true);
        r.start(remembered_ble());
        run_radar(r, 2500);
        CHECK(r.link.state() == LinkState::Found);
        r.mux.set_mode(Connection::Usb);
        run_radar(r, 90, false);
        CHECK(!r.ble.enabled());
        CHECK_EQ(r.fake->unsubscribes, 1);
        CHECK_EQ(r.fake->count(std::string("disconnect ") + kAddr), 1);
        CHECK_EQ(r.fake->stops, 1);
        CHECK(r.fake->connected.empty());
        CHECK(r.link.state() != LinkState::Found);
    }
    /* the app ends while connected: the link lets go, the destructor disconnects and closes */
    {
        FakeBle *fake = new FakeBle;
        fake->add(kAddr, kName, -60, true);
        {
            FakeSys serial;
            BleSys ble{std::unique_ptr<BleBackend>(fake)};
            MuxSys mux(serial, &ble);
            mux.set_mode(Connection::Bluetooth);
            Link link(mux);
            ble.set_remembered(kAddr, kName);
            Ms now = 0;
            link.start(now, remembered_ble());
            for (int i = 0; i < 100; ++i) {
                now += 30;
                if (i % 5 == 0) fake->notify(ld_frame(3, 4, 0, 3));
                link.poll(now);
                mux.update(link, true, now);
            }
            CHECK(link.state() == LinkState::Found);
            link.close();
            CHECK_EQ(fake->count(std::string("disconnect ") + kAddr), 1);
            ble.shutdown();
            CHECK_EQ(fake->stops, 1);
            CHECK(fake->connected.empty());
            CHECK(!fake->subscribed);
        }
    }
    {
        /* the destructor's order: unsubscribe, disconnect, then stop (seen through a backend that outlives BleSys) */
        struct Keep : FakeBle {
            std::vector<std::string> *out = nullptr;
            ~Keep() override
            {
                if (out) *out = calls;
            }
        };
        std::vector<std::string> log;
        Keep *k = new Keep;
        k->out = &log;
        k->add(kAddr, kName, -60, true);
        {
            BleSys ble{std::unique_ptr<BleBackend>(k)};
            ble.set_remembered(kAddr, kName);
            ble.set_active(true, 0);
            ble.set_enabled(true, 0);
            for (Ms t = 30; t < 600; t += 30) ble.poll(t);
            CHECK(ble.state() == BleState::Connected);
        }
        const std::string tail = log.size() >= 3 ? log[log.size() - 3] + "|" + log[log.size() - 2] + "|" + log.back() : "";
        CHECK_EQ(tail, std::string("unsubscribe|disconnect ") + kAddr + "|stop");
    }
}

void test_unavailable()
{
    /* BlueZ missing (no libsystemd / bus): a message, nothing else */
    {
        Rig r(Connection::Bluetooth);
        r.fake->start_ok = false;
        r.fake->add(kAddr, kName, -60, true);
        r.start(remembered_ble());
        r.run(3000);
        CHECK(r.ble.state() == BleState::Unavailable);
        CHECK(r.ble.availability() == BleAvail::NoBluez);
        CHECK_EQ(r.ble.title(), "BlueZ not available");
        CHECK_EQ(r.ble.last_error(), "libsystemd.so.0 is missing (test)");
        CHECK_EQ(r.fake->scans_on + r.fake->connects, 0);
        CHECK(r.mux.list_ports().empty());
    }
    /* bluetoothd not running, no adapter, adapter off */
    struct Case {
        BleAvail avail;
        const char *title;
    };
    for (const Case &c : {Case{BleAvail::NoBluez, "BlueZ not available"}, Case{BleAvail::NoAdapter, "No Bluetooth adapter"},
                          Case{BleAvail::Off, "Bluetooth is off"}}) {
        Rig r(Connection::Bluetooth);
        r.fake->avail = c.avail;
        r.fake->add(kAddr, kName, -60, true);
        r.start(remembered_ble());
        r.run(3000);
        CHECK(r.ble.state() == BleState::Unavailable);
        CHECK_EQ(r.ble.title(), c.title);
        CHECK_EQ(r.fake->scans_on + r.fake->connects + r.fake->subscribes, 0);
    }
    /* the adapter switched on later (by the user, elsewhere): the remembered radar is connected */
    {
        Rig r(Connection::Bluetooth);
        r.fake->avail = BleAvail::Off;
        r.fake->add(kAddr, kName, -60, true);
        r.start(remembered_ble());
        r.run(500);
        CHECK_EQ(r.ble.title(), "Bluetooth is off");
        r.fake->power(true);
        CHECK(r.until([&] { return r.ble.state() == BleState::Connected; }, 2000));
        /* and switched off while connected: lost, then the message */
        run_radar(r, 2500);
        CHECK(r.link.state() == LinkState::Found);
        r.fake->power(false);
        run_radar(r, 200, false);
        CHECK(r.ble.state() == BleState::Unavailable);
        CHECK_EQ(r.ble.title(), "Bluetooth is off");
        CHECK(r.link.state() != LinkState::Found);
    }
    /* BlueZ never answers */
    {
        Rig r(Connection::Bluetooth);
        r.fake->auto_ready = false;
        r.start(remembered_ble());
        r.run(6000);
        CHECK(r.ble.state() == BleState::Unavailable);
        CHECK_EQ(r.ble.title(), "BlueZ not available");
    }
    /* USB mode: BlueZ is never started at all */
    {
        Rig r(Connection::Usb);
        r.fake->add(kAddr, kName, -60, true);
        r.start(remembered_ble());
        r.run(5000);
        CHECK_EQ(r.fake->starts, 0);
        CHECK(r.fake->calls.empty());
    }
}

/* ------------------------------------------------------------------------------------------ Auto */

std::string ld2451_stream()
{
    std::string s;
    for (int k = 0; k < 40; ++k) {
        const Bytes f = ld_frame(-4 + k % 9, 2 + k % 5, k % 2, 3);
        s.append(f.begin(), f.end());
    }
    return s;
}

void test_auto()
{
    /* a USB radar: Bluetooth is never started */
    {
        Rig r(Connection::Auto);
        FakePort &p = r.serial.add("ttyUSB0");
        p.stream[115200] = ld2451_stream();
        p.rate_bps = 120;
        r.fake->add(kAddr, kName, -60, true);
        r.start(remembered_ble());
        r.run(20000);
        CHECK(r.link.state() == LinkState::Found);
        CHECK(r.link.port().transport == Transport::Serial);
        CHECK_EQ(r.fake->starts, 0);
        CHECK(!r.mux.fallback());
    }
    /* no USB radar: after the scan, the remembered Bluetooth radar */
    {
        Rig r(Connection::Auto);
        r.serial.add("ttyACM0", 0x2e8a, 0x000a); /* a silent board */
        r.serial.ports[0].wrong_speed.clear();
        r.fake->add(kAddr, kName, -60, true);
        r.start(remembered_ble());
        r.run(300);
        CHECK(r.link.scanning());
        CHECK_EQ(r.fake->starts, 0); /* not while the USB scan runs */
        CHECK(r.until([&] { return r.fake->starts > 0; }, 20000));
        CHECK(!r.link.scanning());
        run_radar(r, 4000);
        CHECK(r.link.state() == LinkState::Found);
        CHECK(r.link.port().transport == Transport::Ble);
        CHECK(r.mux.fallback());
        /* the Bluetooth radar is lost; meanwhile a USB radar was plugged in: the next scan finds it, Bluetooth stops */
        FakePort &p = r.serial.add("ttyUSB0");
        p.stream[115200] = ld2451_stream();
        p.rate_bps = 120;
        r.fake->drop();
        run_radar(r, 20000, false);
        CHECK(r.link.state() == LinkState::Found);
        CHECK(r.link.port().transport == Transport::Serial);
        CHECK(!r.mux.fallback());
        CHECK(!r.ble.enabled());
        CHECK(r.fake->stops >= 1);
        CHECK(r.fake->connected.empty());
    }
    /* no remembered Bluetooth radar: Auto stays on USB */
    {
        Rig r(Connection::Auto);
        r.fake->add(kAddr, kName, -60, true);
        r.start();
        r.run(15000);
        CHECK(r.mux.fallback());
        CHECK_EQ(r.fake->starts, 0);
        CHECK(r.link.state() == LinkState::Searching);
    }
}

/* ------------------------------------------------------------------------------------------ the real notifications */

void test_fixture_byte_path()
{
    const std::vector<Note> ns = notes();
    CHECK_EQ(ns.size(), 183u);
    Bytes stream;
    std::size_t lens[3] = {0, 0, 0};
    for (const Note &n : ns) {
        stream.insert(stream.end(), n.data.begin(), n.data.end());
        lens[n.data.size() == 10 ? 0 : n.data.size() == 17 ? 1 : 2] += 1;
    }
    CHECK_EQ(lens[0], 14u);  /* empty frames */
    CHECK_EQ(lens[1], 168u); /* one target */
    CHECK_EQ(lens[2], 1u);   /* the malformed one */
    const Bytes uart = uart_bytes();
    CHECK_EQ(uart.size(), 3008u);
    CHECK(stream == uart); /* the notifications mirror the UART stream byte for byte */
    bool malformed_seen = false;
    for (const Note &n : ns)
        if (n.data == hex_bytes("f4f3f2f107000100f8f7f6f5")) malformed_seen = true;
    CHECK(malformed_seen);

    /* through BleSys: one frame per notification, read back as bytes */
    for (int split = 0; split < 2; ++split) {
        FakeBle *fake = new FakeBle;
        fake->add(kAddr, kName, -60, true);
        BleSys ble{std::unique_ptr<BleBackend>(fake)};
        ble.set_remembered(kAddr, kName);
        ble.set_active(true, 0);
        ble.set_enabled(true, 0);
        Ms t = 0;
        for (; t < 600 && ble.state() != BleState::Connected; t += 30) ble.poll(t);
        CHECK(ble.state() == BleState::Connected);
        OpenErr err = OpenErr::None;
        const int h = ble.open(std::string("ble:") + kAddr, err);
        CHECK(h >= kBleHandleBase);
        Bytes got;
        std::uint8_t buf[64];
        std::size_t piece = 1;
        for (const Note &n : ns) {
            if (split == 0) {
                fake->notify(n.data);
            } else { /* the same bytes in notifications of 1 to 7 bytes (a module with a small MTU) */
                for (std::size_t i = 0; i < n.data.size();) {
                    const std::size_t k = std::min(piece, n.data.size() - i);
                    fake->notify(Bytes(n.data.begin() + static_cast<long>(i), n.data.begin() + static_cast<long>(i + k)));
                    i += k;
                    piece = piece % 7 + 1;
                }
            }
            ble.poll(t += 30);
            long r;
            while ((r = ble.read(h, buf, sizeof buf)) > 0) got.insert(got.end(), buf, buf + r);
        }
        CHECK(got == uart);
        DecoderStats sb, su;
        const std::vector<Frame> fb = decode(got, &sb), fu = decode(uart, &su);
        CHECK_EQ(fb.size(), 182u);
        CHECK(same_frames(fb, fu));
        CHECK_EQ(sb.frames_bad, 1u); /* the malformed frame (len 7, a 2-byte body) */
        CHECK_EQ(su.frames_bad, 1u);
        std::size_t empty = 0, target = 0;
        for (const Frame &f : fb) (f.present_count() ? target : empty) += 1;
        CHECK_EQ(empty, 14u);
        CHECK_EQ(target, 168u);
        CHECK_EQ(ble.dropped_bytes(), 0u);
        CHECK(ble.notifications() >= ns.size());
        ble.close(h);
    }
}

/* The decoder resyncs on the malformed frame however it arrives: alone, glued to the next frame, cut in two. */
void test_malformed_frame()
{
    const Bytes bad = hex_bytes("f4f3f2f107000100f8f7f6f5");
    const Bytes next = hex_bytes("f4f3f2f1070001016605010359f8f7f6f5");
    const Bytes empty = hex_bytes("f4f3f2f10000f8f7f6f5");
    Bytes all = bad;
    all.insert(all.end(), next.begin(), next.end());
    all.insert(all.end(), empty.begin(), empty.end());
    for (std::size_t chunk : {1u, 2u, 5u, 12u, 13u, 64u}) {
        Ld2451Decoder dec;
        std::vector<Frame> out;
        for (std::size_t i = 0; i < all.size(); i += chunk) dec.feed(all.data() + i, std::min(chunk, all.size() - i), &out);
        CHECK_EQ(out.size(), 2u);
        if (out.size() == 2) {
            CHECK(out[0].target[0].present);
            CHECK_EQ(out[0].target[0].distance_mm, 5000);
            CHECK(!out[1].target[0].present);
        }
        CHECK_EQ(dec.stats().frames_bad, 1u);
    }
    /* the malformed notification alone: nothing is decoded until more bytes come, and nothing wrong either */
    Ld2451Decoder d1;
    std::vector<Frame> o1;
    d1.feed(bad.data(), bad.size(), &o1);
    CHECK_EQ(o1.size(), 0u);
    d1.feed(empty.data(), empty.size(), &o1);
    CHECK_EQ(o1.size(), 1u);
    CHECK_EQ(d1.stats().frames_bad, 1u);
}

/* The whole path with the recording's own timing: BleSys -> the detector -> the link -> the tracker. */
void run_fixture_link(bool split, Rig &r)
{
    const std::vector<Note> ns = notes();
    r.fake->add(kAddr, kName, -60, true);
    r.start(remembered_ble());
    CHECK(r.until([&] { return r.ble.state() == BleState::Connected; }, 2000));
    const Ms t0 = r.now - 545; /* the subscription came 0.545 s after it was asked for in the recording */
    std::size_t i = 0, piece = 3;
    while (i < ns.size()) {
        r.tick();
        while (i < ns.size() && r.now >= t0 + ns[i].t) {
            const Bytes &d = ns[i].data;
            if (!split) {
                r.fake->notify(d);
            } else {
                for (std::size_t j = 0; j < d.size();) {
                    const std::size_t k = std::min(piece, d.size() - j);
                    r.fake->notify(Bytes(d.begin() + static_cast<long>(j), d.begin() + static_cast<long>(j + k)));
                    j += k;
                    piece = piece % 9 + 2;
                }
            }
            ++i;
        }
    }
    r.run(300);
}

void test_fixture_link()
{
    for (int split = 0; split < 2; ++split) {
        Rig r(Connection::Bluetooth);
        run_fixture_link(split != 0, r);
        CHECK(r.link.state() == LinkState::Found);
        CHECK(r.link.driver() == find_driver("ld2451"));
        CHECK(r.link.port().transport == Transport::Ble);
        CHECK_EQ(r.link.port().address, kAddr);
        CHECK_EQ(r.link.port_title(), std::string(kName) + " (Bluetooth)");
        CHECK_EQ(r.link.baud(), 0);
        CHECK_EQ(r.tap.configures, 0);
        CHECK_EQ(r.tap.flushes, 0);
        CHECK_EQ(r.fake->connects, 1); /* never lost on the way: the longest gap is 3.2 s, the LD2451 quiet time 5 s */
        CHECK_EQ(r.fake->disconnects, 0);
        /* everything the readers (the detector, then the link) got: the UART stream of the same 75 s */
        const Bytes got = r.tap.all_ble();
        const Bytes uart = uart_bytes();
        CHECK(got == uart);
        DecoderStats st;
        CHECK(same_frames(decode(got, &st), decode(uart)));
        CHECK_EQ(st.frames_ok, 182u);
        /* the link decoded all but the frame the detector used to recognise the radar (one: DetectConfig::frames_needed_nobaud;
         * it was three before Found followed the first frame) */
        const LinkStats s = r.link.stats();
        CHECK(s.frames >= 180u && s.frames <= 181u);
        CHECK_EQ(s.bad_frames, 1u); /* the malformed frame came at 66.9 s, well after detection */
        CHECK(r.link.tracker().frames() >= 178u);
        CHECK(r.link.reports().size() == 1u && r.link.reports()[0].verdict == Verdict::Radar);
        if (!r.link.reports().empty()) {
            CHECK_EQ(r.link.reports()[0].baud, 0);
            CHECK_EQ(r.link.reports()[0].text, "mmWave radar (LD2451)");
        }
        /* the last target came at 72.6 s, an empty frame at 74.9 s: the LD2451 keeps a slot for 3 s, so it is still held */
        CHECK(r.link.tracker().slot(0).active);
        r.link.close();
        CHECK_EQ(r.fake->count(std::string("disconnect ") + kAddr), 1);
    }
}

/* A detector verdict over Bluetooth (the Sensor type fixed to the LD2450 family): not a radar of that type, the
 * device is disconnected and tried again later (the status reads "Listening to ..."). */
void test_detector_verdict()
{
    Rig r(Connection::Bluetooth);
    r.link.set_sensor_type("ld2450", 0);
    r.fake->add(kAddr, kName, -60, true);
    r.start(remembered_ble());
    std::string status;
    const Ms end = r.now + 12000;
    Ms next = r.now;
    while (r.now < end) {
        if (r.now >= next) {
            r.fake->notify(ld_frame(4, 3, 1, 4));
            next += 150;
        }
        r.tick();
        if (status.empty() && !r.link.status().empty()) status = r.link.status();
    }
    CHECK_EQ(status, std::string("Listening to ") + kName + " (Bluetooth)");
    CHECK(r.link.state() != LinkState::Found);
    bool reported = false;
    for (const PortReport &p : r.link.reports())
        if (p.meta.transport == Transport::Ble) {
            reported = true;
            CHECK(p.verdict == Verdict::NotRadar);
            CHECK_EQ(p.baud, 0);
            CHECK(p.text.find("not a supported radar") == 0);
        }
    CHECK(reported);
    CHECK(r.fake->count(std::string("disconnect ") + kAddr) >= 1);
    CHECK_EQ(r.tap.configures, 0);
}

/* ------------------------------------------------------------------------------------------ the diagnostic line */

void test_diag()
{
    Rig r(Connection::Bluetooth);
    r.fake->add(kAddr, kName, -60, true);
    r.start(remembered_ble());
    run_radar(r, 3000);
    CHECK(r.link.state() == LinkState::Found);
    const std::string line = diag_line(r.link, r.now);
    CHECK(line.find(std::string("state=Found transport=ble addr=") + kAddr + " name=" + kName + " driver=ld2451") !=
          std::string::npos);
    CHECK(line.find("baud=") == std::string::npos);
    CHECK(line.find(" port=") == std::string::npos);
    unsigned sent = 0;
    const std::string extra = diag_extra(r.link, sent);
    CHECK(extra.find(std::string("ble transport=ble addr=") + kAddr + " name=" + kName + " notify=AcquireNotify mtu=512") == 0);
    /* a serial radar keeps its line */
    FakeSys sys;
    FakePort &p = sys.add("ttyUSB0");
    p.stream[115200] = ld2451_stream();
    p.rate_bps = 120;
    Link link(sys);
    link.start(0, Remembered());
    for (int i = 0; i < 700 && link.state() != LinkState::Found; ++i) {
        sys.now_ms += 30;
        link.poll(sys.now_ms);
    }
    CHECK(link.state() == LinkState::Found);
    const std::string sl = diag_line(link, sys.now_ms);
    CHECK(sl.find("state=Found port=ttyUSB0 baud=115200 driver=ld2451") != std::string::npos);
    CHECK(sl.find("transport=") == std::string::npos);
}

/* ------------------------------------------------------------------------------------------ the diagnostic events */

/* the log lines of a rig: Bluetooth events and the link's (the app's two sinks write the same file) */
struct Lines {
    std::vector<std::string> v;
    std::function<void(const std::string &)> sink()
    {
        return [this](const std::string &l) { v.push_back(l); };
    }
    /* the index of the first line at or after `from` containing `part`, -1 when none */
    int find(const std::string &part, std::size_t from = 0) const
    {
        for (std::size_t i = from; i < v.size(); ++i)
            if (v[i].find(part) != std::string::npos) return static_cast<int>(i);
        return -1;
    }
    std::string all() const
    {
        std::string s;
        for (const std::string &l : v) s += l + "\n";
        return s;
    }
};

void hook(Rig &r, Lines &l)
{
    r.ble.set_diag(l.sink());
    r.link.set_event_log(l.sink());
}

Bytes empty_ld_frame() { return {0xF4, 0xF3, 0xF2, 0xF1, 0, 0, 0xF8, 0xF7, 0xF6, 0xF5}; }

void test_diag_events()
{
    CHECK_EQ(ble_disconnect_result(""), "ok");
    CHECK_EQ(ble_disconnect_result("org.bluez.Error.Failed: No matching connection for (0 devices)"), "ok-already-disconnected");
    CHECK_EQ(ble_disconnect_result("org.bluez.Error.NotConnected: Not connected"), "ok-already-disconnected");
    CHECK_EQ(ble_disconnect_result("org.bluez.Error.Failed: boom"), "error:org.bluez.Error.Failed: boom");
    /* the start line's end */
    CHECK_EQ(diag_start_tail(Connection::Usb, Remembered()), " connection=usb");
    CHECK_EQ(diag_start_tail(Connection::Usb, remembered_ble()), " connection=usb");
    CHECK_EQ(diag_start_tail(Connection::Auto, Remembered()), " connection=auto ble=- name=-");
    CHECK_EQ(diag_start_tail(Connection::Bluetooth, remembered_ble()),
             std::string(" connection=bluetooth ble=") + kAddr + " name=" + kName);

    /* a full flow: the window lists the radars, the user chooses one, it connects and is found, the app ends */
    {
        Lines l; /* declared first: destroyed last (the rig logs while it shuts down) */
        Rig r(Connection::Bluetooth);
        r.fake->add(kAddr, kName, -60, false);
        r.fake->add("C4:3A:1C:7E:A1:C3", "HLK-LD2450_A1C3", -50);
        r.fake->add("11:22:33:44:55:66", "JBL Flip", -40);
        hook(r, l);
        r.start(Remembered());
        r.run(10600); /* the window (10 s) ends */
        CHECK(r.ble.state() == BleState::Idle);
        r.ble.choose(kAddr, r.now);
        r.fake->disconnect_error = "org.bluez.Error.Failed: No matching connection";
        run_radar(r, 4000);
        CHECK(r.link.state() == LinkState::Found);
        r.link.close();
        r.ble.shutdown();
        const int scan0 = l.find("ble-scan start window_ms=10000");
        const int seen1 = l.find(std::string("ble-seen name=") + kName + " addr=" + kAddr + " rssi=-60");
        const int seen2 = l.find("ble-seen name=HLK-LD2450_A1C3 addr=C4:3A:1C:7E:A1:C3 rssi=-50");
        const int scan1 = l.find("ble-scan end found=3 kept=2 reason=window-ended");
        const int ch = l.find(std::string("ble-choose addr=") + kAddr + " name=" + kName);
        const int cs = l.find(std::string("ble-connect-start addr=") + kAddr);
        const int cr = l.find(std::string("ble-connect addr=") + kAddr + " name=" + kName + " ms=");
        const int sub = l.find(std::string("ble-subscribe addr=") + kAddr + " ms=");
        const int fnd = l.find(std::string("ble-found addr=") + kAddr + " name=" + kName + " driver=ld2451");
        const int dreq = l.find(std::string("ble-disconnect-request addr=") + kAddr + " reason=lost"); /* the reader's release at the exit */
        const int dres = l.find(std::string("ble-disconnect addr=") + kAddr + " result=ok-already-disconnected");
        CHECK(scan0 >= 0 && seen1 > scan0 && seen2 > seen1 && scan1 > seen2);
        CHECK(ch > scan1 && cs > ch && cr > cs && sub > cr && fnd > sub);
        CHECK(cr >= 0 && l.v[static_cast<std::size_t>(cr)].find(" result=ok") != std::string::npos);
        CHECK(sub >= 0 && l.v[static_cast<std::size_t>(sub)].find(" result=ok notify=AcquireNotify mtu=512") != std::string::npos);
        CHECK(dreq > fnd && dres > dreq);
        CHECK_EQ(l.find("JBL"), -1); /* only HLK-LD names are listed (the other one counts in found=3) */
        CHECK_EQ(r.fake->count(std::string("disconnect ") + kAddr), 1); /* the reader's release and the exit: one disconnection */
        /* every line has the app's time stamp and none is per notification: a handful for the whole flow */
        for (const std::string &s : l.v) CHECK(s.compare(0, 2, "t=") == 0);
        CHECK(l.v.size() < 20);
        if (std::getenv("MMW_TEST_LINES")) std::fprintf(stderr, "--- diag events, full flow ---\n%s", l.all().c_str());
    }
    /* a connect that never answers: the timeout with its duration, the cancelling disconnect, the first wait */
    {
        Lines l; /* declared first: destroyed last (the rig logs while it shuts down) */
        Rig r(Connection::Bluetooth);
        r.fake->add(kAddr, kName, -60, true);
        r.fake->auto_connect = false;
        hook(r, l);
        r.start(remembered_ble());
        r.run(10300);
        const int cs = l.find("ble-connect-start addr=");
        const int cr = l.find("result=timeout");
        const int dr = l.find("ble-disconnect-request addr=");
        const int bo = l.find("ble-backoff attempt=1 wait_ms=2000 reason=connect timed out");
        CHECK(cs >= 0 && cr > cs && dr > cr && bo > dr);
        CHECK(cr >= 0 && l.v[static_cast<std::size_t>(cr)].find(" ms=100") != std::string::npos); /* 10 s, +- a tick */
        CHECK(dr >= 0 && l.v[static_cast<std::size_t>(dr)].find("reason=failed") != std::string::npos);
        r.run(2300); /* the second try after the wait */
        CHECK(bo >= 0 && l.find("ble-connect-start", static_cast<std::size_t>(bo)) > bo);
        CHECK(bo >= 0 && l.find("attempt=2", static_cast<std::size_t>(bo)) > bo);
        if (std::getenv("MMW_TEST_LINES")) std::fprintf(stderr, "--- diag events, timeout ---\n%s", l.all().c_str());
    }
    /* a link loss: why it ended, the wait, the link's Lost, then the reconnection */
    {
        Lines l; /* declared first: destroyed last (the rig logs while it shuts down) */
        Rig r(Connection::Bluetooth);
        r.fake->add(kAddr, kName, -60, true);
        hook(r, l);
        r.start(remembered_ble());
        run_radar(r, 3000);
        CHECK(r.link.state() == LinkState::Found);
        const std::size_t before = l.v.size();
        r.fake->drop();
        run_radar(r, 90, false);
        const int lose = l.find("ble-lose reason=disconnected had_data=1", before);
        const int bo = l.find("ble-backoff attempt=1 wait_ms=2000 reason=disconnected", before);
        const int lost = l.find(std::string("ble-lost reason=port-gone addr=") + kAddr, before);
        CHECK(lose >= 0 && bo > lose && lost > bo);
        run_radar(r, 2600);
        const int again = l.find("ble-connect-start", static_cast<std::size_t>(lost));
        const int found2 = l.find("ble-found", static_cast<std::size_t>(lost));
        CHECK(again > lost && found2 > again);
        /* the radar goes quiet while the link stays up: the link's own Lost names the silence */
        run_radar(r, 5600, false);
        const int quiet = l.find("ble-lost reason=quiet", static_cast<std::size_t>(found2));
        CHECK(quiet > found2);
        CHECK(quiet >= 0 && l.v[static_cast<std::size_t>(quiet)].find("limit_ms=5000") != std::string::npos);
        if (std::getenv("MMW_TEST_LINES")) std::fprintf(stderr, "--- diag events, link loss ---\n%s", l.all().c_str());
    }
    /* a subscription that fails */
    {
        Lines l; /* declared first: destroyed last (the rig logs while it shuts down) */
        Rig r(Connection::Bluetooth);
        r.fake->add(kAddr, kName, -60, true);
        r.fake->subscribe_ok = false;
        hook(r, l);
        r.start(remembered_ble());
        r.run(300);
        const int s = l.find("ble-subscribe addr=");
        CHECK(s >= 0 && l.v[static_cast<std::size_t>(s)].find("result=error:no 0xfff1 characteristic") != std::string::npos);
    }
    /* logging off: no sink, nothing is built or written; switching it off again stops the lines */
    {
        Rig r(Connection::Bluetooth);
        r.fake->add(kAddr, kName, -60, true);
        r.start(remembered_ble());
        CHECK(!r.fake->diag);
        run_radar(r, 3000);
        CHECK(r.link.state() == LinkState::Found);
        CHECK(!r.fake->diag);
        Lines l;
        hook(r, l);
        CHECK(static_cast<bool>(r.fake->diag));
        r.fake->drop();
        run_radar(r, 90, false);
        CHECK(!l.v.empty());
        r.ble.set_diag(nullptr);
        r.link.set_event_log(nullptr);
        CHECK(!r.fake->diag);
        const std::size_t n = l.v.size();
        run_radar(r, 4000);
        r.link.close();
        r.ble.shutdown();
        CHECK_EQ(l.v.size(), n);
    }
    /* a serial radar logs none of these */
    {
        Lines l; /* declared first: destroyed last */
        FakeSys sys;
        FakePort &p = sys.add("ttyUSB0");
        p.stream[115200] = ld2451_stream();
        p.rate_bps = 120;
        Link link(sys);
        link.set_event_log(l.sink());
        link.start(0, Remembered());
        for (int i = 0; i < 700 && link.state() != LinkState::Found; ++i) {
            sys.now_ms += 30;
            link.poll(sys.now_ms);
        }
        CHECK(link.state() == LinkState::Found);
        CHECK(l.v.empty());
        CHECK_EQ(link_state_line(link), "Found ttyUSB0 (CH340) 115200 baud");
    }
}

/* ------------------------------------------------------------------------------------------ Found without a rescan wait */

void test_found_fast()
{
    /* the radar idle: one empty frame every 1.4 s, the first 1.4 s after the connection; Found follows that frame (a Link
     * that waited for its 2 s rescan would say it up to 2 s later) */
    for (Connection c : {Connection::Bluetooth, Connection::Auto}) {
        Rig r(c);
        r.fake->add(kAddr, kName, -60, true);
        r.start(remembered_ble());
        CHECK(r.until([&] { return r.ble.state() == BleState::Connected; }, 20000));
        const Ms connected = r.now;
        const Bytes f = empty_ld_frame();
        Ms next = connected + 1400, found = -1;
        for (int i = 0; i < 400 && found < 0; ++i) {
            if (r.now + 30 >= next) {
                r.fake->notify(f);
                next += 1400;
            }
            r.tick();
            if (r.link.state() == LinkState::Found) found = r.now;
        }
        CHECK(found > 0);
        if (std::getenv("MMW_TEST_LINES")) std::fprintf(stderr, "found %lld ms after the connection (mode %d)\n", static_cast<long long>(found - connected),
                     static_cast<int>(c));
        CHECK(found - connected >= 1400 - 30); /* not before a frame */
        CHECK(found - connected <= 1400 + 90); /* at the first frame, not at the next 2 s boundary */
    }
}

/* ------------------------------------------------------------------------------------------ the scripted demo */

void test_demo_backend()
{
    Ms clock = 0;
    {
        FakeSys serial;
        BleSys ble(std::unique_ptr<BleBackend>(new DemoBle("ble", [&] { return clock; })));
        MuxSys mux(serial, &ble);
        mux.set_mode(Connection::Bluetooth);
        Link link(mux);
        link.start(clock, Remembered());
        auto run = [&](Ms ms) {
            const Ms end = clock + ms;
            while (clock < end) {
                clock += 30;
                link.poll(clock);
                mux.update(link, true, clock);
            }
        };
        run(2500);
        const std::vector<BleCandidate> c = ble.candidates();
        CHECK_EQ(c.size(), 2u);
        if (c.size() == 2) {
            CHECK_EQ(c[0].name, "HLK-LD2451_49F0");
            CHECK_EQ(c[1].name, "HLK-LD2451_7C1E");
        }
        ble.choose(c.empty() ? kAddr : c[0].address, clock);
        run(6000);
        CHECK(link.state() == LinkState::Found);
        CHECK(link.port().transport == Transport::Ble);
        CHECK(link.tracker().slot(0).active || link.tracker().slot(1).active);
        std::string a, n;
        CHECK(ble.take_chosen(a, n));
        CHECK_EQ(n, "HLK-LD2451_49F0");
    }
    for (const char *s : {"ble-off", "ble-noadapter", "ble-nobluez"}) {
        BleSys ble(std::unique_ptr<BleBackend>(new DemoBle(s, [&] { return clock; })));
        ble.set_active(true, clock);
        ble.set_enabled(true, clock);
        for (int i = 0; i < 20; ++i) ble.poll(clock += 30);
        CHECK(ble.state() == BleState::Unavailable);
        const std::string t = ble.title();
        CHECK_EQ(t, std::string(s) == "ble-off" ? "Bluetooth is off" : std::string(s) == "ble-noadapter" ? "No Bluetooth adapter"
                                                                                                         : "BlueZ not available");
    }
}

/* the Bluetooth line of the "No radar found" TRIED list (Connection Auto) */
void test_tried_line()
{
    const std::string none = "Bluetooth: no HLK-LD module in range (scanning).";
    const std::string seen = "Bluetooth: HLK-LD module seen, connecting (retrying).";
    CHECK_EQ(ble_tried_line(BleState::Scanning, false, false), none);
    CHECK_EQ(ble_tried_line(BleState::Starting, false, false), none);
    CHECK_EQ(ble_tried_line(BleState::Idle, false, false), none);
    CHECK_EQ(ble_tried_line(BleState::Idle, true, false), seen);
    CHECK_EQ(ble_tried_line(BleState::Connecting, true, false), seen);
    CHECK_EQ(ble_tried_line(BleState::Waiting, true, false), seen);
    CHECK_EQ(ble_tried_line(BleState::Unavailable, false, false),
             "Bluetooth is not available (needs the bluez package and a switched-on adapter).");
    CHECK_EQ(ble_tried_line(BleState::Off, false, true), "Bluetooth: no radar chosen yet (Connection > Bluetooth lists them).");
    /* the scripted scenarios the scenes use: nothing in range, and a module that refuses */
    for (const char *sc : {"ble-empty", "ble-refuse"}) {
        Ms clock = 0;
        BleSys ble(std::unique_ptr<BleBackend>(new DemoBle(sc, [&] { return clock; })));
        ble.set_remembered("ED:2F:90:B4:49:F0", "HLK-LD2451_49F0");
        ble.set_active(true, clock);
        ble.set_enabled(true, clock);
        for (int i = 0; i < 200; ++i) ble.poll(clock += 30);
        const bool empty = std::string(sc) == "ble-empty";
        CHECK_EQ(ble.candidates().empty(), empty);
        if (!empty) CHECK(ble.state() != BleState::Connected);
        const std::string line = ble_tried_line(ble.state(), !ble.candidates().empty(), false);
        CHECK_EQ(line, empty ? none : seen);
    }
}


/* ------------------------------------------------------------------------------------------ full resolution (0xfff3) */

/* The owner's CYD radar (an ESP32 with an HLK-LD2452) advertises as an HLK-LD2451 and offers, besides 0xfff1 (the LD2451
 * frame, whole metres), 0xfff3: the raw LD2450-family frames AA FF 03 00 ... 55 CC at full resolution, ~19 a second.
 * Nothing here is a recording of a real CYD (none was available): the frames are made up, the layout is the LD2450
 * family's (tests/test_frame.cpp). */

const char *const kDevPath = "/org/bluez/hci0/dev_ED_2F_90_B4_49_F0";

std::string u16(const char *four) { return std::string("0000") + four + "-0000-1000-8000-00805f9b34fb"; }

BleGattService gsvc(const std::string &n, const std::string &uuid = u16("fff0"))
{
    return {std::string(kDevPath) + "/service" + n, uuid};
}
BleGattChr gchr(const BleGattService &s, const std::string &n, const std::string &uuid, std::vector<std::string> flags)
{
    return {s.path + "/char" + n, uuid, s.path, std::move(flags)};
}
const std::vector<std::string> kNotify = {"read", "notify"};

/* a CYD: 0xfff1 and 0xfff3, 0xfff2 writable (never touched) */
struct Cyd {
    std::vector<BleGattService> s;
    std::vector<BleGattChr> c;
    std::string p1, p3;
    explicit Cyd(bool fff1 = true, bool fff3 = true, std::vector<std::string> flags3 = kNotify)
    {
        const BleGattService d = gsvc("0008");
        s.push_back(d);
        if (fff1) c.push_back(gchr(d, "0009", u16("fff1"), kNotify));
        c.push_back(gchr(d, "000b", u16("fff2"), {"write-without-response"}));
        if (fff3) c.push_back(gchr(d, "000d", u16("fff3"), std::move(flags3)));
        p1 = d.path + "/char0009";
        p3 = d.path + "/char000d";
    }
};

void test_notify_plan()
{
    /* a real HLK-LD2451: 0xfff1 only: unchanged */
    {
        Cyd g(true, false);
        const BleNotifyPlan p = ble_plan_notify(g.s, g.c);
        CHECK(!p.empty());
        CHECK_EQ(p.paths.size(), 1u);
        CHECK_EQ(p.current(), g.p1);
        CHECK_EQ(p.at, 0u);
        BleNotifyPlan q = p;
        CHECK(!q.advance()); /* nothing to fall back to */
    }
    /* both: 0xfff3 first, 0xfff1 the fallback, whatever the order BlueZ lists the objects in */
    {
        Cyd g;
        for (int rev = 0; rev < 2; ++rev) {
            if (rev) {
                std::reverse(g.c.begin(), g.c.end());
                std::reverse(g.s.begin(), g.s.end());
            }
            BleNotifyPlan p = ble_plan_notify(g.s, g.c);
            CHECK_EQ(p.paths.size(), 2u);
            CHECK_EQ(p.current(), g.p3);
            CHECK(p.advance());
            CHECK_EQ(p.current(), g.p1);
            CHECK(!p.advance());
            CHECK_EQ(p.service, g.s[0].path);
        }
    }
    /* 0xfff3 that cannot notify (read only, indicate only, no Flags at all): 0xfff1, not an error */
    for (const std::vector<std::string> &fl : {std::vector<std::string>{"read"}, std::vector<std::string>{"indicate"},
                                               std::vector<std::string>{}}) {
        Cyd g(true, true, fl);
        const BleNotifyPlan p = ble_plan_notify(g.s, g.c);
        CHECK_EQ(p.paths.size(), 1u);
        CHECK_EQ(p.current(), g.p1);
        CHECK(p.error.empty());
    }
    /* no 0xfff1: not an HLK-LD module, even when a notifiable 0xfff3 is there; the text stays "no 0xfff1 ..." */
    {
        Cyd g(false, true);
        const BleNotifyPlan p = ble_plan_notify(g.s, g.c);
        CHECK(p.empty());
        CHECK(p.error.find("no 0xfff1 characteristic") == 0);
        Cyd h(false, false);
        CHECK(ble_plan_notify(h.s, h.c).error.find("no 0xfff1 characteristic") == 0);
    }
    /* no 0xfff0 service at all */
    {
        std::vector<BleGattService> s = {gsvc("0001", u16("180f"))};
        std::vector<BleGattChr> c = {gchr(s[0], "0002", u16("fff1"), kNotify), gchr(s[0], "0003", u16("fff3"), kNotify)};
        const BleNotifyPlan p = ble_plan_notify(s, c);
        CHECK(p.empty());
        CHECK(p.error.find("no 0xfff0 service") == 0);
    }
    /* a 0xfff3 on another service is never used; the data service is the first 0xfff0 service WITH a 0xfff1 */
    {
        const BleGattService other = gsvc("0001", u16("180f")), nodata = gsvc("0004"), data = gsvc("0008"), data2 = gsvc("0010");
        std::vector<BleGattService> s = {data2, data, nodata, other};
        std::vector<BleGattChr> c = {gchr(other, "0002", u16("fff3"), kNotify),   /* wrong service */
                                     gchr(nodata, "0005", u16("fff3"), kNotify),  /* 0xfff0 but no 0xfff1 */
                                     gchr(data, "0009", u16("fff1"), kNotify),
                                     gchr(data2, "0011", u16("fff1"), kNotify), gchr(data2, "0013", u16("fff3"), kNotify)};
        BleNotifyPlan p = ble_plan_notify(s, c);
        CHECK_EQ(p.service, data.path);
        CHECK_EQ(p.paths.size(), 1u); /* the matched service has no 0xfff3: the others' are not borrowed */
        CHECK_EQ(p.current(), data.path + "/char0009");
        c.push_back(gchr(data, "000d", u16("fff3"), kNotify));
        std::reverse(c.begin(), c.end());
        p = ble_plan_notify(s, c);
        CHECK_EQ(p.paths.size(), 2u);
        CHECK_EQ(p.current(), data.path + "/char000d");
    }
    /* duplicates: the first path wins, in any listing order; upper-case UUIDs are the same UUIDs */
    {
        const BleGattService d = gsvc("0008");
        std::vector<BleGattChr> c = {gchr(d, "0040", u16("fff3"), kNotify), gchr(d, "0030", u16("FFF3"), kNotify),
                                     gchr(d, "0020", u16("fff1"), kNotify), gchr(d, "0010", u16("fff1"), kNotify)};
        for (int rev = 0; rev < 2; ++rev) {
            if (rev) std::reverse(c.begin(), c.end());
            const BleNotifyPlan p = ble_plan_notify({d}, c);
            CHECK_EQ(p.paths.size(), 2u);
            CHECK_EQ(p.paths[0], d.path + "/char0030");
            CHECK_EQ(p.paths[1], d.path + "/char0010");
        }
    }
    CHECK_EQ(ble_short_uuid(u16("fff3")), "0xfff3");
    CHECK_EQ(ble_short_uuid("0000FFF1-0000-1000-8000-00805F9B34FB"), "0xfff1");
    CHECK_EQ(ble_short_uuid("6e400001-b5a3-f393-e0a9-e50e24dcca9e"), "6e400001-b5a3-f393-e0a9-e50e24dcca9e");
}

/* ---- the raw frames */

std::uint16_t sign_mag(int v) { return v >= 0 ? static_cast<std::uint16_t>(0x8000 | v) : static_cast<std::uint16_t>(-v); }

struct RawT {
    bool on = false;
    int x = 0, y = 0, v = 0, res = 0;
};

Bytes raw_frame(const RawT (&t)[3])
{
    Bytes b = {0xAA, 0xFF, 0x03, 0x00};
    for (const RawT &q : t) {
        if (!q.on) {
            b.insert(b.end(), 8, 0);
            continue;
        }
        for (int w : {static_cast<int>(sign_mag(q.x)), static_cast<int>(sign_mag(q.y)), static_cast<int>(sign_mag(q.v)), q.res}) {
            b.push_back(static_cast<std::uint8_t>(w & 0xFF));
            b.push_back(static_cast<std::uint8_t>(w >> 8));
        }
    }
    b.push_back(0x55);
    b.push_back(0xCC);
    return b;
}

/* made-up targets: one walks away and sideways, a second comes and goes, resolution 360 / 450 mm */
Bytes walk_frame(int k)
{
    RawT t[3];
    t[0] = {true, -600 + 7 * k, 1500 + 9 * k, (k / 20) % 2 ? 31 : -27, 360};
    if (k % 40 < 25) t[1] = {true, 900 - 5 * k % 1700, 2800 + 3 * (k % 40), -12, 450};
    return raw_frame(t);
}

std::vector<Frame> raw_decode(const Bytes &d, DecoderStats *st = nullptr)
{
    mmw::Decoder dec;
    std::vector<Frame> f;
    dec.feed(d.data(), d.size(), &f);
    if (st) *st = dec.stats();
    return f;
}

/* Golden frames (hand-encoded: sign-magnitude, bit 15 set = positive; x y speed resolution, little endian) */
void test_raw_golden()
{
    const std::string h1 = "aaff0300" "38 81 e2 84 19 00 68 01" "0000000000000000" "0000000000000000" "55cc";
    const std::string h2 = "aaff0300" "93 00 06 89 28 80 68 01" "fc 83 93 8d 00 00 c2 01" "0000000000000000" "55cc";
    const std::string h3 = "aaff0300" "000000000000000000000000000000000000000000000000" "55cc";
    const std::string h4 = "aaff0300" "38 81 9c 84 1e 00 68 01" "93 00 ca 88 28 80 68 01" "fc 83 48 8d 00 00 c2 01" "55cc";
    auto clean = [](std::string h) {
        h.erase(std::remove(h.begin(), h.end(), ' '), h.end());
        return h;
    };
    Bytes all;
    for (const std::string &h : {h1, h2, h3, h4}) {
        const Bytes b = hex_bytes(clean(h));
        CHECK_EQ(b.size(), 30u);
        all.insert(all.end(), b.begin(), b.end());
    }
    DecoderStats st;
    const std::vector<Frame> f = raw_decode(all, &st);
    CHECK_EQ(f.size(), 4u);
    CHECK_EQ(st.frames_bad, 0u);
    CHECK_EQ(st.good_run, 4u); /* all four plausible */
    if (f.size() != 4) return;
    /* frame 1: one target, approaching (negative speed), 360 mm resolution: not whole metres, not whole km/h */
    CHECK_EQ(f[0].present_count(), 1);
    CHECK_EQ(f[0].target[0].x_mm, 312);
    CHECK_EQ(f[0].target[0].y_mm, 1250);
    CHECK_EQ(f[0].target[0].speed_cm_s, -25);
    CHECK_EQ(f[0].target[0].resolution_mm, 360);
    CHECK_EQ(f[0].target[0].distance_mm, 1288);
    CHECK(f[0].target[0].direction == Direction::Approaching);
    CHECK_EQ(f[0].target[0].snr, -1); /* the LD2450 family sends none */
    /* frame 2: two targets, one left of the sensor receding, one to the right standing still */
    CHECK_EQ(f[1].present_count(), 2);
    CHECK_EQ(f[1].target[0].x_mm, -147);
    CHECK_EQ(f[1].target[0].y_mm, 2310);
    CHECK_EQ(f[1].target[0].speed_cm_s, 40);
    CHECK_EQ(f[1].target[0].distance_mm, 2315);
    CHECK(f[1].target[0].direction == Direction::Receding);
    CHECK_EQ(f[1].target[1].x_mm, 1020);
    CHECK_EQ(f[1].target[1].y_mm, 3475);
    CHECK_EQ(f[1].target[1].speed_cm_s, 0);
    CHECK_EQ(f[1].target[1].resolution_mm, 450);
    CHECK(f[1].target[1].direction == Direction::Still);
    CHECK(!f[1].target[2].present);
    /* frame 3: nothing in view (a valid frame, the sensor keeps sending them) */
    CHECK_EQ(f[2].present_count(), 0);
    /* frame 4: three targets */
    CHECK_EQ(f[3].present_count(), 3);
    CHECK_EQ(f[3].target[0].distance_mm, 1221);
    CHECK_EQ(f[3].target[1].distance_mm, 2255);
    CHECK_EQ(f[3].target[2].distance_mm, 3550);
    CHECK_EQ(f[3].target[2].x_mm, 1020);
    CHECK_EQ(f[3].target[2].y_mm, 3400);
    /* the same frames however the bytes are cut (a notification is 20 bytes at the default MTU of 23) */
    for (std::size_t chunk : {1u, 3u, 7u, 20u, 29u, 30u, 31u, 59u, 60u, 120u}) {
        mmw::Decoder dec;
        std::vector<Frame> g;
        for (std::size_t i = 0; i < all.size(); i += chunk) dec.feed(all.data() + i, std::min(chunk, all.size() - i), &g);
        CHECK(same_frames(g, f));
        CHECK_EQ(dec.stats().frames_bad, 0u);
        CHECK_EQ(dec.stats().garbage_bytes, 0u);
    }
    /* the LD2451 decoder finds nothing in them (Sensor type LD2451 on a CYD's 0xfff3): no frame, no false one */
    Ld2451Decoder d1;
    std::vector<Frame> none;
    d1.feed(all.data(), all.size(), &none);
    CHECK_EQ(none.size(), 0u);
    CHECK_EQ(d1.stats().good_run, 0u);
}

/* How a bridge cuts its notifications: 0 one frame each, 1 pieces of 20 bytes (MTU 23), 2 odd pieces of 1..9 bytes,
 * 3 three frames in one notification, 4 as 0 but the first notification starts 11 bytes into a frame (a subscription
 * that came while a frame was on its way). */
struct Cutter {
    int mode = 0;
    Bytes pending;
    int pend_frames = 0;
    std::size_t piece = 1;
    bool first = true;
    Bytes sent;                                  /* every byte given to the radio, in order */
    std::vector<std::size_t> sizes;              /* the notification sizes */
    void send(FakeBle &f, const Bytes &frame)
    {
        Bytes b = frame;
        if (mode == 4 && first) b.erase(b.begin(), b.begin() + 11);
        first = false;
        sent.insert(sent.end(), b.begin(), b.end());
        auto out = [&](const Bytes &x) {
            sizes.push_back(x.size());
            f.notify_on("0xfff3", x);
        };
        if (mode == 3) {
            pending.insert(pending.end(), b.begin(), b.end());
            if (++pend_frames == 3) {
                out(pending);
                pending.clear();
                pend_frames = 0;
            }
            return;
        }
        const std::size_t step = mode == 1 ? 20 : 0;
        for (std::size_t i = 0; i < b.size();) {
            std::size_t k = b.size() - i;
            if (step) k = std::min(step, k);
            if (mode == 2) {
                k = std::min(piece, k);
                piece = piece % 9 + 1;
            }
            out(Bytes(b.begin() + static_cast<long>(i), b.begin() + static_cast<long>(i + k)));
            i += k;
        }
    }
    void flush(FakeBle &f)
    {
        if (pending.empty()) return;
        sizes.push_back(pending.size());
        f.notify_on("0xfff3", pending);
        pending.clear();
    }
};

/* the raw stream through BleSys alone: the bytes come back as sent, in any cutting */
void test_raw_bytes_through_ble()
{
    for (int mode = 0; mode < 5; ++mode) {
        FakeBle *fake = new FakeBle;
        fake->add(kAddr, kName, -60, true);
        const Cyd g;
        fake->gatt = true;
        fake->gatt_svcs = g.s;
        fake->gatt_chrs = g.c;
        BleSys ble{std::unique_ptr<BleBackend>(fake)};
        ble.set_remembered(kAddr, kName);
        ble.set_active(true, 0);
        ble.set_enabled(true, 0);
        Ms t = 0;
        for (; t < 600 && ble.state() != BleState::Connected; t += 30) ble.poll(t);
        CHECK(ble.state() == BleState::Connected);
        CHECK_EQ(fake->chosen, "0xfff3");
        OpenErr err = OpenErr::None;
        const int h = ble.open(std::string("ble:") + kAddr, err);
        CHECK(h >= kBleHandleBase);
        CHECK(ble.describe(h).find("chr=0xfff3") != std::string::npos);
        Cutter c;
        c.mode = mode;
        Bytes got;
        std::uint8_t buf[64];
        const int n = 120;
        for (int k = 0; k < n; ++k) {
            c.send(*fake, walk_frame(k));
            ble.poll(t += 52);
            long r;
            while ((r = ble.read(h, buf, sizeof buf)) > 0) got.insert(got.end(), buf, buf + r);
        }
        c.flush(*fake);
        ble.poll(t += 52);
        long r;
        while ((r = ble.read(h, buf, sizeof buf)) > 0) got.insert(got.end(), buf, buf + r);
        CHECK(got == c.sent);
        CHECK_EQ(ble.dropped_bytes(), 0u);
        DecoderStats st;
        const std::vector<Frame> fr = raw_decode(got, &st);
        CHECK_EQ(fr.size(), mode == 4 ? static_cast<std::size_t>(n - 1) : static_cast<std::size_t>(n));
        CHECK_EQ(st.frames_bad, 0u);
        CHECK_EQ(st.frames_cut, 0u);
        if (mode == 4) CHECK_EQ(st.garbage_bytes, 19u); /* the 19 bytes left of the cut frame, skipped */
        else CHECK_EQ(st.garbage_bytes, 0u);
        /* what the notifications looked like */
        std::size_t biggest = 0, smallest = 1000;
        for (std::size_t z : c.sizes) {
            biggest = std::max(biggest, z);
            smallest = std::min(smallest, z);
        }
        if (mode == 0) CHECK(biggest == 30u && smallest == 30u);
        if (mode == 1) CHECK(biggest == 20u && smallest == 10u);
        if (mode == 2) CHECK(biggest <= 9u && smallest == 1u);
        if (mode == 3) CHECK(biggest == 90u);
        ble.close(h);
    }
}

/* The whole chain on a simulated CYD: both characteristics offered, the raw stream notified on 0xfff3 at ~19 a second and
 * the LD2451 frame on 0xfff1 (never subscribed). Auto finds the LD2450 family, at full resolution. */
void test_cyd_link()
{
    for (int mode = 0; mode < 5; ++mode) {
        Rig r(Connection::Bluetooth);
        r.fake->add(kAddr, kName, -60, true);
        const Cyd g;
        r.fake->gatt = true;
        r.fake->gatt_svcs = g.s;
        r.fake->gatt_chrs = g.c;
        r.start(remembered_ble());
        Cutter c;
        c.mode = mode;
        Ms next = r.now;
        int k = 0, sent = 0;
        const Ms end = r.now + 20000;
        while (r.now < end) {
            if (r.now >= next && r.fake->subscribed) {
                c.send(*r.fake, walk_frame(k++));
                r.fake->notify_on("0xfff1", ld_frame(5, 3, 1, 4)); /* what a CYD sends on 0xfff1: not subscribed, not seen */
                ++sent;
                next += 52;
            }
            r.tick();
        }
        c.flush(*r.fake);
        r.run(120);
        CHECK(r.link.state() == LinkState::Found);
        CHECK(r.link.driver() == find_driver("ld2450"));
        CHECK(r.link.port().transport == Transport::Ble);
        CHECK_EQ(r.link.baud(), 0);
        CHECK_EQ(r.fake->chosen, "0xfff3");
        CHECK_EQ(r.fake->describe(), "notify=AcquireNotify chr=0xfff3 mtu=512");
        CHECK_EQ(r.fake->tried.size(), 1u);
        CHECK_EQ(r.fake->connects, 1); /* never lost: ~19 frames a second, the LD2450 family's 2 s quiet time */
        CHECK_EQ(r.fake->disconnects, 0);
        CHECK_EQ(r.tap.configures, 0);
        CHECK_EQ(r.tap.flushes, 0);
        CHECK_EQ(r.ble.dropped_bytes(), 0u);
        CHECK(r.link.reports().size() == 1u && r.link.reports()[0].verdict == Verdict::Radar);
        if (!r.link.reports().empty()) CHECK_EQ(r.link.reports()[0].text, "mmWave radar (LD2450 family)");
        /* every byte arrived and decoded; the detector took the first frame (mode 3: the first three) */
        CHECK(r.tap.all_ble() == c.sent);
        DecoderStats st;
        const std::vector<Frame> all = raw_decode(r.tap.all_ble(), &st);
        CHECK_EQ(st.frames_bad, 0u);
        CHECK_EQ(all.size(), mode == 4 ? static_cast<std::size_t>(sent - 1) : static_cast<std::size_t>(sent));
        const LinkStats s = r.link.stats();
        CHECK(s.frames + 3 >= all.size() && s.frames <= all.size());
        CHECK_EQ(s.bad_frames, 0u);
        CHECK(r.link.tracker().frames() + 4 >= all.size());
        /* 19 frames a second (the sensor's rate) */
        CHECK(sent >= 375 && sent <= 390);
        CHECK(s.fps > 16.0 && s.fps < 22.0);
        /* the values are the sensor's, not the LD2451's whole metres: a resolution of 360 / 450 mm, odd millimetres */
        const Frame &lf = r.link.last_frame();
        CHECK(lf.target[0].present);
        CHECK_EQ(lf.target[0].resolution_mm, 360);
        CHECK(lf.target[0].x_mm % 1000 != 0 || lf.target[0].y_mm % 1000 != 0);
        CHECK(lf.target[0].speed_cm_s == 31 || lf.target[0].speed_cm_s == -27);
        r.link.close();
        CHECK_EQ(r.fake->count(std::string("disconnect ") + kAddr), 1);
    }
}

/* the same CYD, every way the subscription can go */
void test_cyd_selection_and_fallback()
{
    struct Case {
        const char *what;
        bool fff1, fff3;
        std::vector<std::string> flags3;
        int failing; /* bit 0: 0xfff3 refuses, bit 1: 0xfff1 refuses */
        const char *chosen;
        bool streams;
        std::size_t tries;
    };
    const std::vector<Case> cases = {
        {"a real LD2451 (0xfff1 only)", true, false, kNotify, 0, "0xfff1", true, 1},
        {"a CYD", true, true, kNotify, 0, "0xfff3", true, 1},
        {"0xfff3 cannot notify", true, true, {"read"}, 0, "0xfff1", true, 1},
        {"0xfff3 refuses", true, true, kNotify, 1, "0xfff1", true, 2},
        {"0xfff3 refuses and 0xfff1 too", true, true, kNotify, 3, "", false, 2},
        {"0xfff1 refuses, nothing else", true, false, kNotify, 2, "", false, 1},
        {"0xfff3 alone", false, true, kNotify, 0, "", false, 0},
    };
    for (const Case &cs : cases) {
        Rig r(Connection::Bluetooth);
        r.fake->add(kAddr, kName, -60, true);
        const Cyd g(cs.fff1, cs.fff3, cs.flags3);
        r.fake->gatt = true;
        r.fake->gatt_svcs = g.s;
        r.fake->gatt_chrs = g.c;
        if (cs.failing & 1) r.fake->failing.push_back(g.p3);
        if (cs.failing & 2) r.fake->failing.push_back(g.p1);
        r.start(remembered_ble());
        Ms next = r.now;
        int k = 0;
        const Ms end = r.now + 6000;
        while (r.now < end) {
            if (r.now >= next && r.fake->subscribed) {
                /* a bridge sends both; a real LD2451 only the LD2451 frame */
                if (cs.fff3) r.fake->notify_on("0xfff3", walk_frame(k));
                r.fake->notify_on("0xfff1", ld_frame(5 + k % 7, 3 + (k / 10) % 4, 1, 4));
                ++k;
                next += cs.fff3 ? 52 : 150;
            }
            r.tick();
        }
        if (cs.streams) {
            CHECK(r.link.state() == LinkState::Found);
            CHECK_EQ(r.fake->chosen, cs.chosen);
            const bool raw = std::string(cs.chosen) == "0xfff3";
            CHECK(r.link.driver() == find_driver(raw ? "ld2450" : "ld2451"));
            CHECK_EQ(r.fake->connects, 1);
            CHECK_EQ(r.fake->tried.size(), cs.tries);
            if (!r.link.reports().empty()) CHECK_EQ(r.link.reports()[0].text, raw ? "mmWave radar (LD2450 family)" : "mmWave radar (LD2451)");
            if (!raw) CHECK_EQ(r.link.last_frame().target[0].resolution_mm, 1000); /* whole metres */
            else CHECK_EQ(r.link.last_frame().target[0].resolution_mm, 360);
        } else {
            /* the subscription failed for good: the link is not kept, the reason is the real one, a retry waits */
            CHECK(r.link.state() != LinkState::Found);
            CHECK(r.ble.state() != BleState::Connected);
            CHECK(r.ble.last_error().size() > 0u);
            CHECK(r.fake->count(std::string("disconnect ") + kAddr) >= 1);
            CHECK(r.mux.list_ports().empty());
            if (!cs.fff1) CHECK(r.ble.last_error().find("no 0xfff1 characteristic") == 0);
            else CHECK(r.ble.last_error().find("StartNotify") == 0);
        }
        if (!cs.fff1 || !cs.streams) { /* never a subscription that was not allowed */
            CHECK(r.fake->chosen.empty());
        }
        r.link.close();
    }
}

/* Sensor type: Auto and LD2452 / LD2450 read a CYD's 0xfff3; LD2451 is a fixed choice of the other decoder: the CYD's
 * 0xfff3 is then not a radar (the verdict is "not a supported radar", the link is dropped and tried again later), and
 * a plain LD2451 module works only with Auto or LD2451. The app does not switch characteristic by the Sensor type. */
void test_cyd_sensor_type()
{
    struct Case {
        const char *sensor;
        bool cyd;
        bool found;
        const char *driver;
    };
    const Case cases[] = {{"auto", true, true, "ld2450"},   {"ld2450", true, true, "ld2450"},
                          {"ld2451", true, false, nullptr}, {"auto", false, true, "ld2451"},
                          {"ld2451", false, true, "ld2451"}, {"ld2450", false, false, nullptr}};
    for (const Case &cs : cases) {
        Rig r(Connection::Bluetooth);
        r.link.set_sensor_type(cs.sensor, 0);
        r.fake->add(kAddr, kName, -60, true);
        const Cyd g(true, cs.cyd);
        r.fake->gatt = true;
        r.fake->gatt_svcs = g.s;
        r.fake->gatt_chrs = g.c;
        r.start(remembered_ble());
        Ms next = r.now;
        int k = 0;
        const Ms end = r.now + 9000;
        while (r.now < end) {
            if (r.now >= next && r.fake->subscribed) {
                if (cs.cyd) r.fake->notify_on("0xfff3", walk_frame(k));
                r.fake->notify_on("0xfff1", ld_frame(5 + k % 7, 3, 1, 4));
                ++k;
                next += cs.cyd ? 52 : 150;
            }
            r.tick();
            if (cs.found && r.link.state() == LinkState::Found) break;
        }
        CHECK_EQ(r.link.state() == LinkState::Found, cs.found);
        if (cs.found) {
            CHECK(r.link.driver() == find_driver(cs.driver));
        } else {
            bool reported = false;
            for (const PortReport &p : r.link.reports())
                if (p.meta.transport == Transport::Ble) {
                    reported = true;
                    CHECK(p.verdict == Verdict::NotRadar);
                    CHECK(p.text.find("not a supported radar") == 0);
                }
            CHECK(reported);
            CHECK(r.fake->count(std::string("disconnect ") + kAddr) >= 1);
        }
        r.link.close();
    }
}

} // namespace

void test_ble()
{
    test_names_and_settings();
    test_backoff();
    test_discovery();
    test_remembered_flow();
    test_connect_timeout_and_backoff();
    test_subscribe_failure();
    test_loss_and_reconnect();
    test_clean_disconnect();
    test_unavailable();
    test_auto();
    test_fixture_byte_path();
    test_malformed_frame();
    test_fixture_link();
    test_detector_verdict();
    test_diag();
    test_diag_events();
    test_found_fast();
    test_demo_backend();
    test_tried_line();
    test_notify_plan();
    test_raw_golden();
    test_raw_bytes_through_ble();
    test_cyd_link();
    test_cyd_selection_and_fallback();
    test_cyd_sensor_type();
}
