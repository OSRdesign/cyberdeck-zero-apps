/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Places: the demonstration places (see places_demo.hpp).
 */
#include "places_demo.hpp"

#include <cmath>

namespace atlas {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr std::int64_t kBase = 1796507763; /* 2026-12-05 21:56:03 UTC */

struct Spec {
    const char *name;
    double metres, bearing;
    const char *sym;
};

Place make(double lat, double lon, const Spec &s, int i)
{
    Place p;
    p.name = s.name;
    offset_point(lat, lon, s.bearing, s.metres, p.lat, p.lon);
    p.sym = s.sym;
    p.has_time = true;
    p.time = kBase - static_cast<std::int64_t>(i) * 3600 * 5;
    return p;
}

const Spec kSample[] = {
    {"Cafe", 120, 270, "Restaurant"},        {"Car park", 340, 180, "Parking Area"}, {"Bench by the river", 800, 90, ""},
    {"Camp site", 2400, 45, "Campground"},   {"Home", 3100, 200, "Residence"},       {"Bakery", 3300, 315, "Restaurant"},
    {"Lookout", 5600, 20, "Flag, Blue"},     {"Picnic spot", 7200, 120, ""},         {"Old mill", 9000, 250, "Flag, Red"},
};

} // namespace

void offset_point(double lat, double lon, double bearing, double metres, double &out_lat, double &out_lon)
{
    const double b = bearing * kPi / 180.0;
    out_lat = lat + metres * std::cos(b) / 111195.0;
    const double c = std::cos(lat * kPi / 180.0);
    out_lon = lon + metres * std::sin(b) / (111195.0 * (c < 0.01 ? 0.01 : c));
}

std::vector<Place> demo_places(const std::string &scenario, double lat, double lon)
{
    std::vector<Place> v;
    if (scenario == "sample" || scenario == "n47" || scenario == "one") {
        int i = 0;
        for (const Spec &s : kSample) v.push_back(make(lat, lon, s, i++));
        v[0].has_ele = true;
        v[0].ele = 412;
        v[0].note = "Meet here at six.";
        v[1].has_ele = false;
        if (scenario == "one") v.resize(1);
        if (scenario == "n47") {
            for (int k = 9; k < 47; ++k) {
                Place p;
                p.name = "Place " + std::to_string(k - 8);
                offset_point(lat, lon, 37.0 * k, 400.0 + 190.0 * k, p.lat, p.lon);
                p.has_time = true;
                p.time = kBase - static_cast<std::int64_t>(k) * 3600 * 5;
                v.push_back(p);
            }
        }
    } else if (scenario == "cjk") {
        const Spec s[] = {{"\xE3\x82\xAB\xE3\x83\x95\xE3\x82\xA7 \xE6\x9D\xB1\xE5\x8F\xA3", 120, 270, "Restaurant"},
                          {"\xE5\x92\x96\xE5\x95\xA1\xE9\xA6\x86\xE5\x8C\x97\xE9\x97\xA8", 340, 180, ""},
                          {"\xE5\x85\xAC\xE5\x9C\x92\xE3\x81\xAE\xE3\x83\x99\xE3\x83\xB3\xE3\x83\x81", 800, 90, ""},
                          {"Car park behind the old railway station, level 3 (the blue one)", 2400, 45, "Parking Area"},
                          {"Home", 3100, 200, "Residence"},
                          {"\xE5\x92\x96\xE5\x95\xA1\xE9\xA6\x86 \xE5\x8C\x97\xE9\x97\xA8 \xE8\x80\x81\xE5\x9F\x8E\xE5\x8C\xBA \xE5\x81\x9C\xE8\xBD\xA6\xE5\x9C\xBA \xE4\xB8\x89\xE5\x8F\xB7\xE6\xA5\xBC", 3300, 315, ""},
                          {"Bakery", 5600, 20, "Restaurant"}};
        int i = 0;
        for (const Spec &x : s) v.push_back(make(lat, lon, x, i++));
        v[0].note = "\xE5\x85\xAC\xE5\x9C\x92\xE3\x81\xAE\xE3\x83\x99\xE3\x83\xB3\xE3\x83\x81\xE3\x81\xAE\xE9\x9A\xA3";
    } else if (scenario == "long") {
        Place p = make(lat, lon, {"Car park behind the old railway station, level 3 (the blue one) with a name of exactly 63", 340, 180, "Parking Area"}, 0);
        p.name = p.name.substr(0, 63);
        v.push_back(p);
        v.push_back(make(lat, lon, kSample[0], 1));
    } else if (scenario == "many") {
        for (int k = 0; k < 60; ++k) {
            Place p;
            p.name = "Spot " + std::to_string(k + 1);
            offset_point(lat, lon, 53.0 * k, 25.0 + 3.0 * k, p.lat, p.lon);
            p.has_time = true;
            p.time = kBase - static_cast<std::int64_t>(k) * 60;
            v.push_back(p);
        }
    } else if (scenario == "t114") {
        /* the send preview of the design canvas (4a): 15 places, of which 9 new, 3 with a name over 24 bytes, 2 that a demonstration T114 already
         * holds (Cafe, Home: src/ui/atlas_t114_demo.cpp), and 1 the same place twice (a second Cafe 2 m away) */
        int i = 0;
        for (const Spec &s : kSample) v.push_back(make(lat, lon, s, i++));
        const Spec extra[] = {{"Water tower", 4100, 60, ""},
                              {"Church path", 4700, 300, ""},
                              {"Car park behind the old railway station, level 3", 2000, 100, ""},
                              {"Cafe on the corner of the old market street", 1500, 330, ""},
                              {"Bakery by the old stone bridge near the mill", 3900, 15, ""}};
        for (const Spec &s : extra) v.push_back(make(lat, lon, s, i++));
        Place twice = v[0];
        offset_point(v[0].lat, v[0].lon, 90, 2.0, twice.lat, twice.lon);
        twice.time -= 600;
        v.push_back(twice);
    } else if (scenario == "full") {
        for (int k = 0; k < kPlacesMax; ++k) {
            Place p;
            p.name = "Place " + std::to_string(k + 1);
            offset_point(lat, lon, 137.5 * k, 60.0 + 9.0 * k, p.lat, p.lon);
            p.has_time = true;
            p.time = kBase - static_cast<std::int64_t>(k) * 60;
            v.push_back(p);
        }
    }
    return v;
}

} // namespace atlas
