/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.4.0 (P2d): the Sound input chooser and the Microphone page of VhsApp (canvas CC9A4LBJQ4cg8HmTc5kxjq, boards 4a, 4b, 5a, 5b).
 *
 * Sound input (Settings > Sound input, title "Sound input"): radio rows in the Format page's look, "Camera microphone" first with the
 * Default mark (absent when the camera has no microphone: the first capture card carries it), the other capture cards, Bluetooth
 * headsets (Cassette's words: "Bluetooth headset - speech quality", 16 kHz; "The headset microphone is off" dimmed), No sound; under
 * the list Cassette's note and the call-mode line. One tap or Enter picks a row and goes back.
 *
 * Microphone (Settings > Microphone): the meter at the top (the page opens the microphone while it shows and closes it when you
 * leave), Input level 0 to 100 % in steps of 5, Soft gain 0 to +24 dB in steps of 1, then the switches Mic mute, Low cut 80 Hz and
 * Limiter. A Stepper row has a minus and a plus button; on the keys Left and Right step the selected row, Enter or Space flips a
 * switch, Up and Down move, Esc goes back.
 */
#include "vhs_app.hpp"

#include "cp0_ui_metrics_lvgl.h"
#include "input_keys.h"

#include <algorithm>
#include <cstdio>

namespace vhs {
namespace ui {

void VhsApp::open_sound()
{
    if (view_ != View::Settings) return;
    ctl_->bt_refresh(); /* the headsets the sound server lists now, and the paired ones that are off */
    std::vector<PageRow> rows;
    bool network = false;
    std::string net_rate = "16 kHz";
    for (const SoundChoice &c : ctl_->sound_choices()) {
        if (c.network) {
            network = true;
            const std::size_t dot = c.trail.find(kNetSep);
            if (dot != std::string::npos && dot > 0) net_rate = c.trail.substr(0, dot); /* "16 kHz" (the camera's /info) */
        }
        PageRow r;
        r.kind = PageRow::Radio;
        r.id = c.id;
        r.label = c.label;
        r.detail = c.detail;
        r.value = c.trail;
        r.chosen = c.chosen;
        r.is_default = c.is_default;
        r.dimmed = c.dimmed;
        rows.push_back(r);
    }
    std::vector<std::string> note;
    if (network) { /* 0.9.0 (066 V8, the owner's mockup screen 8): a network camera's microphone */
        note.push_back("The camera sends its sound with the picture, so they stay in step.");
        note.push_back("Sound is mono, " + net_rate + ": fine for speech and room sound.");
    }
    if (ctl_->bt_listed()) { /* Cassette's line, exact, and the call-mode line of the canvas */
        note.push_back("Bluetooth headsets record speech quality (16 kHz)");
        note.push_back("The headset switches to call mode while VHS records.");
    }
    settings_->show(false);
    view_ = View::SoundPick;
    sound_->set_footer(note);
    sound_->set_rows(rows);
    sound_->show(true);
    page_->set_title({"Sound input"});
    later([] {});
    std::fprintf(stderr, "[vhs] sound input: page opened (%zu rows)\n", rows.size());
}

void VhsApp::close_sound()
{
    if (view_ != View::SoundPick) return;
    sound_->show(false);
    view_ = View::Settings;
    settings_->set_rows(settings_rows());
    settings_->show(true);
    page_->set_title({"Settings"});
}

void VhsApp::sound_choose(const std::string &id)
{
    if (guard_ || view_ != View::SoundPick) return;
    ctl_->set_sound_input(id); /* one tap picks it and goes back */
    close_sound();
}

namespace {

std::string gain_text(int db)
{
    return db > 0 ? "+" + std::to_string(db) + " dB" : "0 dB";
}

} // namespace

std::vector<PageRow> VhsApp::mic_rows() const
{
    const MicView v = ctl_->mic_view();
    std::vector<PageRow> rows;
    PageRow lv;
    lv.id = "level";
    lv.label = "Input level";
    if (v.level_ok) {
        lv.kind = PageRow::Stepper;
        lv.value = std::to_string(v.level) + " %";
    } else { /* a headset has no hardware level, nor has a card without the control: greyed */
        lv.kind = PageRow::Item;
        lv.mark = PageRow::None;
        lv.value = "Not applicable";
        lv.dimmed = true;
    }
    rows.push_back(lv);
    PageRow g;
    g.kind = PageRow::Stepper;
    g.id = "gain";
    g.label = "Soft gain";
    g.value = gain_text(v.gain_db);
    rows.push_back(g);
    auto sw = [&rows](const char *id, const char *label, bool on) {
        PageRow r;
        r.kind = PageRow::Switch;
        r.id = id;
        r.label = label;
        r.on = on;
        rows.push_back(r);
    };
    sw("mute", "Mic mute", v.mute);
    sw("lowcut", "Low cut 80 Hz", v.low_cut);
    sw("limiter", "Limiter", v.limiter);
    return rows;
}

void VhsApp::open_mic()
{
    if (view_ != View::Settings) return;
    settings_->show(false);
    view_ = View::Mic;
    ctl_->mic_open(); /* the microphone is open while the page shows: the meter, and the level to set */
    const int bar_h = std::max(10, static_cast<int>(18 * fgeo_.u));
    const int label_px = ltxt_.small_px; /* TARGET and PEAK: the CAPTION size, 14 px at least (D-53) */
    const int pad = std::max(4, static_cast<int>(8 * fgeo_.u));
    const int block_h = MeterView::needed_height(bar_h, label_px, true) + 2 * pad;
    mic_->set_rows(mic_rows(), block_h);
    const Rect hr = mic_->header_rect();
    mic_meter_->place(Rect{hr.x + pad, hr.y + pad, hr.w - 2 * pad, hr.h - 2 * pad}, bar_h, label_px, true);
    mic_meter_->show(true);
    mic_->show(true);
    page_->set_title({"Microphone"});
    later([] {});
    std::fprintf(stderr, "[vhs] microphone: page opened\n");
}

void VhsApp::close_mic()
{
    if (view_ != View::Mic) return;
    mic_meter_->show(false);
    mic_->show(false);
    ctl_->mic_close(); /* the microphone closes when you leave */
    view_ = View::Settings;
    settings_->set_rows(settings_rows());
    settings_->show(true);
    page_->set_title({"Settings"});
}

void VhsApp::mic_activate(const std::string &id)
{
    if (guard_ || view_ != View::Mic) return;
    const MicView v = ctl_->mic_view();
    if (id == "level-") ctl_->mic_step_level(-1);
    else if (id == "level+") ctl_->mic_step_level(1);
    else if (id == "gain-") ctl_->mic_set_gain(v.gain_db - 1);
    else if (id == "gain+") ctl_->mic_set_gain(v.gain_db + 1);
    else if (id == "mute") ctl_->mic_set_mute(!v.mute);
    else if (id == "lowcut") ctl_->mic_set_low_cut(!v.low_cut);
    else if (id == "limiter") ctl_->mic_set_limiter(!v.limiter);
    mic_->update_rows(mic_rows());
    mic_meter_->set(ctl_->mic_view().meter, ctl_->mic_view().mute);
}

void VhsApp::mic_key(std::uint32_t code)
{
    if (guard_) return;
    const std::vector<PageRow> &rows = mic_->rows();
    const int sel = mic_->selected();
    const bool stepper = sel >= 0 && sel < static_cast<int>(rows.size()) && rows[static_cast<std::size_t>(sel)].kind == PageRow::Stepper;
    const std::string id = sel >= 0 && sel < static_cast<int>(rows.size()) ? rows[static_cast<std::size_t>(sel)].id : std::string();
    if (code == KEY_UP) mic_->move(-1);
    else if (code == KEY_DOWN) mic_->move(1);
    else if (code == KEY_LEFT && stepper) mic_activate(id + "-");
    else if (code == KEY_RIGHT && stepper) mic_activate(id + "+");
    else if (code == KEY_LEFT) later([this] { close_mic(); });
    else if (code == KEY_ENTER || code == KEY_KPENTER || code == KEY_RIGHT || code == KEY_SPACE) mic_->act_selected();
}

} // namespace ui
} // namespace vhs
