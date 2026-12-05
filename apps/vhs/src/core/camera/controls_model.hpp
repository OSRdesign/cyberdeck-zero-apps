/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.4.0 (P2c): the model behind the Camera controls page. Pure and LVGL-free (unit-tested without a camera: the fake
 * V4L2 backend feeds it through basic_controls.hpp).
 *
 * The four controls, in the order of the page: Exposure (the stops of exposure.hpp: -2 .. +2, Auto in the middle, no Auto
 * switch), White balance (white_balance_temperature in Kelvin with its Auto switch), Zoom (a percent, 100 and up, only on a
 * camera that really has it) and Power line (a pick list: 50 Hz, 60 Hz, Off, and Auto when the camera lists it). A control the
 * camera does not have is absent: not in rows(), not written. A control the camera marks inactive (white balance while its
 * Auto is on) is greyed: its buttons do nothing.
 *
 * What is saved is what the user changed, per camera (camera_store.hpp): a value equal to the camera's own default is not
 * saved ("only when changed"), so a camera nobody touched has no entry and the Settings row reads Default. Every step is
 * applied at once (the writes come back as CtlWrite lists for the capture thread) and the page keeps no Set button.
 */
#pragma once

#include "basic_controls.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace vhs {

/* The user's changes of one camera (what cameras.json holds under the camera's key). */
struct SavedControls {
    std::optional<bool> wb_auto;  /* only false is ever saved (the camera's default is automatic) */
    std::optional<int> wb_k;      /* white balance temperature (Kelvin) */
    std::optional<int> zoom;      /* percent */
    std::optional<int> power;     /* power_line_frequency menu value */
    std::optional<int> exposure;  /* stops, -2 .. +2 (never 0) */
    bool empty() const { return !wb_auto && !wb_k && !zoom && !power && !exposure; }
    bool operator==(const SavedControls &o) const
    {
        return wb_auto == o.wb_auto && wb_k == o.wb_k && zoom == o.zoom && power == o.power && exposure == o.exposure;
    }
    bool operator!=(const SavedControls &o) const { return !(*this == o); }
};

/* The White balance range of the plan (owner, 2026-12-03); what is shown and stepped is this intersected with the camera's range. */
constexpr int kWbPlanLo = 2300, kWbPlanHi = 6500;

struct CtlWrite {
    std::uint32_t cid = 0;
    int value = 0;
};

/* The writes that bring a camera to `s` (its controls forgotten by a re-enumeration): white balance (the automatic switch
 * first, then the temperature when it is manual), zoom, power line; values clamped to the camera's ranges and steps; a control
 * the camera does not have is skipped. The exposure stop is not here (the feedback loop of exposure.hpp applies it). */
std::vector<CtlWrite> writes_for(const SavedControls &s, const BasicControls &caps);

/* The scenes' stand-in for a camera's saved changes (VHS_FAKE_CAMCTL): "wb_auto=0,wb_k=3200,zoom=150,power=2,exposure=1"; false when a
 * word is not understood (the rest is still parsed). */
bool parse_saved_controls(const std::string &list, SavedControls &out);

/* The rows' ids; kCtlCount of them. */
enum class CtlId { Exposure = 0, WhiteBalance = 1, Zoom = 2, PowerLine = 3 };

class ControlsModel {
public:
    /* The camera in use: what it offers and what it holds now; exposure_ok: the camera does the exposure stops. The user's
     * saved changes (null: none) become the values shown. */
    void configure(const BasicControls &caps, bool exposure_ok, const SavedControls *saved);
    /* The camera's answer after a write (the inactive flags and ranges): the values the user set stay. */
    void refresh(const BasicControls &caps);

    bool available(CtlId id) const;
    bool any() const;
    std::vector<CtlId> rows() const; /* the available ones, in page order */
    static const char *label(CtlId id);   /* "Exposure", "White balance", "Zoom", "Power line" */
    std::string value_text(CtlId id) const; /* "Auto", "4600 K", "100 %", "50 Hz", "+1" */
    std::string edit_value_text(CtlId id) const; /* the big number of the edit page: White balance "4600 K" even in Auto */
    bool inactive(CtlId id) const;          /* greyed: its buttons do nothing */

    /* The edit page. */
    struct Range {
        int lo = 0, hi = 0;
    };
    Range range(CtlId id) const;
    std::string range_text(CtlId id) const;       /* "2300 to 6500 K", "100 to 400 %", "-2 to +2" */
    std::vector<int> deltas(CtlId id) const;      /* the buttons' steps: {-500, -100, 100, 500} K, {-50, -10, 10, 50} %, {-1, 1} stops */
    static std::string delta_text(CtlId id, int delta); /* "-500", "+100" ("+1" for a stop) */
    bool has_auto_switch(CtlId id) const;         /* White balance, on a camera with the switch */
    bool auto_on(CtlId id) const;
    int value(CtlId id) const;                    /* the number now (K, %, stops; Power line: the menu value) */
    bool at_min(CtlId id) const;
    bool at_max(CtlId id) const;

    /* Changes: the writes to make now (empty: nothing changed, a greyed control, or a value already at the end). Exposure is
     * the controller's: exposure_changed() records its stop. */
    std::vector<CtlWrite> step(CtlId id, int delta);
    std::vector<CtlWrite> set_auto(bool on);
    std::vector<CtlWrite> set_power(int menu_value);
    void exposure_changed(int stop);
    /* Default of one control, and of all: the writes, and the user's change forgotten. Exposure comes back as Auto (stop 0):
     * the controller applies it. */
    std::vector<CtlWrite> reset(CtlId id);
    std::vector<CtlWrite> reset_all();

    /* The pick list of Power line: the menu values the camera lists (50 Hz, 60 Hz, Off, Auto) and their words. */
    std::vector<int> power_choices() const { return caps_.power_choices(); }
    static std::string power_text(int menu_value); /* "50 Hz", "60 Hz", "Off", "Auto" */

    /* What the user changed (a value equal to the camera's default is dropped). */
    SavedControls saved() const;
    bool changed() const { return !saved().empty(); }
    const BasicControls &caps() const { return caps_; }

private:
    BasicControls caps_;
    bool exposure_ok_ = false;
    int exposure_ = 0;
    /* now: what the camera holds (the saved value, or what it reported) */
    bool wb_auto_ = true;
    int wb_k_ = 0, zoom_ = 100, power_ = kPower50;
    /* the user's changes */
    std::optional<bool> u_wb_auto_;
    std::optional<int> u_wb_k_, u_zoom_, u_power_;
};

} // namespace vhs
