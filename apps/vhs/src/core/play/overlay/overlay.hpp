/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.3.0 (P2b): the pure rules of full-screen playback (plan 8.1, ruling R-7), LVGL-free and unit-tested with fake clocks.
 *
 *   PlayForm / FormState  windowed or full screen, and what Esc does in each: Esc and Close leave full screen (back to the
 *                         windowed page, never to the scenes list), the next Esc closes the movie (the scenes list).
 *   OverlayTimer          when the overlay shows: from any tap or key for 3 s while playing, always while paused (or while
 *                         something else holds it, a notice); a change of the system volume (status.state) shows it too, and
 *                         the volume group reads the system level for 2 s.
 *   DoubleTap             two taps close in time and place (the double tap that enters full screen).
 *   seek_clamped          the key seeks' target: from the position, by a step, inside the movie.
 */
#pragma once

#include <cstdint>

namespace vhs {

enum class PlayForm { Windowed, Full };
enum class EscAction { LeaveFull, ClosePlayback };

class FormState {
public:
    PlayForm form() const { return form_; }
    bool full() const { return form_ == PlayForm::Full; }
    /* Full screen is entered only where there is a picture to show (can: the movie opened). true when the form changed. */
    bool enter(bool can);
    bool leave();
    bool toggle(bool can) { return full() ? leave() : enter(can); }
    /* What Esc does now (the caller acts on it: leave() for LeaveFull). */
    EscAction esc() const { return full() ? EscAction::LeaveFull : EscAction::ClosePlayback; }
    void reset() { form_ = PlayForm::Windowed; }

private:
    PlayForm form_ = PlayForm::Windowed;
};

class OverlayTimer {
public:
    static constexpr std::int64_t kHideMs = 3000;   /* playing: hidden this long after the last tap or key */
    static constexpr std::int64_t kVolumeMs = 2000; /* the system level shown after a change of status.state */

    /* Full screen was entered: shown, the 3 s start now. */
    void reset(std::int64_t now) { input(now); }
    /* A tap or a key (any): shown, the 3 s start over. */
    void input(std::int64_t now)
    {
        seen_ = true;
        last_ = now;
    }
    /* Paused, ended or a notice up: always shown. The moment it lets go counts as an input (the 3 s start there). */
    void set_hold(bool hold, std::int64_t now)
    {
        if (hold_ && !hold) input(now);
        hold_ = hold;
    }
    /* status.state's volume or mute changed (the launcher acted on a volume key): an input, and the level shows 2 s. */
    void volume_event(std::int64_t now)
    {
        input(now);
        vol_at_ = now;
    }
    bool visible(std::int64_t now) const { return hold_ || (seen_ && now - last_ < kHideMs); }
    bool volume_flash(std::int64_t now) const { return vol_at_ >= 0 && now - vol_at_ < kVolumeMs; }
    bool holding() const { return hold_; }
    /* When a playing overlay goes away (the last input + 3 s); -1 while held or never shown. */
    std::int64_t hides_at() const { return hold_ || !seen_ ? -1 : last_ + kHideMs; }

private:
    bool seen_ = false, hold_ = false;
    std::int64_t last_ = 0, vol_at_ = -1;
};

class DoubleTap {
public:
    static constexpr std::int64_t kWindowMs = 350;
    explicit DoubleTap(int slop_px = 30) : slop_(slop_px) {}
    void set_slop(int px) { slop_ = px > 0 ? px : 1; }
    /* A tap at (x, y) at now: true when it is the second of a double tap (the pair is then used up). */
    bool tap(std::int64_t now, int x, int y);
    void reset() { have_ = false; }

private:
    int slop_;
    bool have_ = false;
    std::int64_t at_ = 0;
    int x_ = 0, y_ = 0;
};

/* The target of a key seek: pos + delta, inside the movie (0 .. duration - 1; no duration known: 0 and up). */
std::int64_t seek_clamped(std::int64_t pos_ms, std::int64_t delta_ms, std::int64_t duration_ms);

} // namespace vhs
