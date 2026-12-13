/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the per-camera controls file (see camera_store.hpp).
 */
#include "camera_store.hpp"

#include "scenes/atomic_file.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace vhs {

std::string by_id_key(const std::string &name)
{
    if (name.compare(0, 4, "usb-") != 0) return "";
    std::string n = name;
    const std::size_t i = n.rfind("-video-index");
    if (i != std::string::npos) n.erase(i);
    return n.empty() ? "" : "by-id:" + n;
}

std::vector<std::string> camera_control_keys(const CamIdentity &id, const std::string &by_id_name)
{
    std::vector<std::string> k;
    auto add = [&k](const std::string &s) {
        if (!s.empty() && std::find(k.begin(), k.end(), s) == k.end()) k.push_back(s);
    };
    if (id.valid() && !id.serial.empty()) add(id.vid + ":" + id.pid + ":" + id.serial);
    add(by_id_key(by_id_name));
    add(id.stable_key());
    return k;
}

std::vector<std::string> camera_control_keys_of(const std::string &entry_key, const std::string &entry_path)
{
    CamIdentity id;
    /* "vid:pid:serial" is a camera with a serial; "vid:pid@usb-path", "sys:..." and "" have none */
    const std::size_t a = entry_key.find(':');
    const std::size_t b = a == std::string::npos ? a : entry_key.find(':', a + 1);
    if (b != std::string::npos && entry_key.find('@') == std::string::npos && entry_key.compare(0, 4, "sys:") != 0) {
        id.vid = entry_key.substr(0, a);
        id.pid = entry_key.substr(a + 1, b - a - 1);
        id.serial = entry_key.substr(b + 1);
    } else {
        id.stable = entry_key; /* the key itself, as stable_key() gives it for an identity without a serial */
    }
    const std::size_t slash = entry_path.find_last_of('/');
    std::vector<std::string> k = camera_control_keys(id, slash == std::string::npos ? entry_path : entry_path.substr(slash + 1));
    return k;
}

std::string cameras_path(const std::string &settings_file)
{
    if (const char *p = std::getenv("VHS_CAMERAS"))
        if (p[0]) return p;
    return dir_name(settings_file) + "/cameras.json";
}

CameraControlsStore::CameraControlsStore(FileOps &ops) : ops_(ops), raw_(json::Value::object()) {}

namespace {

bool num_int(const json::Value *v, int lo, int hi, int &out)
{
    if (!v || v->type != json::Value::Num || !std::isfinite(v->n)) return false;
    const double r = std::floor(v->n + 0.5);
    if (r < lo || r > hi) return false;
    out = static_cast<int>(r);
    return true;
}

SavedControls parse_entry(const json::Value &e)
{
    SavedControls s;
    if (!e.is_obj()) return s;
    int n = 0;
    if (const json::Value *v = e.get("wb_auto"))
        if (v->type == json::Value::Bool) s.wb_auto = v->b;
    if (num_int(e.get("wb_k"), 1000, 20000, n)) s.wb_k = n;
    if (num_int(e.get("zoom"), 100, 1000, n)) s.zoom = n;
    if (num_int(e.get("power"), 0, 3, n)) s.power = n;
    if (num_int(e.get("exposure"), -2, 2, n) && n != 0) s.exposure = n;
    /* 0.6.0 (P3c): the other controls, by their key (basic_controls.hpp extra_key); a key or a value VHS does not understand is kept
     * in the file and not used */
    if (const json::Value *x = e.get("extra")) {
        if (x->is_obj()) {
            for (const auto &kv : x->obj) {
                const std::uint32_t cid = extra_cid_of_key(kv.first);
                if (cid && num_int(&kv.second, -2147483647, 2147483647, n)) s.extra[cid] = n;
            }
        }
    }
    return s;
}

void fill_entry(json::Value &e, const std::string &name, const SavedControls &s)
{
    if (!e.is_obj()) e = json::Value::object();
    if (!name.empty()) e.set("name", json::Value::string(name));
    auto put = [&e](const char *k, const std::optional<int> &v) {
        if (v) e.set(k, json::Value::number(*v));
        else e.erase(k);
    };
    if (s.wb_auto) e.set("wb_auto", json::Value::boolean(*s.wb_auto));
    else e.erase("wb_auto");
    put("wb_k", s.wb_k);
    put("zoom", s.zoom);
    put("power", s.power);
    put("exposure", s.exposure);
    /* 0.6.0: "extra": the keys VHS knows are written from `s`; a key it does not understand stays as it was */
    json::Value x = json::Value::object();
    if (const json::Value *old = e.get("extra"))
        if (old->is_obj())
            for (const auto &kv : old->obj)
                if (!extra_cid_of_key(kv.first)) x.set(kv.first, kv.second);
    for (const auto &kv : s.extra) x.set(extra_key(kv.first), json::Value::number(kv.second));
    if (!x.obj.empty()) e.set("extra", x);
    else e.erase("extra");
}

} // namespace

