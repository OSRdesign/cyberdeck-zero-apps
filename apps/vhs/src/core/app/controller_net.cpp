/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.9.0 (report 066, tasks V4 and V7): the Controller's network camera flows (see controller.hpp, "network cameras").
 * The models live in net/net_cams.hpp; here the app's own parts: the chooser's rows, the remembered camera, the camera in
 * use (Forget refused while it records; reopened on another camera after it).
 */
#include "controller.hpp"

#include "camera/capture.hpp"

#include <algorithm>
#include <cstdio>

namespace vhs {

void Controller::net_rows_sync(bool force)
{
    const int gen = net_->rows_gen();
    if (!force && gen == net_rows_seen_) return;
    net_rows_seen_ = gen;
    if (cams_at_ms_ == 0) return; /* not scanned yet: the first scan lists them (select_camera scans an empty list) */
    net::merge_net_entries(cams_, net_->entries());
}

void Controller::net_watch(bool on)
{
    net_->watch(on);
}

void Controller::net_find_start()
{
    net_->find_start();
}

void Controller::net_find_stop()
{
    net_->find_stop();
}

void Controller::net_find_again()
{
    net_->find_again();
}

net::NetFoundView Controller::net_found() const
{
    return net_->found();
}

net::NetResult Controller::net_pair_found(const std::string &id)
{
    if (net_->pair_found(id, mono_ms())) return net::NetResult::Ok;
    const net::NetFoundView v = net_->found();
    const bool listed = std::any_of(v.cameras.begin(), v.cameras.end(), [&](const net::FoundCamera &c) {
        return (!c.id.empty() && c.id == id) || (c.id.empty() && c.name == id);
    });
    return listed ? net::NetResult::Full : net::NetResult::Unknown;
}

net::NetResult Controller::net_pair_address(const std::string &address, const std::string &token)
{
    return net_->pair_address(address, token, mono_ms());
}

bool Controller::net_pair_retry()
{
    return net_->pair_retry(mono_ms());
}

void Controller::net_pair_cancel()
{
    net_->pair_cancel();
}

void Controller::net_pair_close()
{
    net_->pair_close();
}

net::NetPairView Controller::net_pair() const
{
    return net_->pair_view(mono_ms());
}

net::NetCamPage Controller::net_page(const std::string &key) const
{
    net::NetCamPage p = net_->page(key);
    if (p.found && !p.streaming && p.fps <= 0) { /* 066 V8: Settings releases the camera: the page shows its last stream's rate */
        auto it = net_speed_.find(key);
        if (it != net_speed_.end()) {
            p.fps = it->second.first;
            p.mbps = it->second.second;
        }
    }
    return p;
}

net::NetResult Controller::net_pair_saved(const std::string &key)
{
    return net_->pair_saved(key, mono_ms());
}

bool Controller::net_format_info(std::string &name, net::NetInfo &info) const
{
    const CaptureStatus cam = pipe_->camera();
    const NetFacts f = net_facts_of(cam);
    if (!f.net) return false;
    name = f.name;
    info = f.have_info ? f.info : net::NetInfo(); /* the stream's /info (the router keeps it while Settings shows) */
    if (!f.have_info) net_->last_info(f.key, info); /* else the last check's */
    return true;
}

net::NetResult Controller::net_rename(const std::string &key, const std::string &name)
{
    const net::NetResult r = net_->rename(key, name);
    if (r != net::NetResult::Ok && r != net::NetResult::WriteFailed) return r;
    net_rows_sync(true);
    if (store_.get().camera_id == key) { /* the "not reachable" toast names the remembered camera */
        Settings s = store_.get();
        const std::string label = camera_label_of(key);
        s.camera_name = label.empty() ? net_->page(key).name : label;
        store_.set(s);
    }
    return r;
}

net::NetResult Controller::net_set_quality(const std::string &key, net::NetQuality q)
{
    return net_->set_quality(key, q);
}

net::NetResult Controller::net_set_rate(const std::string &key, net::NetRate r)
{
    return net_->set_rate(key, r);
}

net::NetResult Controller::net_forget(const std::string &key)
{
    if (!net_->is_saved(key)) return net::NetResult::Unknown;
    const CaptureStatus cam = pipe_->camera();
    const bool in_use = pipe_->running() && cam.key == key;
    if (in_use && (rec_ || timer_.active() || timelapse_busy())) return net::NetResult::Busy;
    const net::NetResult r = net_->forget(key);
    if (r == net::NetResult::Unknown) return r;
    if (store_.get().camera_id == key) {
        Settings s = store_.get();
        s.camera_id.clear();
        s.camera_name.clear();
        store_.set(s);
        finder_->prefer(std::string());
    }
    if (switch_to_ == key) switch_to_.clear();
    net_rows_sync(true);
    if (in_use) {
        std::fprintf(stderr, "[vhs] camera: %s forgotten while open: another camera is looked for\n", key.c_str());
        pipe_->capture().reopen();
    }
    return r;
}

} // namespace vhs
