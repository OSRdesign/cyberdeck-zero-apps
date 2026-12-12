/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Follow route (0.8.0, phase B): the words of the Follow preview (artboard B), "Which route?" (C), the dialog Follow ends with (D),
 * the controls sheet (E) and the blocked preview (F), from the follow plan (navlink_follow_plan.hpp), the client's results and the nav state.
 * Pure: no LVGL, no Bluetooth, no write; it never makes a ConfirmedFollow or a ConfirmedControl (only the Follow button's action and a
 * control's row do, in src/ui/atlas_route_follow.cpp). The fixed words are nav_text.hpp's.
 *
 * Numbers: "point N of M" is the device's own numbering (its NAVIGATE page): N = the nav state's leg + 1, M = its legs.
 */
#pragma once

#include "gps_fix.hpp"
#include "navlink_client.hpp"
#include "navlink_follow_plan.hpp"
#include "nav_text.hpp"
#include "settings.hpp"
#include "t114_model.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace atlas {
namespace rfollow {

/* A line of the preview's card: a name and its value, in a tone (plain values white, "not found" amber, "not read" grey). */
struct Row {
    std::string name, value;
    t114::Tone tone = t114::Tone::Normal;
};

/* What the preview's reading found that the plan does not hold. */
struct Reading {
    bool link_lost = false;           /* the link went while the device was read: nothing was planned, nothing started */
    std::string fw;                   /* HELLO's firmware text (the firmware-too-old line) */
};

struct Preview {
    std::string head;                 /* "Follow on the BLE GPS" */
    std::vector<Row> rows;            /* Route, On the BLE GPS (and Copy "2 of 2" when several copies are alike and one was chosen) */
    bool blocked = false;             /* Follow is dimmed and the reason is said (artboard F) */
    std::string problem;              /* the reason, amber */
    std::string problem_detail;       /* a grey line under it ("" none) */
    bool choices = false;             /* Direction and Start at are shown (not when blocked) */
    std::vector<std::string> warnings;   /* amber: what the device navigates now (Follow replaces it), the copy changed, no fix, the state unknown */
    std::string neutral;              /* grey: "Nothing stored on the device is changed or removed." ("" when an amber line says it) */
    std::string footer;               /* "Nothing starts before Follow" */
    std::string left;                 /* the first button: Cancel, or Back when blocked */
    bool can_follow = false;
};
Preview preview(const navlink::FollowPlan &plan, const std::string &route_name, const Reading &reading, Units u);

/* the device's numbering: leg (0 based, the target point) -> point N */
unsigned point_number(std::uint16_t leg);

/* "Which route?" (several device routes are this one) */
struct WhichRow {
    std::string label;                /* the name as the device lists it */
    std::string value;                /* "3 points" (grey) */
    std::string detail;               /* the line under the list for the highlighted row: "0.4 km · copy, sent earlier or by another host" */
    std::uint32_t id = 0;             /* the device's route id: FollowOptions::chosen */
};
struct Which {
    std::string text;                 /* "The BLE GPS holds 2 routes called "T13 test route". Which one?" */
    std::vector<WhichRow> rows;
    std::string footer;               /* "Atlas never deletes: copies stay until you remove them on the device" */
};
/* sent_day: "2026-12-12" (the record of this deck's last send of the route), "" none */
Which which(const navlink::FollowPlan &plan, const std::string &sent_day, Units u);

/* The dialog Follow ends with. points: the device's legs of the route followed (its point count; one more for a loop). */
struct Started {
    std::string title, text;
    bool controls = false;            /* offer Controls (OK | Controls); never "again": a navigation write is never repeated by Atlas */
};
Started started(const navlink::NavWriteResult &r, const std::string &route_name, unsigned points, navlink::NavStart start);

/* ---- the controls sheet (artboard E) ---- */
enum class Phase {
    Link,         /* the link or HELLO is not there yet: the link's words */
    Reading,      /* the state is being read (again after a control: the control rows stay, dimmed) */
    Ready,        /* the state was read */
    Unknown,      /* the state could not be read: Stop is still offered */
    Sending,      /* a control is on its way: the rows wait */
};
struct SheetRow {
    std::string label;
    navlink::NavOp op = navlink::NavOp::Stop;
    bool back = false;                /* the Back row: always the last (fix round 1: also under the controls) */
    bool on = true;                   /* false: dimmed (the device would refuse it now, or a control is on its way) */
};
struct Sheet {
    std::string status;               /* the header line: what the device does, or the link's words */
    std::vector<std::string> parts;   /* the same line in parts when it is the device's state (the page breaks it only between parts); empty otherwise */
    t114::Tone tone = t114::Tone::Muted;
    std::vector<SheetRow> rows;
};
/* name: the name of the route the device follows (as it lists it; "another route" when its list does not hold it), "" when not known ("a route").
 * link_text: the link's words (Phase::Link). */
Sheet sheet(Phase phase, const navlink::NavStateRead &nav, const std::string &name, Units u, const std::string &link_text);
/* "Following Harbour loop · point 3 of 12 · 2.7 km to go" (paused: "Paused on Harbour loop · ..."; a go-to: "Going to a point · 350 m to go"):
 * the parts, and the parts joined by " · " */
std::vector<std::string> status_parts(const navlink::NavState &s, const std::string &name, Units u);
std::string status_line(const navlink::NavState &s, const std::string &name, Units u);
std::string op_label(navlink::NavOp op);
/* Where the sheet's highlight goes when the sheet is built again (an answer came): the row the user moved it to, by its place (Pause and Resume share
 * one), when the new rows have it; otherwise Back (the default: never a control). pick: row_slot() of the user's row, -1 when the user has not moved it. */
int row_slot(const SheetRow &r);
int sheet_focus(const Sheet &sh, int pick);

/* What the sheet says after a control (empty text when it was done: the new state says it). */
struct Said {
    std::string text;
    t114::Tone tone = t114::Tone::Normal;
};
Said control_said(const navlink::NavWriteResult &r);

/* What Atlas's own position stream says of the BLE GPS's fix (the nav state's bit says it only while the device navigates):
 * stream_from_device: the stream is this very device's (the Bluetooth GPS is on, chosen and live). */
navlink::GpsFix gps_fix(bool stream_from_device, const GpsStatus &s);

} // namespace rfollow
} // namespace atlas
