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
#include "places_model.hpp"
#include "places_store.hpp"
#include "atlas_navlink_bt.hpp"
#include "navlink_client.hpp"
#include "t114_model.hpp"
#include "navlink_route_plan.hpp"   /* the route plan's types only: plan_route_send and confirm are called in atlas_route_send.cpp alone */
#include "routes_store.hpp"
#include "tracks_overlay.hpp"
#include "tracks_page.hpp"
#include "tracks_recorder.hpp"
#include "tracks_store.hpp"
#include "source_model.hpp"
#include "browser.hpp"
#include "atlas_fonts.hpp"
#include "worker.hpp"

#include "cp0_map.h"
#include "cp0_map_widget.h"
#include "cp0_ui_roller.h"
#include "cp0_ui_widgets.hpp"
#include "lvgl/lvgl.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

struct key_item;

namespace atlasui {

/* = X-MinSize / X-Portrait of root/usr/share/APPLaunch/applications/deck-atlas.desktop (tests/test_package.cpp) */
constexpr int kMinW = 480, kMinH = 320;
constexpr int kPortraitW = 320, kPortraitH = 480;
constexpr const char *kVersion = "0.8.0~draft.1";

enum class Tab { Map = 0, Sources, Settings };
enum class Sub { None, FileDetail, Browser, Import, Key, Shown, About, GpsStatus, PositionSource, BleChoose,
                 Places, Place, EditPos, GpxBrowser, ImportPreview, ImportReading, Export, FolderBrowser,
                 T114, T114Choose, T114Pick, T114Preview, T114Run, T114Recv, T114Backup,
                 Tracks, Track, Recording,
                 RouteList, Route, RouteEdit, RoutePoints, RoutePlace, RoutePreview,
                 FollowWhich, FollowPreview, FollowRun };
/* where the Places pages that can start from several places (Import, Export) return to; Tracks and TrackPage: the Tracks list and a track's page;
 * Routes and RoutePage: the Routes list and a route's page */
enum class Origin { Map, List, Place, Tracks, TrackPage, Routes, RoutePage };

/* Where a send came from and where Esc on its preview goes back to (T114 waypoints, atlas_t114.cpp). */
enum class T114Back { Choose, Pick, Origin };
enum class T114Goal { Send, Receive, Backup, Route, Follow };   /* Route: a route's Send to BLE GPS (atlas_route_send.cpp) uses the link card and the run page;
                                                                 * Follow: Follow on BLE GPS (atlas_route_follow.cpp) the link card and the run page of its reading */

/* Everything the T114 pages keep: the Bluetooth session and the NavLink client (made when a T114 page opens, gone when the pages are left), what
 * the pages show and the plans. */
struct T114Ui {
    std::unique_ptr<NavlinkSession> session;
    std::unique_ptr<atlas::navlink::Client> client;
    lv_timer_t *timer = nullptr;
    atlas::navlink::HelloResult hello;
    bool hello_ok = false, hello_busy = false;
    bool not_permitted = false;                   /* HELLO was refused for authentication: the link is up but not paired (the card says Not paired) */
    std::int64_t hello_retry = 0;
    std::string sig;                              /* what the T114 page shows now: it is built again when this changes */
    Origin origin = Origin::Map;
    T114Back back = T114Back::Choose;
    T114Goal goal = T114Goal::Send;
    bool pending = false;                         /* "Send to T114" on a place waits for the link and the listing */
    std::vector<std::uint32_t> ids;               /* the places of the send, in the order they go */
    std::vector<std::uint32_t> order;             /* the pick page's places */
    std::vector<bool> picked;
    std::vector<atlas::Place> selection;
    atlas::navlink::SendPlan plan;
    std::optional<atlas::navlink::ConfirmedSend> conf;
    atlas::navlink::RecvPlan rplan;
    std::vector<atlas::navlink::Waypoint> dev;
    bool running = false, stopping = false;
    bool writing = false;                         /* a route send is writing (the run page says Sending; atlas_route_send.cpp) */
    std::size_t done = 0, total = 0;
    std::string current;
    lv_obj_t *bar = nullptr, *count = nullptr, *head = nullptr, *hint = nullptr, *cur = nullptr, *cap = nullptr, *bar_box = nullptr, *line = nullptr;
    std::vector<lv_obj_t *> buttons;              /* the page's button bar, left to right */
    std::vector<std::function<void()>> acts;      /* what each button does */
    int primary = -1;
    std::vector<int> row_ref;                     /* list row -> item index (pick: place order; receive: plan item) */
    std::vector<int> row_sect;                    /* the rows' dimmed state is by index in the list */
    int tap = -1;                                 /* a press on this list row (a tap toggles a box at once) */
    std::int64_t tap_ms = 0;
    std::int64_t key_ms = 0;
    std::int64_t bar_ms = 0;                      /* when the button bar was made: a click in the first 400 ms is the release of the key that opened the page */
    int stats_places = 0;
    std::string fw;                               /* the firmware text of the last HELLO */
    int scroll_row = 0;                           /* the read-only preview list's top row for the Up / Down keys */
};

/* Everything the Tracks pages keep (atlas_tracks*.cpp): the store, the recorder, what the pages show, the map layer's cache. */
struct DemoTracks;   /* harness only (atlas_tracks_demo.hpp) */
struct ShownTrack {
    std::shared_ptr<atlas::Track> pts;     /* the points, read on the worker; null while loading or when it cannot be read */
    bool loading = false, failed = false;
    atlas::OverlayResult ov;               /* the polylines for `key` */
    std::string key;
};
struct TracksUi {
    std::unique_ptr<atlas::TrackFileIo> io;
    std::unique_ptr<atlas::TracksStore> store;
    std::unique_ptr<atlas::Recorder> rec;
    std::string dir;
    bool ready = false;                    /* the first read of the folder is done */
    bool busy = false;                     /* a worker job holds the store (an export): no other change meanwhile */
    atlas::LoadReport report;
    std::atomic<int> progress{0};
    std::int64_t load_delay_ms = 0;        /* demonstration mode: a slow card */
    /* the list page */
    std::vector<std::string> row_ids;      /* the list's rows: a track id, "" for the recording's row */
    std::vector<std::string> row_detail, row_detail_short;
    bool rec_row = false;                  /* the first row is the recording */
    lv_obj_t *count = nullptr, *hint = nullptr, *detail = nullptr, *note = nullptr, *record = nullptr, *open_rec = nullptr, *bar = nullptr;
    int press_row = -1;                    /* a press on this list row ... */
    int press_x = 0, press_w = 0;          /* ... at x inside a row of width w */
    std::int64_t press_ms = 0;
    std::int64_t sel_ms = 0;
    std::string page_id;                   /* the track page's track, and the list's highlight to return to */
    std::string list_sel_id;
    std::string last_sheet_id;
    bool recover_busy = false;
    std::vector<atlas::RecoverInfo> recover;   /* what a power loss left behind: asked one by one */
    /* the map layer */
    std::map<std::string, ShownTrack> shown;
    std::string rec_key;
    atlas::OverlayResult rec_ov;
    int drawn_points = -1;                 /* the recording's points at the last drawing of the map */
    std::vector<atlas::RecEvent> events;   /* what the recorder said and no dialog has taken yet */
    int rec_state_shown = -1;              /* the Recording page's state (Pause becomes Resume) */
    std::int64_t big_notice_ms = 0;
    /* the REC chip */
    lv_obj_t *chip = nullptr;
    int chip_w = 0, chip_h = 0, chip_dx = 0, chip_dy = 0;
    std::string chip_text;
    int chip_state = -1;
    /* the Recording page */
    lv_obj_t *rp_status = nullptr, *rp_saved = nullptr, *rp_dot = nullptr, *rp_note = nullptr, *rp_keys = nullptr, *rp_grid = nullptr;
    std::vector<lv_obj_t *> rp_value, rp_unit, rp_detail;
    std::string rp_sig;
    std::int64_t rp_updated = 0;
    /* dialogs */
    int ring = 0, ring_n = 0, ring_primary = 0;
    std::function<void(int)> ring_press;
    std::shared_ptr<bool> ring_done;
    bool lost_shown = false, write_shown = false, was_front = true, away_pending = false, quit_saving = false;
    std::int64_t away_mono = 0, away_utc = 0;
    int stop_from = 0;                     /* 0 the page, 1 the leave dialog */
    std::int64_t skew_ms = 0;              /* demonstration mode: the recorder's clock runs ahead of the real one */
    std::shared_ptr<DemoTracks> demo;
    /* import */
    atlas::TracksGpxResult file;
    atlas::TracksImportPlan plan;
    bool has_places_in_file = false, has_tracks_in_file = false;
    atlas::ImportWhat what = atlas::ImportWhat::Both;
    std::atomic<int> read_points{0};
    /* export */
    bool exporting = false, export_all = false;
    std::string export_id;
};

/* Everything the Routes pages keep (atlas_routes*.cpp, atlas_route_edit.cpp, atlas_route_send.cpp; docs/decisions.md "Routes, P5a, phase B"). */
struct DemoRoutes;   /* harness only (atlas_routes_demo.hpp) */
struct RoutesUi {
    std::unique_ptr<atlas::TrackFileIo> io;
    std::unique_ptr<atlas::RoutesStore> store;
    std::string dir;
    bool ready = false;                    /* the first read of the folder is done */
    bool busy = false;                     /* a worker job holds the store (an import, an export) */
    atlas::RoutesLoadReport report;
    /* the list page */
    std::vector<std::string> row_ids, row_detail, row_detail_short;
    lv_obj_t *detail = nullptr, *count = nullptr, *more = nullptr;
    int press_row = -1, press_x = 0;       /* a press on this list row, at x inside the row */
    std::int64_t press_ms = 0;
    std::string list_sel_id, page_id, last_sheet_id;
    /* the map layer: the points of the shown routes (read on the worker), as a one-segment track the overlay draws */
    std::map<std::string, ShownTrack> shown;
    /* the editor */
    std::unique_ptr<atlas::RouteEditor> editor;
    std::string edit_id;                   /* "" a new route */
    std::string edit_name;
    lv_obj_t *plate = nullptr;
    std::shared_ptr<atlas::Track> edit_track;
    std::string edit_key;
    atlas::OverlayResult edit_ov;
    int edit_ver = 0;                      /* counts the edits: the line is made again when it changes */
    int edit_shrink = 0;                   /* the view's height given up to a second row of buttons */
    int points_sel = 0;
    bool away_saved = false;               /* the editor's route was written when Atlas left the front (once until it is back) */
    std::vector<std::uint32_t> pick_ids;   /* the place picker's rows */
    /* the send (the link and the run page are the T114 pages'; atlas_route_send.cpp) */
    std::string send_id;
    atlas::Route send_route;
    atlas::navlink::RoutePlan plan;
    atlas::navlink::RouteDeviceInfo dev_info;
    std::optional<atlas::navlink::ConfirmedRouteSend> conf;
    std::vector<atlas::navlink::RouteEntry> dev;
    /* import and export */
    bool importing = false;                /* the Import pages read routes (the Routes list's Import GPX) */
    atlas::RoutesGpxResult file;
    atlas::RoutesImportPlan iplan;
    bool exporting = false, export_all = false;
    std::string export_id;
    std::shared_ptr<DemoRoutes> demo;
};

/* Follow on BLE GPS and the navigation controls (atlas_route_follow.cpp, 0.8.0): its state is a type of that file alone (the follow plan, the confirmed
 * follow and control live only there); the pages hold it through this pointer. */
struct FollowUi;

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
    void show_notices(const std::vector<atlas::Notice> &notices, bool log = true);   /* the in-app notices (atlas_notice.cpp) */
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


