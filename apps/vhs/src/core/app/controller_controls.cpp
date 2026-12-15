/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.4.0 (P2c): the Controller's part of the Camera controls pages (see controller.hpp). The model of each camera lives here
 * (camera/controls_model.hpp), is read from the camera when it opens (capture.hpp status().basic) or, while Settings shows and the
 * camera is released, by opening the node for QUERYCTRL and closing it again; a step goes to the capture thread (set_controls) and
 * to cameras.json at once; the saved ones are written to the camera again at every open (the capture thread's own call).
 */
#include "app/controller.hpp"

#include "camera/exposure.hpp"

#include <cstdio>

namespace vhs {

Controller::CamCtl *Controller::ctl_live()
{
    const CaptureStatus cam = pipe_->camera();
    if ((cam.state != CamState::Streaming && cam.state != CamState::Turned) || cam.key.empty()) return nullptr;
    auto it = camctl_.find(cam.key);
    return it == camctl_.end() ? nullptr : &it->second;
}

Controller::CamCtl *Controller::ctl_current()
{
    if (CamCtl *l = ctl_live()) return l;
    auto it = camctl_.find(store_.get().camera_id);
    if (!store_.get().camera_id.empty() && it != camctl_.end()) return &it->second;
    const CaptureStatus cam = pipe_->camera();
    it = camctl_.find(cam.key);
    if (!cam.key.empty() && it != camctl_.end()) return &it->second;
    if (camctl_.size() == 1) return &camctl_.begin()->second;
    return nullptr;
}

const Controller::CamCtl *Controller::ctl_current() const
{
    return const_cast<Controller *>(this)->ctl_current();
}

void Controller::controls_sync(const CaptureStatus &cam)
{
    if ((cam.state != CamState::Streaming && cam.state != CamState::Turned) || cam.key.empty()) return;
    CamCtl &c = camctl_[cam.key];
    if (c.configured && c.basic_gen == cam.basic_gen) return;
    c.keys = camera_control_keys(cam.id, cam.by_id_name);
    c.name = !cam.id.product.empty() ? cam.id.product : cam.card;
    if (!c.configured) {
        SavedControls sv;
        const bool has = cstore_.get(c.keys, sv);
        c.model.configure(cam.basic, cam.exp_caps.manual, has ? &sv : nullptr);
        c.configured = true;
        std::fprintf(stderr, "[vhs] controls: %s: %s%s\n", c.name.c_str(), basic_controls_log(cam.basic).c_str(),
                     has ? " (saved changes of this camera are in force)" : "");
        std::fprintf(stderr, "[vhs] %s%s\n", extra_controls_log(cam.basic).c_str(),
                     c.model.extra_left_out() ? (" (" + std::to_string(c.model.extra_left_out()) + " left out: the list holds 24 rows)").c_str() : "");
    } else {
        c.model.refresh(cam.basic);
    }
    c.basic_gen = cam.basic_gen;
}

void Controller::controls_probe()
{
    if (!api_) return;
    const CaptureStatus cam = pipe_->camera();
    const bool streaming = cam.state == CamState::Streaming || cam.state == CamState::Turned;
    for (const CameraEntry &e : cams_) {
        if (e.path.empty() || e.key.empty()) continue;
        if (streaming && e.key == cam.key) continue; /* the live status feeds it */
        /* 0.9.0: a network camera is opened here (two requests on the LAN) only when it was last reached: one that is away
         * would hold this thread for its timeouts */
        if (e.network && e.net != NetRowState::WiFi && e.net != NetRowState::CameraNetwork) continue;
        CamCtl &c = camctl_[e.key];
        if (c.configured) continue;
        const int fd = api_->open(e.path.c_str());
        if (fd < 0) {
            if (c.keys.empty()) camctl_.erase(e.key);
            continue;
        }
        const BasicControls b = query_basic_controls(*api_, fd);
        const ExposureCaps ec = detect_exposure_caps(*api_, fd);
        api_->close(fd);
        c.keys = camera_control_keys_of(e.key, e.path);
        c.name = e.name;
        SavedControls sv;
        const bool has = cstore_.get(c.keys, sv);
        c.model.configure(b, ec.manual, has ? &sv : nullptr);
        c.configured = true;
        std::fprintf(stderr, "[vhs] controls: %s (read while released): %s; %s\n", e.name.c_str(), basic_controls_log(b).c_str(),
                     extra_controls_log(b).c_str());
    }
}

bool Controller::controls_available() const
{
    const CamCtl *c = ctl_current();
    return c && c->configured && c->model.any();
}

bool Controller::controls_changed() const
{
    const CamCtl *c = ctl_current();
    return c && c->model.changed();
}

const ControlsModel *Controller::control_model() const
{
    const CamCtl *c = ctl_current();
    return c && c->configured ? &c->model : nullptr;
}

std::vector<Controller::ControlRow> Controller::control_rows() const
{
    std::vector<ControlRow> out;
    const CamCtl *c = ctl_current();
    if (!c || !c->configured) return out;
    /* the owner's board I: Exposure, White balance, Zoom, the other controls, Power line last */
    auto four = [&](CtlId id) {
        ControlRow r;
        r.id = id;
        r.label = ControlsModel::label(id);
        r.value = c->model.value_text(id);
        r.inactive = c->model.inactive(id);
        out.push_back(r);
    };
    const std::vector<CtlId> rows = c->model.rows();
    for (CtlId id : rows)
        if (id != CtlId::PowerLine) four(id);
    for (const ControlsModel::ExtraRow &x : c->model.extra_rows()) {
        ControlRow r;
        r.cid = x.cid;
        r.kind = x.kind;
        r.label = x.label;
        r.value = c->model.extra_value_text(x.cid);
        r.inactive = c->model.extra_inactive(x.cid);
        r.dimmed = c->model.extra_row_dimmed(x.cid);
        r.on = x.kind == ExtraKind::Switch && c->model.extra_value(x.cid) != 0;
        out.push_back(r);
    }
    for (CtlId id : rows)
        if (id == CtlId::PowerLine) four(id);
    return out;
}

void Controller::controls_extra_step(std::uint32_t cid, int delta)
{
    CamCtl *c = ctl_current();
    if (!c || !c->configured) return;
    controls_apply(*c, c->model.extra_step(cid, delta));
    controls_persist(*c);
}

void Controller::controls_extra_auto(std::uint32_t cid, bool on)
{
    CamCtl *c = ctl_current();
    if (!c || !c->configured) return;
    controls_apply(*c, c->model.extra_set_auto(cid, on));
    controls_persist(*c);
}

void Controller::controls_extra_set(std::uint32_t cid, int value)
{
    CamCtl *c = ctl_current();
    if (!c || !c->configured) return;
    controls_apply(*c, c->model.extra_set(cid, value));
    controls_persist(*c);
}

void Controller::controls_extra_reset(std::uint32_t cid)
{
    CamCtl *c = ctl_current();
    if (!c || !c->configured) return;
    controls_apply(*c, c->model.extra_reset(cid));
    controls_persist(*c);
}

void Controller::controls_apply(CamCtl &c, const std::vector<CtlWrite> &w)
{
    (void)c;
    if (w.empty()) return;
    pipe_->capture().set_controls(w);
}

void Controller::controls_persist(CamCtl &c)
{
    if (c.keys.empty()) return;
    const int r = cstore_.set(c.keys, c.name, c.model.saved());
    if (r < 0) std::fprintf(stderr, "[vhs] controls: cameras.json not written (%d)\n", r);
}

void Controller::controls_note_exposure()
{
    if (CamCtl *c = ctl_live()) {
        c->model.exposure_changed(exp_meter_.stop());
        controls_persist(*c);
    }
}

void Controller::controls_step(CtlId id, int delta)
{
    CamCtl *c = ctl_current();
    if (!c || !c->configured) return;
    if (id == CtlId::Exposure) {
        exposure_step(delta); /* the Photo-mode row's own setting; it notes and saves itself */
        return;
    }
    controls_apply(*c, c->model.step(id, delta));
    controls_persist(*c);
}

void Controller::controls_set_auto(bool on)
{
    CamCtl *c = ctl_current();
    if (!c || !c->configured) return;
    controls_apply(*c, c->model.set_auto(on));
    controls_persist(*c);
}

void Controller::controls_set_power(int v)
{
    CamCtl *c = ctl_current();
    if (!c || !c->configured) return;
    controls_apply(*c, c->model.set_power(v));
    controls_persist(*c);
}

void Controller::controls_reset(CtlId id)
{
    CamCtl *c = ctl_current();
    if (!c || !c->configured) return;
    if (id == CtlId::Exposure) {
        exposure_set(0);
        c->model.exposure_changed(0);
    } else {
        controls_apply(*c, c->model.reset(id));
    }
    controls_persist(*c);
}

void Controller::controls_reset_all()
{
    CamCtl *c = ctl_current();
    if (!c || !c->configured) return;
    if (c->model.available(CtlId::Exposure)) {
        exposure_set(0);
        c->model.exposure_changed(0);
    }
    controls_apply(*c, c->model.reset_all());
    controls_persist(*c);
    notices_.push(Notice{"Camera controls: Default.", false}); /* canvas words (the row and Default); no question (owner, 2026-12-03) */
}

} // namespace vhs
