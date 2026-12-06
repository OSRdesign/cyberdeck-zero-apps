/*
 * SPDX-License-Identifier: MIT
 *
 * The CJK fallback of the app's text (see atlas_fonts.hpp).
 */
#include "atlas_fonts.hpp"

#include "cp0_font_service.hpp"
#include "cp0_lvgl_app.h"
#include "cp0_ui_metrics_lvgl.h"

#include <string>
#include <unistd.h>

namespace atlasui {

namespace {

/* share/font/<name> where the running program finds its resources, else the launcher's installed copy */
std::string font_file(const char *name)
{
    const std::string rel = std::string("share/font/") + name;
    if (const char *own = cp0_file_path_c(rel.c_str()); own && own[0] && ::access(own, R_OK) == 0) return own;
    const std::string installed = std::string("/usr/share/APPLaunch/") + rel;
    if (::access(installed.c_str(), R_OK) == 0) return installed;
    return std::string();
}

} // namespace

Fonts::~Fonts()
{
    for (lv_font_t *f : covered_) f->fallback = nullptr;
#if LV_USE_FREETYPE
    for (lv_font_t *f : loaded_) lv_freetype_font_delete(f);
#endif
}

lv_font_t *Fonts::load(const char *file, int px)
{
#if LV_USE_FREETYPE
    const std::string path = font_file(file);
    if (path.empty()) return nullptr;
    lv_font_t *f = lv_freetype_font_create(path.c_str(), LV_FREETYPE_FONT_RENDER_MODE_BITMAP, static_cast<uint32_t>(px),
                                           LV_FREETYPE_FONT_STYLE_NORMAL);
    if (f) loaded_.push_back(f);
    return f;
#else
    (void)file;
    (void)px;
    return nullptr;
#endif
}

const lv_font_t *Fonts::chain(int px)
{
    const auto found = chains_.find(px);
    if (found != chains_.end()) return found->second;
    lv_font_t *dejavu = load("DejaVuSans.ttf", px);
    lv_font_t *cjk = load("NotoSansCJK-Regular.ttc", px);
    if (!cjk) cjk = load("AlibabaPuHuiTi-3-55-Regular.ttf", px);
    if (dejavu) dejavu->fallback = cjk;
    const lv_font_t *head = dejavu ? dejavu : cjk;
    chains_[px] = head;
    return head;
}

void Fonts::cover(int px)
{
    if (px <= 0) return;
    for (const char *name : {"Montserrat-Medium.ttf", "Montserrat-Bold.ttf"}) {
        lv_font_t *f = cp0_fonts().get(name, static_cast<uint16_t>(px));
        /* the service answers a builtin (read only) face when it cannot load the file: that one is left alone */
        if (!f || f == cp0_fonts().fallback(static_cast<uint16_t>(px)) || f->fallback) continue;
        f->fallback = chain(px);
        if (f->fallback) covered_.push_back(f);
    }
}

const lv_font_t *Fonts::with_chain(const lv_font_t *base, int px)
{
    if (!base || base->fallback) return base;
    const auto found = copies_.find(base);
    if (found != copies_.end()) return found->second.get();
    const lv_font_t *back = chain(px);
    if (!back) return base;
    auto copy = std::make_unique<lv_font_t>(*base);
    copy->fallback = back;
    const lv_font_t *out = copy.get();
    copies_[base] = std::move(copy);
    return out;
}

const lv_font_t *Fonts::label(int px)
{
    return with_chain(cp0_ui_font_px(px), cp0_ui_font_snap(px));
}

} // namespace atlasui
