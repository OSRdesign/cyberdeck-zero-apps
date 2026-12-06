/*
 * SPDX-License-Identifier: MIT
 *
 * Fonts for text that comes from outside (the name of a Bluetooth GPS): the launcher's Montserrat with DejaVu Sans and Noto Sans CJK (else PuHuiTi) behind it, all from the launcher's
 * font folder (the chain Reticulum, RSS Reader, Markdown Notes and Vinyl use; the package ships no font). For Deck Atlas:
 * the name of a Bluetooth GPS, which can be in any script.
 *
 *   Fonts::cover(px)   the toolkit's own faces (cp0_fonts(): lists, dialogs, text fields) get the chain as their fallback;
 *   Fonts::label(px)   for the labels the toolkit draws with the builtin Montserrat (the header title, a status line, a
 *                      hint): that face, the same glyphs and metrics, with the chain behind it.
 *
 * The object must outlive every widget that draws with these fonts. LVGL thread only.
 */
#pragma once

#include "lvgl/lvgl.h"

#include <map>
#include <memory>
#include <vector>

namespace atlasui {

class Fonts {
public:
    Fonts() = default;
    ~Fonts();
    Fonts(const Fonts &) = delete;
    Fonts &operator=(const Fonts &) = delete;

    void cover(int px);
    /* the builtin face `base` with the chain of its own size behind it (base itself when no font can be loaded) */
    const lv_font_t *with_chain(const lv_font_t *base, int px);
    const lv_font_t *label(int px);

private:
    const lv_font_t *chain(int px);
    lv_font_t *load(const char *file, int px);

    std::map<int, const lv_font_t *> chains_;
    std::map<const lv_font_t *, std::unique_ptr<lv_font_t>> copies_;
    std::vector<lv_font_t *> loaded_;
    std::vector<lv_font_t *> covered_; /* the toolkit's faces that point at a chain */
};

} // namespace atlasui
