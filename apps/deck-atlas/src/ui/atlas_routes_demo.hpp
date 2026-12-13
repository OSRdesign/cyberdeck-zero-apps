/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Routes: the scenes' made-up routes. HARNESS ONLY: compiled only where CDK_APP_DIR is defined (the headless and unit builds, never the scons device
 * build), so none of it, and none of its environment variables, is in a package. DECKATLAS_ROUTES names a scenario of tokens joined by '+' (unset: no route,
 * so the older scenes' maps stay as they were):
 *   sample  three routes round the demonstration GPS's point: Harbour loop (12 points, about 4.2 km, shown), Dune walk to the lighthouse (9 points, about
 *           16.2 km in a zigzag, hidden), Old town (6 points, about 3.2 km in a zigzag, shown); made 2026-12-02..04
 *   none    no route (the empty list)
 *   many    40 routes (the list scrolls)
 *   full    100 routes (the limit: the count is amber, New route is dimmed)
 *   cjk     a route with a Japanese name and point names
 *   long    a route of 1500 points with a name of 28 bytes and point names over 12 bytes (the Send preview's fit and cut notices)
 *   longname  with sample: a route of 9 points with a long Latin name of 44 characters (Follow's preview, warning and sheet)
 *   farleg  a route with a leg of about 250 km (the Send preview's blocking problem)
 *   sent    Harbour loop was sent from this deck on 2026-12-05 (the route page's "On BLE GPS")
 *   rofail  after the scenario is written, every write of the folder fails as on a read-only card ("Cannot save the route")
 *   unreadable  after the list is read, the file of Old town is overwritten with bytes that are not GPX (opening it says "Cannot read this route")
 * The positions are computed from the demonstration GPS's invented point (no real place).
 */
#pragma once

#ifdef CDK_APP_DIR

#include "routes_store.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace atlasui {

struct DemoRoutes {
    std::string scenario;
    std::vector<std::string> shown_ids;   /* the routes the scenario shows on the map */
    std::string sent_id;                  /* token sent: the route with a send record */
    bool token(const char *t) const;
};

/* one of the scenario's routes by its short name (harbour, dune, old, cjk, longname), as the folder gets it: the scenes' BLE GPS keeps copies of them
 * (atlas_t114_demo.cpp, Follow on BLE GPS) */
atlas::Route demo_route(const std::string &which, double lat, double lon);
/* clears the folder and writes the scenario's routes */
std::shared_ptr<DemoRoutes> demo_routes_start(const std::string &dir, atlas::TrackFileIo &io, double lat, double lon);
/* token rofail: the folder's io for the app from now on (reads pass, writes fail as read-only); nullptr: keep the real one */
std::unique_ptr<atlas::TrackFileIo> demo_routes_io(const DemoRoutes &d);
/* token unreadable: Old town's file spoilt after the list was read */
void demo_routes_spoil(const DemoRoutes &d, const atlas::RoutesStore &store, atlas::TrackFileIo &io);

} // namespace atlasui

#endif /* CDK_APP_DIR */
