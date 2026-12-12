/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Routes (0.7.0, P5a phase B): the words and numbers of the Routes pages (the list, the route page, the editor's plate, the points list,
 * the place picker, import and export), as pure functions the unit tests read. No LVGL, no Bluetooth, no NavLink, no file: the Send preview's words
 * are route_send_model.hpp (it alone looks at a route plan). The user-visible name of the device is "BLE GPS".
 */
#pragma once

#include "routes_model.hpp"
#include "routes_store.hpp"
#include "routes_text.hpp"
#include "settings.hpp"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace atlas {

/* a route's length: one decimal below 100 ("4.2 km", "0.0 km", "11.8 km", "2.6 mi"), none from 100 on ("240 km"); "" for a bad number */
std::string route_distance(double metres, Units u);
/* "12 points" / "1 point" */
std::string route_points_word(int n);
/* "2026-12-04": the day the route was made, read from its id ("route-20261204-101500", UTC); "" when the id says none */
std::string route_made_date(const std::string &id);
/* "2 of 100 routes" */
std::string route_count_text(int n);

/* What "On BLE GPS" says, from the record of the last send from this deck (settings.hpp RouteSent): "not sent", "sent 2026-12-10",
 * "sent 2026-12-10, changed since" (the positions changed after it was sent). */
std::string route_on_gps(const RouteSent *sent, std::uint64_t shape_now);

/* ---- the list ---- */
struct RouteListText {
    std::string label;          /* the mark and the name: "● Harbour loop" */
    std::string value;          /* the length (grey; dropped when it would cut the name) */
    std::string detail_full;    /* the highlighted row's line: "12 points · 4.2 km · made 2026-12-04 · on the BLE GPS: not sent" */
    std::string detail_short;   /* "12 points · 4.2 km · not sent" */
};
RouteListText route_list_text(const RouteInfo &i, bool shown, const std::string &on_gps, Units u);

/* ---- the route page ---- */
struct RouteCardRow {
    std::string name, value;
};
/* Length, Points, Legs, On BLE GPS */
std::vector<RouteCardRow> route_card_rows(const RouteInfo &i, const std::string &on_gps, Units u);
/* the line under the actions: the longest that fits is chosen by the page (keyboard: Ctrl+O; touch: the hold) */
std::vector<std::string> route_more_variants(bool keyboard);
/* the list's line of hints (the Tracks list's words): the longest that fits is chosen by the page; the options' key or hold is in every form */
std::vector<std::string> route_hint_variants(bool keyboard);

/* ---- the editor and the points ---- */
/* "Harbour loop · 6 points · 3.1 km" (a route not saved yet: "New route · ...") */
std::string route_plate(const std::string &name, const Route &r, Units u);
/* "3  Water point" / "5  Point on the map" (index from 0, shown from 1); short: "5  Map point" (a row where the long words do not fit) */
std::string route_point_label(const Route &r, int index, bool short_words = false);
/* every point's distance from the start along the legs: 0 for the first */
std::vector<double> route_distances_so_far(const Route &r);
/* the points page's line: "6 points · 3.1 km · hold or Ctrl+O for options", shorter forms after it (the page takes the first that fits) */
std::vector<std::string> route_points_footer(const Route &r, Units u, bool keyboard);

/* ---- delete, export, import ---- */
std::string route_delete_title(const std::string &name);              /* "Delete Harbour loop?" (a long name: "Delete this route?") */
std::vector<std::string> route_delete_lines(const RouteInfo &i, Units u);
std::string route_summary(const RouteInfo &i, Units u);                /* "12 points, 4.2 km" */
std::string routes_word(int n);                                        /* "1 route" / "3 routes" */
std::string export_routes_done(int routes, const std::string &where_phrase, const std::vector<std::string> &files);

struct RouteImportText {
    std::string headline, sub, button;
    bool can_import = false;
    std::vector<std::pair<std::string, std::string>> rows;              /* New, Already here, No points, Too long, Over the limit (the zeros left out but New) */
};
RouteImportText route_import_text(const RoutesImportPlan &plan, const RoutesGpxResult &file, const std::string &file_name, bool store_full);
/* the routes of the file, each with its state ("new", "already here", "no points", "too long", "over the limit") and its length */
std::vector<std::pair<std::string, std::string>> route_import_list(const RoutesGpxResult &file, const RoutesImportPlan &plan, Units u, int limit);
std::string route_import_notice(int added, int skipped);               /* "3 routes imported" / "3 routes imported, 2 skipped" */
/* why a file gave no route: no routes in it (it may hold places or tracks), or it could not be read */
std::string route_file_problem(const RoutesGpxResult &file);

} // namespace atlas