    /* ---- Places (atlas_places.cpp, atlas_places_io.cpp, atlas_markers.cpp) */
    void places_start();                                   /* the store's folder, the demonstration data, the read on the worker */
    void places_loaded(atlas::LoadState st);
    bool places_ready() const { return places_ready_; }
    void places_changed();                                 /* a place was added, moved, renamed, deleted or imported: markers, lists */
    void open_places(bool keep_state);                     /* the list page */
    void build_places_list();
    void refill_places_list(bool reset);
    void places_activate(std::intptr_t id);
    std::vector<cp0::ui::ListRow> places_rows() const;
    void places_header_text();
    void places_search_changed(const std::string &text);
    void places_cycle_sort();
    void open_place(std::uint32_t id, bool from_map);
    void build_place_page();
    void place_activate(std::intptr_t id);
    void place_back();
    void show_place_on_map(std::uint32_t id);
    void confirm_delete(std::uint32_t id);
    void delete_place(std::uint32_t id);
    void ask_text_dialog(const std::string &title, const std::vector<std::string> &lines, const std::string &text, bool select_all,
                         const std::string &hint, const std::string &primary, std::function<std::string(const std::string &)> submit);
    void close_text_dialog();
    void text_dialog_message(const std::string &text, bool error, bool note = false);   /* the line under the field: wrapped (one line while the keyboard is up) */
    void ask_rename(std::uint32_t id);
    void ask_add(const std::vector<std::string> &lines, double lat, double lon, bool has_ele, double ele);
    void begin_add(bool here);                             /* Add here / Add at map centre, with the gates (limit, fix) */
    void add_at_point(double lat, double lon);             /* the hold sheet's "Add place here" */
    void open_edit_position(std::uint32_t id);
    void edit_pos_set(double lat, double lon, bool has_ele, double ele);
    void style_delete_focus();
    void edit_pos_save();
    void open_sheet(const std::string &title, std::vector<cp0::ui::ListRow> rows, std::function<void(std::intptr_t)> on_row);
    void close_sheet(bool refocus_after = true);
    void open_map_menu();
    void open_hold_sheet(double lat, double lon);
    void open_list_sheet(std::uint32_t id);                /* a row's options (id 0: the list's own: import, export) */
    void notice(const std::string &text, bool error = false);
    bool physical_keyboard();
    std::string where_text(double lat, double lon);
    bool have_position(double &lat, double &lon) const;    /* a live fix (not stale), else false */
    void open_import(Origin from);
    void open_gpx_browser(const std::string &path);
    void gpx_browser_loaded(const std::string &path, std::vector<atlas::BrowserRow> rows, const std::string &error);
    void gpx_browser_activate(std::intptr_t id);
    void gpx_browser_back();
    void start_gpx_read(const std::string &path);
    void show_import_preview();
    void do_import();
    void open_export(Origin from, std::uint32_t one_id);
    void build_export_page();
    void export_activate(std::intptr_t id);
    void export_save();
    void open_folder_browser(const std::string &path);
    void folder_browser_activate(std::intptr_t id);
    void show_places_error(const std::string &title, const std::string &text);
    void io_back(); /* Esc on the import, export and folder pages */

