/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Routes (0.7.0, P5a phase B): the words of the Send preview and of the dialog a route send ends with, from the route plan
 * (navlink_route_plan.hpp), the device's listing (RT_LIST) and HELLO. Pure: no LVGL, no Bluetooth, no write; it never makes a ConfirmedRouteSend
 * (only the confirmation does, made by the page's final Send button). The numbers on the preview are the plan's and the device's real values.
 *
 * The owner's rulings (docs/decisions.md "Routes, P5a, phase B"): a route whose name the BLE GPS already lists may be sent, and the preview says so
 * in amber (it adds a second copy); nothing on the device is changed or removed; named points keep the announce flag.
 */
#pragma once

#include "navlink_client.hpp"
#include "navlink_route_plan.hpp"
#include "routes_text.hpp"
#include "settings.hpp"
#include "t114_model.hpp"

#include <string>
#include <vector>

namespace atlas {
namespace rsend {

/* true when the device lists a route with the name the BLE GPS would get (the whole listing: RT_LIST read to its end) */
bool name_on_device(const navlink::RoutePlan &p, const std::vector<navlink::RouteEntry> &dev);

struct Preview {
    std::string head;                     /* "Send 1 route to the BLE GPS" */
    std::vector<t114::CardRow> rows;      /* Route, Points sent, Free routes on the device, Added as */
    std::vector<std::string> notes;       /* the amber box: the same-name notice or the canvas's note, then the cuts and the fit */
    bool blocked = false;                 /* the plan has a problem: Send is dimmed, the problem is said instead of the notes */
    std::string problem_title, problem_text;
    std::string button;                   /* "Send 1 route" */
    std::string footer;                   /* "Nothing is written before Send" */
};
Preview preview(const navlink::RoutePlan &p, const navlink::RouteDeviceInfo &d, const std::vector<navlink::RouteEntry> &dev, Units u);

/* the words of a blocking problem */
std::string problem_title(navlink::RoutePlanProblem problem);
std::string problem_text(const navlink::RoutePlan &p, const navlink::RouteDeviceInfo &d, Units u);

/* The dialog a send ends with (again: offer "Send again"). name: the route's name in Atlas. */
t114::Words outcome(const navlink::RouteSendResult &r, const std::string &name, double plan_length_m, Units u);

/* "20261210": the day of a send (UTC), for the record in settings (settings.hpp RouteSent) */
std::string sent_day(std::int64_t utc);

} // namespace rsend
} // namespace atlas
