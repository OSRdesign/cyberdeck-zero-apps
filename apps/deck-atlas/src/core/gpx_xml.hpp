/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas: the small XML helpers of places_gpx.cpp that the track reader (tracks_gpx.cpp) shares: the number, entity and name
 * rules of a GPX file. Thin exports of the Places code, unchanged; the Places reader itself is not touched by tracks.
 */
#pragma once

#include <cstddef>
#include <string>

namespace atlas {
namespace gpxx {

/* a number as written in a GPX file: digits, a sign, a point and an exponent only, C locale, finite */
bool parse_number(const std::string &raw, double &out);
/* text with its entities read: the five predefined and numeric references; any other &name; stays as written; at most `limit` bytes of out */
void decode_entities(const char *p, std::size_t n, std::string &out, std::size_t limit);
bool is_space(char c);
/* "gpx:name" -> "name" */
std::string local_name(const std::string &q);

} // namespace gpxx
} // namespace atlas
