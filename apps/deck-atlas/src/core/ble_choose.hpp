/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas: what the Device page (Settings > GPS receiver > Device) shows, as data: the paired devices that send a position,
 * the chosen one marked, a None row, and the text that says what to do (or why there is nothing to choose). Pure: the UI turns
 * the rows into list rows (atlas_ble_pages.cpp).
 *
 * A None row is there whenever a device is chosen, in every state (Bluetooth off, none on the board, not paired any more), so a
 * chosen device can always be cleared; with nothing chosen and nothing to choose there is no row at all.
 */
#pragma once

#include "ble_types.hpp"
#include "settings.hpp"

#include <string>
#include <vector>

namespace atlas {

struct ChooseRow {
    enum class Tone { Normal, Ok, Warn, Muted };
    std::string label, value;
    Tone tone = Tone::Normal;
};

struct ChooseModel {
    std::vector<ChooseRow> rows;           /* the device rows, then None; no section row */
    std::vector<std::string> ids, names;   /* per row: its address ("" = None) and name */
    std::string head, text, sig;           /* the text under the list: an optional heading and the words */
    bool warn = false;                     /* the text is a warning (amber) */
};

extern const char *const kChooseSection;   /* "Paired devices" */
extern const char *const kInUse;           /* "In use" */

/* not_paired: the link says the key no longer fits (BlueZ may still list the device). */
ChooseModel choose_model(const ble::BleSnapshot &snap, const Settings &st, bool not_paired);

} // namespace atlas
