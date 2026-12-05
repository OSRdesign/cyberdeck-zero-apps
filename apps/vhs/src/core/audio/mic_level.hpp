/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.4.0 (P2d): the card's own capture level as a percent (Microphone page > Input level, 0 to 100 in steps of 5, no dB: owner,
 * 2026-12-03). Reduced from Cassette's Mixer (apps/cassette src/core/alsa/mixer.*): the capture level control is found by name among
 * the card's controls ("Mic Capture Volume", else "Capture Volume", else another writable "... Capture Volume") and read or written
 * through the AlsaApi seam; the percent is the position in the control's raw range (a dB scale is not assumed linear, so the
 * percent is of the steps, which is what the owner asked to see). Nothing is written unless set_percent() is called: a card's
 * level is left as found (plan 3.6), and the Microphone page shows "Not applicable" for a card without a control. The mic boost,
 * the auto gain and Cassette's sound-server path (pactl) are not taken over. LVGL-free.
 */
#pragma once

#include "alsa/alsa_api.hpp"

#include <string>

namespace vhs {

constexpr int kLevelStepPercent = 5;

class MicLevel {
public:
    /* mixer_dev: "hw:CARD=<id>" (alsa/card.hpp mixer_device). */
    MicLevel(AlsaApi &api, std::string mixer_dev) : api_(api), dev_(std::move(mixer_dev)) {}
    /* Finds the control; false when the card has none that can be written. */
    bool discover();
    bool has() const { return found_; }
    const std::string &control() const { return name_; }
    /* The level now, 0..100 (the position in the control's raw range, to a whole percent); -1 when it cannot be read. */
    int percent();
    /* The nearest raw step of the control to `pct` (clamped); 0, or a negative errno. `applied`: the percent actually set. */
    int set_percent(int pct, int *applied = nullptr);
    /* One press of minus (dir < 0) or plus (dir > 0): the level moves by 5 % or by one raw step of the control, whichever is more
     * (a card of 16 steps moves 6.7 % a press, so a press never lands on the value it left), clamped to the ends: a press is never
     * ignored away from an end and both ends are reached. 0, or a negative errno; `applied`: the percent now. */
    int step_level(int dir, int *applied = nullptr);
    /* The raw distance of one press for a control of lo..hi with step `step` (a multiple of the step, at least one step). */
    static long press_delta(long lo, long hi, long step);

    static int raw_to_percent(long raw, long lo, long hi);          /* 0..100 */
    static long percent_to_raw(int pct, long lo, long hi, long step); /* on the control's step grid */
    static int clamp_step(int pct);                                   /* 0..100 on the page's 5 % grid */

private:
    AlsaApi &api_;
    std::string dev_, name_;
    bool found_ = false;
    long lo_ = 0, hi_ = 0, step_ = 1;
};

} // namespace vhs