    /* ---- GPX tracks (atlas_tracks.cpp, atlas_track_page.cpp, atlas_rec.cpp, atlas_tracks_map.cpp, atlas_tracks_io.cpp; docs/decisions.md "GPX tracks, P4, phase B") */
    void tracks_start();                                   /* the store's folder, the read on the worker, then the recoverable recordings */
    void tracks_loaded(atlas::LoadReport report, std::vector<atlas::RecoverInfo> recover);
    void tracks_changed();                                 /* the list changed (saved, renamed, deleted, imported): pages, layer, chip */
    bool tracks_ok() const { return trk_.ready && trk_.store; }
    void open_tracks(bool keep_state);                     /* the list page */
    void build_tracks_list();
    void refill_tracks_list(bool reset);
    std::vector<cp0::ui::ListRow> tracks_rows();
    void tracks_activate(std::intptr_t id);
    void tracks_selected(int index);
    void tracks_detail();                                  /* the line under the list follows the highlight */
    void tracks_bind_taps();
    bool track_is_shown(const std::string &id) const;
    void set_track_shown(const std::string &id, bool shown);
    void toggle_track_shown(const std::string &id);
    void hide_all_tracks();
    void open_tracks_sheet(const std::string &id);         /* a row's options (id "": the list's own) */
    void open_track(const std::string &id);
    void build_track_page();
    void track_activate(std::intptr_t id);
    void track_page_back();
    void zoom_to_track(const std::string &id);
    void ask_track_rename(const std::string &id);
    void confirm_track_delete(const std::string &id);
    void delete_track(const std::string &id);
    bool tracks_key(const key_item &item);
    void choice_dialog(const std::string &title, const std::vector<std::string> &lines, const std::vector<std::pair<std::string, cp0::ui::ButtonRole>> &buttons,
                       std::vector<std::function<void()>> acts, int focus, int esc_index, std::vector<std::string> shorts = {});
    void choice_ring(int to);
    /* recording */
    std::int64_t rec_now() const;
    std::int64_t wall_utc() const;
    atlas::RecSample rec_sample() const;
    void rec_tick(std::int64_t now);
    void rec_events();
    void rec_begin();                                      /* Record: the checks, then the start question */
    void rec_start_now();
    void rec_pause_or_resume();
    void rec_ask_stop();
    void rec_do_stop(atlas::StopAction action);
    void rec_ask_discard();
    void rec_ask_leave();
    void rec_leave_front();
    void rec_back_in_front();
    void rec_ask_away();
    void open_recording();
    void build_rec_page();
    void update_rec_page(bool force);
    void rec_chip_update();
    void build_rec_chip();
    void layout_rec_chip();
    void draw_rec_chip(lv_layer_t *layer, const lv_area_t &area);
    static void rec_chip_draw_cb(lv_event_t *e);
    static void rec_chip_click_cb(lv_event_t *e);
    void ask_recoveries();
    void load_shown_track(const std::string &id);
    void sync_shown_tracks();                              /* the points of the tracks that are on, read on the worker; the others let go */
    void draw_tracks(lv_layer_t *layer, const lv_area_t &area);
    void tracks_invalidate();
    bool tracks_demo_seed(const std::string &dir);
    /* import and export of tracks (atlas_tracks_io.cpp) */
    void show_import_preview_tracks();
    void do_import_tracks();
    void open_export_tracks(Origin from, const std::string &id, bool all);
    void build_export_tracks_page();
    void export_tracks_save();
    bool want_places_part() const;
    bool want_tracks_part() const;
    /* markers, selection, the bubble, the Menu button, the tap and the hold on the map */
    void build_markers();
    void sync_markers(bool force);
    void update_marker_style(bool force);
    void select_marker(std::uint32_t id, bool centre);
    void step_selection(int dir);
    bool marker_screen(const atlas::Place &p, double &sx, double &sy) const;
    bool screen_to_latlon(double sx, double sy, double &lat, double &lon) const;
    void draw_marker_extras(lv_layer_t *layer, const lv_area_t &area);   /* the bubble and the hold ring, in the GPS layer */
    void build_menu_button();
    void layout_menu_button();
    void draw_menu_button(lv_layer_t *layer, const lv_area_t &area);
    static void menu_draw_cb(lv_event_t *e);
    static void menu_click_cb(lv_event_t *e);
    static void map_input_cb(lv_event_t *e);
    void on_map_input(lv_event_code_t code);
    void pointer_poll(std::int64_t now);                   /* the 3 s hold on the map and on a list row (the pointer, polled) */
    void hold_fired_at(int x, int y);
    void refocus();
    void drop_cut_values(const cp0_ui_list_layout_t &ll, std::vector<cp0::ui::ListRow> &rows) const;   /* a grey value that would cut its label is left out */
    void make_list_below(cp0::ui::CompactListEvents ev, int reserve = 0, bool read_only = false, const std::vector<cp0::ui::ListRow> *snap = nullptr);   /* snap: the list is as high as the whole rows (sections are shorter) that fit */
    std::string places_note_text() const;                  /* the amber line under the hint: damaged file, no position */
    std::string fit_value(const cp0_ui_list_layout_t &ll, const std::string &label, const std::string &value) const;   /* a value shortened so its label stays whole */
    void osk_cover();                                      /* while a text dialog has the on-screen keyboard up, nothing of the page lies under it */
    bool places_key(const key_item &item);
    void request_markers_redraw();

