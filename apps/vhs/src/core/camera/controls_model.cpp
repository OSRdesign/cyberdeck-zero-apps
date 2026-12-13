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

/* A value for one of the other controls: a number on its range and step, a switch 0 / 1, a menu value the camera lists (ok false
 * otherwise). */
int extra_fit(const ExtraCtl &e, int v, bool &ok)
{
    ok = true;
    switch (e.kind) {
    case ExtraKind::Number: return snap(v, e.q.min, e.q.max, e.q.step, e.q.min);
    case ExtraKind::Switch: return v != 0 ? 1 : 0;
    case ExtraKind::Menu:
        for (const MenuEntry &m : e.menu)
            if (m.value == v) return v;
        ok = false;
        return v;
    }
    ok = false;
    return v;
}

} // namespace

int extra_small_step(const CtlQuery &q)
{
    const long long range = static_cast<long long>(q.max) - q.min;
    const int st = std::max(1, q.step);
    long long n = 1;
    for (long long base = 1; base <= 1000000000LL; base *= 10) {
        bool done = false;
        for (int m : {1, 2, 5}) {
            n = base * m;
            if (range / n <= 64) {
                done = true;
                break;
            }
        }
        if (done) break;
    }
    const long long s = std::max<long long>(st, (n + st - 1) / st * st);
    return static_cast<int>(std::min<long long>(s, 1 << 30));
}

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
    /* 0.6.0: the other controls, the automatic switches first */
    auto after = [&](std::uint32_t cid) {
        auto it = s.extra.find(cid);
        if (it != s.extra.end()) return it->second;
        const ExtraCtl *e = caps.find_extra(cid);
        return e ? e->q.value : 0;
    };
    for (int pass = 0; pass < 2; ++pass) {
        for (const auto &kv : s.extra) {
            if (extra_is_auto(kv.first) != (pass == 0)) continue;
            const ExtraCtl *e = caps.find_extra(kv.first);
            if (!e) continue;
            const std::uint32_t a = pass == 1 ? extra_auto_of(kv.first) : 0;
            if (a && caps.find_extra(a) && after(a) != 0) continue; /* its switch stays on: the camera ignores the value */
            bool ok = true;
            const int v = extra_fit(*e, kv.second, ok);
            if (ok) w.push_back({kv.first, v});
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
        else if (const std::uint32_t cid = extra_cid_of_key(k)) out.extra[cid] = n;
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
    xnow_.clear();
    xuser_.clear();
    for (const ExtraCtl &e : caps.extra) xnow_[e.cid] = e.q.value;
    if (saved) {
        for (const auto &kv : saved->extra) {
            const ExtraCtl *e = caps.find_extra(kv.first);
            if (!e) continue;
            bool ok = true;
            const int v = extra_fit(*e, kv.second, ok);
            if (!ok) continue;
            xnow_[kv.first] = v;
            xuser_[kv.first] = v;
        }
    }
    build_extra_rows();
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
    for (const ExtraCtl &e : caps.extra)
        if (!xuser_.count(e.cid)) xnow_[e.cid] = e.q.value;
    build_extra_rows();
}

void ControlsModel::build_extra_rows()
{
    std::vector<const ExtraCtl *> list;
    for (const ExtraCtl &e : caps_.extra) {
        /* a switch that governs a number shown is that number's Auto, not a row */
        if (e.kind == ExtraKind::Switch && extra_is_auto(e.cid)) {
            bool governs = false;
            for (const ExtraCtl &m : caps_.extra)
                governs = governs || (m.kind == ExtraKind::Number && extra_auto_of(m.cid) == e.cid);
            if (governs) continue;
        }
        list.push_back(&e);
    }
    std::stable_sort(list.begin(), list.end(), [](const ExtraCtl *a, const ExtraCtl *b) {
        const int ra = extra_rank(a->cid), rb = extra_rank(b->cid);
        return ra != rb ? ra < rb : a->cid < b->cid;
    });
    const int room = std::max(0, kMaxControlRows - static_cast<int>(rows().size()));
    xrows_.clear();
    x_left_out_ = 0;
    for (const ExtraCtl *e : list) {
        if (static_cast<int>(xrows_.size()) >= room) {
            ++x_left_out_;
            continue;
        }
        ExtraRow r;
        r.cid = e->cid;
        r.kind = e->kind;
        r.label = extra_label(*e);
        if (e->kind == ExtraKind::Number) {
            const std::uint32_t a = extra_auto_of(e->cid);
            const ExtraCtl *ac = a ? caps_.find_extra(a) : nullptr;
            if (ac && ac->kind == ExtraKind::Switch) r.auto_cid = a;
        }
        xrows_.push_back(r);
    }
}

int ControlsModel::xnow(std::uint32_t cid) const
{
    auto it = xnow_.find(cid);
    if (it != xnow_.end()) return it->second;
    const ExtraCtl *e = caps_.find_extra(cid);
    return e ? e->q.value : 0;
}

const ControlsModel::ExtraRow *ControlsModel::extra_row(std::uint32_t cid) const
{
    for (const ExtraRow &r : xrows_)
        if (r.cid == cid) return &r;
    return nullptr;
}

bool ControlsModel::extra_has_auto(std::uint32_t cid) const
{
    const ExtraRow *r = extra_row(cid);
    return r && r->auto_cid != 0;
}

bool ControlsModel::extra_auto_on(std::uint32_t cid) const
{
    const ExtraRow *r = extra_row(cid);
    return r && r->auto_cid != 0 && xnow(r->auto_cid) != 0;
}

int ControlsModel::extra_value(std::uint32_t cid) const
{
    /* a greyed number that is not on its own Auto (Gain while an Exposure stop drives it, a value the camera marks inactive) shows
     * what the camera holds, not the number kept for when it is live again (0.6.0 release, board test: "Gain 0" while the camera was
     * at 255) */
    const ExtraRow *r = extra_row(cid);
    const ExtraCtl *e = caps_.find_extra(cid);
    if (r && e && r->kind == ExtraKind::Number && extra_inactive(cid) && !extra_auto_on(cid)) return e->q.value;
    return xnow(cid);
}

bool ControlsModel::extra_inactive(std::uint32_t cid) const
{
    const ExtraRow *r = extra_row(cid);
    const ExtraCtl *e = caps_.find_extra(cid);
    if (!r || !e) return true;
    if (cid == kCidGainCtl && exposure_ok_ && exposure_ != 0) return true; /* the stops drive the gain (exposure.hpp) */
    if (r->auto_cid) return xnow(r->auto_cid) != 0; /* the switch is the control's own word, at once */
    return e->q.inactive;
}

bool ControlsModel::extra_row_dimmed(std::uint32_t cid) const
{
    const ExtraRow *r = extra_row(cid);
    if (!r) return true;
    if (r->auto_cid) return false; /* its page has the Auto switch */
    return extra_inactive(cid);
}

std::string ControlsModel::extra_value_text(std::uint32_t cid) const
{
    const ExtraRow *r = extra_row(cid);
    const ExtraCtl *e = caps_.find_extra(cid);
    if (!r || !e) return "";
    const int v = xnow(cid);
    switch (r->kind) {
    case ExtraKind::Number: return extra_auto_on(cid) ? "Auto" : std::to_string(extra_value(cid));
    case ExtraKind::Switch: return v ? "On" : "Off";
    case ExtraKind::Menu:
        for (const MenuEntry &m : e->menu)
            if (m.value == v) return m.name;
        return std::to_string(v);
    }
    return "";
}

ControlsModel::Range ControlsModel::extra_range(std::uint32_t cid) const
{
    const ExtraCtl *e = caps_.find_extra(cid);
    if (!e) return {};
    return {e->q.min, e->q.max};
}

std::string ControlsModel::extra_range_text(std::uint32_t cid) const
{
    const ExtraCtl *e = caps_.find_extra(cid);
    if (!e || e->kind != ExtraKind::Number) return "";
    return std::to_string(e->q.min) + " to " + std::to_string(e->q.max) + ", camera default " + std::to_string(e->q.def);
}

std::vector<int> ControlsModel::extra_deltas(std::uint32_t cid) const
{
    const ExtraCtl *e = caps_.find_extra(cid);
    if (!e || e->kind != ExtraKind::Number || !extra_row(cid)) return {};
    const int s = extra_small_step(e->q);
    return {-s, s};
}

int ControlsModel::extra_big_step(std::uint32_t cid) const
{
    const ExtraCtl *e = caps_.find_extra(cid);
    if (!e || e->kind != ExtraKind::Number) return 0;
    const long long b = 5LL * extra_small_step(e->q);
    return static_cast<int>(std::min<long long>(b, 1 << 30));
}

bool ControlsModel::extra_at_min(std::uint32_t cid) const
{
    const ExtraCtl *e = caps_.find_extra(cid);
    return e && e->kind == ExtraKind::Number && xnow(cid) <= e->q.min;
}

bool ControlsModel::extra_at_max(std::uint32_t cid) const
{
    const ExtraCtl *e = caps_.find_extra(cid);
    return e && e->kind == ExtraKind::Number && xnow(cid) >= e->q.max;
}

std::vector<MenuEntry> ControlsModel::extra_menu(std::uint32_t cid) const
{
    const ExtraCtl *e = caps_.find_extra(cid);
    return e && e->kind == ExtraKind::Menu ? e->menu : std::vector<MenuEntry>();
}

std::vector<CtlWrite> ControlsModel::extra_step(std::uint32_t cid, int delta)
{
    std::vector<CtlWrite> w;
    const ExtraRow *r = extra_row(cid);
    const ExtraCtl *e = caps_.find_extra(cid);
    if (!r || !e || r->kind != ExtraKind::Number || delta == 0 || extra_inactive(cid)) return w;
    const long long want = static_cast<long long>(xnow(cid)) + delta;
    const int clamped = static_cast<int>(std::max<long long>(e->q.min, std::min<long long>(e->q.max, want)));
    const int v = snap(clamped, e->q.min, e->q.max, e->q.step, e->q.min);
    if (v == xnow(cid)) return w;
    xnow_[cid] = v;
    xuser_[cid] = v;
    w.push_back({cid, v});
    return w;
}

std::vector<CtlWrite> ControlsModel::extra_set_auto(std::uint32_t cid, bool on)
{
    std::vector<CtlWrite> w;
    const ExtraRow *r = extra_row(cid);
    const ExtraCtl *e = caps_.find_extra(cid);
    if (!r || !e || !r->auto_cid || on == extra_auto_on(cid)) return w;
    const std::uint32_t a = r->auto_cid;
    xnow_[a] = on ? 1 : 0;
    xuser_[a] = on ? 1 : 0;
    w.push_back({a, on ? 1 : 0});
    if (!on) { /* manual: the value the user last set (else the camera's) goes back in, so the picture does not jump */
        const int v = snap(std::max(e->q.min, std::min(e->q.max, xnow(cid))), e->q.min, e->q.max, e->q.step, e->q.min);
        xnow_[cid] = v;
        xuser_[cid] = v;
        w.push_back({cid, v});
    }
    return w;
}

std::vector<CtlWrite> ControlsModel::extra_set(std::uint32_t cid, int value)
{
    std::vector<CtlWrite> w;
    const ExtraRow *r = extra_row(cid);
    const ExtraCtl *e = caps_.find_extra(cid);
    if (!r || !e || r->kind == ExtraKind::Number || extra_inactive(cid)) return w;
    bool ok = true;
    const int v = extra_fit(*e, value, ok);
    if (!ok || v == xnow(cid)) return w;
    xnow_[cid] = v;
    xuser_[cid] = v;
    w.push_back({cid, v});
    return w;
}

std::vector<CtlWrite> ControlsModel::extra_reset(std::uint32_t cid)
{
    std::vector<CtlWrite> w;
    const ExtraRow *r = extra_row(cid);
    const ExtraCtl *e = caps_.find_extra(cid);
    if (!r || !e) return w;
    bool ok = true;
    const int def = extra_fit(*e, e->q.def, ok);
    if (r->auto_cid) {
        /* the value first (the camera still takes it while it is manual), then the switch back to its default */
        const ExtraCtl *ac = caps_.find_extra(r->auto_cid);
        const bool manual_now = !extra_auto_on(cid);
        if (ok && manual_now && !(cid == kCidGainCtl && exposure_ok_ && exposure_ != 0)) w.push_back({cid, def});
        if (ok) xnow_[cid] = def;
        xuser_.erase(cid);
        if (ac) {
            const int adef = ac->q.def != 0 ? 1 : 0;
            w.push_back({r->auto_cid, adef});
            xnow_[r->auto_cid] = adef;
            xuser_.erase(r->auto_cid);
        }
        return w;
    }
    const bool greyed = extra_inactive(cid);
    xuser_.erase(cid);
    if (!ok) return w;
    if (!greyed) w.push_back({cid, def}); /* a greyed control refuses writes: what it holds is read again */
    xnow_[cid] = greyed ? e->q.value : def;
    return w;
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
    return available(CtlId::Exposure) || available(CtlId::WhiteBalance) || available(CtlId::Zoom) || available(CtlId::PowerLine) ||
           !xrows_.empty();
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
    const std::vector<ExtraRow> rows = xrows_; /* 0.6.0: the other controls too */
    for (const ExtraRow &r : rows) {
        std::vector<CtlWrite> w = extra_reset(r.cid);
        all.insert(all.end(), w.begin(), w.end());
    }
    xuser_.clear(); /* a change of a control the cap left out goes too */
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
    /* 0.6.0: the other controls the user set off their camera default; a value under an automatic switch only while it is manual */
    for (const auto &kv : xuser_) {
        const ExtraCtl *e = caps_.find_extra(kv.first);
        if (!e) continue;
        bool ok = true;
        const int def = extra_fit(*e, e->q.def, ok);
        if (ok && kv.second == def) continue;
        const std::uint32_t a = extra_auto_of(kv.first);
        if (a && caps_.find_extra(a) && xnow(a) != 0) continue;
        s.extra[kv.first] = kv.second;
    }
    return s;
}

} // namespace vhs
