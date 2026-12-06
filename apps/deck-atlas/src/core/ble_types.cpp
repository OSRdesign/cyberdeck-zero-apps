/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas: Bluetooth LE types (see ble_types.hpp).
 */
#include "ble_types.hpp"

#include <cctype>

namespace atlas {
namespace ble {

bool is_position_device(const BleDevice &d) { return d.paired && d.lns && valid_address(d.address); }

bool valid_address(const std::string &a)
{
    if (a.size() != 17) return false;
    for (std::size_t i = 0; i < 17; ++i) {
        if (i % 3 == 2) {
            if (a[i] != ':') return false;
        } else if (!std::isxdigit(static_cast<unsigned char>(a[i]))) {
            return false;
        }
    }
    return true;
}

std::string address_from_path(const std::string &path)
{
    const std::size_t p = path.rfind("/dev_");
    if (p == std::string::npos) return "";
    std::string a = path.substr(p + 5);
    if (a.size() != 17) return "";
    for (char &c : a)
        if (c == '_') c = ':';
    return valid_address(a) ? a : "";
}

std::string device_path(const std::string &adapter_path, const std::string &address)
{
    std::string a = address;
    for (char &c : a)
        if (c == ':') c = '_';
    return adapter_path + "/dev_" + a;
}

std::string display_name(const BleDevice &d)
{
    if (!d.name.empty()) return d.name;
    if (d.address.size() == 17) return "GPS " + d.address.substr(12);
    return "Bluetooth GPS";
}

} // namespace ble
} // namespace atlas
