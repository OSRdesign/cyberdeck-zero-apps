/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas tests, Places: the made-up places of the scenes (core/places_demo.hpp): each scenario's size, names, distances from the
 * centre, that nothing in them is a real place, and that they all pass the store's own rules (names, positions, the limit).
 */
#include "check.hpp"
#include "place.hpp"
#include "places_demo.hpp"
#include "places_geo.hpp"
#include "places_store.hpp"

#include <set>

using namespace atlas;

void test_places_demo()
{
    const double lat = 12.3456, lon = 65.4321; /* open sea */
    CHECK_EQ(static_cast<int>(demo_places("", lat, lon).size()), 0);
    CHECK_EQ(static_cast<int>(demo_places("nothing", lat, lon).size()), 0);
    CHECK_EQ(static_cast<int>(demo_places("one", lat, lon).size()), 1);
    CHECK_EQ(static_cast<int>(demo_places("sample", lat, lon).size()), 9);
    CHECK_EQ(static_cast<int>(demo_places("n47", lat, lon).size()), 47);
    CHECK_EQ(static_cast<int>(demo_places("cjk", lat, lon).size()), 7);
    CHECK_EQ(static_cast<int>(demo_places("long", lat, lon).size()), 2);
    CHECK_EQ(static_cast<int>(demo_places("t114", lat, lon).size()), 15);
    CHECK_EQ(static_cast<int>(demo_places("many", lat, lon).size()), 60);
    CHECK_EQ(static_cast<int>(demo_places("full", lat, lon).size()), kPlacesMax);
    const std::vector<Place> s = demo_places("sample", lat, lon);
    CHECK_EQ(s[0].name, "Cafe");
    CHECK_NEAR(distance_m(lat, lon, s[0].lat, s[0].lon), 120.0, 1.0);
    CHECK_EQ(std::string(direction_word(bearing_deg(lat, lon, s[0].lat, s[0].lon))), "west");
    CHECK_NEAR(distance_m(lat, lon, s[1].lat, s[1].lon), 340.0, 2.0);
    CHECK_NEAR(distance_m(lat, lon, s[8].lat, s[8].lon), 9000.0, 40.0);
    CHECK(s[0].has_ele && s[0].has_time && !s[0].note.empty());
    /* every scenario is valid for the store: positions, names of 1..100 characters, no duplicates of the same name and place */
    for (const char *name : {"sample", "n47", "cjk", "long", "t114", "many", "full"}) {
        const std::vector<Place> v = demo_places(name, lat, lon);
        std::set<std::string> seen;
        for (const Place &p : v) {
            CHECK(valid_lat(p.lat) && valid_lon(p.lon));
            CHECK(!p.name.empty());
            CHECK_EQ(clean_name(p.name), p.name);
            seen.insert(p.name + "@" + std::to_string(p.lat) + "," + std::to_string(p.lon));
        }
        CHECK_EQ(seen.size(), v.size());
    }
    const std::vector<Place> lg = demo_places("long", lat, lon);
    CHECK_EQ(static_cast<int>(lg[0].name.size()), 63);
    /* "many": more than 30 within a small area (the names are dropped there) */
    int near = 0;
    for (const Place &p : demo_places("many", lat, lon))
        if (distance_m(lat, lon, p.lat, p.lon) < 400) ++near;
    CHECK(near > 30);
    double a = 0, b = 0;
    offset_point(0, 0, 90, 111195.0, a, b);
    CHECK_NEAR(a, 0.0, 1e-6);
    CHECK_NEAR(b, 1.0, 1e-3);
}
