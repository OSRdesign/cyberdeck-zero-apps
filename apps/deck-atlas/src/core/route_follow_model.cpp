/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Follow route (0.8.0, phase B): the words of the Follow pages (see route_follow_model.hpp).
 */
#include "route_follow_model.hpp"

#include "places_geo.hpp"
#include "places_text.hpp"
#include "routes_page.hpp"

#include <cstdarg>
#include <cstdio>

namespace atlas {
namespace rfollow {

using navlink::FollowPlan;
using navlink::FollowProblem;
using navlink::NavOp;
using navlink::NavState;
using navlink::Outcome;
using t114::Tone;

namespace {

std::string fmt(const char *f, ...)
{
    char buf[512];
    va_list ap;
    va_start(ap, f);
    std::vsnprintf(buf, sizeof buf, f, ap);
    va_end(ap);
    return buf;
}

/* "unknown whether ..." as a sentence of its own */
std::string sentence(const char *s)
{
    std::string t = s;
    if (!t.empty() && t[0] >= 'a' && t[0] <= 'z') t[0] = static_cast<char>(t[0] - 'a' + 'A');
    if (!t.empty() && t.back() != '.') t += '.';
    return t;
}

unsigned points_of(const NavState &s) { return s.legs; }

} // namespace

unsigned point_number(std::uint16_t leg) { return static_cast<unsigned>(leg) + 1u; }

Preview preview(const FollowPlan &plan, const std::string &route_name, const Reading &reading, Units u)
{
    Preview v;
    v.head = txt::kFollowHead;
    v.footer = txt::kFollowNothingBefore;
    v.rows.push_back({txt::kFollowRowRoute, route_name, Tone::Normal});
    Row on{txt::kFollowRowOnGps, txt::kFollowNotRead, Tone::Muted};
    if (reading.link_lost) {
        v.problem = txt::kFollowLinkLost;
    } else {
        switch (plan.problem) {
        case FollowProblem::NoRoutes:
        case FollowProblem::NoNavigation:
            v.problem = txt::kFollowFirmwareOld;
            v.problem_detail = fmt(txt::kFollowFirmwareOldDetailFmt, reading.fw.empty() ? "?" : reading.fw.c_str());
            break;
        case FollowProblem::Busy: v.problem = txt::kFollowBusy; break;
        case FollowProblem::ListIncomplete: v.problem = txt::kFollowListIncomplete; break;
        case FollowProblem::NotOnDevice:
            v.problem = txt::kFollowNotFoundText;
            on.value = txt::kFollowNotFound;
            on.tone = Tone::Warn;
            break;
        case FollowProblem::None:
            if (const navlink::RouteEntry *m = plan.matched()) {
                on.value = route_points_word(m->npoints) + ", " + route_distance(m->length_m, u);
                on.tone = Tone::Normal;
            }
            break;
        }
    }
    v.rows.push_back(on);
    /* several copies alike and one chosen on "Which route?": which one (its place in that list) */
    if (!reading.link_lost && plan.problem == FollowProblem::None && plan.candidates.size() > 1 && plan.matched())
        v.rows.push_back({txt::kFollowRowCopy, fmt(txt::kFollowCopyOfFmt, static_cast<unsigned>(plan.match + 1), static_cast<unsigned>(plan.candidates.size())),
                          Tone::Normal});
    v.blocked = !v.problem.empty();
    v.left = v.blocked ? txt::kBtnFollowBack : txt::kCancel;
    if (v.blocked) return v;   /* artboard F: the reason alone, no choice, no warning */

    v.choices = true;
    v.can_follow = plan.ok();
    const navlink::FollowWarnings &w = plan.warn;
    if (!w.nav_known) {
        v.warnings.push_back(txt::kFollowNavUnknown);
    } else if (w.replaces) {
        const NavState &s = w.current;
        const unsigned at = point_number(s.leg), of = points_of(s);
        if (s.mode == navlink::kNavModeGoto) v.warnings.push_back(txt::kFollowReplacesGoto);
        else if (w.same_route) v.warnings.push_back(fmt(txt::kFollowSameFmt, w.current_name.empty() ? route_name.c_str() : w.current_name.c_str(), at, of));
        else if (!w.current_name.empty()) v.warnings.push_back(fmt(txt::kFollowReplacesFmt, w.current_name.c_str(), at, of));
        else v.warnings.push_back(fmt(txt::kFollowReplacesOtherFmt, at, of));
    }
    if (plan.copy_differs) v.warnings.push_back(txt::kFollowCopyDiffers);
    if (w.no_fix) v.warnings.push_back(txt::kFollowNoFix);
    /* the canvas's neutral line, unless the amber warning already says it */
    if (!(w.nav_known && w.replaces)) v.neutral = txt::kFollowNothingChanged;
    return v;
}

Which which(const FollowPlan &plan, const std::string &sent_day, Units u)
{
    Which w;
    w.footer = txt::kWhichNeverDeletes;
    const std::string name = plan.candidates.empty() ? plan.dev_name : plan.candidates.front().entry.name;
    w.text = fmt(txt::kWhichRouteFmt, static_cast<unsigned>(plan.candidates.size()), name.c_str());
    for (const navlink::FollowCandidate &c : plan.candidates) {
        WhichRow r;
        r.label = c.entry.name;
        r.value = route_points_word(c.entry.npoints);
        std::string whose;
        if (c.sent_here) whose = std::string(txt::kWhichSentHere) + (sent_day.empty() ? "" : " " + sent_day);
        else if (c.atlas_id) whose = txt::kWhichAtlasCopy;
        else whose = txt::kWhichCopy;
        r.detail = route_distance(c.entry.length_m, u) + " \xC2\xB7 " + whose;
        r.id = c.entry.id;
        w.rows.push_back(r);
    }
    return w;
}

Started started(const navlink::NavWriteResult &r, const std::string &route_name, unsigned points, navlink::NavStart start)
{
    Started s;
    if (r.done) {
        s.title = txt::kTitleFollowing;
        const unsigned at = r.leg_known ? point_number(r.leg) : 1u;
        s.text = fmt(start == navlink::NavStart::FirstPoint ? txt::kFollowingFirstFmt : txt::kFollowingNearestFmt, route_name.c_str(), at, points);
        s.controls = true;
        return s;
    }
    if (r.unknown) {   /* it went out and no answer came: it may have started. Never sent again; the controls read what the device does */
        s.title = txt::kFollowUnknownTitle;
        s.text = sentence(txt::kNavUnknownDone);
        s.controls = true;
        return s;
    }
    s.title = txt::kFollowNotStartedTitle;
    switch (r.outcome) {
    case Outcome::LinkLost: s.text = txt::kFollowLinkLost; break;
    case Outcome::Busy: s.text = txt::kFollowBusy; break;
    case Outcome::FirmwareOld:
    case Outcome::Unsupported: s.text = txt::kFollowFirmwareOld; break;
    case Outcome::NotFound: s.text = txt::kFollowGone; break;
    case Outcome::Cancelled: s.text = txt::kFollowCancelled; break;
    default: s.text = fmt(txt::kFollowRefusedFmt, static_cast<unsigned>(r.status)); break;
    }
    return s;
}

std::string op_label(NavOp op)
{
    switch (op) {
    case NavOp::Pause: return txt::kNavPause;
    case NavOp::Resume: return txt::kNavResume;
    case NavOp::Next: return txt::kNavNext;
    case NavOp::Previous: return txt::kNavPrevious;
    case NavOp::Reverse: return txt::kNavReverse;
    case NavOp::Stop: return txt::kNavStop;
    }
    return std::string();
}

std::vector<std::string> status_parts(const NavState &s, const std::string &name, Units u)
{
    if (!s.active()) return {txt::kNavIdle};
    std::vector<std::string> p;
    if (s.mode == navlink::kNavModeGoto) {
        if (s.paused()) p.push_back(txt::kNavPaused);
        p.push_back(txt::kNavToPoint);
        if (s.distance_dm > 0) p.push_back(fmt(txt::kNavToGoFmt, distance_label(s.distance_dm / 10.0, u).c_str()));
    } else {
        const std::string n = name.empty() ? std::string(txt::kNavSomeRoute) : name;
        p.push_back(fmt(s.paused() ? txt::kNavPausedOnFmt : txt::kNavFollowingFmt, n.c_str()));
        p.push_back(fmt(txt::kNavPointFmt, point_number(s.leg), points_of(s)));
        if (s.remaining_m > 0) p.push_back(fmt(txt::kNavToGoFmt, distance_label(static_cast<double>(s.remaining_m), u).c_str()));
    }
    if (s.arrived()) p.push_back(txt::kNavArrived);
    return p;
}

std::string status_line(const NavState &s, const std::string &name, Units u)
{
    std::string t;
    for (const std::string &part : status_parts(s, name, u)) t += (t.empty() ? "" : " \xC2\xB7 ") + part;
    return t;
}

int row_slot(const SheetRow &r)
{
    if (r.back) return 5;
    switch (r.op) {
    case NavOp::Pause:
    case NavOp::Resume: return 0;
    case NavOp::Next: return 1;
    case NavOp::Previous: return 2;
    case NavOp::Reverse: return 3;
    case NavOp::Stop: return 4;
    }
    return 4;
}

int sheet_focus(const Sheet &sh, int pick)
{
    int back = -1;
    for (std::size_t i = 0; i < sh.rows.size(); ++i) {
        if (pick >= 0 && row_slot(sh.rows[i]) == pick) return static_cast<int>(i);
        if (sh.rows[i].back) back = static_cast<int>(i);
    }
    return back >= 0 ? back : 0;
}

Sheet sheet(Phase phase, const navlink::NavStateRead &nav, const std::string &name, Units u, const std::string &link_text)
{
    Sheet sh;
    auto back_row = [&] {   /* always the last row: where the highlight starts */
        SheetRow r;
        r.label = txt::kNavBack;
        r.back = true;
        sh.rows.push_back(r);
    };
    auto control_rows = [&](bool all_off) {
        const bool paused = nav.known && nav.state.active() && nav.state.paused();
        for (NavOp op : {paused ? NavOp::Resume : NavOp::Pause, NavOp::Next, NavOp::Previous, NavOp::Reverse, NavOp::Stop}) {
            SheetRow r;
            r.label = op_label(op);
            r.op = op;
            r.on = !all_off && navlink::control_available(op, nav);
            sh.rows.push_back(r);
        }
    };
    switch (phase) {
    case Phase::Link:
        sh.status = link_text;
        back_row();
        return sh;
    case Phase::Reading:   /* read again after a control: the rows stay where they were, dimmed, until the state is known */
        sh.status = txt::kNavReading;
        if (nav.known && nav.state.active()) control_rows(true);
        back_row();
        return sh;
    case Phase::Unknown: {   /* what the device does is not known: Stop is always possible (an idle device answers it OK) */
        sh.status = txt::kNavStateUnknown;
        sh.tone = Tone::Warn;
        SheetRow stop;
        stop.label = txt::kNavStop;
        stop.op = NavOp::Stop;
        sh.rows.push_back(stop);
        back_row();
        return sh;
    }
    case Phase::Sending:   /* the rows wait for the answer (dimmed, no press; Back too: the sheet stays until the answer) */
        sh.status = txt::kNavSending;
        if (nav.known && nav.state.active()) {
            control_rows(true);
        } else {
            SheetRow stop;
            stop.label = txt::kNavStop;
            stop.op = NavOp::Stop;
            sh.rows.push_back(stop);
        }
        back_row();
        for (SheetRow &r : sh.rows) r.on = false;
        return sh;
    case Phase::Ready:
        break;
    }
    if (!nav.known) return sheet(Phase::Unknown, nav, name, u, link_text);
    sh.parts = status_parts(nav.state, name, u);
    sh.status = status_line(nav.state, name, u);
    if (nav.state.active()) control_rows(false);   /* not navigating: nothing to control, the message and Back */
    back_row();
    return sh;
}

Said control_said(const navlink::NavWriteResult &r)
{
    Said s;
    if (r.done) return s;
    if (r.unknown) {
        s.text = sentence(txt::kNavUnknownDone);
        s.tone = Tone::Warn;
        return s;
    }
    switch (r.outcome) {
    case Outcome::LinkLost:
        s.text = txt::kNavLinkLost;
        s.tone = Tone::Bad;
        break;
    case Outcome::Busy:
        s.text = txt::kFollowBusy;
        s.tone = Tone::Warn;
        break;
    case Outcome::FirmwareOld:
    case Outcome::Unsupported:
        s.text = txt::kFollowFirmwareOld;
        s.tone = Tone::Bad;
        break;
    case Outcome::Cancelled:
        s.text = txt::kNavNotSent;
        s.tone = Tone::Warn;
        break;
    case Outcome::DeviceError:
        if (r.status == static_cast<std::uint8_t>(navlink::Status::BadState)) {
            s.text = txt::kNavRefused;
            s.tone = Tone::Warn;
            break;
        }
        s.text = fmt(txt::kNavRefusedFmt, static_cast<unsigned>(r.status));
        s.tone = Tone::Bad;
        break;
    default:
        s.text = fmt(txt::kNavRefusedFmt, static_cast<unsigned>(r.status));
        s.tone = Tone::Bad;
        break;
    }
    return s;
}

navlink::GpsFix gps_fix(bool stream_from_device, const GpsStatus &s)
{
    if (!stream_from_device) return navlink::GpsFix::Unknown;
    if (s.has_fix() && !s.stale) return navlink::GpsFix::Yes;
    if (s.kind == GpsStatus::Kind::Searching || s.has_fix()) return navlink::GpsFix::No;
    return navlink::GpsFix::Unknown;
}

} // namespace rfollow
} // namespace atlas
