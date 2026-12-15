/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the network camera's /info and /controls as V4L2 facts (see cam_api.hpp).
 */
#include "net/cam_api.hpp"

#include "scenes/json.hpp"

#include <linux/videodev2.h>

#include <algorithm>
#include <cmath>
#include <map>

namespace vhs {
namespace net {
namespace {

const json::Value *member(const json::Value &v, const char *key) { return v.is_obj() ? v.get(key) : nullptr; }

std::string str_of(const json::Value &v, const char *key)
{
    const json::Value *m = member(v, key);
    return m && m->type == json::Value::Str ? m->s : std::string();
}

bool num_of(const json::Value &v, const char *key, double &out)
{
    const json::Value *m = member(v, key);
    if (!m) return false;
    if (m->type == json::Value::Bool) {
        out = m->b ? 1 : 0;
        return true;
    }
    if (m->type != json::Value::Num || !std::isfinite(m->n)) return false;
    out = m->n;
    return true;
}

int int_of(const json::Value &v, const char *key, int def)
{
    double d = 0;
    if (!num_of(v, key, d) || d < -2147483647.0 || d > 2147483647.0) return def;
    return static_cast<int>(std::lround(d));
}

/* The firmware ids VHS gives a V4L2 id (7.4), and those it leaves at the firmware's defaults. */
struct Known {
    const char *key;
    std::uint32_t cid;
};
const Known kKnown[] = {
    {"brightness", V4L2_CID_BRIGHTNESS},
    {"contrast", V4L2_CID_CONTRAST},
    {"saturation", V4L2_CID_SATURATION},
    {"sharpness", V4L2_CID_SHARPNESS},
    {"ae_level", V4L2_CID_AUTO_EXPOSURE_BIAS},
    {"aec", V4L2_CID_EXPOSURE_AUTO},
    {"aec_value", V4L2_CID_EXPOSURE_ABSOLUTE},
    {"agc", V4L2_CID_AUTOGAIN},
    {"agc_gain", V4L2_CID_GAIN},
    {"awb", V4L2_CID_AUTO_WHITE_BALANCE},
    {"wb_mode", V4L2_CID_AUTO_N_PRESET_WHITE_BALANCE},
    {"special_effect", V4L2_CID_COLORFX},
    {"hmirror", V4L2_CID_HFLIP},
    {"vflip", V4L2_CID_VFLIP},
};
const char *const kUnlisted[] = {"denoise", "aec2", "awb_gain", "lenc", "bpc", "wpc", "raw_gma", "dcw", "colorbar"};

std::uint32_t fnv1a(const std::string &s)
{
    std::uint32_t h = 2166136261u;
    for (unsigned char c : s) {
        h ^= c;
        h *= 16777619u;
    }
    return h;
}

} // namespace

bool parse_info(const std::string &text, NetInfo &out)
{
    out = NetInfo();
    json::Value v;
    if (!json::parse(text, v) || !v.is_obj()) return false;
    out.id = str_of(v, "id");
    out.name = str_of(v, "name");
    out.fw = str_of(v, "fw");
    out.sensor = str_of(v, "sensor");
    out.boot_id = str_of(v, "boot_id");
    out.mode = str_of(v, "active_mode");
    if (out.mode.empty()) out.mode = str_of(v, "mode");
    out.ip = str_of(v, "ip");
    out.host = str_of(v, "host");
    out.proto = int_of(v, "proto", 0);
    {
        double d = 0;
        if (num_of(v, "rssi", d) && d < 0 && d > -127) out.rssi = static_cast<int>(std::lround(d)); /* 0 in AP mode: none */
        if (num_of(v, "temp", d) && d > -100 && d < 200) out.temp = d;
    }
    if (const json::Value *s = member(v, "sizes")) {
        if (s->type == json::Value::Arr) {
            for (const json::Value &e : s->arr) {
                NetSize z;
                z.name = str_of(e, "name");
                z.w = int_of(e, "w", 0);
                z.h = int_of(e, "h", 0);
                double f = 0;
                if (num_of(e, "fps_max", f) && f > 0) z.fps_max = f;
                if (!z.name.empty() && z.w > 0 && z.h > 0 && z.w <= 8192 && z.h <= 8192) out.sizes.push_back(z);
            }
        }
    }
    if (const json::Value *d = member(v, "defaults")) {
        out.def_size = str_of(*d, "size");
        out.def_quality = int_of(*d, "quality", -1);
        out.fps_cap = int_of(*d, "fps_cap", -1);
        out.video_bias_us = int_of(*d, "video_bias_us", 0);
    }
    if (const json::Value *a = member(v, "audio")) {
        const json::Value *p = member(*a, "present");
        out.audio = p && ((p->type == json::Value::Bool && p->b) || (p->type == json::Value::Num && p->n != 0));
        out.audio_rate = int_of(*a, "rate", 0);
    }
    return !out.id.empty() && !out.sizes.empty();
}

std::vector<int> size_rates(const NetSize &s, int fps_cap)
{
    int top;
    if (s.fps_max > 0) {
        top = static_cast<int>(std::floor(s.fps_max + 0.05));
        if (fps_cap > 0) top = std::min(top, fps_cap);
    } else {
        top = fps_cap > 0 ? fps_cap : 30;
    }
    top = std::max(1, std::min(60, top));
    std::vector<int> out{top};
    for (int f : {30, 25, 20, 15, 10, 5})
        if (f < top) out.push_back(f);
    return out;
}

std::vector<CamMode> info_modes(const NetInfo &info)
{
    std::vector<CamMode> out;
    for (const NetSize &s : info.sizes) {
        bool dup = false;
        for (const CamMode &m : out) dup = dup || (m.w == s.w && m.h == s.h);
        if (dup) continue;
        CamMode m;
        m.fourcc = kMJPG;
        m.w = s.w;
        m.h = s.h;
        m.fps = size_rates(s, info.fps_cap);
        out.push_back(m);
    }
    std::stable_sort(out.begin(), out.end(), [](const CamMode &a, const CamMode &b) {
        return static_cast<long>(a.w) * a.h > static_cast<long>(b.w) * b.h;
    });
    return out;
}

std::string size_name_of(const NetInfo &info, int w, int h)
{
    for (const NetSize &s : info.sizes)
        if (s.w == w && s.h == h) return s.name;
    return std::string();
}

std::uint32_t known_control_cid(const std::string &key)
{
    for (const Known &k : kKnown)
        if (key == k.key) return k.cid;
    for (const char *u : kUnlisted)
        if (key == u) return 0;
    return kNetPrivateCidBase;
}

bool parse_controls(const std::string &text, std::vector<NetControl> &out)
{
    out.clear();
    json::Value v;
    if (!json::parse(text, v) || !v.is_obj()) return false;
    const json::Value *list = member(v, "controls");
    if (!list || list->type != json::Value::Arr) return false;
    std::vector<NetControl> unknown;
    for (const json::Value &e : list->arr) {
        NetControl c;
        c.key = str_of(e, "id");
        c.name = str_of(e, "name");
        c.kind = str_of(e, "kind");
        if (c.key.empty() || (c.kind != "number" && c.kind != "switch" && c.kind != "menu")) continue;
        if (c.name.empty()) c.name = c.key;
        c.min = int_of(e, "min", 0);
        c.max = int_of(e, "max", 0);
        c.step = std::max(1, int_of(e, "step", 1));
        c.def = int_of(e, "default", c.min);
        c.value = int_of(e, "value", c.def);
        if (c.max < c.min) continue;
        c.type = c.kind == "switch" ? V4L2_CTRL_TYPE_BOOLEAN : c.kind == "menu" ? V4L2_CTRL_TYPE_MENU : V4L2_CTRL_TYPE_INTEGER;
        if (c.kind == "menu") {
            if (const json::Value *m = member(e, "menu"))
                if (m->type == json::Value::Arr)
                    for (const json::Value &n : m->arr) c.menu.push_back(n.type == json::Value::Str ? n.s : std::string());
            c.menu.resize(static_cast<std::size_t>(c.max - c.min + 1));
            for (std::size_t i = 0; i < c.menu.size(); ++i)
                if (c.menu[i].empty()) c.menu[i] = std::to_string(c.min + static_cast<int>(i));
        }
        c.cid = known_control_cid(c.key);
        if (c.cid == 0) continue;
        if (c.key == "aec") { /* the automatic exposure: V4L2's auto_exposure menu (Manual 1, Aperture Priority 3) */
            c.type = V4L2_CTRL_TYPE_MENU;
            c.min = 0;
            c.max = 3;
            c.step = 1;
            c.def = c.def ? 3 : 1;
            c.value = c.value ? 3 : 1;
            c.menu = {"", "Manual Mode", "", "Aperture Priority Mode"};
        }
        if (c.key == "aec_value") {
            c.auto_cid = V4L2_CID_EXPOSURE_AUTO;
            c.auto_on = 3;
        }
        if (c.key == "agc_gain") {
            c.auto_cid = V4L2_CID_AUTOGAIN;
            c.auto_on = 1;
        }
        if (c.cid == kNetPrivateCidBase) unknown.push_back(c);
        else out.push_back(c);
    }
    /* the private ids: from the name, the first free one in name order (a later firmware's own controls) */
    std::sort(unknown.begin(), unknown.end(), [](const NetControl &a, const NetControl &b) { return a.key < b.key; });
    std::map<std::uint32_t, bool> used;
    for (NetControl &c : unknown) {
        std::uint32_t slot = fnv1a(c.key) & 0xFFu;
        for (int i = 0; i < 256 && used.count(kNetPrivateCidBase + slot); ++i) slot = (slot + 1) & 0xFFu;
        if (used.count(kNetPrivateCidBase + slot)) continue;
        c.cid = kNetPrivateCidBase + slot;
        used[c.cid] = true;
        out.push_back(c);
    }
    std::sort(out.begin(), out.end(), [](const NetControl &a, const NetControl &b) { return a.cid < b.cid; });
    out.erase(std::unique(out.begin(), out.end(), [](const NetControl &a, const NetControl &b) { return a.cid == b.cid; }), out.end());
    return true;
}

bool to_firmware_value(const NetControl &c, int v, int &fw, bool &range)
{
    range = false;
    if (c.key == "aec") {
        if (v != 1 && v != 3) return false;
        fw = v == 3 ? 1 : 0;
        return true;
    }
    if (c.type == V4L2_CTRL_TYPE_BOOLEAN) v = v != 0 ? 1 : 0;
    if (v < c.min || v > c.max) {
        range = true;
        return false;
    }
    if (c.step > 1 && (v - c.min) % c.step != 0) {
        range = true;
        return false;
    }
    fw = v;
    return true;
}

std::string controls_body(const std::string &key, int fw_value)
{
    std::string k;
    for (char ch : key)
        if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_') k += ch; /* the firmware's ids are these */
    return "{\"" + k + "\":" + std::to_string(fw_value) + "}";
}

bool control_inactive(const NetControl &c, const std::vector<NetControl> &all)
{
    if (!c.auto_cid) return false;
    for (const NetControl &s : all)
        if (s.cid == c.auto_cid) return s.value == c.auto_on;
    return false;
}

} // namespace net
} // namespace vhs
