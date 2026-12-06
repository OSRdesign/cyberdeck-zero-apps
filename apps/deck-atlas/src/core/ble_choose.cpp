/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas: the Device page's rows and words (see ble_choose.hpp).
 */
#include "ble_choose.hpp"

#include <algorithm>

namespace atlas {

const char *const kChooseSection = "Paired devices";
const char *const kInUse = "In use";

ChooseModel choose_model(const ble::BleSnapshot &snap, const Settings &st, bool not_paired)
{
    using Tone = ChooseRow::Tone;
    ChooseModel m;
    auto note = [&](const std::string &h, const std::string &t, bool warn) {
        m.head = h;
        m.text = t;
        m.warn = warn;
    };
    auto none_row = [&] {
        if (m.ids.empty() && st.gps_ble.empty()) return;
        m.rows.push_back(ChooseRow{"None", st.gps_ble.empty() ? kInUse : "", Tone::Ok});
        m.ids.push_back("");
        m.names.push_back("");
    };
    const std::string chosen_name = st.gps_ble_name.empty() ? std::string("Bluetooth GPS") : st.gps_ble_name;
    auto chosen_only = [&] {   /* the chosen device, when the list cannot be read: a row to see it and to clear it with None */
        if (st.gps_ble.empty()) return;
        m.rows.push_back(ChooseRow{chosen_name, "Chosen", Tone::Muted});
        m.ids.push_back(st.gps_ble);
        m.names.push_back(chosen_name);
    };
    if (!snap.started && snap.error.empty()) { /* the bus is being opened */
    } else if (!snap.started || (!snap.ready && !snap.error.empty())) {
        chosen_only();
        none_row();
        note("No Bluetooth on this board", "Use a USB GPS receiver instead. Set Source to Auto or USB.", true);
    } else if (!snap.ready) {
    } else if (!snap.powered) {
        chosen_only();
        none_row();
        note("Bluetooth is off", "Switch it on in the launcher: Settings > Bluetooth. Atlas never switches Bluetooth on by itself.", true);
    } else {
        std::vector<const ble::BleDevice *> list;
        for (const ble::BleDevice &d : snap.devices)
            if (ble::is_position_device(d)) list.push_back(&d);
        std::sort(list.begin(), list.end(),
                  [](const ble::BleDevice *a, const ble::BleDevice *b) { return ble::display_name(*a) < ble::display_name(*b); });
        bool chosen_listed = false;
        for (const ble::BleDevice *d : list) {
            const bool chosen = d->address == st.gps_ble;
            chosen_listed = chosen_listed || chosen;
            const bool gone = chosen && not_paired;   /* BlueZ still lists it, but its key no longer fits */
            /* the chosen row says "In use" while it is connected (short: the name of a device keeps its room), else "Chosen" */
            const std::string v = gone ? "Not paired" : chosen ? (d->connected ? kInUse : "Chosen") : d->connected ? "Connected" : "Not connected";
            m.rows.push_back(ChooseRow{ble::display_name(*d), v, gone ? Tone::Warn : d->connected ? Tone::Ok : chosen ? Tone::Normal : Tone::Muted});
            m.ids.push_back(d->address);
            m.names.push_back(ble::display_name(*d));
        }
        if (!st.gps_ble.empty() && (!chosen_listed || not_paired)) { /* chosen, and not paired (any more) */
            if (!chosen_listed) {
                m.rows.insert(m.rows.begin(), ChooseRow{chosen_name, "Not paired", Tone::Warn});
                m.ids.insert(m.ids.begin(), st.gps_ble);
                m.names.insert(m.names.begin(), chosen_name);
            }
            note(chosen_name + " is not paired any more", "Pair it again in the launcher: Settings > Bluetooth. Remove the old entry there first.", true);
        } else if (list.empty()) {
            note("No Bluetooth GPS found",
                 "Pair it first in the launcher: Settings > Bluetooth. Switch the GPS on and keep it close while you pair. Then come back here.", false);
        } else {
            note("", "To pair a new device, use Settings > Bluetooth in the launcher.", false);
        }
        none_row();
    }
    for (const ChooseRow &r : m.rows) m.sig += r.label + "|" + r.value + "|" + std::to_string(static_cast<int>(r.tone)) + ";";
    m.sig += m.head + "|" + m.text;
    return m;
}

} // namespace atlas
