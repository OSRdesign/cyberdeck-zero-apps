/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas: the screen. The launcher's shared page header (cp0::ui::Page: Esc, title, status strip) over three tabs
 * switched by a tab strip at the bottom (the mmWave Radar pattern):
 *   Map       the engine's map widget (cp0_map_widget.h) over the whole area: drag and arrow keys pan, its + / - pad,
 *             the + and - keys and a double tap zoom, its scale bar and attribution in the corners, its state strip
 *             for online sources (offline, needs a key, cap reached...); "No map here" when no imported file covers
 *             the view. The view (centre, zoom) is remembered in settings.conf.
 *   Sources   "Map shows" (all map files, one file, or an online source), the imported map files (a row opens its
 *             page: path, size, zooms, tiles, bounds, Show on map, Remove), "Import a map" (the file browser, then the
 *             import page with its progress bar, rate and Cancel), the three online sources of the engine (a tap on
 *             the row switches it: the key page first for a keyed source without key, the terms dialog the first
 *             time) and their key rows.
 *   Settings  Units, Display scale, Cache size, Offline mode, Clear saved tiles (asks first), the saved tiles' usage,
 *             About (version, the map data attributions, credits).
 * Sub-pages (a file's page, the browser, the import, a key, the "Map shows" choice, About) take the whole body; Esc or
 * the header's Esc goes back; at a tab a short Esc ends the app. Tab / Shift+Tab cycle the tabs.
 *
 * Threads: everything slow runs on one worker (worker.hpp); the map widget has its own tile thread. LVGL thread only.
 */
#pragma once

#include "attribution.hpp"
#include "follow.hpp"
#include "gps_chip.hpp"
#include "ble_source.hpp"
#include "gps_link.hpp"
#include "gps_page.hpp"
#include "position_source.hpp"
#include "position_state.hpp"
#include "geo.hpp"
#include "import_model.hpp"
#include "settings.hpp"
#include "source_model.hpp"
#include "browser.hpp"
#include "atlas_fonts.hpp"
#include "worker.hpp"

#include "cp0_map.h"
#include "cp0_ui_roller.h"
#include "cp0_ui_widgets.hpp"
#include "lvgl/lvgl.h"

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

struct key_item;

namespace atlasui {

/* = X-MinSize / X-Portrait of root/usr/share/APPLaunch/applications/deck-atlas.desktop (tests/test_package.cpp) */
constexpr int kMinW = 480, kMinH = 320;
constexpr int kPortraitW = 320, kPortraitH = 480;
constexpr const char *kVersion = "0.3.1";

enum class Tab { Map = 0, Sources, Settings };
enum class Sub { None, FileDetail, Browser, Import, Key, Shown, About, GpsStatus, PositionSource, BleChoose };

/* One imported archive as the pages show it (the engine's listing). */
struct ArchiveItem {
    std::string id, title, path, attribution, imported, source_path;
    int state = 0;
    int mode = 0;               /* cp0_map_import_mode_t */
    int minzoom = -1, maxzoom = -1, tile_px = 0;
    bool has_bounds = false;
    atlas::Box bounds;
    std::uint64_t bytes = 0, tiles = 0;
    bool has_zoom_extents = false; /* the record keeps every zoom's tile rectangle: the bounds are the union of all levels */
};

/* One online source. */
struct OnlineItem {
    atlas::SourceFacts facts;
    std::string licence, note, attribution;
    bool shipped = false;
};

class AtlasApp {
public:
    explicit AtlasApp(lv_obj_t *screen);
    ~AtlasApp();
    AtlasApp(const AtlasApp &) = delete;
    AtlasApp &operator=(const AtlasApp &) = delete;

private:
    /* ---- shell (atlas_app.cpp) */
    void compute_sizes();
    void open_store();
    void build_tabs();
    void build_map();
    void set_tab(Tab t);
    void update_tabs();
    void show_tabs(bool shown);
    void back();
    void close_sub();
    void focus(lv_obj_t *obj);
    void post(std::function<void()> fn);
    static void posted_cb(void *data);
    static void timer_cb(lv_timer_t *t);
    void tick();
    void save_settings();
    void set_title();
    void make_list(bool with_tabs, cp0::ui::CompactListEvents ev);
    void clear_page_objects();
    lv_obj_t *make_label(lv_obj_t *parent, int px, std::uint32_t rgb, bool wrap);
    lv_obj_t *make_button(lv_obj_t *parent, const char *text, lv_event_cb_t cb);
    void confirm(const std::string &title, const std::string &text, const std::string &yes, std::function<void()> on_yes);
    void message(const std::string &title, const std::string &text);
    void close_dialog();
    static void tab_cb(lv_event_t *e);
    static void keyboard_cb(lv_event_t *e);
    static void map_key_cb(lv_event_t *e);
    void on_keyboard(const key_item &item);
    static void log_cb(void *user, const char *line);

    /* ---- map (atlas_app.cpp) */
    void apply_map_source();
    void first_view();
    void fit_archive(const ArchiveItem &a);
    static void view_cb(void *user, double lat, double lon, int zoom);
    void update_chip();
    void build_gps_layer();      /* the position dot's layer, over the map (atlas_gps.cpp) */
    void build_gps_controls();   /* the status chip and the follow button */
    void build_gps_chip();       /* the dish-and-bars chip (atlas_chip.cpp) */
    void update_attribution();   /* the bottom row: scale bar and credit in the smallest font (core/attribution.hpp) */
    std::string engine_attribution() const;
    void build_credit();         /* the bottom row's drawing object (atlas_credit.cpp) */
    void draw_credit(lv_layer_t *layer, const lv_area_t &area);
    static void credit_cb(lv_event_t *e);
    void apply_reserve(int reserve);   /* the widget's extra height below the view (the engine's own bottom rows hide there) */
    void visible_center(double &lat, double &lon) const;  /* the centre of what the view shows (not the widget's) */
    void set_visible_center(double lat, double lon);
    void show_on_map(const std::string &id);
    void store_changed();     /* an archive came or went: the widget's limits, attribution and "*" tiles refreshed */

    /* ---- GPS (atlas_gps.cpp) */
    void gps_start();
    void gps_stop();
    void gps_apply_settings();             /* the Settings rows changed: configure the reader, show or hide the overlays */
    void gps_tick(std::int64_t now);
    void gps_refresh_ports();
    void show_notices(const std::vector<atlas::Notice> &notices);   /* the in-app notices (atlas_notice.cpp) */
    void notice_tick(std::int64_t now);
    void build_notice();
    void place_notice();
    void open_position_source();           /* Settings > GPS receiver > Position source (atlas_ble_pages.cpp) */
    void source_activate(std::intptr_t id);
    void update_source_note(int index);    /* the line under the GPS source list follows the highlighted row */
    void open_ble_choose();                /* Settings > GPS receiver > Bluetooth GPS */
    void ble_choose_activate(std::intptr_t id);
    void refresh_ble_choose(bool force = false);
    void set_page_note(const std::string &head, const std::string &text, bool warn, int y);   /* a wrapped text under a list */
    void first_use_hint();
    void gps_layout();                     /* the follow button, laid out from the engine's controls */
    void gps_layout_chip();                /* the chip's plate and touch square (atlas_chip.cpp) */
    void gps_show_overlays();              /* chip and button visibility, a redraw of the chip and the dot */
    void open_gps_status(atlas::StatusOrigin from);   /* the chip's tap and the S key (Map), the Settings row (Settings): the page below */
    void draw_gps_chip(lv_layer_t *layer, const lv_area_t &area);
    static void chip_draw_cb(lv_event_t *e);
    static void chip_click_cb(lv_event_t *e);
    void set_follow(bool on);
    void on_follow_off();
    void recentre_on(double lat, double lon);
    bool gps_key(std::uint32_t key_code, char ch);
    void draw_gps(lv_layer_t *layer, const lv_area_t &area);
    void draw_follow_button(lv_layer_t *layer, const lv_area_t &area);
    static void gps_layer_cb(lv_event_t *e);
    static void follow_draw_cb(lv_event_t *e);
    static void follow_click_cb(lv_event_t *e);
    atlas::AttrInput overlay_input() const;

    /* ---- GPS status page (atlas_gps_page.cpp) */
    void build_gps_page();
    void update_gps_page(bool force);
    void apply_gps_text(const atlas::GpsPageText &t);
    void layout_gps_bars();
    lv_obj_t *gp_card(lv_obj_t *parent, const char *title, int width);
    lv_obj_t *gp_row(lv_obj_t *card, const char *name, std::string atlas::GpsPageText::*field, bool optional = false);
    void gp_cell(lv_obj_t *parent, int width, const char *name, std::string atlas::GpsPageText::*field);
    void draw_gps_sky(lv_layer_t *layer, const lv_area_t &area);
    void draw_gps_bars(lv_layer_t *layer, const lv_area_t &area);
    static void gp_sky_cb(lv_event_t *e);
    static void gp_bars_cb(lv_event_t *e);
    static void gp_chip_cb(lv_event_t *e);

    /* ---- store data (atlas_sources.cpp) */
    void refresh_store(std::function<void()> then = nullptr);
    const ArchiveItem *find_archive(const std::string &id) const;
    const OnlineItem *find_online(const std::string &id) const;
    std::string shown_title() const;
    std::string active_attribution() const;

    /* ---- Sources tab and its pages (atlas_sources.cpp) */
    void build_sources();
    std::vector<cp0::ui::ListRow> sources_rows() const;
    void sources_activate(std::intptr_t id);
    void open_file_detail(const std::string &id);
    std::vector<cp0::ui::ListRow> detail_rows() const;
    void detail_activate(std::intptr_t id);
    void confirm_remove(const std::string &id);
    void open_shown();
    void shown_activate(std::intptr_t id);
    void set_shown(const std::string &id, bool fit);
    void toggle_source(const std::string &id);
    void ask_terms(const std::string &id);
    void enable_source(const std::string &id, bool on);
    void open_key(const std::string &id, bool then_enable);
    void submit_key(const std::string &text);
    void remove_key();
    void set_key_status(const std::string &text, bool error);
    void refresh_sources_rows();

    /* ---- import (atlas_import.cpp) */
    void open_browser(const std::string &path); /* "" = the places to start from */
    void browser_back();
    void browser_loaded(const std::string &path, std::vector<atlas::BrowserRow> rows, const std::string &error);
    void browser_activate(std::intptr_t id);
    void confirm_import(const atlas::BrowserRow &row);
    void start_import(const std::string &path, atlas::ImportKind kind);
    void build_import_page();
    void update_import_page(bool force);
    void finish_import(int rc, const std::string &id, const std::string &reason);
    static void import_progress_cb(void *user, const cp0_map_progress_t *p);
    static void import_cancel_cb(lv_event_t *e);
    static void import_show_cb(lv_event_t *e);
    static void import_done_cb(lv_event_t *e);

    /* ---- Settings tab (atlas_settings.cpp) */
    void build_settings();
    std::vector<cp0::ui::ListRow> settings_rows() const;
    void settings_activate(std::intptr_t id);
    void refresh_stats();
    void confirm_clear();
    void open_about();
    void refresh_gps_row();                /* the GPS status row's value changed with the receiver */
    std::string about_text() const;

    lv_obj_t *screen_ = nullptr;
    std::unique_ptr<Fonts> fonts_;     /* the CJK chain behind the toolkit faces: declared first, so it outlives every widget */
    cp0_ui_roller_page_t layout_{};
    std::unique_ptr<cp0::ui::Page> page_;
    std::unique_ptr<cp0::ui::CompactList> list_;
    std::unique_ptr<cp0::ui::Dialog> dialog_;
    std::unique_ptr<cp0::ui::TextField> field_;
    std::unique_ptr<cp0::ui::TextBlock> text_;
    std::unique_ptr<Worker> worker_;

    /* sizes from the toolkit's tokens */
    int w_ = 0, h_ = 0, body_y_ = 0, view_h_ = 0, tab_h_ = 0;
    int space_s_ = 8, space_m_ = 16, row_ = 40, target_ = 44, body_px_ = 18, caption_px_ = 14;
    bool narrow_ = false;

    lv_obj_t *map_box_ = nullptr, *map_ = nullptr, *chip_ = nullptr, *chip_label_ = nullptr;
    lv_obj_t *credit_ = nullptr;          /* draws the scale bar and the credit at the view's bottom edge */
    std::string attr_key_, credit_text_;
    atlas::CreditLayout credit_plan_;
    bool credit_pending_ = false;          /* the zoom buttons were not laid out yet: the row is planned again at the next tick */
    int credit_top_ = -1;        /* y of the top of the credit's plate in the view (the buttons stay above it), -1 none */
    int credit_y_ = 0, credit_h_ = 0;      /* the drawing object's place in the view */
    int map_h_ = 0, reserve_ = 0;          /* the widget's height = view_h_ + reserve_ (the extra lies below the view, clipped) */

    /* GPS: the reader (a fake port in demonstration mode), position.state, follow mode, what the overlays show now */
    std::unique_ptr<atlas::GpsPortSys> gps_ports_;
    std::unique_ptr<atlas::GpsLink> gps_;
    std::unique_ptr<atlas::ble::IBleGps> ble_backend_;     /* the real one runs on its own thread (BleThread) */
    std::unique_ptr<atlas::BleGpsSource> ble_;
    std::unique_ptr<atlas::PositionManager> pos_;
    std::unique_ptr<atlas::PositionStateWriter> pos_writer_;
    atlas::FollowLogic follow_;
    atlas::GpsStatus gps_status_;
    std::string gps_source_;
    atlas::ChipState gps_chip_state_;        /* what the chip shows now (core/gps_chip.hpp) */
    mutable std::string gps_row_shown_;      /* the value the Settings > GPS status row shows (core/gps_page.hpp: gps_row_value) */
    atlas::StatusNav status_nav_;            /* how the GPS status page was opened (where Esc returns to) */
    atlas::GpsPageLive gps_live_;            /* what changed on the page since the last look */
    atlas::GpsPageText gp_text_;
    std::vector<atlas::SkySat> gp_sats_;
    std::int64_t gp_at_ = 0;
    struct GpsPageUi {
        lv_obj_t *headline = nullptr, *detail = nullptr, *chip = nullptr, *sky = nullptr, *bars = nullptr, *legend[6] = {};
        std::vector<std::pair<lv_obj_t *, std::string atlas::GpsPageText::*>> fields;
        bool built_off = false;
        atlas::PageVariant variant = atlas::PageVariant::Usb;
        std::vector<std::pair<lv_obj_t *, std::string atlas::GpsPageText::*>> optional;   /* rows that are not drawn while their text is empty */
        lv_obj_t *battery_value = nullptr;
        int plot_h = 0, row_h = 0, bars_w = 0, axis_w = 0, label_w = 0, lh = 0;
        atlas::BarLayout layout;
    } gp_;
    /* the in-app notice (a small label for 4 s, no sound) */
    lv_obj_t *notice_ = nullptr, *notice_label_ = nullptr;
    std::vector<atlas::Notice> notice_queue_;
    std::int64_t notice_until_ = 0;
    /* the Bluetooth GPS pages */
    lv_obj_t *note_ = nullptr;
    std::vector<std::string> ble_ids_;          /* the choose page's rows: the addresses, "" = None */
    std::vector<std::string> ble_names_;
    std::string ble_rows_sig_;
    int ble_sel_ = 0;
    int source_note_row_ = -1, source_note_y_ = 0;
    bool ble_hint_pending_ = false;
    int chip_w_ = 0, chip_h_ = 0, chip_dx_ = 0, chip_dy_ = 0;   /* the chip plate's size and its offset inside its touch square */
    std::vector<std::string> gps_present_;   /* the serial ports present, for the Port row */
    lv_obj_t *gps_layer_ = nullptr, *gps_chip_ = nullptr, *follow_btn_ = nullptr;
    int follow_plate_ = 0, follow_dx_ = 0, follow_dy_ = 0;   /* the follow plate's size and offset inside its touch square */
    std::int64_t gps_ports_at_ = 0;
    lv_obj_t *tabbar_ = nullptr;
    struct Cell {
        lv_obj_t *obj = nullptr, *label = nullptr, *mark = nullptr;
    } tabs_[3];
    lv_obj_t *page_box_ = nullptr;   /* a sub-page's own objects (key page, import page) */
    lv_obj_t *key_status_ = nullptr;
    lv_obj_t *imp_title_ = nullptr, *imp_bar_ = nullptr, *imp_count_ = nullptr, *imp_rate_ = nullptr,
             *imp_result_ = nullptr, *imp_note_ = nullptr, *imp_cancel_ = nullptr, *imp_show_ = nullptr,
             *imp_done_ = nullptr;

    Tab tab_ = Tab::Map;
    Sub sub_ = Sub::None;
    lv_timer_t *timer_ = nullptr;
    std::vector<std::function<void()>> posted_;
    bool post_armed_ = false;

    /* the store and what it holds (refreshed by the worker) */
    cp0_map_store_t *store_ = nullptr;
    std::string store_dir_, store_error_;
    std::vector<ArchiveItem> archives_;
    std::vector<OnlineItem> online_;
    bool refreshing_ = false, refresh_again_ = false;
    std::vector<std::function<void()>> refresh_thens_; /* closures waiting for the next listing */
    std::int64_t last_refresh_ = 0;
    bool listed_once_ = false;

    /* the settings */
    atlas::Settings settings_;
    std::string config_dir_;
    bool demo_ = false;
    std::string demo_mode_;

    /* the map's view as last seen (polled: the widget has no view-change event) */
    bool view_dirty_ = false;
    std::int64_t view_saved_at_ = 0;
    std::string chip_shown_;
    bool widget_by_id_ = false;   /* the widget reads one archive or source by its id (not the every-archive lookup) */

    /* the sub-pages' state */
    std::string detail_id_;
    std::string key_id_;
    bool key_then_enable_ = false;
    std::string browser_path_;                 /* "" = the places to start from */
    std::vector<std::string> root_paths_;      /* those places' folders (Esc there goes back to the list of them) */
    std::vector<atlas::BrowserRow> browser_rows_;
    int browser_req_ = 0;                      /* the listing asked last (an older answer is dropped) */
    std::vector<std::string> shown_ids_;
    std::string home_, user_;
    int sources_sel_ = -1, settings_sel_ = -1;

    /* the import */
    atlas::ImportProgress import_;
    bool importing_ = false;
    volatile int import_cancel_ = 0;
    std::string import_id_;
    std::mutex prog_mu_;
    struct Prog {
        int phase = 0;
        std::uint64_t done = 0, total = 0, skipped = 0, resumed = 0;
        bool fresh = false;
    } prog_;
    std::string imp_shown_;
    std::int64_t imp_updated_ = 0;

    /* the cache statistics (Settings) */
    bool stats_known_ = false, stats_busy_ = false, clearing_ = false;
    std::uint64_t stats_disk_ = 0, stats_cap_ = 0, stats_tiles_ = 0;
    std::int64_t last_stats_ = 0;
};

} // namespace atlasui