    /* ---- T114 waypoints (atlas_t114.cpp; phase B of docs/decisions.md "T114 waypoints, P2") */
    void open_t114(Origin from);                           /* Map menu > T114 waypoints (key T) */
    void t114_send_place(std::uint32_t id, Origin from);   /* Send to T114 on a place page or a list row: the link, the listing, then the preview of this place */
    void t114_begin();                                     /* the session (BlueZ on a thread of its own; the scenes' scripted T114 in the harness) */
    void t114_end();
    static void t114_timer_cb(lv_timer_t *t);
    void t114_tick();
    bool t114_family() const;
    bool t114_ready() const;
    atlas::LinkState t114_shown() const;                   /* the state the card shows (the transport's, with what HELLO said) */                               /* connected and HELLO answered */
    int t114_battery() const;                              /* from the GPS session of the same device, else -1 */
    void t114_open_page();                                 /* the T114 page itself (build, focus) */
    void build_t114_page();
    void t114_page_activate(std::intptr_t id);
    void t114_leave();
    void t114_start_hello();
    void t114_reopen();
    void t114_pick_refresh();
    void t114_message_page(const std::string &head, const std::string &text);
    std::vector<std::uint32_t> t114_places(bool view_only) const;   /* the places in the Places list's order, or only those in the map view */
    void t114_ask_state();                                 /* a row was pressed that the state does not allow: the state's words */
    void t114_start(T114Goal goal);                        /* Send: the choose page; Receive and Back up: read the T114 */
    void open_t114_choose();
    void t114_choose_activate(std::intptr_t id);
    void open_t114_pick();
    void t114_pick_toggle(int index);
    void t114_pick_all();
    void t114_begin_send(std::vector<std::uint32_t> ids, T114Back back);   /* read the T114, then the preview */
    void t114_read(T114Goal goal);
    void t114_read_done(const atlas::navlink::ListResult &r);
    void show_t114_run(const char *title_head, const std::string &first_line, bool cancel_button);
    void t114_progress(const atlas::navlink::Progress &p);
    void t114_cancel();
    void show_t114_send_preview();
    void t114_do_send();
    void t114_send_done(const atlas::navlink::SendResult &r);
    void show_t114_recv_preview();
    void t114_recv_toggle(int index);
    void t114_recv_all();
    void t114_do_receive();
    void open_t114_backup();
    void build_t114_backup();
    void t114_backup_activate(std::intptr_t id);
    void t114_backup_save();
    void t114_say(const std::string &title, const std::string &text, std::vector<std::pair<std::string, std::function<void()>>> buttons);
    bool t114_key(const key_item &item);
    void t114_bar(const std::vector<std::string> &labels, const std::vector<int> &weights, int primary, const std::vector<bool> &off, std::vector<std::function<void()>> acts);
    void t114_focus_ring(bool forward);
    void t114_focus_button(lv_obj_t *b);                   /* the keyboard focus on a button, with the blue ring when a physical keyboard is there */
    lv_obj_t *t114_card(lv_obj_t *parent, const std::string &head, const std::string &sub, std::uint32_t sub_rgb, const std::vector<atlas::t114::CardRow> &rows, const std::string &hint, bool compact = false);
    void t114_bind_taps();
    void t114_tap_row(int row);
    void t114_dim_rows(const std::vector<int> &rows);
    std::string t114_label(const std::vector<std::string> &variants, const std::string &value) const;   /* the longest words that fit the row (the list cuts a label with dots) */
    std::string save_fail_text(const std::string &dir);    /* why a save failed: no stick mounted there, or the stick is full or read-only */
    void prepare_export_target();                          /* the Where choice of Export, shared by Back up the T114 */
    void export_return();                                  /* the Where browser is done: back to the page it came from */

