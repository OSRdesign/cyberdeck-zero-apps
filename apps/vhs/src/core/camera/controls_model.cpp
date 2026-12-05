/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the Camera controls model (see controls_model.hpp).
 */
#include "controls_model.hpp"

#include "exposure.hpp"

#include <algorithm>
#include <cstdlib>

namespace vhs {

namespace {

int snap(int v, int lo, int hi, int step, int base)
{
    if (step > 1) v = base + ((v - base) + step / 2) / step * step;
    return std::max(lo, std::min(hi, v));
}

/* The White balance range VHS offers: the plan's 2300..6500 K intersected with the camera's own (a C270 says 0..10000); a camera
 * whose range does not meet it at all is offered its own. */
int wb_lo(const BasicControls &c)
{
    const int lo = std::max(c.wb_temp.min, kWbPlanLo), hi = std::min(c.wb_temp.max, kWbPlanHi);
    return lo <= hi ? lo : c.wb_temp.min;
}

int wb_hi(const BasicControls &c)
{
    const int lo = std::max(c.wb_temp.min, kWbPlanLo), hi = std::min(c.wb_temp.max, kWbPlanHi);
    return lo <= hi ? hi : c.wb_temp.max;
}

int wb_shown(const BasicControls &c)
{
    return std::max(wb_lo(c), std::min(wb_hi(c), c.wb_temp.value));
}

} // namespace

std::vector<CtlWrite> writes_for(const SavedControls &s, const BasicControls &caps)
{
    std::vector<CtlWrite> w;
    if (caps.has_wb()) {
        const bool manual = s.wb_auto.has_value() && !*s.wb_auto;
        if (caps.has_wb_auto() && s.wb_auto) w.push_back({kCidAutoWhiteBalance, *s.wb_auto ? 1 : 0});
        if (s.wb_k && (manual || !caps.has_wb_auto()))
            w.push_back({kCidWhiteBalanceTemperature, snap(*s.wb_k, wb_lo(caps), wb_hi(caps), caps.wb_temp.step, caps.wb_temp.min)});
    }
    if (caps.has_zoom() && s.zoom)
        w.push_back({kCidZoomAbsolute, snap(*s.zoom, caps.zoom.min, caps.zoom.max, caps.zoom.step, caps.zoom.min)});
    if (caps.has_power() && s.power) {
        for (int v : caps.power_choices())
            if (v == *s.power) {
                w.push_back({kCidPowerLineFrequency, v});
                break;
            }
    }
    return w;
}

bool parse_saved_controls(const std::string &list, SavedControls &out)
{
    bool ok = true;
    std::size_t i = 0;
    while (i <= list.size()) {
        std::size_t j = list.find(',', i);
        if (j == std::string::npos) j = list.size();
        const std::string w = list.substr(i, j - i);
        i = j + 1;
        if (w.empty()) continue;
        const std::size_t eq = w.find('=');
        const std::string k = w.substr(0, eq), v = eq == std::string::npos ? std::string() : w.substr(eq + 1);
        const int n = std::atoi(v.c_str());
        if (k == "wb_auto") out.wb_auto = n != 0;
        else if (k == "wb_k") out.wb_k = n;
        else if (k == "zoom") out.zoom = n;
        else if (k == "power") out.power = n;
        else if (k == "exposure" && n != 0) out.exposure = std::max(kStopMin, std::min(kStopMax, n));
        else ok = false;
    }
    return ok;
}

const char *ControlsModel::label(CtlId id)
{
    switch (id) {
    case CtlId::Exposure: return "Exposure";
    case CtlId::WhiteBalance: return "White balance";
    case CtlId::Zoom: return "Zoom";
    case CtlId::PowerLine: return "Power line";
    }
    return "";
}

std::string ControlsModel::power_text(int v)
{
    switch (v) {
    case kPower50: return "50 Hz";
    case kPower60: return "60 Hz";
    case kPowerOff: return "Off";
    case kPowerAuto: return "Auto";
    }
    return std::to_string(v);
}

void ControlsModel::configure(const BasicControls &caps, bool exposure_ok, const SavedControls *saved)
{
    caps_ = caps;
    exposure_ok_ = exposure_ok;
    exposure_ = 0;
    wb_auto_ = caps.has_wb_auto() ? caps.wb_auto.value != 0 : false;
    wb_k_ = wb_shown(caps);
    zoom_ = caps.zoom.present ? caps.zoom.value : 100;
    power_ = caps.power.value;
    u_wb_auto_.reset();
    u_wb_k_.reset();
    u_zoom_.reset();
    u_power_.reset();
    if (!saved) return;
    if (saved->exposure && exposure_ok) exposure_ = clamp_stop(*saved->exposure);
    if (caps.has_wb()) {
        if (saved->wb_auto && caps.has_wb_auto()) {
            wb_auto_ = *saved->wb_auto;
            u_wb_auto_ = wb_auto_;
        }
        if (saved->wb_k) {
            wb_k_ = snap(*saved->wb_k, wb_lo(caps), wb_hi(caps), caps.wb_temp.step, caps.wb_temp.min);
            u_wb_k_ = wb_k_;
        }
    }
    if (caps.has_zoom() && saved->zoom) {
        zoom_ = snap(*saved->zoom, caps.zoom.min, caps.zoom.max, caps.zoom.step, caps.zoom.min);
        u_zoom_ = zoom_;
    }
    if (caps.has_power() && saved->power) {
        for (int v : caps.power_choices())
            if (v == *saved->power) {
                power_ = v;
                u_power_ = v;
            }
    }
}

void ControlsModel::refresh(const BasicControls &caps)
{
    /* the ranges and the flags are the camera's; the numbers the user set are kept */
    const bool had_wb = caps_.has_wb();
    caps_ = caps;
    if (!had_wb && caps_.has_wb()) wb_k_ = wb_shown(caps);
    if (!u_wb_auto_ && caps.has_wb_auto()) wb_auto_ = caps.wb_auto.value != 0;
    if (!u_wb_k_ && caps.has_wb()) wb_k_ = wb_shown(caps);
    if (!u_zoom_ && caps.zoom.present) zoom_ = caps.zoom.value;
    if (!u_power_ && caps.power.present) power_ = caps.power.value;
}

bool ControlsModel::available(CtlId id) const
{
    switch (id) {
    case CtlId::Exposure: return exposure_ok_;
    case CtlId::WhiteBalance: return caps_.has_wb();
    case CtlId::Zoom: return caps_.has_zoom();
    case CtlId::PowerLine: return caps_.has_power();
    }
    return false;
}

bool ControlsModel::any() const
{
    return available(CtlId::Exposure) || available(CtlId::WhiteBalance) || available(CtlId::Zoom) || available(CtlId::PowerLine);
}

std::vector<CtlId> ControlsModel::rows() const
{
    std::vector<CtlId> r;
    for (CtlId id : {CtlId::Exposure, CtlId::WhiteBalance, CtlId::Zoom, CtlId::PowerLine})
        if (available(id)) r.push_back(id);
    return r;
}

bool ControlsModel::has_auto_switch(CtlId id) const
{
    return id == CtlId::WhiteBalance && caps_.has_wb_auto();
}

bool ControlsModel::auto_on(CtlId id) const
{
    return has_auto_switch(id) && wb_auto_;
}

std::string ControlsModel::value_text(CtlId id) const
{
    switch (id) {
    case CtlId::Exposure: return stop_text(exposure_);
    case CtlId::WhiteBalance: return auto_on(id) ? "Auto" : std::to_string(wb_k_) + " K";
    case CtlId::Zoom: return std::to_string(zoom_) + " %";
    case CtlId::PowerLine: return power_text(power_);
    }
    return "";
}

std::string ControlsModel::edit_value_text(CtlId id) const
{
    if (id == CtlId::WhiteBalance) return std::to_string(wb_k_) + " K";
    return value_text(id);
}

bool ControlsModel::inactive(CtlId id) const
{
    switch (id) {
    case CtlId::Exposure: return false;
    case CtlId::WhiteBalance: return has_auto_switch(id) ? wb_auto_ : caps_.wb_temp.inactive; /* the switch is the control's own word, at once */
    case CtlId::Zoom: return caps_.zoom.inactive;
    case CtlId::PowerLine: return caps_.power.inactive;
    }
    return false;
}

ControlsModel::Range ControlsModel::range(CtlId id) const
{
    switch (id) {
    case CtlId::Exposure: return {kStopMin, kStopMax};
    case CtlId::WhiteBalance: return {wb_lo(caps_), wb_hi(caps_)};
    case CtlId::Zoom: return {caps_.zoom.min, caps_.zoom.max};
    case CtlId::PowerLine: return {0, 3};
    }
    return {};
}

std::string ControlsModel::range_text(CtlId id) const
{
    const Range r = range(id);
    switch (id) {
    case CtlId::Exposure: return stop_text(r.lo) + " to " + stop_text(r.hi);
    case CtlId::WhiteBalance: return std::to_string(r.lo) + " to " + std::to_string(r.hi) + " K";
    case CtlId::Zoom: return std::to_string(r.lo) + " to " + std::to_string(r.hi) + " %";
    case CtlId::PowerLine: return "";
    }
    return "";
}

std::vector<int> ControlsModel::deltas(CtlId id) const
{
    switch (id) {
    case CtlId::Exposure: return {-1, 1};
    case CtlId::WhiteBalance: return {-500, -100, 100, 500};
    case CtlId::Zoom: return {-50, -10, 10, 50};
    case CtlId::PowerLine: return {};
    }
    return {};
}

std::string ControlsModel::delta_text(CtlId, int d)
{
    return (d > 0 ? "+" : "") + std::to_string(d);
}

int ControlsModel::value(CtlId id) const
{
    switch (id) {
    case CtlId::Exposure: return exposure_;
    case CtlId::WhiteBalance: return wb_k_;
    case CtlId::Zoom: return zoom_;
    case CtlId::PowerLine: return power_;
    }
    return 0;
}

bool ControlsModel::at_min(CtlId id) const
{
    return id == CtlId::PowerLine ? false : value(id) <= range(id).lo;
}

bool ControlsModel::at_max(CtlId id) const
{
    return id == CtlId::PowerLine ? false : value(id) >= range(id).hi;
}

std::vector<CtlWrite> ControlsModel::step(CtlId id, int delta)
{
    std::vector<CtlWrite> w;
    if (!available(id) || inactive(id) || delta == 0) return w;
    if (id == CtlId::WhiteBalance) {
        const int v = snap(wb_k_ + delta, wb_lo(caps_), wb_hi(caps_), caps_.wb_temp.step, caps_.wb_temp.min);
        if (v == wb_k_) return w;
        wb_k_ = v;
        u_wb_k_ = v;
        w.push_back({kCidWhiteBalanceTemperature, v});
    } else if (id == CtlId::Zoom) {
        const int v = snap(zoom_ + delta, caps_.zoom.min, caps_.zoom.max, caps_.zoom.step, caps_.zoom.min);
        if (v == zoom_) return w;
        zoom_ = v;
        u_zoom_ = v;
        w.push_back({kCidZoomAbsolute, v});
    }
    return w;
}

std::vector<CtlWrite> ControlsModel::set_auto(bool on)
{
    std::vector<CtlWrite> w;
    if (!has_auto_switch(CtlId::WhiteBalance) || on == wb_auto_) return w;
    wb_auto_ = on;
    u_wb_auto_ = on;
    w.push_back({kCidAutoWhiteBalance, on ? 1 : 0});
    if (!on) { /* manual: the temperature the user last set (else the camera's) goes back in, so the picture does not jump */
        const int v = snap(wb_k_, wb_lo(caps_), wb_hi(caps_), caps_.wb_temp.step, caps_.wb_temp.min);
        wb_k_ = v;
        w.push_back({kCidWhiteBalanceTemperature, v});
        u_wb_k_ = v;
    }
    return w;
}

std::vector<CtlWrite> ControlsModel::set_power(int v)
{
    std::vector<CtlWrite> w;
    if (!available(CtlId::PowerLine)) return w;
    bool ok = false;
    for (int c : caps_.power_choices()) ok = ok || c == v;
    if (!ok || v == power_) return w;
    power_ = v;
    u_power_ = v;
    w.push_back({kCidPowerLineFrequency, v});
    return w;
}

void ControlsModel::exposure_changed(int stop)
{
    exposure_ = clamp_stop(stop);
}

std::vector<CtlWrite> ControlsModel::reset(CtlId id)
{
    std::vector<CtlWrite> w;
    if (!available(id)) return w;
    switch (id) {
    case CtlId::Exposure: exposure_ = 0; break;
    case CtlId::WhiteBalance: {
        /* the temperature first (the camera still takes it while it is manual), then the switch back to its default */
        const bool manual_now = !caps_.has_wb_auto() || !wb_auto_;
        wb_k_ = snap(caps_.wb_temp.def, wb_lo(caps_), wb_hi(caps_), caps_.wb_temp.step, caps_.wb_temp.min);
        if (manual_now) w.push_back({kCidWhiteBalanceTemperature, wb_k_});
        if (caps_.has_wb_auto()) {
            wb_auto_ = caps_.wb_auto.def != 0;
            w.push_back({kCidAutoWhiteBalance, caps_.wb_auto.def});
        }
        u_wb_auto_.reset();
        u_wb_k_.reset();
        break;
    }
    case CtlId::Zoom:
        zoom_ = snap(caps_.zoom.def, caps_.zoom.min, caps_.zoom.max, caps_.zoom.step, caps_.zoom.min);
        w.push_back({kCidZoomAbsolute, zoom_});
        u_zoom_.reset();
        break;
    case CtlId::PowerLine:
        power_ = caps_.power.def;
        w.push_back({kCidPowerLineFrequency, power_});
        u_power_.reset();
        break;
    }
    return w;
}

std::vector<CtlWrite> ControlsModel::reset_all()
{
    std::vector<CtlWrite> all;
    for (CtlId id : rows()) {
        std::vector<CtlWrite> w = reset(id);
        all.insert(all.end(), w.begin(), w.end());
    }
    return all;
}

SavedControls ControlsModel::saved() const
{
    SavedControls s;
    if (exposure_ != 0 && exposure_ok_) s.exposure = exposure_;
    if (caps_.has_wb()) {
        const bool manual = has_auto_switch(CtlId::WhiteBalance) && !wb_auto_;
        /* only what the user set (the switch or the temperature): a camera found manual, left so by another program, writes nothing by itself */
        if (manual && (u_wb_auto_ || u_wb_k_)) s.wb_auto = false;
        /* the temperature counts when it is manual (a switch is there and off), or, on a camera without the switch, when the user
         * moved it off the camera's default */
        if (u_wb_k_ && manual) s.wb_k = *u_wb_k_;
        else if (u_wb_k_ && !caps_.has_wb_auto() && *u_wb_k_ != caps_.wb_temp.def) s.wb_k = *u_wb_k_;
    }
    if (caps_.has_zoom() && u_zoom_ && *u_zoom_ != caps_.zoom.def) s.zoom = *u_zoom_;
    if (caps_.has_power() && u_power_ && *u_power_ != caps_.power.def) s.power = *u_power_;
    return s;
}

} // namespace vhs
