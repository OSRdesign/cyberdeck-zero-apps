/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, T114 waypoints (0.5.0, phase A): the send and receive plans. See navlink_plan.hpp for the rules. The symbol aliases
 * are those of gpx.symbol_for in tools/navlink/gpx.py of the T114 firmware repository (MIT, OSRdesign).
 */
#include "navlink_plan.hpp"

#include "places_geo.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace atlas {
namespace navlink {

DeviceInfo device_info(const Hello &h)
{
    DeviceInfo d;
    d.wp2 = h.has_wp2();
    d.max_wp = h.max_wp > 0 ? h.max_wp : kDefaultMaxWp;
    d.wp_count = h.wp_count;
    d.free_bytes = h.free_bytes;
    d.max_frame = h.max_frame >= 16 && h.max_frame < kMaxBody ? h.max_frame : kMaxBody;
    d.fw = h.fw;
    return d;
}

bool firmware_too_old(const Hello &h)
{
    if (!h.has_waypoints()) return true;
    int a, b, c;
    if (!parse_fw(h.fw, a, b, c)) return false;
    return a == 0 && b < 10;
}

/* ------------------------------------------------------------------------------------------------ mapping */

std::int32_t to_e7(double d)
{
    if (!std::isfinite(d)) return 0;
    const double v = std::round(d * 1e7);
    if (v > 2147483647.0) return 2147483647;
    if (v < -2147483648.0) return static_cast<std::int32_t>(-2147483647 - 1);
    return static_cast<std::int32_t>(v);
}

std::int16_t alt_from_ele(bool has_ele, double metres)
{
    if (!has_ele || !std::isfinite(metres)) return static_cast<std::int16_t>(kAltUnknown);
    const double v = std::round(metres);
    if (v < -32767.0 || v > 32767.0) return static_cast<std::int16_t>(kAltUnknown);
    return static_cast<std::int16_t>(v);
}

namespace {

struct Alias {
    const char *name;
    std::uint8_t symbol;
};
const Alias kAliases[] = {
    {"generic", 0}, {"waypoint", 0},
    {"flag", 1}, {"flag, blue", 1}, {"flag, red", 1}, {"flag, green", 1}, {"pin", 1},
    {"home", 2}, {"residence", 2}, {"house", 2},
    {"camp", 3}, {"campground", 3}, {"camping", 3}, {"tent", 3},
    {"parking", 4}, {"parking area", 4},
    {"water", 5}, {"drinking water", 5}, {"water source", 5},
    {"food", 6}, {"restaurant", 6}, {"fast food", 6}, {"picnic area", 6},
    {"fuel", 7}, {"gas station", 7}, {"fuel station", 7},
    {"summit", 8}, {"peak", 8}, {"mountain", 8},
    {"viewpoint", 9}, {"scenic area", 9}, {"lookout", 9},
    {"danger", 10}, {"danger area", 10}, {"skull and crossbones", 10}, {"hazard", 10},
    {"information", 11}, {"info", 11}, {"information point", 11},
    {"first aid", 12}, {"medical facility", 12}, {"hospital", 12},
    {"harbour", 13}, {"harbor", 13}, {"marina", 13}, {"anchor", 13},
    {"trailhead", 14}, {"trail head", 14},
    {"shelter", 15}, {"lodge", 15}, {"hut", 15}, {"lodging", 15},
};

const char *const kSymNames[16] = {"", "Flag", "Home", "Camp", "Parking", "Water", "Food", "Fuel", "Summit", "Viewpoint", "Danger",
                                   "Information", "First Aid", "Harbour", "Trailhead", "Shelter"};

} // namespace

std::uint8_t symbol_for(const std::string &sym)
{
    std::size_t a = 0, b = sym.size();
    while (a < b && (sym[a] == ' ' || sym[a] == '\t')) ++a;
    while (b > a && (sym[b - 1] == ' ' || sym[b - 1] == '\t')) --b;
    const std::string key = fold_case(sym.substr(a, b - a));
    for (const Alias &al : kAliases)
        if (key == al.name) return al.symbol;
    return 0;
}

std::string sym_text(std::uint8_t symbol) { return symbol < 16 ? std::string(kSymNames[symbol]) : std::string(); }

std::uint32_t time_for(const Place &p)
{
    if (!p.has_time || p.time <= 0 || p.time > 0xFFFFFFFFLL) return 0;
    return static_cast<std::uint32_t>(p.time);
}

std::uint32_t crc32(const std::uint8_t *d, std::size_t n)
{
    static const std::vector<std::uint32_t> table = [] {
        std::vector<std::uint32_t> t(256);
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            t[i] = c;
        }
        return t;
    }();
    std::uint32_t c = 0xFFFFFFFFu;
    for (std::size_t i = 0; i < n; ++i) c = table[(c ^ d[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

std::uint32_t base_id(const std::string &cut_name, double lat, double lon)
{
    const long long la = std::llround(lat * 1e5), lo = std::llround(lon * 1e5);
    const std::string s = "atlas:" + cut_name + ":" + std::to_string(la) + ":" + std::to_string(lo);
    std::uint32_t id = crc32(reinterpret_cast<const std::uint8_t *>(s.data()), s.size()) & 0x7FFFFFFFu;
    return id == 0 ? 1 : id;
}

std::uint32_t free_id(std::uint32_t id, const std::vector<std::uint32_t> &taken)
{
    id &= 0x7FFFFFFFu;
    if (id == 0) id = 1;
    for (std::size_t guard = 0; guard <= taken.size(); ++guard) {
        if (std::find(taken.begin(), taken.end(), id) == taken.end()) return id;
        id = (id + 1) & 0x7FFFFFFFu;
        if (id == 0) id = 1;
    }
    return id;   /* unreachable: more tries than ids to avoid */
}

/* ------------------------------------------------------------------------------------------------ same place */

namespace {

struct Spot {
    double lat, lon;
};

/* places by name folded (ASCII case), each with its positions */
class SameIndex {
public:
    void add(const std::string &cut_name, double lat, double lon) { by_name_[fold_case(cut_name)].push_back({lat, lon}); }
    bool has(const std::string &cut_name, double lat, double lon) const
    {
        const auto it = by_name_.find(fold_case(cut_name));
        if (it == by_name_.end()) return false;
        for (const Spot &s : it->second)
            if (distance_m(s.lat, s.lon, lat, lon) <= kSamePlaceM) return true;
        return false;
    }
private:
    std::unordered_map<std::string, std::vector<Spot>> by_name_;
};

} // namespace

/* ------------------------------------------------------------------------------------------------ send */

SendPlan plan_send(const std::vector<Place> &selection, const std::vector<Waypoint> &device, const DeviceInfo &dev, bool list_complete)
{
    SendPlan plan;
    plan.total = static_cast<int>(selection.size());
    plan.wp2 = dev.wp2;
    plan.list_complete = list_complete;
    plan.max_frame = dev.max_frame >= 16 && dev.max_frame <= kMaxBody ? dev.max_frame : kMaxBody;
    const int held = std::max(dev.wp_count, static_cast<int>(device.size()));
    plan.room = std::max(0, dev.max_wp - held);
    std::int64_t bytes_left = dev.free_bytes;

    SameIndex on_device, chosen;
    std::vector<std::uint32_t> taken;
    taken.reserve(device.size() + selection.size());
    for (const Waypoint &w : device) {
        on_device.add(t114_name(w.name), w.lat / 1e7, w.lon / 1e7);
        taken.push_back(w.id);
    }

    int room = plan.room;
    bool full = false;   /* once one place does not fit, none after it is sent (the first that fit are) */
    for (std::size_t i = 0; i < selection.size(); ++i) {
        const Place &p = selection[i];
        SendItem it;
        it.place = i;
        it.name_bytes = p.name.size();
        it.cut_name = t114_name(p.name);
        if (chosen.has(it.cut_name, p.lat, p.lon)) {
            it.cls = SendClass::Skipped;
            ++plan.n_skipped;
        } else {
            chosen.add(it.cut_name, p.lat, p.lon);
            if (on_device.has(it.cut_name, p.lat, p.lon)) {
                it.cls = SendClass::AlreadyThere;
                ++plan.n_there;
            } else {
                Waypoint w;
                w.lat = to_e7(p.lat);
                w.lon = to_e7(p.lon);
                w.alt = alt_from_ele(p.has_ele, p.ele);
                w.symbol = symbol_for(p.sym);
                w.name = it.cut_name;
                w.time = plan.wp2 ? time_for(p) : 0;
                w.has_time_field = plan.wp2;
                const std::int64_t cost = static_cast<std::int64_t>(waypoint_size(w, true));   /* the longest form: safe */
                if (!waypoint_valid(w)) {
                    it.cls = SendClass::Invalid;
                    ++plan.n_invalid;
                } else if (full || room <= 0 || cost > bytes_left) {
                    full = true;
                    it.cls = SendClass::NoRoom;
                    ++plan.n_noroom;
                } else {
                    --room;
                    bytes_left -= cost;
                    w.id = free_id(base_id(it.cut_name, p.lat, p.lon), taken);
                    taken.push_back(w.id);
                    it.wp = std::move(w);
                    if (exceeds_t114(p.name)) {
                        it.cls = SendClass::NameCut;
                        ++plan.n_cut;
                    } else {
                        it.cls = SendClass::New;
                        ++plan.n_new;
                    }
                }
            }
        }
        plan.items.push_back(std::move(it));
    }
    return plan;
}

std::optional<ConfirmedSend> confirm(const SendPlan &plan)
{
    if (!plan.list_complete || plan.nothing_to_send()) return std::nullopt;
    ConfirmedSend c;
    c.wp2_ = plan.wp2;
    c.max_frame_ = plan.max_frame;
    std::vector<std::uint32_t> ids;
    for (const SendItem &it : plan.items) {
        if (it.cls != SendClass::New && it.cls != SendClass::NameCut) continue;
        const Waypoint &w = it.wp;
        if (w.id == 0 || (w.id & 0x80000000u) != 0 || !waypoint_valid(w)) return std::nullopt;
        if (std::find(ids.begin(), ids.end(), w.id) != ids.end()) return std::nullopt;
        ids.push_back(w.id);
        c.wps_.push_back(w);
    }
    if (c.wps_.empty()) return std::nullopt;
    return c;
}

/* ------------------------------------------------------------------------------------------------ receive */

int RecvPlan::ticked() const
{
    int n = 0;
    for (const RecvItem &it : items)
        if (it.ticked && (it.cls == RecvClass::New || it.cls == RecvClass::Mark)) ++n;
    return n;
}

RecvPlan plan_receive(const std::vector<Waypoint> &device, const std::vector<Place> &existing, bool device_has_time)
{
    RecvPlan plan;
    plan.total = static_cast<int>(device.size());
    plan.no_time = !device_has_time;
    plan.room = std::max(0, kPlacesMax - static_cast<int>(existing.size()));
    SameIndex here;
    for (const Place &p : existing) here.add(t114_name(p.name), p.lat, p.lon);
    int next_n = next_default_number(existing);
    for (std::size_t d = 0; d < device.size(); ++d) {
        const Waypoint &w = device[d];
        RecvItem it;
        it.dev = d;
        it.name = w.name;
        const double lat = w.lat / 1e7, lon = w.lon / 1e7;
        if (!valid_lat(lat) || !valid_lon(lon) || (w.lat == 0 && w.lon == 0)) {
            it.cls = RecvClass::NoPosition;
            ++plan.n_nopos;
        } else {
            const std::string cut = t114_name(w.name);
            if (here.has(cut, lat, lon)) {
                it.cls = RecvClass::Here;
                ++plan.n_here;
            } else {
                here.add(cut, lat, lon);   /* the same waypoint twice in the list counts once */
                const bool mark = (w.id & 0x80000000u) != 0;
                it.cls = mark ? RecvClass::Mark : RecvClass::New;
                if (mark) ++plan.n_mark;
                else ++plan.n_new;
                it.ticked = true;
                Place p;
                p.name = clean_name(w.name);
                if (p.name.empty()) p.name = default_name(next_n++);
                p.lat = lat;
                p.lon = lon;
                if (w.alt != kAltUnknown) {
                    p.has_ele = true;
                    p.ele = w.alt;
                }
                p.sym = sym_text(w.symbol);
                if (device_has_time && w.has_time_field && w.time != 0) {
                    p.has_time = true;
                    p.time = w.time;
                    it.has_time = true;
                    it.time = w.time;
                }
                it.place = std::move(p);
            }
        }
        plan.items.push_back(std::move(it));
    }
    return plan;
}

std::vector<Place> places_to_add(const RecvPlan &plan)
{
    std::vector<Place> out;
    for (const RecvItem &it : plan.items)
        if (it.ticked && (it.cls == RecvClass::New || it.cls == RecvClass::Mark)) out.push_back(it.place);
    return out;
}

} // namespace navlink
} // namespace atlas
