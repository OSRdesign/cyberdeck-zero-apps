/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the board's SoC class (see soc.hpp).
 */
#include "soc.hpp"

#include <fstream>
#include <iterator>

namespace vhs {
namespace {

struct Row {
    const char *compatible;
    SocClass cls;
};
/* the table (brief 4.1 rule 4) */
const Row kTable[] = {
    {"brcm,bcm2712", SocClass::Bcm2712},
    {"brcm,bcm2711", SocClass::Bcm2711},
    {"brcm,bcm2837", SocClass::Bcm2837},
};

struct BoardRow {
    const char *compatible;
    BoardClass cls;
};
/* the board classes' table (0.2.0): entries are tried in the device tree's order, so a Zero 2 W's own entry wins over its
 * SoC's */
const BoardRow kBoardTable[] = {
    {"raspberrypi,model-zero-2-w", BoardClass::Zero2},
    {"brcm,bcm2837", BoardClass::Pi3},
    {"brcm,bcm2711", BoardClass::Pi4},
    {"brcm,bcm2712", BoardClass::Pi5},
};

std::string read_all(const std::string &path)
{
    std::ifstream f(path, std::ios::binary);
    if (!f) return "";
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

} // namespace

const char *soc_name(SocClass s)
{
    switch (s) {
    case SocClass::Bcm2712: return "bcm2712";
    case SocClass::Bcm2711: return "bcm2711";
    case SocClass::Bcm2837: return "bcm2837";
    case SocClass::Other: return "other";
    }
    return "other";
}

SocClass soc_from_compatible(const std::string &text)
{
    std::size_t i = 0;
    while (i < text.size()) {
        std::size_t j = i;
        while (j < text.size() && text[j] != '\0' && text[j] != '\n') ++j;
        const std::string item = text.substr(i, j - i);
        for (const Row &r : kTable)
            if (item == r.compatible) return r.cls;
        i = j + 1;
    }
    return SocClass::Other;
}

SocClass detect_soc(const std::string &root)
{
    std::string c = read_all(root + "/proc/device-tree/compatible");
    if (c.empty()) c = read_all(root + "/sys/firmware/devicetree/base/compatible");
    return soc_from_compatible(c);
}

const char *board_class_name(BoardClass c)
{
    switch (c) {
    case BoardClass::Zero2: return "zero2";
    case BoardClass::Pi3: return "pi3";
    case BoardClass::Pi4: return "pi4";
    case BoardClass::Pi5: return "pi5";
    case BoardClass::Other: return "other";
    }
    return "other";
}

bool parse_board_class(const std::string &name, BoardClass &out)
{
    static const struct {
        const char *name;
        BoardClass cls;
    } kNames[] = {{"zero2", BoardClass::Zero2}, {"pi3", BoardClass::Pi3},       {"pi4", BoardClass::Pi4},
                  {"pi5", BoardClass::Pi5},     {"other", BoardClass::Other},   {"bcm2837", BoardClass::Pi3},
                  {"bcm2711", BoardClass::Pi4}, {"bcm2712", BoardClass::Pi5}};
    for (const auto &n : kNames)
        if (name == n.name) {
            out = n.cls;
            return true;
        }
    return false;
}

BoardClass board_class_from_compatible(const std::string &text)
{
    std::size_t i = 0;
    while (i < text.size()) {
        std::size_t j = i;
        while (j < text.size() && text[j] != '\0' && text[j] != '\n') ++j;
        const std::string item = text.substr(i, j - i);
        for (const BoardRow &r : kBoardTable)
            if (item == r.compatible) return r.cls;
        i = j + 1;
    }
    return BoardClass::Other;
}

BoardClass detect_board_class(const std::string &root)
{
    std::string c = read_all(root + "/proc/device-tree/compatible");
    if (c.empty()) c = read_all(root + "/sys/firmware/devicetree/base/compatible");
    return board_class_from_compatible(c);
}

} // namespace vhs
