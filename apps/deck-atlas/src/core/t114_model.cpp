/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, T114 waypoints (0.5.0, phase B): the words and decisions of the T114 pages (see t114_model.hpp).
 */
#include "t114_model.hpp"

#include "places_gpx.hpp"
#include "places_model.hpp"

#include <algorithm>
#include <cstdarg>
#include <cstdio>

namespace atlas {
namespace t114 {

namespace {

std::string fmt(const char *f, ...) __attribute__((format(printf, 1, 2)));
std::string fmt(const char *f, ...)
{
    char buf[256];
    va_list ap;
    va_start(ap, f);
    std::vsnprintf(buf, sizeof buf, f, ap);
    va_end(ap);
    return buf;
}

CardRow crow(const char *name, int n)
{
    CardRow r;
    r.name = name;
    r.value = std::to_string(n);
    r.zero = n == 0;
    return r;
}

std::string places_of(int n) { return n == 1 ? "1 place" : fmt("%d places", n); }

} // namespace

/* ------------------------------------------------------------------------------------------------ the link card */

LinkWords link_words(LinkState s)
{
    switch (s) {
    case LinkState::Connected: return {txt::kStConnected, txt::kHelpConnected, Tone::Ok};
    case LinkState::Connecting: return {txt::kStConnecting, txt::kHelpConnecting, Tone::Normal};
    case LinkState::NotConnected: return {txt::kStNotConnected, txt::kHelpNotConnected, Tone::Warn};
    case LinkState::InUse: return {txt::kStInUse, txt::kHelpInUse, Tone::Warn};
    case LinkState::BluetoothOff: return {txt::kStBtOff, txt::kHelpBtOff, Tone::Bad};
    case LinkState::NoDevice: return {txt::kStNone, txt::kHelpNone, Tone::Normal};
    case LinkState::NotPaired: return {txt::kStNotPaired, txt::kHelpNotPaired, Tone::Warn};
    case LinkState::FirmwareOld: return {txt::kStFwOld, txt::kHelpFwOld, Tone::Warn};
    }
    return {};
}

LinkState shown_state(LinkState bt, bool hello_ok)
{
    if (bt == LinkState::Connected && !hello_ok) return LinkState::Connecting;
    return bt;
}

std::string free_text(std::uint32_t bytes)
{
    if (bytes == 0xFFFFFFFFu) return std::string();
    if (bytes >= 1000000u) return fmt("%.1f MB", bytes / 1e6);
    if (bytes >= 1000u) return fmt("%.1f KB", bytes / 1e3);
    return fmt("%u B", static_cast<unsigned>(bytes));
}

std::string wp_text(int count, int max_wp) { return fmt("%d of %d", count, max_wp); }

std::string battery_text(int percent) { return percent < 0 ? std::string() : fmt("%d %%", std::min(percent, 100)); }

std::vector<CardRow> link_rows(const navlink::HelloResult &h, int battery_percent)
{
    std::vector<CardRow> rows;
    rows.push_back({txt::kLabFirmware, h.info.fw.empty() ? std::string("?") : h.info.fw, false});
    rows.push_back({txt::kLabWaypoints, wp_text(h.info.wp_count, h.info.max_wp), false});
    const std::string fr = free_text(h.info.free_bytes);
    if (!fr.empty()) rows.push_back({txt::kLabFree, fr, false});
    const std::string b = battery_text(battery_percent);
    if (!b.empty()) rows.push_back({txt::kLabBattery, b, false});
    return rows;
}

/* ------------------------------------------------------------------------------------------------ the cards */

Card send_card(const navlink::SendPlan &p, int max_wp)
{
    Card c;
    c.head = p.nothing_to_send() ? std::string(txt::kNothingToSend) : fmt("%d to send", p.to_send());
    c.sub = "of " + places_of(p.total);
    c.rows.push_back(crow(txt::kCntNew, p.n_new));
    c.rows.push_back(crow(txt::kCntCut, p.n_cut));
    c.rows.push_back(crow(txt::kCntThere, p.n_there));
    CardRow nr = crow(txt::kCntNoRoom, p.n_noroom);
    nr.name = fmt("%s (%d limit)", txt::kCntNoRoom, max_wp);
    c.rows.push_back(nr);
    c.rows.push_back(crow(txt::kCntSkipped, p.n_skipped + p.n_invalid));
    return c;
}

Card recv_card(const navlink::RecvPlan &p)
{
    Card c;
    const int n = p.ticked();
    c.head = fmt("%d to add", n);
    c.sub = fmt("of %d on the BLE GPS", p.total);
    c.rows.push_back(crow(txt::kCntNew, p.n_new));
    c.rows.push_back(crow(txt::kCntMarks, p.n_mark));
    c.rows.push_back(crow(txt::kCntHere, p.n_here));
    c.rows.push_back(crow(txt::kCntNoPos, p.n_nopos));
    return c;
}

/* ------------------------------------------------------------------------------------------------ the groups */

std::vector<Group> send_groups(const navlink::SendPlan &p, const std::vector<Place> &sel, const std::function<std::string(const Place &)> &distance)
{
    using navlink::SendClass;
    struct Spec {
        SendClass a, b;
        const char *title;
    };
    const Spec specs[] = {{SendClass::New, SendClass::New, txt::kCntNew},
                          {SendClass::NameCut, SendClass::NameCut, txt::kCntCut},
                          {SendClass::AlreadyThere, SendClass::AlreadyThere, txt::kCntThere},
                          {SendClass::NoRoom, SendClass::NoRoom, txt::kCntNoRoom},
                          {SendClass::Skipped, SendClass::Invalid, txt::kCntSkipped}};
    std::vector<Group> out;
    for (const Spec &s : specs) {
        Group g;
        g.title = s.title;
        for (std::size_t i = 0; i < p.items.size(); ++i) {
            const navlink::SendItem &it = p.items[i];
            if (it.cls != s.a && it.cls != s.b) continue;
            Item r;
            r.ref = static_cast<int>(i);
            const Place *pl = it.place < sel.size() ? &sel[it.place] : nullptr;
            const std::string name = pl ? pl->name : it.cut_name;
            switch (it.cls) {
            case SendClass::New:
                r.label = name;
                r.value = pl && distance ? distance(*pl) : std::string();
                r.tone = Tone::Ok;
                break;
            case SendClass::NameCut:
                r.label = it.cut_name;
                r.value = fmt("was %u bytes", static_cast<unsigned>(it.name_bytes));
                r.tone = Tone::Warn;
                break;
            case SendClass::NoRoom:
                r.label = name;
                r.tone = Tone::Bad;
                break;
            case SendClass::Skipped:
                r.label = name;
                r.value = txt::kValTwice;
                r.tone = Tone::Muted;
                break;
            case SendClass::Invalid:
                r.label = name;
                r.value = txt::kValNotValid;
                r.tone = Tone::Bad;
                break;
            default: r.label = name; break;
            }
            g.items.push_back(std::move(r));
        }
        if (!g.items.empty()) out.push_back(std::move(g));
    }
    return out;
}

std::vector<Group> recv_groups(const navlink::RecvPlan &p)
{
    using navlink::RecvClass;
    struct Spec {
        RecvClass c;
        const char *title;
    };
    const Spec specs[] = {{RecvClass::New, txt::kCntNew}, {RecvClass::Mark, txt::kCntMarks}, {RecvClass::Here, txt::kCntHere}, {RecvClass::NoPosition, txt::kCntNoPos}};
    std::vector<Group> out;
    for (const Spec &s : specs) {
        Group g;
        g.title = s.title;
        for (std::size_t i = 0; i < p.items.size(); ++i) {
            const navlink::RecvItem &it = p.items[i];
            if (it.cls != s.c) continue;
            Item r;
            r.ref = static_cast<int>(i);
            r.label = it.name.empty() ? it.place.name : it.name;
            switch (it.cls) {
            case RecvClass::New:
                r.tick = true;
                r.ticked = it.ticked;
                break;
            case RecvClass::Mark:
                r.tick = true;
                r.ticked = it.ticked;
                r.value = it.has_time ? created_label(it.time) : std::string(txt::kValNoDate);
                r.tone = Tone::Muted;
                break;
            case RecvClass::Here:
                r.value = txt::kValAlreadyHere;
                r.tone = Tone::Muted;
                break;
            case RecvClass::NoPosition:
                r.value = txt::kValNoPosition;
                r.tone = Tone::Bad;
                break;
            }
            g.items.push_back(std::move(r));
        }
        if (!g.items.empty()) out.push_back(std::move(g));
    }
    return out;
}

/* ------------------------------------------------------------------------------------------------ buttons, notices */

std::string send_button(int n) { return fmt("Send %d", n); }
std::string add_button(int n) { return fmt("Add %d to Places", n); }
std::string next_button(int n) { return fmt("Next, %d", n); }
std::string pick_line(int picked, int total) { return fmt("%d picked of %d", picked, total); }

std::string room_notice(const navlink::SendPlan &p)
{
    if (p.n_noroom <= 0) return std::string();
    if (p.to_send() <= 0) return "No room on the BLE GPS. Delete waypoints on the BLE GPS to make room.";
    return fmt("Room for %d only. The first %d are sent, in list order. Delete waypoints on the BLE GPS to make room.", p.to_send(), p.to_send());
}

std::string old_send_notice(const std::string &fw)
{
    return "T114 firmware " + (fw.empty() ? std::string("0.10.0") : fw) + " keeps no time. Places are sent without it. Update to 0.11 to keep it.";
}

std::string old_recv_notice(const std::string &fw)
{
    return "T114 firmware " + (fw.empty() ? std::string("0.10.0") : fw) + " keeps no time, so marks have no date.";
}

std::string recv_room_notice(const navlink::RecvPlan &p)
{
    if (!p.over_room()) return std::string();
    if (p.room <= 0) return txt::kPlacesFullNote;
    return fmt("Room for %d only. The first %d ticked are added.", p.room, p.room);
}

/* ------------------------------------------------------------------------------------------------ running */

std::string count_of(std::size_t done, std::size_t total) { return fmt("%u of %u", static_cast<unsigned>(done), static_cast<unsigned>(total)); }

std::string waypoints_word(int n) { return n == 1 ? "1 waypoint" : fmt("%d waypoints", n); }

std::string sent_text(int stored, int there, int noroom, int skipped)
{
    std::string t = fmt("%d sent", stored);
    if (there > 0) t += fmt(", %d already there", there);
    if (noroom > 0) t += fmt(", %d no room", noroom);
    if (skipped > 0) t += fmt(", %d skipped", skipped);
    return t + ".";
}

std::string lost_text(int stored, int total) { return fmt("%d of %d sent; the rest was not sent. Sending again is safe.", stored, total); }

std::string cancelled_text(int stored, int total) { return fmt("%d of %d sent. The rest was not sent. Sending again is safe.", stored, total); }

std::string added_text(int added, int here, int nopos)
{
    std::string t = fmt("%d added to Places.", added);
    if (here > 0) t += fmt(" %d already here%s", here, nopos > 0 ? "," : ".");
    if (nopos > 0) t += fmt(" %d without position.", nopos);
    return t;
}

std::string backup_done_text(int count, const std::string &where, const std::string &file) { return waypoints_word(count) + " " + where + " as " + file + "."; }

Words send_outcome(const navlink::SendResult &r, int there, int noroom, int skipped, int max_wp, const std::string &fw)
{
    using navlink::Outcome;
    const int stored = static_cast<int>(r.stored), total = static_cast<int>(r.total);
    Words w;
    switch (r.outcome) {
    case Outcome::Ok:
        w.title = txt::kSentTitle;
        w.text = sent_text(stored, there, noroom, skipped);
        break;
    case Outcome::Cancelled:
        w.title = txt::kCancelledTitle;
        w.text = cancelled_text(stored, total);
        break;
    case Outcome::LinkLost:
        w.title = txt::kLinkLostTitle;
        w.text = lost_text(stored, total);
        w.again = true;
        break;
    case Outcome::Full:
        w.title = txt::kNoRoomTitle;
        w.text = (stored > 0 ? fmt("%d of %d sent. ", stored, total) : std::string()) +
                 fmt("It holds %d waypoints and all are used. Delete some on the BLE GPS, then send again.", max_wp);
        break;
    case Outcome::NotPermitted:
        w.title = txt::kNoneTitle114;
        w.text = txt::kNoneText114;
        break;
    case Outcome::FirmwareOld:
        w.title = txt::kFwOldTitle;
        w.text = "This T114 has firmware " + (fw.empty() ? std::string("?") : fw) + ". Atlas needs 0.10.0 or newer to send places.";
        break;
    default:
        w.title = txt::kStoppedTitle;
        w.text = fmt("The BLE GPS did not take all the places. %d of %d sent. Sending again is safe.", stored, total);
        w.again = true;
        break;
    }
    return w;
}

Words read_failure(navlink::Outcome o, const std::string &fw)
{
    using navlink::Outcome;
    Words w;
    switch (o) {
    case Outcome::LinkLost:
        w.title = txt::kLinkLostTitle;
        w.text = txt::kLostReadText;
        break;
    case Outcome::FirmwareOld:
        w.title = txt::kFwOldTitle;
        w.text = "This T114 has firmware " + (fw.empty() ? std::string("?") : fw) + ". Atlas needs 0.10.0 or newer to send places.";
        break;
    case Outcome::NotPermitted:
        w.title = txt::kNoneTitle114;
        w.text = txt::kNoneText114;
        break;
    default:
        w.title = txt::kCannotReadTitle;
        w.text = txt::kCannotReadText;
        break;
    }
    return w;
}

StateAsk state_ask(LinkState s, const std::string &fw)
{
    StateAsk a;
    switch (s) {
    case LinkState::InUse:
        a.dialog = true;
        a.title = txt::kBusyTitle;
        a.text = txt::kBusyText;
        a.try_again = true;
        break;
    case LinkState::FirmwareOld:
        a.dialog = true;
        a.title = txt::kFwOldTitle;
        a.text = "This T114 has firmware " + (fw.empty() ? std::string("?") : fw) + ". Atlas needs 0.10.0 or newer to send places.";
        break;
    case LinkState::BluetoothOff:
        a.dialog = true;
        a.title = txt::kBtOffTitle;
        a.text = txt::kBtOffText;
        break;
    case LinkState::NoDevice:
    case LinkState::NotPaired:
        a.dialog = true;
        a.title = txt::kNoneTitle114;
        a.text = txt::kNoneText114;
        break;
    default: a.text = link_words(s).help; break;   /* a notice: the state's one line (Not connected, Connecting) */
    }
    return a;
}

/* ------------------------------------------------------------------------------------------------ back up */

std::string backup_name(std::int64_t now)
{
    const std::string iso = format_gpx_time(now);
    return "t114-" + (iso.size() >= 10 ? iso.substr(0, 10) : std::string("1970-01-01")) + ".gpx";
}

std::string backup_note(int count)
{
    return "Reads the " + waypoints_word(count) + " and saves them as a GPX file. Places in Atlas are not changed. A waypoint without a position is left out.";
}

std::vector<Place> backup_places(const std::vector<navlink::Waypoint> &dev, bool device_has_time, int *left_out)
{
    std::vector<Place> out;
    int left = 0;
    for (const navlink::Waypoint &w : dev) {
        const double lat = w.lat / 1e7, lon = w.lon / 1e7;
        if (!valid_lat(lat) || !valid_lon(lon) || (w.lat == 0 && w.lon == 0)) {
            ++left;
            continue;
        }
        Place p;
        p.name = clean_name(w.name);
        if (p.name.empty()) p.name = "Waypoint";
        p.lat = lat;
        p.lon = lon;
        if (w.alt != navlink::kAltUnknown) {
            p.has_ele = true;
            p.ele = w.alt;
        }
        p.sym = navlink::sym_text(w.symbol);
        if (device_has_time && w.has_time_field && w.time != 0) {
            p.has_time = true;
            p.time = w.time;
        }
        out.push_back(std::move(p));
    }
    if (left_out) *left_out = left;
    return out;
}

/* ------------------------------------------------------------------------------------------------ focus */

int ring_step(int cur, int n, bool forward, const std::vector<bool> &off)
{
    if (n <= 0) return -1;
    int at = cur < 0 || cur >= n ? (forward ? -1 : 0) : cur;
    for (int k = 0; k < n; ++k) {
        at = (at + (forward ? 1 : n - 1)) % n;
        if (at >= static_cast<int>(off.size()) || !off[static_cast<std::size_t>(at)]) return at;
    }
    return cur;
}

} // namespace t114
} // namespace atlas
