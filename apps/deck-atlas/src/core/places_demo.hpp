/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Places: the made-up places of the demonstration mode (the scenes, DECKATLAS_DEMO=1; never on a board). A scenario
 * names a set of places placed round a centre by distance and bearing (so they sit on whatever map the scene shows, and no real
 * place is ever written in a file): "sample" (nine places, the nearest 120 m west), "n47" (47), "cjk" (Japanese, Chinese and a long
 * name), "many" (60 within about 200 m: the names are dropped), "long" (a 63 character name), "t114" (15 places for the send preview), "full" (2000), "one", "" (none).
 */
#pragma once

#include "place.hpp"

#include <string>
#include <vector>

namespace atlas {

/* A point `metres` from (lat, lon) at `bearing` degrees (flat earth: right for a few kilometres). */
void offset_point(double lat, double lon, double bearing, double metres, double &out_lat, double &out_lon);
/* The places of a scenario round (lat, lon); an unknown or empty scenario gives none. Times are fixed (2026-12-05 and before). */
std::vector<Place> demo_places(const std::string &scenario, double lat, double lon);

} // namespace atlas