void CameraControlsStore::load(const std::string &path)
{
    std::lock_guard<std::mutex> lock(m_);
    path_ = path;
    raw_ = json::Value::object();
    existed_ = false;
    migrations_ = 0;
    std::string text;
    if (read_small_file(ops_, path, text, 1u << 18) != 0) return;
    json::Value v;
    if (!json::parse(text, v) || !v.is_obj()) return; /* damaged: no entries (the next save replaces it) */
    existed_ = true;
    raw_ = v;
    const json::Value *ver = raw_.get("version");
    if (!ver || ver->type != json::Value::Num || ver->n < 1) ++migrations_; /* an unversioned file is read as version 1 */
    if (!raw_.get("cameras") || !raw_.get("cameras")->is_obj()) raw_.set("cameras", json::Value::object());
}

void CameraControlsStore::set_read_only(bool on)
{
    std::lock_guard<std::mutex> lock(m_);
    read_only_ = on;
}

bool CameraControlsStore::get(const std::vector<std::string> &keys, SavedControls &out) const
{
    std::lock_guard<std::mutex> lock(m_);
    const json::Value *cams = raw_.get("cameras");
    if (!cams) return false;
    for (const std::string &k : keys) {
        const json::Value *e = cams->get(k);
        if (!e) continue;
        const SavedControls s = parse_entry(*e);
        if (s.empty()) continue;
        out = s;
        return true;
    }
    return false;
}

int CameraControlsStore::set(const std::vector<std::string> &keys, const std::string &name, const SavedControls &s)
{
    if (keys.empty()) return 1;
    std::lock_guard<std::mutex> lock(m_);
    if (!raw_.is_obj()) raw_ = json::Value::object();
    json::Value *cams = raw_.get("cameras");
    if (!cams || !cams->is_obj()) {
        raw_.set("cameras", json::Value::object());
        cams = raw_.get("cameras");
    }
    /* what is stored now, under any of the keys */
    SavedControls cur;
    bool have = false;
    std::string found;
    for (const std::string &k : keys) {
        if (const json::Value *e = cams->get(k)) {
            found = k;
            cur = parse_entry(*e);
            have = true;
            break;
        }
    }
    const std::string &primary = keys.front();
    const bool moved = have && found != primary;
    if (!have && s.empty()) return 1;
    if (have && !moved && cur == s) return 1;
    json::Value before = raw_;
    for (const std::string &k : keys) cams->erase(k); /* every alias goes; the entry lives under the primary key only */
    if (!s.empty()) {
        json::Value e = json::Value::object();
        if (have) {
            /* keep what the file held that VHS does not know */
            const json::Value *old = before.get("cameras")->get(found);
            if (old && old->is_obj()) e = *old;
        }
        fill_entry(e, name, s);
        cams->set(primary, e);
    }
    if (moved) ++migrations_;
    raw_.set("version", json::Value::number(1));
    if (read_only_ || path_.empty()) return 0;
    int r = make_dirs(ops_, dir_name(path_));
    if (r == 0) r = atomic_write_file(ops_, path_, json::write(raw_));
    if (r == 0) {
        ++writes_;
        existed_ = true;
    }
    return r;
}

int CameraControlsStore::writes() const
{
    std::lock_guard<std::mutex> lock(m_);
    return writes_;
}

bool CameraControlsStore::existed() const
{
    std::lock_guard<std::mutex> lock(m_);
    return existed_;
}

int CameraControlsStore::migrations() const
{
    std::lock_guard<std::mutex> lock(m_);
    return migrations_;
}

std::string CameraControlsStore::path() const
{
    std::lock_guard<std::mutex> lock(m_);
    return path_;
}

} // namespace vhs