    /* ---- Routes (atlas_routes.cpp, atlas_route_edit.cpp, atlas_routes_map.cpp, atlas_route_send.cpp, atlas_routes_io.cpp; docs/decisions.md "Routes, P5a, phase B") */
    void routes_start();                                   /* the store's folder, the read on the worker */
    void routes_loaded(atlas::RoutesLoadReport report);
    void routes_changed();                                 /* the list changed (saved, renamed, deleted, imported): pages, layer */
    bool routes_ok() const { return rte_.ready && rte_.store; }
    void routes_tick();
    void open_routes(bool keep_state);                     /* the list page (Map menu > Routes, key U) */
    void build_routes_list();
    void refill_routes_list(bool reset);
    void routes_activate(std::intptr_t id);
    void routes_selected(int index);
    void routes_detail();
    void routes_bind_taps();
    std::string route_on_gps_text(const std::string &id) const;
    bool route_is_shown(const std::string &id) const;
    void set_route_shown(const std::string &id, bool shown);
    void toggle_route_shown(const std::string &id);
    void hide_all_routes();
    void open_routes_sheet(const std::string &id);         /* a row's options (id "": the list's own) */
    void open_route(const std::string &id);                /* the route page */
    void build_route_page();
    void route_activate(std::intptr_t id);
    void open_route_page_sheet();
    void zoom_to_route(const std::string &id);
    void ask_route_rename(const std::string &id);
    void confirm_route_delete(const std::string &id);
    void delete_route(const std::string &id);
    bool routes_key(const key_item &item);
    void routes_hold(int x, int y);                        /* the 3 s hold on a Routes page's list */
    void route_footer(const std::string &left, const std::vector<std::string> &labels, int primary, std::vector<std::function<void()>> acts);   /* a null act: the button is dimmed */
    void route_view_shrink(int px);                        /* the map's view gives up px at its bottom (the editor's second row of buttons); 0 restores it */
    lv_obj_t *route_bar_button(lv_obj_t *parent, const std::string &label, std::size_t index, bool on, bool grow);   /* a button of t114_.buttons (acts by index) */
    int route_footer_height(const std::string &left, const std::vector<std::string> &labels) const;   /* the footer's height, its count line included when it needs one */
    void route_ring(bool forward);                         /* Tab: the list (when there is one) and the footer's buttons */
    /* the editor (atlas_route_edit.cpp) */
    void route_new();
    void route_edit(const std::string &id);
    void open_route_editor();                              /* the editor on the map (crosshair, plate, button bar) */
    void route_edit_layout();
    void route_edit_leave();                               /* the view and the map's controls as they were */
    void route_edit_plate();
    void route_add_here();
    void route_undo();
    void route_edit_done();
    bool route_edit_autosave(const char *why);             /* the app closed or sent away while editing: the route written, the editor stays */
    void route_edit_changed();
    void open_route_points();
    void refill_route_points(int sel);
    void open_route_point_sheet(int index);
    void open_route_place();
    void route_place_activate(std::intptr_t id);
    /* the map layer (atlas_routes_map.cpp) */
    void sync_shown_routes();
    void load_shown_route(const std::string &id);
    void draw_routes(lv_layer_t *layer, const lv_area_t &area);
    void draw_route_edit(lv_layer_t *layer, const lv_area_t &area);
    /* the send (atlas_route_send.cpp: the only file that reads the device's routes and writes one) */
    void route_send(const std::string &id);                /* Send to BLE GPS: the link card, the device's list, then the preview */
    void route_read();
    void route_read_done(const atlas::navlink::RouteListResult &r);
    void show_route_preview();
    void route_do_send();
    void route_send_done(const atlas::navlink::RouteSendResult &r);
    /* Follow on BLE GPS and the navigation controls (atlas_route_follow.cpp: the only file that plans a follow, starts one, reads the device's navigation
     * and sends a control; docs/decisions.md "Follow route, phase B") */
    void route_follow(const std::string &id);              /* Follow on BLE GPS: the link card, the device's routes and navigation, then the preview */
    void follow_read();                                    /* the link is up: the device's routes (read only), then its navigation state */
    void follow_read_routes(bool for_sheet);              /* the one listing of the device's routes in this file (read only) */
    void follow_nav_state(bool for_sheet);                /* the one read of what the device navigates */
    void follow_list_done();
    void follow_state_done();
    void follow_plan_now();                                /* plan with the choices made; Which route? or the preview */
    void show_follow_which();
    void follow_which_detail();
    void show_follow_preview();
    void follow_choose(int what, int value);               /* a segment of Direction (0) or Start at (1) */
    void follow_style_segments();
    void follow_do();                                      /* the Follow button: the one confirm and the one start */
    void follow_done();
    void follow_cancel();                                  /* Esc on the start page: cancels only before the write went out */
    void open_nav_sheet(const std::string &id);            /* Navigation controls: the sheet over the route page, the device's state read first */
    void nav_sheet_build();
    void nav_sheet_read();
    void nav_sheet_state_done();
    void nav_sheet_names_done();
    void nav_press(atlas::navlink::NavOp op);             /* a control's row: the one press and the one send */
    void nav_press_done();
    void nav_sheet_esc();                                  /* Esc, Back, a tap outside: the sheet closes (not while a control waits for its answer) */
    bool nav_sheet_open() const;
    bool nav_sheet_busy() const;
    void follow_sheet_closed();                            /* close_sheet() took the controls sheet away */
    bool follow_holds_session() const;                     /* the route page keeps the BLE GPS session: the controls sheet, the Follow result */
    void follow_tick();
    bool follow_key(const key_item &item);
    /* import and export (atlas_routes_io.cpp) */
    void open_routes_import();
    void start_routes_read(const std::string &path);
    void show_routes_import_preview();
    void do_import_routes();
    void open_export_routes(Origin from, const std::string &id, bool all);
    void build_export_routes_page();
    void export_routes_save();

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
    int map_top_ = 0;                      /* the route editor's short view: the widget (and the overlay layer) also reach this far above the view, clipped, so
                                              the engine's zoom buttons (centred in the widget) come up into the view; 0 elsewhere. map_h_ includes it */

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


