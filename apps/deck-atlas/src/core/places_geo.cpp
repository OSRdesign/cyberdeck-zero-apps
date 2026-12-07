/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Places: distance and direction (see places_geo.hpp).
 */
#include "places_geo.hpp"

#include <algorithm>

#include <cmath>
#include <cstdio>

namespace atlas {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kEarthM = 6371000.0;
double rad(double d) { return d * kPi / 180.0; }
} // namespace

double distance_m(double lat1, double lon1, double lat2, double lon2)
{
    const double p1 = rad(lat1), p2 = rad(lat2), dp = p2 - p1, dl = rad(lon2 - lon1);
    const double a = std::sin(dp / 2) * std::sin(dp / 2) + std::cos(p1) * std::cos(p2) * std::sin(dl / 2) * std::sin(dl / 2);
    const double c = 2 * std::atan2(std::sqrt(a), std::sqrt(std::max(0.0, 1 - a)));
    return kEarthM * c;
}

double bearing_deg(double lat1, double lon1, double lat2, double lon2)
{
    const double p1 = rad(lat1), p2 = rad(lat2), dl = rad(lon2 - lon1);
    const double y = std::sin(dl) * std::cos(p2);
    const double x = std::cos(p1) * std::sin(p2) - std::sin(p1) * std::cos(p2) * std::cos(dl);
    double b = std::atan2(y, x) * 180.0 / kPi;
    if (b < 0) b += 360.0;
    if (b >= 360.0) b -= 360.0;
    return b;
}

const char *direction_word(double bearing)
{
    static const char *const w[8] = {"north", "north-east", "east", "south-east", "south", "south-west", "west", "north-west"};
    double b = std::fmod(bearing, 360.0);
    if (b < 0) b += 360.0;
    return w[static_cast<int>((b + 22.5) / 45.0) % 8];
}

std::string distance_label(double metres, Units units)
{
    char buf[48];
    if (!(metres >= 0) || !std::isfinite(metres)) return std::string();
    if (units == Units::Mi) {
        const double feet = metres * 3.280839895;
        const double miles = metres / 1609.344;
        if (feet < 528.0) std::snprintf(buf, sizeof buf, "%d ft", feet < 100 ? static_cast<int>(feet + 0.5) : static_cast<int>(feet / 10 + 0.5) * 10);
        else if (miles < 10.0) std::snprintf(buf, sizeof buf, "%.1f mi", miles);
        else std::snprintf(buf, sizeof buf, "%d mi", static_cast<int>(miles + 0.5));
        return buf;
    }
    if (metres < 100.0) std::snprintf(buf, sizeof buf, "%d m", static_cast<int>(metres + 0.5));
    else if (metres < 1000.0) std::snprintf(buf, sizeof buf, "%d m", static_cast<int>(metres / 10 + 0.5) * 10);
    else if (metres < 10000.0) std::snprintf(buf, sizeof buf, "%.1f km", metres / 1000.0);
    else std::snprintf(buf, sizeof buf, "%d km", static_cast<int>(metres / 1000.0 + 0.5));
    return buf;
}

std::string distance_dir_label(double metres, double bearing, Units units)
{
    const std::string d = distance_label(metres, units);
    if (d.empty()) return d;
    return d + ", " + direction_word(bearing);
}

std::string elevation_label(double metres, Units units)
{
    if (!std::isfinite(metres)) return std::string();
    const long v = std::lround(units == Units::Mi ? metres * 3.280839895 : metres);
    std::string digits = std::to_string(v < 0 ? -v : v);
    std::string grouped;
    for (std::size_t i = 0; i < digits.size(); ++i) {
        if (i && (digits.size() - i) % 3 == 0 && units == Units::Mi) grouped += ',';
        grouped += digits[i];
    }
    return (v < 0 ? "-" : "") + grouped + (units == Units::Mi ? " ft" : " m");
}

} // namespace atlas
