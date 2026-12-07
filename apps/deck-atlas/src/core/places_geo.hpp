/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Places: distance and direction between two points (great circle, a sphere of 6371 km), and the words the
 * pages use for them ("120 m, west"). Pure. geo.hpp keeps the map's own geometry (Web Mercator); this is the other half.
 */
#pragma once

#include "settings.hpp"

#include <string>

namespace atlas {

/* metres along the great circle */
double distance_m(double lat1, double lon1, double lat2, double lon2);
/* the initial bearing from point 1 to point 2, 0 = north, clockwise, 0..360 */
double bearing_deg(double lat1, double lon1, double lat2, double lon2);
/* "north", "north-east", "east", "south-east", "south", "south-west", "west", "north-west" */
const char *direction_word(double bearing);

/* "120 m", "0.8 km", "12 km"; miles: "400 ft", "0.5 mi", "12 mi" */
std::string distance_label(double metres, Units units);
/* "120 m, west" */
std::string distance_dir_label(double metres, double bearing, Units units);
/* "412 m" (metres) or "1,352 ft" */
std::string elevation_label(double metres, Units units);

} // namespace atlas