    /* Places (0.4.0) */
    atlas::PosixFileIo place_io_;
    std::unique_ptr<atlas::PlacesStore> places_;
    bool places_ready_ = false;
    atlas::LoadState places_state_ = atlas::LoadState::Missing;
    std::atomic<int> places_progress_{0};
    std::int64_t places_load_delay_ms_ = 0;     /* demonstration mode: a slow card */
    atlas::SortMode sort_ = atlas::SortMode::Newest;
    bool sort_chosen_ = false;                  /* the user picked a sort: it is kept while the page is open */
    std::string search_;
    std::vector<std::uint32_t> list_ids_;       /* the rows' places, in the order shown */
    std::vector<std::uint32_t> sorted_ids_;     /* every place in the chosen order (the search filters this) */
    std::int64_t list_refreshed_ = 0;
    std::unique_ptr<cp0::ui::TextField> search_field_;
    lv_obj_t *places_count_ = nullptr, *places_hint_ = nullptr, *places_add_ = nullptr, *places_note_ = nullptr;
    lv_obj_t *place_dist_ = nullptr;
    bool hold_latched_ = false;                 /* the finger that held is still down */
    lv_indev_t *hold_indev_ = nullptr;          /* the pointer that is pressed (the one a hold follows until it lifts) */
    lv_indev_t *decoy_pointer_ = nullptr;       /* scenes (DECKATLAS_DECOY_POINTER): a second pointer that never presses, as the launcher's */
    double hold_lat_ = 0, hold_lon_ = 0;        /* the point the hold sheet is about */
    bool cross_on_ = false;                     /* the crosshair of an Add dialog */
    double cross_lat_ = 0, cross_lon_ = 0;
    bool stepping_ = false;                     /* ] and [ are walking the places from step_lat_, step_lon_ */
    double step_lat_ = 0, step_lon_ = 0;
    bool tap_ok_ = false;                       /* a press on the map that has not moved yet */
    lv_obj_t *empty_note_ = nullptr;
    lv_obj_t *menu_name_ = nullptr;             /* demonstration mode: the Menu button's name for the scenes */
    bool covered_ = false;
    bool places_note_shown_ = false;            /* the amber line was counted in the list's layout */
    std::int64_t nav_ms_ = 0;                   /* when a tab or a page last changed */
    std::uint32_t delete_id_ = 0;               /* the place a delete dialog is about */
    double demo_lat_ = 0, demo_lon_ = 0;        /* demonstration mode: where the made-up places are put round */
    int list_top_ = 0;
    std::uint32_t place_id_ = 0, sel_id_ = 0;   /* the place page's place, the selected marker's place */
    bool place_from_map_ = false;
    Origin io_origin_ = Origin::Map;
    std::uint32_t export_one_id_ = 0;
    lv_obj_t *place_head_ = nullptr;
    /* the sheet (the map menu, a row's options) and the text dialog */
    lv_obj_t *sheet_ = nullptr;
    std::unique_ptr<cp0::ui::CompactList> sheet_list_;
    std::function<void(std::intptr_t)> sheet_action_;
    std::unique_ptr<cp0::ui::Dialog> tdlg_;
    std::unique_ptr<cp0::ui::TextField> tfield_;
    std::function<std::string(const std::string &)> tsubmit_;
    std::function<void()> dialog_esc_;          /* a dialog whose Esc and Enter are not the toolkit's (delete: Enter cancels) */
    bool dialog_enter_cancels_ = false;
    /* edit position */
    std::unique_ptr<cp0::ui::TextField> pos_field_;
    std::string pos_orig_text_, pos_fill_text_;
    bool pos_orig_has_ele_ = false, pos_filled_ = false, pos_fill_has_ele_ = false, delete_focus_ = false, places_ctx_set_ = false;
    double pos_orig_ele_ = 0, pos_fill_ele_ = 0;
    int places_saved_ctx_ = 0;
    bool pos_err_ = false, pos_caption_ = false, tcompact_ = false, tdlg_plain_ = false;   /* tdlg_plain_: a text dialog with no word of the T114 (a track's name) */
    bool tdlg_tones_ = false;   /* the Routes rename: the hint grey and the BLE GPS note amber (the toolkit's line is green) */
    lv_obj_t *pos_act_ = nullptr, *pos_cancel_ = nullptr, *pos_save_ = nullptr;
    bool pos_user_scroll_ = false;
    int pos_pad_[3] = {-1, -1, -1};   /* the page body's own top, bottom and row padding, kept while the on-screen keyboard squeezes the page */
    std::vector<lv_obj_t *> tinfo_;
    std::string thint_;
    lv_obj_t *pos_status_ = nullptr, *pos_use_a_ = nullptr, *pos_use_b_ = nullptr;
    /* the markers and the map's own input */
    cp0_map_layer_t *markers_ = nullptr;
    std::vector<cp0_map_marker_t> marker_buf_;
    std::vector<std::uint32_t> marker_ids_;
    atlas::MarkerStyle marker_style_;
    bool marker_style_set_ = false;
    lv_obj_t *menu_btn_ = nullptr;
    int menu_plate_ = 0, menu_dx_ = 0, menu_dy_ = 0, menu_w_ = 0;
    atlas::HoldTracker hold_;
    lv_point_t press_pt_{0, 0};
    bool pressing_map_ = false, hold_fired_ = false;
    lv_area_t bubble_area_{0, 0, -1, -1};
    /* the import */
    atlas::GpxResult parsed_;
    atlas::ImportPlan plan_;
    std::string import_path_, import_dir_, import_error_;
    std::vector<atlas::BrowserRow> gpx_rows_;
    int gpx_req_ = 0;
    std::atomic<int> read_progress_{0};
    std::atomic<int> read_cancel_{0};
    int read_req_ = 0;
    lv_obj_t *read_count_ = nullptr;
    bool export_for_t114_ = false;              /* the Export pages' Where choice is for Back up the T114 */
    T114Ui t114_;
    TracksUi trk_;
    RoutesUi rte_;
    std::shared_ptr<FollowUi> fol_;
    /* the export */
    std::string export_dir_, export_file_;
    atlas::ExportTarget export_default_;
    std::vector<atlas::BrowserRow> folder_rows_;
    std::vector<atlas::BrowserRow> export_roots_;

    /* the cache statistics (Settings) */
    bool stats_known_ = false, stats_busy_ = false, clearing_ = false;
    std::uint64_t stats_disk_ = 0, stats_cap_ = 0, stats_tiles_ = 0;
    std::int64_t last_stats_ = 0;
};

} // namespace atlasui
