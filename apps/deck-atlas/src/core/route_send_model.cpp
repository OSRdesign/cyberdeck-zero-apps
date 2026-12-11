/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Routes: the words of the Send preview and of its result (see route_send_model.hpp).
 */
#include "route_send_model.hpp"

#include "format.hpp"
#include "places_gpx.hpp"
#include "routes_page.hpp"
#include "t114_text.hpp"
#include "tracks_text.hpp"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>

namespace atlas {
namespace rsend {

namespace {

std::string fmt(const char *f, ...) __attribute__((format(printf, 1, 2)));
std::string fmt(const char *f, ...)
{
    char buf[320];
    va_list ap;
    va_start(ap, f);
    std::vsnprintf(buf, sizeof buf, f, ap);
    va_end(ap);
    return buf;
}

} // namespace

bool name_on_device(const navlink::RoutePlan &p, const std::vector<navlink::RouteEntry> &dev)
{
    if (p.dev_name.empty()) return false;
    for (const navlink::RouteEntry &e : dev)
        if (e.name == p.dev_name) return true;
    return false;
}

std::string problem_title(navlink::RoutePlanProblem problem)
{
    using P = navlink::RoutePlanProblem;
    switch (problem) {
    case P::NoRoutes: return txt::kRoutePlanNoRoutes;
    case P::ListIncomplete: return txt::kCannotReadTitle;
    case P::NoName: return "A name is needed";
    case P::TooFewPoints: return txt::kNeed2Title;
    case P::BadPoint: return "A point has no valid position";
    case P::TooManyNamed: return txt::kRouteFitTooManyNamed;
    case P::LegTooLong: return txt::kRoutePlanLegTooLong;
    case P::NoSlot: return txt::kRoutePlanNoSlot;
    case P::NoSpace: return txt::kRoutePlanNoSpace;
    case P::None: break;
    }
    return std::string();
}

std::string problem_text(const navlink::RoutePlan &p, const navlink::RouteDeviceInfo &d, Units u)
{
    using P = navlink::RoutePlanProblem;
    switch (p.problem) {
    case P::NoRoutes:
        return "This BLE GPS has firmware " + (d.fw.empty() ? std::string("?") : d.fw) + ", which keeps no routes. Update its firmware to send routes. Nothing was written.";
    case P::ListIncomplete: return "Its list of routes could not be read to the end, so no route can be sent safely. Nothing was written. Try again.";
    case P::NoName: return "The BLE GPS cannot keep this route's name. Rename the route, then send it again.";
    case P::TooFewPoints: return "The BLE GPS takes a route of two points or more. Add points in Edit points.";
    case P::BadPoint: return fmt("Point %d has a position out of range. Remove it in Edit points.", p.bad_point + 1);
    case P::TooManyNamed:
        return fmt("The BLE GPS keeps %d points a route and every named point must stay; this route has %d named points.", d.max_pts, p.named);
    case P::LegTooLong:
        return "One leg is " + route_distance(p.longest_leg_m, u) + ". The BLE GPS refuses a route with a leg over 200 km: add a point between its ends.";
    case P::NoSlot:
        return fmt("It holds %d routes, its limit. Atlas never deletes a route on the device: delete one on the BLE GPS, then send again.", std::max(d.rt_count, d.max_rt - p.slots_free));
    case P::NoSpace:
        return "It has " + t114::free_text(p.free_bytes) + " free; this route needs " + t114::free_text(static_cast<std::uint32_t>(std::min<std::uint64_t>(p.bytes_needed, 0xFFFFFFFEu))) + ".";
    case P::None: break;
    }
    return std::string();
}

Preview preview(const navlink::RoutePlan &p, const navlink::RouteDeviceInfo &d, const std::vector<navlink::RouteEntry> &dev, Units u)
{
    Preview v;
    v.head = txt::kSendHead;
    v.button = txt::kBtnSendRoute;
    v.footer = txt::kSendFooter;
    const bool same = name_on_device(p, dev);
    v.rows.push_back({txt::kPrevRoute, p.name, false});
    v.rows.push_back({txt::kPrevPointsSent, p.points_sent > 0 ? fmt("%d of %d", p.points_sent, p.points_in) : std::string(txt::kDash), p.points_sent == 0});
    v.rows.push_back({txt::kPrevFreeRoutes, d.routes ? fmt("%d of %d", p.slots_free, d.max_rt) : std::string(txt::kDash), !d.routes || p.slots_free == 0});
    v.rows.push_back({txt::kPrevAddedAs, same ? txt::kAddedCopy : txt::kAddedNew, false});
    if (!p.ok()) {
        v.blocked = true;
        v.problem_title = problem_title(p.problem);
        v.problem_text = problem_text(p, d, u);
        return v;
    }
    if (same)
        v.notes.push_back("The BLE GPS has a route called " + p.dev_name + " already: a second copy is added next to it, nothing on the device is changed or removed.");
    else
        v.notes.push_back(txt::kSendNote);
    if (p.name_cut) v.notes.push_back(fmt("The name has %d bytes: the BLE GPS keeps 24, ", static_cast<int>(p.name_bytes)) + p.dev_name + ".");
    if (p.labels_cut > 0) v.notes.push_back(p.labels_cut == 1 ? std::string("1 point name is cut to 12 bytes.") : fmt("%d point names are cut to 12 bytes.", p.labels_cut));
    if (p.points_dropped > 0)
        v.notes.push_back(fmt("%d of %d points are sent: the BLE GPS keeps %d a route. The line stays within %d m of yours; named points all stay.", p.points_sent,
                              p.points_in, d.max_pts, static_cast<int>(std::ceil(p.max_dev_m))));
    if (p.repeats_merged > 0)
        v.notes.push_back(p.repeats_merged == 1 ? std::string("2 points at the same spot are sent as one.") : fmt("%d repeated points at the same spot are sent as one.", p.repeats_merged));
    return v;
}

t114::Words outcome(const navlink::RouteSendResult &r, const std::string &name, double plan_length_m, Units u)
{
    using navlink::Outcome;
    t114::Words w;
    if (r.committed) {
        const double len = r.length_m > 0 ? static_cast<double>(r.length_m) : plan_length_m;
        w.title = txt::kRtSentTitle;
        w.text = name + " is on the BLE GPS: " + route_points_word(static_cast<int>(r.total)) + ", " + route_distance(len, u) + ". Nothing else on it was changed.";
        return w;
    }
    switch (r.outcome) {
    case Outcome::Cancelled:
        w.title = txt::kRtCancelledTitle;
        w.text = "Nothing was added: the BLE GPS dropped the unfinished route. Nothing else on it was changed.";
        w.again = true;
        break;
    case Outcome::LinkLost:
        w.title = txt::kRtLinkLostTitle;
        w.text = fmt("The link went down after %d of %d points. Nothing was added: the BLE GPS drops an unfinished route. Send again when it is back.",
                     static_cast<int>(r.acked), static_cast<int>(r.total));
        w.again = true;
        break;
    case Outcome::Full:
        w.title = txt::kRtNoRoomTitle;
        w.text = "It has no room for this route. Nothing was added. Atlas never deletes a route on the device.";
        break;
    case Outcome::Busy:
        w.title = txt::kBusyTitle;
        w.text = "Another device is sending to the BLE GPS. Nothing was added. Try again in a moment.";
        w.again = true;
        break;
    case Outcome::NotPermitted:
        w.title = txt::kNoneTitle114;
        w.text = txt::kNoneText114;
        break;
    case Outcome::FirmwareOld:
        w.title = txt::kRoutePlanNoRoutes;
        w.text = "This BLE GPS keeps no routes. Nothing was written.";
        break;
    case Outcome::CrcMismatch:
        w.title = txt::kRtStoppedTitle;
        w.text = "The BLE GPS got other bytes than were sent and kept nothing. Send again.";
        w.again = true;
        break;
    case Outcome::NoAnswer:
        w.title = txt::kRtStoppedTitle;
        w.text = fmt("The BLE GPS stopped answering after %d of %d points. Nothing was added. Send again.", static_cast<int>(r.acked), static_cast<int>(r.total));
        w.again = true;
        break;
    default:
        w.title = txt::kRtStoppedTitle;
        w.text = "The BLE GPS did not take the route. Nothing was added.";
        w.again = true;
        break;
    }
    return w;
}

std::string sent_day(std::int64_t utc)
{
    const std::string iso = format_gpx_time(utc);
    if (iso.size() < 10) return std::string();
    return iso.substr(0, 4) + iso.substr(5, 2) + iso.substr(8, 2);
}

} // namespace rsend
} // namespace atlas
