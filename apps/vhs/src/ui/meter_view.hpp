/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.4.0 (P2d) UI: Cassette's level meter (canvas boards 5a, 5b, 6a to 6c): 15 bars over -40 to 0 dBFS (the first 12 green, then
 * two amber, the last red; lit by the period's sample peak), a white tick on the peak hold, the TARGET bracket under the bars from
 * -18 to -6 dBFS, and the PEAK lamp (red for a second after a sample at -1 dBFS) at the right. Cassette's scale numbers are not
 * drawn (canvas notes). A muted microphone is a dark meter: no bar, no tick, no lamp. The levels come from the processing chain
 * (audio/dsp/meter.hpp: what goes into the file). LVGL thread only.
 */
#pragma once

#include "core/audio/dsp/meter.hpp"
#include "core/live/convert.hpp"

#include "lvgl/lvgl.h"

#include <string>

namespace vhs {
namespace ui {

class MeterView {
public:
    static constexpr int kSteps = 15;
    explicit MeterView(lv_obj_t *parent);
    ~MeterView();
    MeterView(const MeterView &) = delete;
    MeterView &operator=(const MeterView &) = delete;

    /* The height a meter needs: bars, the bracket and (with_label) the TARGET caption. */
    static int needed_height(int bar_h, int label_px, bool with_label);
    /* Puts it in `area` (screen coordinates of the parent): the bars as high as bar_h, the width shared by 15 steps and the PEAK lamp. */
    void place(const Rect &area, int bar_h, int label_px, bool with_label);
    void set(const MeterSnapshot &m, bool muted);
    void show(bool on);
    bool shown() const { return shown_; }
    const Rect &area() const { return area_; }
    int lit() const { return lit_; }       /* test hook: the bars lit now */
    bool peak_lit() const { return peak_on_; }

private:
    lv_obj_t *parent_ = nullptr;
    lv_obj_t *bars_[kSteps] = {};
    lv_obj_t *dbg_ = nullptr; /* the scenes only (VHS_FAKE and VHS_DEBUG_METER): "meter N peak P muted M", the bars lit: the harness cannot read pixels */
    lv_obj_t *tick_ = nullptr, *bracket_ = nullptr, *target_ = nullptr, *peak_dot_ = nullptr, *peak_txt_ = nullptr;
    Rect area_;
    std::string dbg_text_;
    int led_w_ = 6, gap_ = 3, tick_w_ = 2, bar_h_ = 18, x0_ = 0;
    int lit_ = -1, hold_ = -1;
    bool peak_on_ = false, muted_ = false, shown_ = false, with_label_ = false;
};

} // namespace ui
} // namespace vhs
