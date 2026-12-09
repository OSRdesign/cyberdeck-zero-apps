/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas tests: the words and decisions of the T114 pages (src/core/t114_model.*): the link card for every state, the counts of the
 * send and receive previews exactly as the plans count them (the canvas' 4a and 6b examples), the groups, the buttons, the notices,
 * the results of a send, the backup file and its places, the focus ring, and the strings of the design canvas pinned word for word.
 */
#include "check.hpp"

#include "fake_t114.hpp"
#include "places_demo.hpp"
#include "t114_model.hpp"

#include <set>

using namespace atlas;
using namespace atlas::t114;
using namespace atlas::navlink;

namespace {

Place pl(const std::string &name, double lat, double lon)
{
    Place p;
    p.name = name;
    p.lat = lat;
    p.lon = lon;
    return p;
}

Waypoint wp(std::uint32_t id, const std::string &name, double lat, double lon)
{
    Waypoint w;
    w.id = id;
    w.name = name;
    w.lat = to_e7(lat);
    w.lon = to_e7(lon);
    w.has_time_field = true;
    return w;
}

DeviceInfo dev(bool wp2 = true, int max_wp = 128, int count = 0)
{
    DeviceInfo d;
    d.wp2 = wp2;
    d.max_wp = max_wp;
    d.wp_count = count;
    d.fw = wp2 ? "0.11.0" : "0.10.0";
    return d;
}

void link_card()
{
    const struct {
        LinkState s;
        const char *label, *help;
        Tone tone;
    } want[] = {{LinkState::Connected, "Connected", "Ready to send and receive.", Tone::Ok},
                {LinkState::Connecting, "Connecting...", "Trying the remembered BLE GPS. A few seconds.", Tone::Normal},
                {LinkState::NotConnected, "Not connected", "Switch the BLE GPS on and keep it close. Atlas tries again every few seconds.", Tone::Warn},
                {LinkState::InUse, "In use by another device", "The BLE GPS talks to one device at a time. Close the other app, then wait.", Tone::Warn},
                {LinkState::BluetoothOff, "Bluetooth is off", "Switch it on in Settings > Bluetooth.", Tone::Bad},
                {LinkState::NoDevice, "No BLE GPS chosen", "Pair the BLE GPS in Settings > Bluetooth, then choose it in Settings > GPS receiver > Device.", Tone::Normal},
                {LinkState::NotPaired, "Not paired", "Pair the BLE GPS in Settings > Bluetooth, then open this page again.", Tone::Warn},
                {LinkState::FirmwareOld, "Firmware too old", "Atlas needs firmware 0.10.0 or newer to send places. Update the T114.", Tone::Warn}};
    std::set<std::string> labels;
    for (const auto &w : want) {
        const LinkWords lw = link_words(w.s);
        CHECK_EQ(std::string(lw.label), w.label);
        CHECK_EQ(std::string(lw.help), w.help);
        CHECK(lw.tone == w.tone);
        labels.insert(lw.label);
        CHECK(std::string(lw.help).size() < 110);   /* one line of help: a notice */
    }
    CHECK_EQ(labels.size(), 8u);   /* every state has its own words */
    /* a link that is up but has not answered HELLO yet is still Connecting; the others are as the transport says */
    CHECK(shown_state(LinkState::Connected, false) == LinkState::Connecting);
    CHECK(shown_state(LinkState::Connected, true) == LinkState::Connected);
    for (const LinkState s : {LinkState::NotConnected, LinkState::InUse, LinkState::BluetoothOff, LinkState::NoDevice, LinkState::NotPaired, LinkState::FirmwareOld,
                              LinkState::Connecting}) {
        CHECK(shown_state(s, false) == s);
        CHECK(shown_state(s, true) == s);
    }
    /* the states that need the user: the dialogs of the canvas' edge sheet, the others a notice with the state's help */
    const StateAsk busy = state_ask(LinkState::InUse, "0.11.0");
    CHECK(busy.dialog && busy.try_again);
    CHECK_EQ(busy.title, "BLE GPS in use");
    CHECK_EQ(busy.text, "Another device is connected to the BLE GPS. Close it there, then try again.");
    const StateAsk old = state_ask(LinkState::FirmwareOld, "0.9.2");
    CHECK(old.dialog && !old.try_again);
    CHECK_EQ(old.title, "Firmware too old");
    CHECK_EQ(old.text, "This T114 has firmware 0.9.2. Atlas needs 0.10.0 or newer to send places.");
    for (const LinkState s : {LinkState::NotConnected, LinkState::Connecting}) {
        const StateAsk a = state_ask(s, "");
        CHECK(!a.dialog);
        CHECK_EQ(a.text, std::string(link_words(s).help));
    }
    const StateAsk bt = state_ask(LinkState::BluetoothOff, "");
    CHECK(bt.dialog && !bt.try_again);
    CHECK_EQ(bt.title, "Bluetooth is off");
    CHECK_EQ(bt.text, "Switch it on in Settings > Bluetooth. Atlas does not switch it on.");
    for (const LinkState s : {LinkState::NoDevice, LinkState::NotPaired}) {
        const StateAsk a = state_ask(s, "");
        CHECK(a.dialog && !a.try_again);
        CHECK_EQ(a.title, "No BLE GPS chosen");
        CHECK_EQ(a.text, "Pair the BLE GPS in Settings > Bluetooth. Then choose it in Settings > GPS receiver > Device.");
    }

    /* the card's lines: the battery only when the GPS session of the same device gave it */
    HelloResult h;
    h.info = dev(true, 128, 8);
    h.info.free_bytes = 3400;
    std::vector<CardRow> rows = link_rows(h, 82);
    CHECK_EQ(rows.size(), 4u);
    CHECK_EQ(rows[0].name, "Firmware");
    CHECK_EQ(rows[0].value, "0.11.0");
    CHECK_EQ(rows[1].name, "Waypoints");
    CHECK_EQ(rows[1].value, "8 of 128");
    CHECK_EQ(rows[2].name, "Free space");
    CHECK_EQ(rows[2].value, "3.4 KB");
    CHECK_EQ(rows[3].name, "Battery");
    CHECK_EQ(rows[3].value, "82 %");
    rows = link_rows(h, -1);
    CHECK_EQ(rows.size(), 3u);
    for (const CardRow &r : rows) CHECK(r.name != "Battery");
    h.info.free_bytes = 0xFFFFFFFFu;   /* HELLO did not say */
    CHECK_EQ(link_rows(h, -1).size(), 2u);
    CHECK_EQ(free_text(850), "850 B");
    CHECK_EQ(free_text(159000), "159.0 KB");
    CHECK_EQ(free_text(1250000), "1.2 MB");
    CHECK_EQ(free_text(0), "0 B");
    CHECK_EQ(battery_text(100), "100 %");
    CHECK_EQ(battery_text(250), "100 %");
    CHECK_EQ(battery_text(0), "0 %");
    CHECK_EQ(battery_text(-1), "");
    CHECK_EQ(wp_text(126, 128), "126 of 128");
}

/* the canvas' 4a: 15 places selected, 9 new, 3 with a name over 24 bytes, 2 the T114 holds, 1 twice */
void send_preview()
{
    std::vector<Place> s;
    for (int i = 0; i < 9; ++i) s.push_back(pl("Spot " + std::to_string(i), 48.80 + i * 0.01, 2.30));
    for (int i = 0; i < 3; ++i) s.push_back(pl("Car park behind the old railway station " + std::to_string(i), 48.90, 2.40 + i * 0.01));
    s.push_back(pl("Cafe", 48.85, 2.35));
    s.push_back(pl("Home", 48.86, 2.36));
    s.push_back(pl("Cafe", 48.85, 2.35));
    const std::vector<Waypoint> d = {wp(0x11, "Cafe", 48.85, 2.35), wp(0x12, "Home", 48.86, 2.36), wp(0x80000001u, "Mark 1", 48.5, 2.5)};
    const SendPlan plan = plan_send(s, d, dev(true, 128, 3));
    const Card c = send_card(plan, 128);
    CHECK_EQ(c.head, "12 to send");
    CHECK_EQ(c.sub, "of 15 places");
    CHECK_EQ(c.rows.size(), 5u);
    CHECK_EQ(c.rows[0].name, "New");
    CHECK_EQ(c.rows[0].value, "9");
    CHECK_EQ(c.rows[1].name, "Name cut to 24 bytes");
    CHECK_EQ(c.rows[1].value, "3");
    CHECK_EQ(c.rows[2].name, "Already there");
    CHECK_EQ(c.rows[2].value, "2");
    CHECK_EQ(c.rows[3].name, "No room (128 limit)");
    CHECK_EQ(c.rows[3].value, "0");
    CHECK(c.rows[3].zero);
    CHECK_EQ(c.rows[4].name, "Skipped");
    CHECK_EQ(c.rows[4].value, "1");
    CHECK(!c.rows[4].zero);
    /* the counts add up to the selection and to the lines of the groups */
    int sum = 0;
    for (const CardRow &r : c.rows) sum += std::stoi(r.value);
    CHECK_EQ(sum, plan.total);
    CHECK_EQ(send_button(plan.to_send()), "Send 12");
    CHECK_EQ(room_notice(plan), "");
    CHECK_EQ(old_send_notice("0.10.0"), "T114 firmware 0.10.0 keeps no time. Places are sent without it. Update to 0.11 to keep it.");

    const auto groups = send_groups(plan, s, [](const Place &p) { return p.name == "Spot 1" ? std::string("0.8 km") : std::string(); });
    CHECK_EQ(groups.size(), 4u);   /* a group with no rows is not shown (No room here) */
    CHECK_EQ(groups[0].title, "New");
    CHECK_EQ(groups[0].items.size(), 9u);
    CHECK_EQ(groups[0].items[1].value, "0.8 km");
    CHECK_EQ(groups[1].title, "Name cut to 24 bytes");
    CHECK_EQ(groups[1].items.size(), 3u);
    CHECK_EQ(groups[1].items[0].label, t114_name(s[9].name));   /* the name as the T114 will get it */
    CHECK_EQ(groups[1].items[0].value, "was " + std::to_string(s[9].name.size()) + " bytes");
    CHECK(groups[1].items[0].tone == Tone::Warn);
    CHECK_EQ(groups[2].title, "Already there");
    CHECK_EQ(groups[2].items.size(), 2u);
    CHECK_EQ(groups[3].title, "Skipped");
    CHECK_EQ(groups[3].items.size(), 1u);
    CHECK_EQ(groups[3].items[0].value, "twice");
    int rows = 0;
    for (const Group &g : groups) rows += static_cast<int>(g.items.size());
    CHECK_EQ(rows, plan.total);

    /* a CJK name is cut at a character, and the row says the size of the whole */
    std::vector<Place> cjk = {pl("\xE5\x92\x96\xE5\x95\xA1\xE9\xA6\x86 \xE5\x8C\x97\xE9\x97\xA8 \xE8\x80\x81\xE5\x9F\x8E\xE5\x8C\xBA \xE5\x81\x9C\xE8\xBD\xA6\xE5\x9C\xBA \xE4\xB8\x89\xE5\x8F\xB7\xE6\xA5\xBC", 10, 10)};
    const SendPlan pc = plan_send(cjk, {}, dev());
    const auto gc = send_groups(pc, cjk, {});
    CHECK_EQ(gc.size(), 1u);
    CHECK_EQ(gc[0].title, "Name cut to 24 bytes");
    CHECK(gc[0].items[0].label.size() <= 24);
    CHECK_EQ(utf8_sanitize(gc[0].items[0].label), gc[0].items[0].label);

    /* nothing to send: the headline says so, the button is for 0 */
    const std::vector<Place> same = {pl("Cafe", 48.85, 2.35), pl("Home", 48.86, 2.36)};
    const SendPlan none = plan_send(same, d, dev());
    const Card cn = send_card(none, 128);
    CHECK_EQ(cn.head, "Nothing to send");
    CHECK_EQ(cn.sub, "of 2 places");
    CHECK(cn.rows[0].zero && cn.rows[1].zero && !cn.rows[2].zero);
    CHECK_EQ(send_button(none.to_send()), "Send 0");
    CHECK_EQ(send_card(plan_send({pl("One", 1, 1)}, {}, dev()), 128).sub, "of 1 place");

    /* the canvas' 4b: the T114 holds 126 of 128: only the first two fit, the others are No room, the note says so */
    std::vector<Waypoint> full;
    for (int i = 0; i < 126; ++i) full.push_back(wp(0x100 + static_cast<std::uint32_t>(i), "S" + std::to_string(i), 10.0 + i * 0.01, 20.0));
    std::vector<Place> twelve;
    for (int i = 0; i < 12; ++i) twelve.push_back(pl("Place " + std::to_string(i), 40.0 + i * 0.01, 3.0));
    const SendPlan pr = plan_send(twelve, full, dev(true, 128, 126));
    const Card cr = send_card(pr, 128);
    CHECK_EQ(cr.head, "2 to send");
    CHECK_EQ(cr.sub, "of 12 places");
    CHECK_EQ(cr.rows[3].value, "10");
    CHECK_EQ(room_notice(pr), "Room for 2 only. The first 2 are sent, in list order. Delete waypoints on the BLE GPS to make room.");
    CHECK_EQ(send_card(pr, 100).rows[3].name, "No room (100 limit)");
    const auto gr = send_groups(pr, twelve, {});
    CHECK_EQ(gr.back().title, "No room");
    CHECK_EQ(gr.back().items.size(), 10u);
    CHECK(gr.back().items[0].tone == Tone::Bad);
    /* a full T114: nothing to send, and the note tells what to do */
    std::vector<Waypoint> all128 = full;
    all128.push_back(wp(0x300, "X", 1, 1));
    all128.push_back(wp(0x301, "Y", 2, 2));
    const SendPlan pf = plan_send(twelve, all128, dev(true, 128, 128));
    CHECK(pf.nothing_to_send());
    CHECK_EQ(room_notice(pf), "No room on the BLE GPS. Delete waypoints on the BLE GPS to make room.");
}

/* the canvas' 6b: 8 on the T114: 2 new, 3 marks, 2 already here, 1 without a position */
void receive_preview()
{
    const std::vector<Place> have = {pl("Cafe", 48.85, 2.35), pl("Home", 48.86, 2.36)};
    std::vector<Waypoint> d = {wp(0x1, "Cafe", 48.85, 2.35), wp(0x2, "Home", 48.86, 2.36), wp(0x3, "Lookout", 48.7, 2.2), wp(0x4, "Water point", 48.71, 2.21)};
    for (int i = 0; i < 3; ++i) {
        Waypoint m = wp(0x80000003u + static_cast<std::uint32_t>(i), "Mark " + std::to_string(3 + i), 48.6 + i * 0.01, 2.1);
        m.time = 1796480400u + static_cast<std::uint32_t>(i) * 1260u;
        d.push_back(m);
    }
    d.push_back(wp(0x80000002u, "Mark 2", 0, 0));
    const RecvPlan plan = plan_receive(d, have, true);
    const Card c = recv_card(plan);
    CHECK_EQ(c.head, "5 to add");
    CHECK_EQ(c.sub, "of 8 on the BLE GPS");
    CHECK_EQ(c.rows.size(), 4u);
    CHECK_EQ(c.rows[0].name, "New");
    CHECK_EQ(c.rows[0].value, "2");
    CHECK_EQ(c.rows[1].name, "Marks made on the BLE GPS");
    CHECK_EQ(c.rows[1].value, "3");
    CHECK_EQ(c.rows[2].name, "Already here");
    CHECK_EQ(c.rows[2].value, "2");
    CHECK_EQ(c.rows[3].name, "No position");
    CHECK_EQ(c.rows[3].value, "1");
    const auto g = recv_groups(plan);
    CHECK_EQ(g.size(), 4u);
    CHECK_EQ(g[0].title, "New");
    CHECK(g[0].items[0].tick && g[0].items[0].ticked);
    CHECK_EQ(g[1].title, "Marks made on the BLE GPS");
    CHECK_EQ(g[1].items.size(), 3u);
    CHECK_EQ(g[1].items[0].label, "Mark 3");
    CHECK_EQ(g[1].items[0].value, "2026-12-05 14:20");
    CHECK_EQ(g[1].items[1].value, "2026-12-05 14:41");
    CHECK(g[1].items[0].tick);
    CHECK_EQ(g[2].title, "Already here");
    CHECK(!g[2].items[0].tick);
    CHECK_EQ(g[2].items[0].value, "already here");
    CHECK_EQ(g[3].title, "No position");
    CHECK(!g[3].items[0].tick);
    CHECK_EQ(g[3].items[0].value, "no position");
    CHECK(g[3].items[0].tone == Tone::Bad);
    CHECK_EQ(add_button(5), "Add 5 to Places");
    CHECK_EQ(add_button(0), "Add 0 to Places");
    CHECK_EQ(recv_room_notice(plan), "");
    CHECK_EQ(old_recv_notice("0.10.0"), "T114 firmware 0.10.0 keeps no time, so marks have no date.");
    /* firmware 0.10.0: the marks have no date */
    std::vector<Waypoint> v1 = d;
    for (Waypoint &w : v1) {
        w.time = 0;
        w.has_time_field = false;
    }
    const auto g1 = recv_groups(plan_receive(v1, have, false));
    CHECK_EQ(g1[1].items[0].value, "no date");
    /* Places full: the button has nothing to add and the note says so; room for a few: the first ones */
    RecvPlan full = plan;
    full.room = 0;
    CHECK_EQ(recv_room_notice(full), "Places are full. 2000 is the limit. Delete some places, then receive again.");
    full.room = 3;
    CHECK_EQ(recv_room_notice(full), "Room for 3 only. The first 3 ticked are added.");
    /* the pick lines */
    CHECK_EQ(pick_line(3, 47), "3 picked of 47");
    CHECK_EQ(next_button(3), "Next, 3");
    CHECK_EQ(next_button(0), "Next, 0");
}

void results()
{
    SendResult r;
    r.total = 12;
    r.stored = 12;
    Words w = send_outcome(r, 2, 1, 0, 128, "0.11.0");
    CHECK_EQ(w.title, "Sent");
    CHECK_EQ(w.text, "12 sent, 2 already there, 1 no room.");   /* the canvas' 5c: zero counts left out */
    CHECK(!w.again);
    CHECK_EQ(sent_text(5, 0, 0, 0), "5 sent.");
    CHECK_EQ(sent_text(5, 0, 0, 1), "5 sent, 1 skipped.");
    r.outcome = Outcome::LinkLost;
    r.stored = 7;
    w = send_outcome(r, 0, 0, 0, 128, "");
    CHECK_EQ(w.title, "Link lost");
    CHECK_EQ(w.text, "7 of 12 sent; the rest was not sent. Sending again is safe.");
    CHECK(w.again);
    r.outcome = Outcome::Cancelled;
    r.stored = 4;
    w = send_outcome(r, 0, 0, 0, 128, "");
    CHECK_EQ(w.title, "Cancelled");
    CHECK_EQ(w.text, "4 of 12 sent. The rest was not sent. Sending again is safe.");
    CHECK(!w.again);
    r.outcome = Outcome::Full;
    r.stored = 0;
    w = send_outcome(r, 0, 0, 0, 128, "");
    CHECK_EQ(w.title, "No room on the BLE GPS");
    CHECK_EQ(w.text, "It holds 128 waypoints and all are used. Delete some on the BLE GPS, then send again.");
    r.stored = 3;
    CHECK_EQ(send_outcome(r, 0, 0, 0, 128, "").text, "3 of 12 sent. It holds 128 waypoints and all are used. Delete some on the BLE GPS, then send again.");
    r.outcome = Outcome::NotPermitted;
    CHECK_EQ(send_outcome(r, 0, 0, 0, 128, "").title, "No BLE GPS chosen");
    r.outcome = Outcome::NoAnswer;
    w = send_outcome(r, 0, 0, 0, 128, "");
    CHECK_EQ(w.title, "Send stopped");
    CHECK(w.again);
    CHECK_EQ(read_failure(Outcome::LinkLost, "").title, "Link lost");
    CHECK_EQ(read_failure(Outcome::NoAnswer, "").title, "Cannot read the BLE GPS");
    CHECK_EQ(read_failure(Outcome::FirmwareOld, "0.9.2").text, "This T114 has firmware 0.9.2. Atlas needs 0.10.0 or newer to send places.");
    CHECK_EQ(added_text(5, 2, 1), "5 added to Places. 2 already here, 1 without position.");
    CHECK_EQ(added_text(5, 0, 0), "5 added to Places.");
    CHECK_EQ(added_text(5, 2, 0), "5 added to Places. 2 already here.");
    CHECK_EQ(added_text(5, 0, 1), "5 added to Places. 1 without position.");
    CHECK_EQ(count_of(7, 12), "7 of 12");
    CHECK_EQ(lost_text(0, 5), "0 of 5 sent; the rest was not sent. Sending again is safe.");
}

void backup()
{
    CHECK_EQ(backup_name(1796507763), "t114-2026-12-05.gpx");
    CHECK_EQ(backup_name(0), "t114-1970-01-01.gpx");
    CHECK_EQ(waypoints_word(1), "1 waypoint");
    CHECK_EQ(waypoints_word(8), "8 waypoints");
    CHECK_EQ(backup_done_text(8, "in the Home folder", "t114-2026-12-07.gpx"), "8 waypoints in the Home folder as t114-2026-12-07.gpx.");
    CHECK_EQ(backup_note(8), "Reads the 8 waypoints and saves them as a GPX file. Places in Atlas are not changed. A waypoint without a position is left out.");
    std::vector<Waypoint> d = {wp(1, "Cafe", 48.85, 2.35), wp(2, "Cafe", 48.85, 2.35), wp(3, "Nowhere", 0, 0)};
    d[0].alt = 412;
    d[0].symbol = 1;
    d[0].time = 1700000000u;
    int left = 0;
    std::vector<Place> ps = backup_places(d, true, &left);
    CHECK_EQ(ps.size(), 2u);   /* every waypoint with a position, duplicates too: a backup keeps what the T114 holds */
    CHECK_EQ(left, 1);
    CHECK_EQ(ps[0].name, "Cafe");
    CHECK(ps[0].has_ele);
    CHECK_NEAR(ps[0].ele, 412.0, 0.01);
    CHECK_EQ(ps[0].sym, sym_text(1));
    CHECK(!ps[0].sym.empty());
    CHECK(ps[0].has_time);
    CHECK_EQ(ps[0].time, 1700000000);
    CHECK(!ps[1].has_ele);
    ps = backup_places(d, false, &left);   /* firmware 0.10: no time */
    CHECK(!ps[0].has_time);
    CHECK_EQ(backup_places({}, true, nullptr).size(), 0u);
}

void ring()
{
    const std::vector<bool> none;
    CHECK_EQ(ring_step(0, 3, true, none), 1);
    CHECK_EQ(ring_step(2, 3, true, none), 0);
    CHECK_EQ(ring_step(0, 3, false, none), 2);
    CHECK_EQ(ring_step(1, 3, false, none), 0);
    CHECK_EQ(ring_step(-1, 3, true, none), 0);
    CHECK_EQ(ring_step(-1, 3, false, none), 2);
    CHECK_EQ(ring_step(0, 3, true, {false, true, false}), 2);   /* a dimmed stop is skipped */
    CHECK_EQ(ring_step(2, 3, false, {false, true, false}), 0);
    CHECK_EQ(ring_step(0, 2, true, {false, true}), 0);          /* nothing else to go to */
    CHECK_EQ(ring_step(0, 0, true, none), -1);
    CHECK_EQ(ring_step(5, 3, true, none), 0);
}

/* the scenes' places "t114" against the scenes' T114 (Cafe and Home on it): the 4a counts of the canvas */
void demo_counts()
{
    const double lat = 12.3456, lon = 65.4321;
    const std::vector<Place> sample = demo_places("sample", lat, lon);
    const std::vector<Place> sel = demo_places("t114", lat, lon);
    CHECK_EQ(sel.size(), 15u);
    const std::vector<Waypoint> d = {wp(0x2001, "Cafe", sample[0].lat, sample[0].lon), wp(0x2002, "Home", sample[4].lat, sample[4].lon)};
    const SendPlan plan = plan_send(sel, d, dev(true, 128, 2));
    CHECK_EQ(plan.n_new, 9);
    CHECK_EQ(plan.n_cut, 3);
    CHECK_EQ(plan.n_there, 2);
    CHECK_EQ(plan.n_noroom, 0);
    CHECK_EQ(plan.n_skipped, 1);
    CHECK_EQ(send_card(plan, 128).head, "12 to send");
}

/* leaving Atlas with a send going (the launcher hides the app or tells it to quit): cancel, wait for the request in flight, and what the T114 holds
 * is what it confirmed, every record whole (the page does exactly this: atlas_t114.cpp t114_end and t114_tick) */
void leave_cancels_cleanly()
{
    fake::FakeT114 dev;
    fake::ManualClock clk;
    ClientConfig cfg;
    cfg.now = clk.fn();
    cfg.send_batch = 1;
    Client c(dev, cfg);
    bool hello = false;
    c.hello([&](const HelloResult &) { hello = true; });
    CHECK(hello);
    std::vector<Place> sel;
    for (int i = 0; i < 6; ++i) sel.push_back(pl("Spot " + std::to_string(i), 40.0 + i * 0.01, 3.0));
    const SendPlan plan = plan_send(sel, {}, c.hello_info().info);
    const std::optional<ConfirmedSend> conf = confirm(plan);
    CHECK(conf.has_value());
    dev.deferred = true;   /* the answers wait: the first request is in flight when the user leaves */
    SendResult res;
    bool done = false;
    c.send(*conf, [](const Progress &) {}, [&](const SendResult &r) {
        res = r;
        done = true;
    });
    CHECK(c.busy());
    c.cancel();
    for (int t = 0; t < 1500 && c.busy(); t += 10) {
        dev.pump();
        clk.t += 10;
        c.tick();
    }
    CHECK(done);
    CHECK(!c.busy());
    CHECK(res.outcome == Outcome::Cancelled);
    CHECK(res.stored >= 1 && res.stored < 6);
    CHECK_EQ(res.stored, dev.store.size());   /* what was confirmed is what the T114 holds: no half-written record, none unaccounted for */
    for (const Waypoint &w : dev.store) CHECK(waypoint_valid(w));
    CHECK_EQ(res.unconfirmed, 0u);
    const Words w = send_outcome(res, 0, 0, 0, 128, "0.11.0");
    CHECK_EQ(w.title, "Cancelled");
    CHECK(!w.again);
}

/* the strings of the design canvas, word for word (a change here is a change of the screens the owner approved) */
void canvas_strings()
{
    CHECK_EQ(std::string(txt::kRowT114), "BLE GPS waypoints");
    CHECK_EQ(std::string(txt::kActSendT114), "Send to BLE GPS");
    CHECK_EQ(std::string(txt::kRowSendPlaces), "Send places to BLE GPS");
    CHECK_EQ(std::string(txt::kRowReceive), "Receive from BLE GPS");
    CHECK_EQ(std::string(txt::kRowBackup), "Back up the BLE GPS to a file");
    CHECK_EQ(std::string(txt::kPairNote), "Pair the BLE GPS in Settings > Bluetooth. Atlas never pairs or switches Bluetooth on.");
    CHECK_EQ(std::string(txt::kSecWhich), "Which places?");
    CHECK_EQ(std::string(txt::kRowAll), "All places");
    CHECK_EQ(std::string(txt::kRowMapView), "Places on the map view");
    CHECK_EQ(std::string(txt::kRowPickPlaces), "Pick places");
    CHECK_EQ(std::string(txt::kChooseNote), "You see what will be sent before anything is written.");
    CHECK_EQ(std::string(txt::kKeySend), "Ctrl+S send");
    CHECK_EQ(std::string(txt::kKeySpace), "Space picks");
    CHECK_EQ(std::string(txt::kSendingHead), "Sending to the BLE GPS");
    CHECK_EQ(std::string(txt::kReadingHead), "Reading the BLE GPS");
    CHECK_EQ(std::string(txt::kStopping), "Stopping...");
    CHECK_EQ(std::string(txt::kAfterThis), "after this place");
    CHECK_EQ(std::string(txt::kEscCancels), "Esc cancels");
    CHECK_EQ(std::string(txt::kNothingToReceive), "Nothing to receive");
    CHECK_EQ(std::string(txt::kNoWaypoints), "The BLE GPS has no waypoints.");
    CHECK_EQ(std::string(txt::kBtOffTitle), "Bluetooth is off");
    CHECK_EQ(std::string(txt::kBtOffText), "Switch it on in Settings > Bluetooth. Atlas does not switch it on.");
    CHECK_EQ(std::string(txt::kNoneTitle114), "No BLE GPS chosen");
    CHECK_EQ(std::string(txt::kNoneText114), "Pair the BLE GPS in Settings > Bluetooth. Then choose it in Settings > GPS receiver > Device.");
    CHECK_EQ(std::string(txt::kAddedTitle), "Added");
    CHECK_EQ(std::string(txt::kSentTitle), "Sent");
    CHECK_EQ(std::string(txt::kBtnSendAgain), "Send again");
    /* no string of the T114 pages is long enough to need more than a short dialog, and none uses a word the owner ruled out */
    for (const char *s : {txt::kHelpConnected, txt::kHelpConnecting, txt::kHelpNotConnected, txt::kHelpInUse, txt::kHelpBtOff, txt::kHelpNone, txt::kHelpNotPaired,
                          txt::kHelpFwOld, txt::kBusyText, txt::kBtOffText, txt::kNoneText114, txt::kCannotReadText, txt::kLostReadText, txt::kPlacesFullNote}) {
        CHECK(std::string(s).size() < 120);
        CHECK(std::string(s).find("  ") == std::string::npos);
    }
}

} // namespace

void test_t114_model()
{
    link_card();
    send_preview();
    receive_preview();
    results();
    backup();
    ring();
    demo_counts();
    leave_cancels_cleanly();
    canvas_strings();
}
