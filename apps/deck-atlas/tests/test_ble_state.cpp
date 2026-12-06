/*
 * Deck Atlas tests: the Bluetooth GPS in the settings, the chip, the status page's words, the Settings row, the notices and
 * position.state (source=ble, no address).
 */
#include "check.hpp"

#include "ble_choose.hpp"
#include "ble_source.hpp"
#include "format.hpp"
#include "gps_chip.hpp"
#include "gps_page.hpp"
#include "position_state.hpp"
#include "settings.hpp"

using namespace atlas;

namespace {

GpsStatus ble_status(BleLink link, GpsStatus::Kind kind, bool stale = false, bool alive = false)
{
    GpsStatus s;
    s.source = SourceKind::Ble;
    s.kind = kind;
    s.stale = stale;
    s.receiver_alive = alive;
    s.ble.link = link;
    s.ble.name = "T114-GPS";
    if (kind == GpsStatus::Kind::Fix3D || kind == GpsStatus::Kind::Fix2D) {
        s.fix.kind = kind == GpsStatus::Kind::Fix3D ? 3 : 2;
        s.fix.lat = 46.8;
        s.fix.lon = 8.2;
        s.fix.has_alt = kind == GpsStatus::Kind::Fix3D;
        s.fix.alt_m = 412;
        s.fix.hdop = 2.8;
        s.fix.sats_used = 6;
        s.fix.sats_view = 14;
        s.fix.speed_mps = 1.11;
        s.fix.course_deg = 108;
        s.fix.fix_ms = 1000;
        s.fix.utc = "2026-12-05T21:56:22Z";
        s.age_ms = stale ? 12000 : 0;
    }
    return s;
}

} // namespace

void test_ble_state()
{
    /* settings: the new keys, their defaults, a round trip, junk */
    Settings d = parse_settings("");
    CHECK(d.gps_source == GpsSourceMode::Auto);
    CHECK(d.gps_ble.empty() && d.gps_ble_name.empty() && !d.ble_hint);
    CHECK_EQ(serialize_settings(d).find("gps_"), std::string::npos);   /* nothing new is written by default */
    CHECK_EQ(serialize_settings(d).find("ble_hint"), std::string::npos);
    Settings s;
    s.gps = true;
    s.gps_source = GpsSourceMode::Ble;
    s.gps_ble = "AA:BB:CC:00:11:22";
    s.gps_ble_name = "\xE5\x8D\xAB\xE6\x98\x9F T114";   /* CJK in a name */
    s.ble_hint = true;
    const std::string text = serialize_settings(s);
    CHECK(text.find("gps=auto\n") != std::string::npos);
    CHECK(text.find("gps_source=ble\n") != std::string::npos);
    CHECK(text.find("gps_ble=AA:BB:CC:00:11:22\n") != std::string::npos);
    CHECK(text.find("ble_hint=1\n") != std::string::npos);
    const Settings r = parse_settings(text);
    CHECK(r.gps && r.gps_source == GpsSourceMode::Ble);
    CHECK_EQ(r.gps_ble, std::string("AA:BB:CC:00:11:22"));
    CHECK_EQ(r.gps_ble_name, s.gps_ble_name);
    CHECK(r.ble_hint);
    CHECK(parse_settings("gps_source=usb").gps_source == GpsSourceMode::Usb);
    CHECK(parse_settings("gps_source=maybe").gps_source == GpsSourceMode::Auto);
    CHECK(parse_settings("gps_ble=not-an-address").gps_ble.empty());
    CHECK(parse_settings("gps_ble=AA:BB:CC:00:11").gps_ble.empty());
    CHECK(parse_settings("gps_ble=AA:BB:CC:00:11:ZZ").gps_ble.empty());
    CHECK(parse_settings("gps_ble_name=").gps_ble_name.empty());
    CHECK(parse_settings(std::string("gps_ble_name=a") + char(1) + "b").gps_ble_name.empty());
    CHECK(parse_settings(std::string("gps_ble_name=") + std::string(49, 'x')).gps_ble_name.empty());
    CHECK(parse_settings("gps_ble_name=\xE5\x8D").gps_ble_name.empty());   /* a cut UTF-8 sequence */
    CHECK(!parse_settings("ble_hint=0").ble_hint);
    Settings noaddr;   /* a name with no address is not written */
    noaddr.gps_ble_name = "T114-GPS";
    CHECK_EQ(serialize_settings(noaddr).find("gps_ble"), std::string::npos);
    CHECK(next_gps_source(GpsSourceMode::Auto) == GpsSourceMode::Usb);
    CHECK(next_gps_source(GpsSourceMode::Ble) == GpsSourceMode::Auto);
    CHECK_EQ(std::string(gps_source_label(GpsSourceMode::Usb)), std::string("USB"));
    CHECK_EQ(std::string(gps_source_label(GpsSourceMode::Ble)), std::string("Bluetooth"));
    CHECK_EQ(ble_device_label(""), std::string("None"));
    /* the line under the GPS source list describes the highlighted row, one text per row */
    {
        CHECK(gps_source_at(0) == GpsSourceMode::Auto);
        CHECK(gps_source_at(1) == GpsSourceMode::Usb);
        CHECK(gps_source_at(2) == GpsSourceMode::Ble);
        CHECK(gps_source_at(-1) == GpsSourceMode::Auto);
        CHECK(gps_source_at(7) == GpsSourceMode::Auto);
        const SourceDescription a = gps_source_description(GpsSourceMode::Auto), u = gps_source_description(GpsSourceMode::Usb),
                                b = gps_source_description(GpsSourceMode::Ble);
        CHECK_EQ(std::string(a.head), std::string("Auto"));
        CHECK_EQ(std::string(a.text), std::string("Uses a USB GPS when one is plugged in, otherwise the Bluetooth GPS you chose."));
        CHECK_EQ(std::string(u.head), std::string("USB"));
        CHECK_EQ(std::string(u.text), std::string("Uses only a USB GPS. Bluetooth is never touched."));
        CHECK_EQ(std::string(b.head), std::string("Bluetooth"));
        CHECK_EQ(std::string(b.text), std::string("Uses only the Bluetooth GPS you chose in Device. No serial port is opened."));
        CHECK(std::string(a.text) != u.text && std::string(u.text) != b.text && std::string(a.text) != b.text);
        for (int row = 0; row < 3; ++row) CHECK_EQ(std::string(gps_source_description(gps_source_at(row)).head), std::string(gps_source_label(gps_source_at(row))));
    }
    CHECK_EQ(ble_device_label("T114-GPS"), std::string("T114-GPS"));

    /* the chip: bars and sign per state */
    ChipState c = chip_state(ble_status(BleLink::Live, GpsStatus::Kind::Fix3D));
    CHECK(c.level == ChipLevel::Good && c.bars == 3 && c.bt == BtMark::Up && !c.stale);
    c = chip_state(ble_status(BleLink::Live, GpsStatus::Kind::Searching, false, true));
    CHECK(c.level == ChipLevel::Searching && c.bars == 1 && c.bt == BtMark::Up);
    GpsStatus weak = ble_status(BleLink::Live, GpsStatus::Kind::Fix2D);
    c = chip_state(weak);
    CHECK(c.level == ChipLevel::Weak && c.bars == 2 && c.bt == BtMark::Up);
    c = chip_state(ble_status(BleLink::Lost, GpsStatus::Kind::Fix3D, true));
    CHECK(c.level == ChipLevel::Good && c.stale && c.bt == BtMark::Down);
    c = chip_state(ble_status(BleLink::Live, GpsStatus::Kind::Fix3D, true));
    CHECK(c.stale && c.bt == BtMark::Up);
    c = chip_state(ble_status(BleLink::Connecting, GpsStatus::Kind::Searching));
    CHECK(c.level == ChipLevel::Connecting && c.bars == 0 && !c.crossed && c.bt == BtMark::Down);
    c = chip_state(ble_status(BleLink::Lost, GpsStatus::Kind::Searching));
    CHECK(c.level == ChipLevel::Connecting);
    for (BleLink l : {BleLink::None, BleLink::NotPaired, BleLink::BtOff, BleLink::NoBt, BleLink::NoAnswer, BleLink::NoService}) {
        c = chip_state(ble_status(l, GpsStatus::Kind::NoDevice));
        CHECK(c.level == ChipLevel::NoReceiver && c.crossed && c.bars == 0 && c.bt == BtMark::Down);
    }
    GpsStatus off;
    off.source = SourceKind::Ble;
    CHECK(chip_state(off).level == ChipLevel::Hidden);
    CHECK(chip_state(off).bt == BtMark::None);
    GpsStatus usb;
    usb.source = SourceKind::Usb;
    usb.kind = GpsStatus::Kind::Fix3D;
    usb.fix.kind = 3;
    usb.fix.hdop = 1.0;
    usb.fix.sats_used = 9;
    CHECK(chip_state(usb).bt == BtMark::None);   /* no sign for USB */
    CHECK(chip_state(usb).level == ChipLevel::Good);
    CHECK_EQ(chip_description(ChipState{ChipLevel::Connecting, 0, false, false, BtMark::Down}), std::string("Connecting"));

    /* the Settings row */
    CHECK_EQ(gps_row_value(ble_status(BleLink::None, GpsStatus::Kind::NoDevice)), std::string("None chosen"));
    CHECK_EQ(gps_row_value(ble_status(BleLink::Connecting, GpsStatus::Kind::Searching)), std::string("Connecting"));
    CHECK_EQ(gps_row_value(ble_status(BleLink::Live, GpsStatus::Kind::Searching, false, true)), std::string("Searching"));
    CHECK_EQ(gps_row_value(ble_status(BleLink::Live, GpsStatus::Kind::Fix2D)), std::string("2D fix"));
    CHECK_EQ(gps_row_value(ble_status(BleLink::Live, GpsStatus::Kind::Fix3D)), std::string("3D fix"));
    CHECK_EQ(gps_row_value(ble_status(BleLink::Live, GpsStatus::Kind::Fix3D, true)), std::string("Signal lost"));
    CHECK_EQ(gps_row_value(ble_status(BleLink::Lost, GpsStatus::Kind::Fix3D, true)), std::string("Reconnecting"));
    CHECK_EQ(gps_row_value(ble_status(BleLink::NotPaired, GpsStatus::Kind::NoDevice)), std::string("Not paired"));
    CHECK_EQ(gps_row_value(ble_status(BleLink::BtOff, GpsStatus::Kind::NoDevice)), std::string("Bluetooth off"));
    CHECK_EQ(gps_row_value(ble_status(BleLink::NoBt, GpsStatus::Kind::NoDevice)), std::string("No Bluetooth"));
    CHECK_EQ(gps_row_value(ble_status(BleLink::NoAnswer, GpsStatus::Kind::NoDevice)), std::string("No answer"));
    GpsStatus offs = ble_status(BleLink::None, GpsStatus::Kind::Off);
    CHECK_EQ(gps_row_value(offs), std::string("Off"));
    CHECK_EQ(gps_row_value(GpsStatus()), std::string("Off"));

    /* the status page: the canvas' words */
    GpsPageText t = gps_page_text(ble_status(BleLink::Live, GpsStatus::Kind::Fix3D), false, 2000);
    CHECK(t.variant == PageVariant::Ble);
    CHECK_EQ(t.headline, std::string("3D fix"));
    CHECK_EQ(t.detail, std::string("Good 3D fix"));
    CHECK_EQ(t.source, std::string("Bluetooth GPS"));
    CHECK_EQ(t.device, std::string("T114-GPS"));
    CHECK_EQ(t.link, std::string("Connected"));
    CHECK(t.battery.empty());   /* no battery: no row */
    CHECK_EQ(t.altitude, std::string("412.0 m"));
    CHECK_EQ(t.hdop, std::string("-"));   /* the DOP comes from the status' dop (the source fills it) */
    CHECK_EQ(t.used, std::string("6"));
    CHECK_EQ(t.in_view, std::string("14"));
    CHECK_EQ(t.lat, std::string("46.800000 N"));
    CHECK_EQ(t.course, std::string("108\xC2\xB0 E"));
    GpsStatus withbat = ble_status(BleLink::Live, GpsStatus::Kind::Fix3D);
    withbat.ble.battery = 95;
    withbat.ble.updates_per_s = 1.0;
    withbat.dop.hdop = 2.8;
    t = gps_page_text(withbat, false, 2000);
    CHECK_EQ(t.battery, std::string("95 %"));
    CHECK(!t.battery_low);
    CHECK_EQ(t.updates, std::string("1.0 per s"));
    CHECK_EQ(t.hdop, std::string("2.8"));
    withbat.ble.battery = 18;
    t = gps_page_text(withbat, false, 2000);
    CHECK_EQ(t.battery, std::string("18 % (low)"));
    CHECK(t.battery_low);
    withbat.fix.speed_mps = 0.5;   /* under 3 km/h the GPS sends no course */
    t = gps_page_text(withbat, false, 2000);
    CHECK_EQ(t.course, std::string("-"));
    t = gps_page_text(ble_status(BleLink::Live, GpsStatus::Kind::Searching, false, true), false, 2000);
    CHECK_EQ(t.headline, std::string("Searching for satellites"));
    CHECK_EQ(t.detail, std::string("Receiver connected, no fix yet"));
    CHECK(t.variant == PageVariant::Ble);
    t = gps_page_text(ble_status(BleLink::Lost, GpsStatus::Kind::Fix3D, true), false, 13000);
    CHECK_EQ(t.headline, std::string("3D fix"));
    CHECK_EQ(t.detail, std::string("Good 3D fix, signal lost, last fix 12 s ago"));
    CHECK_EQ(t.link, std::string("Reconnecting"));
    t = gps_page_text(ble_status(BleLink::Connecting, GpsStatus::Kind::Searching), false, 2000);
    CHECK_EQ(t.headline, std::string("Connecting to T114-GPS"));
    CHECK_EQ(t.detail, std::string("This takes a few seconds."));
    CHECK_EQ(t.link, std::string("Connecting"));
    CHECK_EQ(t.last_data, std::string("no data yet"));
    struct P {
        BleLink l;
        const char *head, *detail;
    } probs[] = {
        {BleLink::None, "No Bluetooth GPS chosen", "Choose one in Settings > GPS receiver > Device. Pair it first in the launcher: Settings > Bluetooth."},
        {BleLink::NotPaired, "T114-GPS is not paired any more", "Pair it again in the launcher: Settings > Bluetooth. Remove the old entry there first."},
        {BleLink::NoAnswer, "T114-GPS does not answer", "Is it switched on and close? A Bluetooth GPS talks to one device at a time: disconnect it from your phone."},
        {BleLink::BtOff, "Bluetooth is off", "Switch it on in the launcher: Settings > Bluetooth."},
        {BleLink::NoBt, "No Bluetooth on this board", "Use a USB GPS receiver instead."},
    };
    for (const P &p : probs) {
        t = gps_page_text(ble_status(p.l, GpsStatus::Kind::NoDevice), false, 2000);
        CHECK(t.variant == PageVariant::BleProblem);
        CHECK_EQ(t.headline, std::string(p.head));
        CHECK_EQ(t.detail, std::string(p.detail));
    }
    /* the USB page is what it was; with a Bluetooth GPS chosen it names its source and the one it found */
    GpsStatus u = usb;
    u.link.port = "/dev/ttyACM0";
    t = gps_page_text(u, false, 2000);
    CHECK(t.variant == PageVariant::Usb);
    CHECK(t.source.empty() && t.also_found.empty());
    u.ble_chosen = true;
    u.via_auto = true;
    u.also_found = "T114-GPS";
    t = gps_page_text(u, false, 2000);
    CHECK_EQ(t.source, std::string("USB GPS (Auto)"));
    CHECK_EQ(t.also_found, std::string("T114-GPS, not used"));
    u.via_auto = false;
    CHECK_EQ(gps_page_text(u, false, 2000).source, std::string("USB GPS"));
    CHECK(gps_page_text(GpsStatus(), false, 0).variant == PageVariant::Off);
    /* an equal page needs no redraw, a changed link does */
    GpsPageText a = gps_page_text(withbat, false, 2000), b = gps_page_text(withbat, false, 2000);
    CHECK(a == b);
    withbat.ble.link = BleLink::Lost;
    CHECK(a != gps_page_text(withbat, false, 2000));

    /* the Device page: rows, marks and the None row in every state where a device is chosen */
    {
        ble::BleSnapshot snap;
        snap.started = snap.ready = snap.powered = true;
        ble::BleDevice a, b, c;
        a.address = "AA:BB:CC:00:11:22"; a.name = "T114-GPS"; a.paired = a.lns = a.connected = true;
        b.address = "AA:BB:CC:00:33:44"; b.name = "GPS-Puck 7"; b.paired = b.lns = true;
        c.address = "AA:BB:CC:00:55:66"; c.name = "Headset"; c.paired = true;   /* no position service: not listed */
        snap.devices = {a, b, c};
        Settings cs;
        cs.gps_ble = a.address;
        cs.gps_ble_name = "T114-GPS";
        ChooseModel m = choose_model(snap, cs, false);
        CHECK_EQ(m.rows.size(), std::size_t(3));
        CHECK_EQ(m.rows[0].label, std::string("GPS-Puck 7"));
        CHECK_EQ(m.rows[0].value, std::string("Not connected"));
        CHECK_EQ(m.rows[1].label, std::string("T114-GPS"));
        CHECK_EQ(m.rows[1].value, std::string("In use"));
        CHECK_EQ(m.rows[2].label, std::string("None"));
        CHECK_EQ(m.ids[2], std::string(""));
        CHECK_EQ(m.text, std::string("To pair a new device, use Settings > Bluetooth in the launcher."));
        CHECK(!m.warn);
        CHECK_EQ(std::string(kChooseSection), std::string("Paired devices"));
        m = choose_model(snap, cs, true);   /* the key no longer fits */
        CHECK_EQ(m.rows[1].value, std::string("Not paired"));
        CHECK(m.warn);
        CHECK_EQ(m.head, std::string("T114-GPS is not paired any more"));
        Settings none;
        m = choose_model(snap, none, false);
        CHECK_EQ(m.rows.back().label, std::string("None"));
        CHECK_EQ(m.rows.back().value, std::string("In use"));
        /* Bluetooth off, a device chosen: the device and None are still there; nothing chosen: no row at all */
        ble::BleSnapshot off = snap;
        off.powered = false;
        m = choose_model(off, cs, false);
        CHECK_EQ(m.rows.size(), std::size_t(2));
        CHECK_EQ(m.rows[0].label, std::string("T114-GPS"));
        CHECK_EQ(m.rows[1].label, std::string("None"));
        CHECK_EQ(m.head, std::string("Bluetooth is off"));
        CHECK(m.warn);
        CHECK(choose_model(off, none, false).rows.empty());
        /* no Bluetooth on the board */
        ble::BleSnapshot nobt;
        nobt.started = false;
        nobt.error = "no system D-Bus";
        m = choose_model(nobt, cs, false);
        CHECK_EQ(m.rows.size(), std::size_t(2));
        CHECK_EQ(m.rows[1].label, std::string("None"));
        CHECK_EQ(m.head, std::string("No Bluetooth on this board"));
        CHECK_EQ(m.text, std::string("Use a USB GPS receiver instead. Set Source to Auto or USB."));
        CHECK(choose_model(nobt, none, false).rows.empty());
        /* the device is gone from BlueZ's list: its row says Not paired, None clears it */
        ble::BleSnapshot gone = snap;
        gone.devices = {b};
        m = choose_model(gone, cs, false);
        CHECK_EQ(m.rows.size(), std::size_t(3));
        CHECK_EQ(m.rows[0].label, std::string("T114-GPS"));
        CHECK_EQ(m.rows[0].value, std::string("Not paired"));
        CHECK_EQ(m.rows[2].label, std::string("None"));
        /* nothing paired, nothing chosen: only the words */
        ble::BleSnapshot empty;
        empty.started = empty.ready = empty.powered = true;
        m = choose_model(empty, none, false);
        CHECK(m.rows.empty());
        CHECK_EQ(m.head, std::string("No Bluetooth GPS found"));
        /* the bus is still being opened: nothing yet */
        ble::BleSnapshot opening;
        CHECK(choose_model(opening, cs, false).text.empty());
    }
    /* a device that offers no position */
    {
        GpsStatus ns = ble_status(BleLink::NoService, GpsStatus::Kind::NoDevice);
        const GpsPageText nt = gps_page_text(ns, false, 1000);
        CHECK_EQ(nt.headline, std::string("T114-GPS does not send a position"));
        CHECK_EQ(nt.detail, std::string("It does not offer a position. Choose another device in Settings > GPS receiver > Device."));
    }

    CHECK_EQ(speed_short_text(3.4, false), std::string("12 km/h"));
    CHECK_EQ(speed_short_text(3.4, true), std::string("7.6 mph"));
    CHECK_EQ(speed_short_text(-1, false), std::string("-"));
    CHECK_EQ(speed_text(3.4, false), std::string("12 km/h (3.4 m/s)"));

    /* the notices: the canvas' words */
    CHECK_EQ(make_notice(NoticeKind::Connected, "T114-GPS").text, std::string("Bluetooth GPS connected: T114-GPS"));
    CHECK_EQ(make_notice(NoticeKind::Connecting, "T114-GPS").text, std::string("Connecting to T114-GPS."));
    CHECK_EQ(make_notice(NoticeKind::Lost, "T114-GPS").text, std::string("Bluetooth GPS lost. Trying again."));
    CHECK_EQ(make_notice(NoticeKind::Back, "T114-GPS").text, std::string("Bluetooth GPS is back."));
    CHECK_EQ(make_notice(NoticeKind::UsingUsb, "").text, std::string("Using USB GPS."));
    CHECK_EQ(make_notice(NoticeKind::UsingBluetooth, "").text, std::string("Using Bluetooth GPS."));
    CHECK_EQ(make_notice(NoticeKind::NotPaired, "T114-GPS").text, std::string("T114-GPS is not paired any more."));
    CHECK_EQ(make_notice(NoticeKind::BtOff, "T114-GPS").text, std::string("Bluetooth is off."));
    CHECK_EQ(make_notice(NoticeKind::NoAnswer, "T114-GPS").text, std::string("T114-GPS does not answer."));
    CHECK_EQ(make_notice(NoticeKind::BatteryLow, "T114-GPS", 18).text, std::string("T114-GPS battery low: 18 %."));
    CHECK(make_notice(NoticeKind::NotPaired, "x").error && make_notice(NoticeKind::BtOff, "x").error && make_notice(NoticeKind::NoAnswer, "x").error);
    CHECK(!make_notice(NoticeKind::Connected, "x").error && !make_notice(NoticeKind::BatteryLow, "x", 5).error);

    /* position.state: source=ble, no address, a fix only when there is a current one */
    PositionStateInfo info;
    info.pid = 1;
    info.gen = 3;
    info.source = "ble";
    info.now_ms = 5000;
    GpsStatus fixed = ble_status(BleLink::Live, GpsStatus::Kind::Fix3D);
    fixed.fix.fix_ms = 4900;
    const std::string ps = format_position_state(fixed, info);
    CHECK(ps.find("source=ble\n") != std::string::npos);
    CHECK(ps.find("fix=3\n") != std::string::npos);
    CHECK(ps.find("AA:BB") == std::string::npos && ps.find("T114") == std::string::npos);
    const std::string nofix = format_position_state(ble_status(BleLink::Lost, GpsStatus::Kind::Fix3D, true), info);
    CHECK(nofix.find("fix=0\n") != std::string::npos);
    CHECK(nofix.find("lat=") == std::string::npos);
    CHECK(nofix.find("source=ble\n") != std::string::npos);
}
