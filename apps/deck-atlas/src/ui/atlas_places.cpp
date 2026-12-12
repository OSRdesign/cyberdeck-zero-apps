/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Places (0.4.0): the store's start, the list page, the place page, the sheets (the Map menu, the hold sheet, a
 * row's options), the Add / Rename / Position / Delete dialogs and the notices (see atlas_app.hpp, core/places_model.hpp). The
 * pages are built from the toolkit's pieces: CompactList rows with their affordances (a chevron opens a page, a dot acts, grey
 * is information), Dialog, TextField (the shared rule: the on-screen keyboard only when no physical keyboard is connected).
 * Everything that changes a place goes through core/places_store.hpp and ends in places_changed().
 */
#include "atlas_app.hpp"
#include "atlas_util.hpp"

#include "format.hpp"
#include "gps_fix.hpp"
#include "osk_policy.hpp"
#include "places_demo.hpp"
#include "places_text.hpp"
#include "routes_text.hpp"
#include "t114_text.hpp"

#include "app.hpp"
#include "keyboard_input.h"

#include "cp0_map_widget.h"
#include "cp0_ui_metrics_lvgl.h"

#include <linux/input-event-codes.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <thread>
#include <unistd.h>

namespace atlasui {

namespace {

using cp0::ui::ListRow;
using cp0::ui::RowAffordance;
using cp0::ui::ValueTone;

constexpr std::intptr_t kSortRow = -2;
constexpr std::intptr_t kInfoRow = -3;

enum : std::intptr_t { kPlShow = 1, kPlRename, kPlEditPos, kPlDelete, kPlExportOne, kPlExportAll, kPlImport, kPlSend };
enum : std::intptr_t { kMnPlaces = 1, kMnAddHere, kMnAddCentre, kMnImport, kMnExport, kMnStatus, kMnFollow, kHoldAdd, kHoldMine, kMnT114, kMnTracks, kMnRecord, kMnRoutes };

std::int64_t wall_now() { return static_cast<std::int64_t>(std::time(nullptr)); }

} // namespace

/* ------------------------------------------------------------------------------------------------ helpers */

bool AtlasApp::physical_keyboard()
{
    cdk::osk_policy::Policy *p = cdk::osk_policy::installed();
    if (!p) return false;
    (void)p->allowed(mono_ms());
    if (p->from_file()) return p->input().keyboards > 0;
    return p->fallback_keyboards() > 0;
}

/* The toolkit's rule for a form: while the on-screen keyboard is up nothing of the page lies under it. A text dialog over the map or a list
 * hides what is behind it for that time (the dialog is a card on black; with a physical keyboard there is no on-screen one and nothing hides). */
void AtlasApp::osk_cover()
{
    if (menu_name_) {   /* the scenes' name of the Menu button is no text under a sheet or a dialog */
        if (dialog_ || tdlg_ || sheet_) lv_obj_add_flag(menu_name_, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_remove_flag(menu_name_, LV_OBJ_FLAG_HIDDEN);
    }
    if (sub_ == Sub::EditPos && pos_status_ && pos_field_) {
        /* the keyboard is up: the hint and Cancel / Save give way (the keyboard's Enter saves, its Esc and the header's Esc cancel), the two fills stay above the
         * field, and the field's label says "Enter saves"; an error stays in sight */
        const bool up = cp0::ui::osk::visible();
        if (pos_pad_[0] < 0) {   /* the first look: the page is as the toolkit made it */
            pos_pad_[0] = lv_obj_get_style_pad_top(page_->body(), LV_PART_MAIN);
            pos_pad_[1] = lv_obj_get_style_pad_bottom(page_->body(), LV_PART_MAIN);
            pos_pad_[2] = lv_obj_get_style_pad_row(page_->body(), LV_PART_MAIN);
        }
        if (lv_group_t *g = cdk::input_group(); g && pos_cancel_ && pos_save_) {   /* hidden buttons are no stops of the keyboard walk */
            for (lv_obj_t *b : {pos_cancel_, pos_save_}) {
                if (up && lv_obj_get_group(b) == g) lv_group_remove_obj(b);
                else if (!up && lv_obj_get_group(b) != g) lv_group_add_obj(g, b);
            }
        }
        for (lv_obj_t *o : {pos_status_, pos_act_}) {
            if (!o || (o == pos_status_ && pos_err_)) continue;
            if (up) lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
            else lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
        }
        lv_obj_t *label = lv_obj_get_child(pos_field_->row(), 0);
        if (up != pos_caption_) {
            pos_caption_ = up;
            /* every pixel above the keyboard counts; without it the page is as the toolkit made it (the keys can drop the keyboard by leaving the field) */
            lv_obj_set_style_pad_row(page_->body(), up ? 0 : pos_pad_[2], 0);
            lv_obj_set_style_pad_top(page_->body(), up ? 0 : pos_pad_[0], 0);   /* up: the gap under the header is set below from the room that is left */
            lv_obj_set_style_pad_bottom(page_->body(), up ? 0 : pos_pad_[1], 0);
            if (!up) lv_obj_scroll_to_y(page_->body(), 0, LV_ANIM_OFF);
            if (label) {
                lv_label_set_text(label, up ? atlas::txt::kEnterSaves : atlas::txt::kPosLabel);
                lv_obj_remove_flag(label, LV_OBJ_FLAG_HIDDEN);
            }
            page_->set_title_override(this, nullptr);
            pos_user_scroll_ = false;
        }
        if (up && !pos_user_scroll_) {
            for (lv_indev_t *i = lv_indev_get_next(nullptr); i; i = lv_indev_get_next(i))
                if (lv_indev_get_type(i) == LV_INDEV_TYPE_POINTER && lv_indev_get_state(i) == LV_INDEV_STATE_PRESSED) pos_user_scroll_ = true;
        }
        if (up) {   /* the toolkit scrolls the field to the keyboard's edge; when everything fits above it, nothing scrolls away */
            lv_obj_t *body = page_->body();
            auto total_h = [&] {
                lv_obj_update_layout(body);
                int total = 0;
                for (uint32_t i = 0; i < lv_obj_get_child_count(body); ++i) {
                    lv_obj_t *c = lv_obj_get_child(body, static_cast<int32_t>(i));
                    if (!lv_obj_has_flag(c, LV_OBJ_FLAG_HIDDEN)) total += lv_obj_get_height(c);
                }
                return total;
            };
            /* no room for the caption's line beside the two fills and the field: the caption goes into the header's title slot (the toolkit's way for a dialog) */
            if (label && !lv_obj_has_flag(label, LV_OBJ_FLAG_HIDDEN) && total_h() > lv_obj_get_height(body)) {
                lv_obj_add_flag(label, LV_OBJ_FLAG_HIDDEN);
                page_->set_title_override(this, atlas::txt::kEnterSaves);
            }
            /* a gap under the header: the ring's width and a margin, as far as the room above the keyboard allows (every pixel counts here) */
            {
                const int slack = lv_obj_get_height(body) - total_h();
                const int gap = slack < 0 ? pal::kRingPx + 3 : std::clamp(slack, 0, pal::kRingPx + 3);   /* the fills scroll (640x480): the full gap above them */
                if (lv_obj_get_style_pad_top(body, LV_PART_MAIN) != gap) {
                    lv_obj_set_style_pad_top(body, gap, 0);
                    lv_obj_update_layout(body);
                }
            }
            if (total_h() + lv_obj_get_style_pad_top(body, LV_PART_MAIN) <= lv_obj_get_height(body)) {
                if (lv_obj_get_scroll_y(body) != 0) lv_obj_scroll_to_y(body, 0, LV_ANIM_OFF);
            } else if (!pos_user_scroll_) {
                /* the fills and the field do not both fit (the deck, 640x480): the field is whole at the body's top, the fills lie above it and a drag down reaches them
                 * (asserted every cycle until a finger touches the screen: that drag is the user's) */
                lv_group_t *fg = cdk::input_group();
                lv_obj_t *fo = fg ? lv_group_get_focused(fg) : nullptr;
                const bool on_fill = fo && (fo == pos_use_a_ || fo == pos_use_b_);   /* the ring is on a fill above the field: the page shows it, from the top, whole */
                const int y = on_fill ? 0 : lv_obj_get_y(pos_field_->row());
                /* the scroll range ends where the content ends: room below the field lets it reach the body's top */
                const int room = std::max(0, lv_obj_get_height(body) - lv_obj_get_height(pos_field_->row()));
                if (lv_obj_get_style_pad_bottom(body, LV_PART_MAIN) != room) {
                    lv_obj_set_style_pad_bottom(body, room, 0);
                    lv_obj_update_layout(body);
                }
                if (lv_obj_get_scroll_y(body) != y) lv_obj_scroll_to_y(body, y, LV_ANIM_OFF);
            }
        }
    }
    if (tdlg_) {
        /* a text dialog with the keyboard up: the info lines and the button row give way, the message line says "Enter saves" (Enter adds or saves, Esc cancels) */
        const bool up = cp0::ui::osk::visible();
        auto buttons = [&](bool hide) {   /* the dialog's relayout shows its buttons again: they are hidden again every cycle while the keyboard is up */
            std::vector<lv_obj_t *> stack = {tdlg_->root()};
            while (!stack.empty()) {
                lv_obj_t *o = stack.back();
                stack.pop_back();
                for (uint32_t i = 0; i < lv_obj_get_child_count(o); ++i) {
                    lv_obj_t *c = lv_obj_get_child(o, static_cast<int32_t>(i));
                    if (lv_obj_check_type(c, &lv_button_class)) {
                        if (hide) lv_obj_add_flag(c, LV_OBJ_FLAG_HIDDEN);
                        else lv_obj_remove_flag(c, LV_OBJ_FLAG_HIDDEN);
                    } else {
                        stack.push_back(c);
                    }
                }
            }
        };
        if (up != tcompact_) {
            tcompact_ = up;
            for (lv_obj_t *o : tinfo_) {
                if (up) lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
                else lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
            }
            if (up) text_dialog_message(atlas::txt::kEnterSaves, false);
            else text_dialog_message(thint_, false);
            buttons(up);
        } else if (up) {
            buttons(true);
        }
    } else {
        tcompact_ = false;
    }
    const bool want = tdlg_ && cp0::ui::osk::visible();
    if (want == covered_) return;
    covered_ = want;
    if (map_box_ && sub_ == Sub::None && tab_ == Tab::Map) {
        if (want) lv_obj_add_flag(map_box_, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_remove_flag(map_box_, LV_OBJ_FLAG_HIDDEN);
    }
    if (sub_ == Sub::None) show_tabs(!want);
    if (page_box_) {
        if (want) lv_obj_add_flag(page_box_, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_remove_flag(page_box_, LV_OBJ_FLAG_HIDDEN);
    }
    if (list_) list_->set_hidden(want);
}

bool AtlasApp::have_position(double &lat, double &lon) const
{
    if (!settings_.gps || !gps_status_.has_fix() || gps_status_.stale) return false;
    lat = gps_status_.fix.lat;
    lon = gps_status_.fix.lon;
    return true;
}

void AtlasApp::notice(const std::string &text, bool error)
{
    atlas::Notice n;
    n.text = text;
    n.error = error;
    show_notices({n}, false);   /* a notice may hold a place name: it is not logged */
}

void AtlasApp::refocus()
{
    if (tfield_) focus(tfield_->focus_object());
    else if (pos_field_) focus(pos_field_->focus_object());
    else if (sheet_list_) focus(sheet_list_->focus_object());
    else if (search_field_ && search_field_->editing()) focus(search_field_->focus_object());
    else if (list_) focus(list_->focus_object());
    else if (sub_ == Sub::None && tab_ == Tab::Map && map_) focus(map_);
}

/* ------------------------------------------------------------------------------------------------ the store */

void AtlasApp::places_start()
{
    std::string dir;
    if (demo_) {
        const char *state = std::getenv("APPLAUNCH_STATE_DIR");
        dir = std::string(state && *state ? state : "/tmp") + "/deck-atlas-demo/places";
    } else {
        dir = atlas::places_dir();
    }
    places_ = std::make_unique<atlas::PlacesStore>(dir, place_io_);
    if (demo_) {
        /* the scenes: made-up places round the fixture map's centre (or the view's), a fresh file every run */
        (void)::unlink((dir + "/places.gpx").c_str());
        (void)::unlink((dir + "/places.gpx.bak").c_str());
        (void)::unlink((dir + "/places.gpx.damaged").c_str());
        const char *sc = std::getenv("DECKATLAS_PLACES");
        const std::string scenario = sc && *sc ? sc : "";
        double lat = 0, lon = 0;
        if (demo_lat_ != 0 || demo_lon_ != 0) {
            lat = demo_lat_;
            lon = demo_lon_;
        } else if (settings_.view.set) {
            lat = settings_.view.lat;
            lon = settings_.view.lon;
        } else if (!archives_.empty() && archives_.front().has_bounds) {
            lat = (archives_.front().bounds.south + archives_.front().bounds.north) / 2;
            lon = (archives_.front().bounds.west + archives_.front().bounds.east) / 2;
        }
        if (scenario == "damaged") {
            atlas::make_dirs(dir);
            (void)place_io_.write_atomic(dir + "/places.gpx", "<gpx><wpt lat=\"1\" lon=\"2\"><name>cut");
        } else if (!scenario.empty()) {
            atlas::PlacesStore seed(dir, place_io_);
            seed.load();
            atlas::ImportPlan plan;
            plan.add = atlas::demo_places(scenario, lat, lon);
            seed.apply_import(plan);
        }
        if (const char *d = std::getenv("DECKATLAS_PLACES_DELAY_MS"); d && *d) places_load_delay_ms_ = std::atol(d);
    }
    if (!worker_) return;
    auto st = std::make_shared<atlas::PlacesStore>(dir, place_io_);
    const std::int64_t delay = places_load_delay_ms_;
    worker_->submit([this, st, delay]() -> Worker::Done {
        if (delay > 0) std::this_thread::sleep_for(std::chrono::milliseconds(delay));
        const atlas::LoadState state = st->load(&places_progress_);
        return [this, st, state] {
            *places_ = std::move(*st);
            places_loaded(state);
        };
    });
}

void AtlasApp::places_loaded(atlas::LoadState st)
{
    places_ready_ = true;
    places_state_ = st;
    log_line("places: %d read (%s)", places_->size(),
             st == atlas::LoadState::Ok ? "ok" : st == atlas::LoadState::Missing ? "no file yet" : st == atlas::LoadState::Damaged ? "damaged, kept as .damaged" : "cannot be read");
    if (demo_) {
        if (const char *s = std::getenv("DECKATLAS_PLACE_SELECT"); s && *s) {
            /* a name, or "#2" for the second place stored (a name in another script need not survive a scene file) */
            const int nth = s[0] == '#' ? std::atoi(s + 1) : 0;
            for (std::size_t i = 0; i < places_->places().size(); ++i) {
                const atlas::Place &p = places_->places()[i];
                if (nth > 0 ? static_cast<int>(i) + 1 == nth : p.name == s) sel_id_ = p.id;
            }
        }
    }
    sync_markers(true);
    if (sub_ == Sub::Places) refill_places_list(true);
    if (sub_ == Sub::None && tab_ == Tab::Map && map_) lv_obj_invalidate(map_);
    if (gps_layer_) lv_obj_invalidate(gps_layer_);
}

void AtlasApp::places_changed()
{
    if (sel_id_ && !places_->find(sel_id_)) sel_id_ = 0;
    sync_markers(true);
    if (sub_ == Sub::Places) refill_places_list(false);
    if (gps_layer_) lv_obj_invalidate(gps_layer_);
}

/* ------------------------------------------------------------------------------------------------ the list page */

void AtlasApp::open_places(bool keep_state)
{
    if (tdlg_) close_text_dialog();
    if (dialog_) close_dialog();
    close_sheet();
    if (!keep_state) {
        search_.clear();
        sort_chosen_ = false;
    }
    clear_page_objects();
    lv_obj_add_flag(map_box_, LV_OBJ_FLAG_HIDDEN);
    sub_ = Sub::Places;
    show_tabs(false);
    set_title();
    build_places_list();
    if (keep_state && place_id_ && list_) {   /* back from a place: the highlight is on it */
        for (int i = 0; i < list_->count(); ++i)
            if (list_->row(i).id == static_cast<std::intptr_t>(place_id_)) {
                list_->select(i, false);
                break;
            }
    }
}

void AtlasApp::build_places_list()
{
    using namespace atlas;
    double plat = 0, plon = 0;
    const bool has_pos = have_position(plat, plon);
    if (!sort_chosen_) sort_ = default_sort(has_pos);
    const int x = layout_.roller_x, w = layout_.roller_w;
    const bool kb = physical_keyboard();
    const bool empty = places_ready_ && places_->size() == 0;

    page_box_ = lv_obj_create(page_->root());
    plain(page_box_);
    lv_obj_set_pos(page_box_, x, body_y_);
    lv_obj_set_size(page_box_, w, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(page_box_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(page_box_, space_s_, 0);
    lv_obj_set_style_pad_top(page_box_, space_s_, 0);
    lv_obj_set_style_pad_bottom(page_box_, space_s_, 0);

    /* the bar: Add, and beside it the count */
    lv_obj_t *bar = lv_obj_create(page_box_);
    plain(bar);
    lv_obj_set_size(bar, w, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(bar, space_m_, 0);
    places_add_ = make_button(bar, txt::kButtonAdd, [](lv_event_t *e) {
        auto *self = static_cast<AtlasApp *>(lv_event_get_user_data(e));
        self->post([self] { self->begin_add(false); });
    });
    places_count_ = make_label(bar, caption_px_ + 2, pal::kMuted, false);
    lv_label_set_long_mode(places_count_, LV_LABEL_LONG_MODE_CLIP);
    lv_obj_set_flex_grow(places_count_, 1);

    places_hint_ = make_label(page_box_, caption_px_, pal::kMuted, true);
    lv_obj_set_width(places_hint_, w);
    lv_label_set_text(places_hint_, kb ? txt::kHintCtrl : txt::kHintHold);

    places_note_ = make_label(page_box_, caption_px_, pal::kWarn, true);
    lv_obj_set_width(places_note_, w);
    {
        const std::string note = places_note_text();
        lv_label_set_text(places_note_, note.c_str());
        places_note_shown_ = !note.empty();
        if (note.empty()) lv_obj_add_flag(places_note_, LV_OBJ_FLAG_HIDDEN);
    }

    search_field_.reset();
    if (kb && !empty) {
        cp0::ui::TextFieldSpec spec;
        spec.label = "";
        spec.placeholder = txt::kSearch;
        spec.text = search_;
        spec.max_bytes = 120;
        cp0::ui::TextFieldEvents ev;
        ev.changed = [this](const std::string &t) { post([this, t] { places_search_changed(t); }); };
        ev.submit = [this](const std::string &) {
            post([this] {
                if (search_field_) search_field_->end_edit();
                if (list_) focus(list_->focus_object());
            });
        };
        ev.escape = [this] {
            post([this] {
                if (!search_field_) return;
                if (!search_field_->text().empty()) {
                    search_field_->set_text("");
                    places_search_changed("");
                } else {
                    search_field_->end_edit();
                    back();
                }
            });
        };
        ev.back = [this] { post([this] { back(); }); };
        search_field_ = std::make_unique<cp0::ui::TextField>(page_box_, layout_, std::move(spec), std::move(ev));
        if (lv_obj_t *label = lv_obj_get_child(search_field_->row(), 0)) lv_obj_add_flag(label, LV_OBJ_FLAG_HIDDEN); /* the placeholder says it */
    }

    if (search_field_ && !places_ctx_set_) {
        /* typed letters are text here: the deck's navigation aliases (F X Z C = Up Down Left Right) would turn the "c" of "cat" into a Right on the Sort row and
         * change the sort. With a search field on the page they are off (the arrows, Enter and Esc navigate; Ctrl+O and Ctrl+R stay); restored when the page goes */
        places_saved_ctx_ = static_cast<int>(cp0_keyboard_get_input_context());
        cp0_keyboard_set_input_context(KBD_INPUT_CONTEXT_TEXT);
        places_ctx_set_ = true;
    }
    lv_obj_update_layout(page_box_);
    list_top_ = body_y_ + lv_obj_get_height(page_box_);

    /* the list below it (the empty list: a card of words) */
    cp0::ui::CompactListEvents ev;
    ev.activate = [this](int, std::intptr_t id) { post([this, id] { places_activate(id); }); };
    ev.back = [this] { post([this] { back(); }); };
    make_list_below(std::move(ev));
    const cp0_ui_list_layout_t ll = list_->layout();
    (void)ll;
    if (search_field_) {
        if (lv_group_t *g = cdk::input_group()) lv_group_add_obj(g, search_field_->focus_object());
    }
    focus(list_->focus_object());
    refill_places_list(true);
}

/* The list under a header: its height is a whole number of rows, so a scrolled row is never cut by the list's top or bottom edge. */
void AtlasApp::make_list_below(cp0::ui::CompactListEvents ev, int reserve, bool read_only, const std::vector<cp0::ui::ListRow> *snap)
{
    list_.reset();
    cp0_ui_list_layout_t ll{};
    const int avail = std::max(1, h_ - list_top_ - reserve);
    cp0_ui_list_layout(cp0_ui_metrics_get(), CP0_UI_LIST_COMFORTABLE, layout_.roller_x, list_top_, layout_.roller_w, avail, &ll);
    if (ll.row_h > 0 && avail >= ll.row_h)
        cp0_ui_list_layout(cp0_ui_metrics_get(), CP0_UI_LIST_COMFORTABLE, layout_.roller_x, list_top_, layout_.roller_w, avail / ll.row_h * ll.row_h, &ll);
    if (snap && ll.row_h > 0 && avail >= ll.row_h) {   /* rows of two heights (a group's name and its items): the first rows that fit whole, never a sliver at the bottom */
        int used = 0;
        for (const cp0::ui::ListRow &r : *snap) {
            const int hh = r.kind == cp0::ui::ListRowKind::Section ? ll.section_h : ll.row_h;
            if (used + hh > avail) break;
            used += hh;
        }
        if (used >= ll.row_h) cp0_ui_list_layout(cp0_ui_metrics_get(), CP0_UI_LIST_COMFORTABLE, layout_.roller_x, list_top_, layout_.roller_w, used, &ll);
    }
    list_ = std::make_unique<cp0::ui::CompactList>(page_->root(), ll, std::move(ev), cp0::ui::CompactListOptions{read_only, false, ""});
}

/* The amber line: a damaged or unreadable places.gpx, or no position with the default sort (the list says why it is not by distance). */
std::string AtlasApp::places_note_text() const
{
    using namespace atlas;
    if (!places_ready_) return std::string();
    if (places_state_ == LoadState::Damaged) return txt::kDamagedNote;
    if (places_state_ == LoadState::Unreadable || places_state_ == LoadState::TooBig) return txt::kUnreadableNote;
    double lat = 0, lon = 0;
    if (!have_position(lat, lon) && !sort_chosen_ && places_->size() > 0) return txt::kNoPosition;
    return std::string();
}

void AtlasApp::drop_cut_values(const cp0_ui_list_layout_t &ll, std::vector<cp0::ui::ListRow> &rows) const
{
    auto width = [&](const std::string &s, int px) {
        lv_point_t pt{0, 0};
        lv_text_get_size(&pt, s.c_str(), fonts_ ? fonts_->label(px) : cp0_ui_font_px(px), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        return static_cast<int>(pt.x);
    };
    for (ListRow &r : rows) {
        if (r.kind != cp0::ui::ListRowKind::Item || r.value.empty() || r.tone != ValueTone::Muted) continue;
        const int need = width(r.label, ll.text_px) * 112 / 100 + width(r.value, ll.value_px) + 3 * ll.gap + 2 * ll.inset;
        if (need > ll.w) r.value.clear();
    }
}

/* A value shortened in the middle so that its label stays whole (the list gives the value its room first and cuts the label). */
std::string AtlasApp::fit_value(const cp0_ui_list_layout_t &ll, const std::string &label, const std::string &value) const
{
    auto width = [&](const std::string &s, int px) {
        lv_point_t p{0, 0};
        lv_text_get_size(&p, s.c_str(), fonts_ ? fonts_->label(px) : cp0_ui_font_px(px), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        return static_cast<int>(p.x);
    };
    const int avail = (ll.w - 2 * ll.inset - 2 * ll.gap - width(label, ll.text_px) * 112 / 100) - ll.inset;   /* the bold of a selected row, the chevron */
    int n = atlas::utf8_chars(value);
    std::string v = value;
    while (n > 4 && width(v, ll.value_px) > avail) v = atlas::ellipsize_middle(value, --n);
    return v;
}

void AtlasApp::places_header_text()
{
    if (!places_count_) return;
    using namespace atlas;
    const bool searching = !search_.empty();
    std::string t;
    if (!places_ready_) t = txt::kLoading;
    else t = count_line(static_cast<int>(list_ids_.size()), places_->size(), searching);
    lv_label_set_text(places_count_, t.c_str());
    const bool full = places_ready_ && places_->full();
    lv_obj_set_style_text_color(places_count_, lv_color_hex(full ? pal::kWarn : pal::kMuted), 0);
    if (places_add_) {
        if (!places_ready_ || full) lv_obj_add_state(places_add_, LV_STATE_DISABLED);
        else lv_obj_remove_state(places_add_, LV_STATE_DISABLED);
        lv_obj_set_style_opa(places_add_, (!places_ready_ || full) ? LV_OPA_50 : LV_OPA_COVER, 0);
    }
}

std::vector<cp0::ui::ListRow> AtlasApp::places_rows() const
{
    using namespace atlas;
    std::vector<ListRow> rows;
    if (!places_ready_) {
        rows.push_back(ListRow::item(txt::kLoading, "", ValueTone::Muted, kInfoRow, RowAffordance::Info));
        return rows;
    }
    double plat = 0, plon = 0;
    const bool has_pos = have_position(plat, plon);
    rows.push_back(ListRow::item(txt::kRowSort, sort_label(sort_), ValueTone::Normal, kSortRow, RowAffordance::Edit));
    for (std::uint32_t id : list_ids_) {
        const Place *p = places_->find(id);
        if (!p) continue;
        rows.push_back(ListRow::item(p->name, row_distance(*p, has_pos, plat, plon, settings_.units), ValueTone::Ok, static_cast<std::intptr_t>(id),
                                     RowAffordance::Open));
    }
    if (list_ids_.empty() && !search_.empty()) rows.push_back(ListRow::item(txt::kNoMatch, "", ValueTone::Muted, kInfoRow, RowAffordance::Info));
    return rows;
}

/* The order is computed here (the page opens, Sort changes, the places change, the search types), never while the user looks. */
void AtlasApp::refill_places_list(bool reset)
{
    using namespace atlas;
    if (sub_ != Sub::Places || !list_) return;
    double plat = 0, plon = 0;
    const bool has_pos = have_position(plat, plon);
    sorted_ids_.clear();
    list_ids_.clear();
    if (places_ready_) {
        const std::vector<int> order = sort_order(places_->places(), sort_, has_pos, plat, plon);
        for (int i : order) sorted_ids_.push_back(places_->places()[static_cast<std::size_t>(i)].id);
        const std::vector<int> shown = filter_places(places_->places(), order, search_);
        for (int i : shown) list_ids_.push_back(places_->places()[static_cast<std::size_t>(i)].id);
    }
    /* the card of an empty list (nothing to sort, nothing to search) */
    const bool empty = places_ready_ && places_->size() == 0;
    if (page_box_ && places_note_ && places_note_text().empty() == places_note_shown_) {
        /* the amber line came or went since the list was laid out: the list goes again under the new header */
        post([this] {
            if (sub_ != Sub::Places || dialog_ || tdlg_ || sheet_) return;
            const int sel = list_ ? list_->selected() : 0;
            clear_page_objects();
            build_places_list();
            if (list_ && sel > 0) list_->select(std::min(sel, list_->count() - 1), false);
        });
        return;
    }
    places_header_text();
    std::vector<ListRow> rows;
    if (empty) {
        rows.push_back(ListRow::item(txt::kEmptyTitle, "", ValueTone::Muted, kInfoRow, RowAffordance::Info));
    } else {
        rows = places_rows();
    }
    if (reset) list_->reset_rows(rows, empty ? 0 : (rows.size() > 1 && !search_.empty() ? 1 : 0));
    else list_->set_rows(rows);
    list_refreshed_ = mono_ms();
    if (empty) {
        /* the second line of the card: the words that tell what to do (a wrapped label under the one row) */
        if (!empty_note_) {
            empty_note_ = make_label(page_->root(), caption_px_, pal::kMuted, true);
            lv_obj_set_width(empty_note_, layout_.roller_w - 2 * list_->layout().inset);
        }
        lv_label_set_text(empty_note_, txt::kEmptyText);
        lv_obj_set_pos(empty_note_, layout_.roller_x + list_->layout().inset, list_top_ + list_->layout().row_h + space_s_);
        lv_obj_remove_flag(empty_note_, LV_OBJ_FLAG_HIDDEN);
    } else if (empty_note_) {
        lv_obj_add_flag(empty_note_, LV_OBJ_FLAG_HIDDEN);
    }
}

void AtlasApp::places_search_changed(const std::string &text)
{
    if (sub_ != Sub::Places) return;
    search_ = text;
    refill_places_list(true);
}

void AtlasApp::places_cycle_sort()
{
    double plat = 0, plon = 0;
    const bool has_pos = have_position(plat, plon);
    sort_ = atlas::next_sort(sort_, has_pos);
    sort_chosen_ = true;
    const int sel = list_ ? list_->selected() : 0;
    refill_places_list(true);
    if (list_) list_->select(std::max(0, sel), false);
}

void AtlasApp::places_activate(std::intptr_t id)
{
    if (dialog_ || tdlg_ || sheet_) return;
    if (id == kSortRow) {
        places_cycle_sort();
        return;
    }
    if (id <= 0) return;
    open_place(static_cast<std::uint32_t>(id), false);
}

/* ------------------------------------------------------------------------------------------------ the place page */

void AtlasApp::open_place(std::uint32_t id, bool from_map)
{
    if (!places_ || !places_->find(id)) return;
    if (tdlg_) close_text_dialog();
    close_sheet();
    clear_page_objects();
    lv_obj_add_flag(map_box_, LV_OBJ_FLAG_HIDDEN);
    sub_ = Sub::Place;
    place_id_ = id;
    place_from_map_ = from_map;
    show_tabs(false);
    set_title();
    build_place_page();
}

void AtlasApp::build_place_page()
{
    using namespace atlas;
    const Place *p = places_->find(place_id_);
    if (!p) return;
    double plat = 0, plon = 0;
    const bool has_pos = have_position(plat, plon);
    const int x = layout_.roller_x, w = layout_.roller_w, inset = space_m_;
    const lv_font_t *name_font = fonts_ ? fonts_->label(body_px_ + 2) : cp0_ui_font_px(body_px_ + 2);
    const int name_lh = lv_font_get_line_height(name_font);

    page_box_ = lv_obj_create(page_->root());
    plain(page_box_);
    lv_obj_set_pos(page_box_, x, body_y_);
    lv_obj_set_size(page_box_, w, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(page_box_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(page_box_, 2, 0);
    lv_obj_set_style_pad_top(page_box_, space_s_, 0);
    lv_obj_set_style_pad_bottom(page_box_, space_s_, 0);
    lv_obj_set_style_pad_hor(page_box_, inset, 0);
    const int tw = w - 2 * inset;

    lv_obj_t *name = lv_label_create(page_box_);
    lv_obj_set_style_text_font(name, name_font, 0);
    lv_obj_set_style_text_color(name, lv_color_hex(pal::kText), 0);
    lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(name, tw, 2 * name_lh);          /* at most two lines, then dots */
    lv_obj_remove_flag(name, LV_OBJ_FLAG_SCROLLABLE);
    lv_label_set_text(name, p->name.c_str());
    {
        lv_point_t sz{0, 0};
        lv_text_get_size(&sz, p->name.c_str(), name_font, 0, 0, tw, LV_TEXT_FLAG_NONE);
        lv_obj_set_height(name, std::min<int>(2 * name_lh, std::max<int>(name_lh, sz.y)));   /* one line takes one line */
    }

    place_dist_ = make_label(page_box_, caption_px_ + 2, pal::kOk, false);
    lv_label_set_long_mode(place_dist_, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_width(place_dist_, tw);
    const std::string d2 = bubble_text(*p, has_pos, plat, plon, settings_.units).line2;
    lv_label_set_text(place_dist_, d2.c_str());
    if (d2.empty()) lv_obj_add_flag(place_dist_, LV_OBJ_FLAG_HIDDEN);

    auto text_block = [&](const char *head, const std::string &t, std::uint32_t rgb, int lines) {
        if (t.empty()) return;
        if (head) {
            lv_obj_t *hl = make_label(page_box_, caption_px_, pal::kMuted, false);
            lv_label_set_text(hl, head);
            lv_obj_set_style_text_letter_space(hl, 1, 0);
        }
        const lv_font_t *f = fonts_ ? fonts_->label(caption_px_ + 2) : cp0_ui_font_px(caption_px_ + 2);
        lv_obj_t *l = lv_label_create(page_box_);
        lv_obj_set_style_text_font(l, f, 0);
        lv_obj_set_style_text_color(l, lv_color_hex(rgb), 0);
        lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_remove_flag(l, LV_OBJ_FLAG_SCROLLABLE);
        lv_label_set_text(l, t.c_str());
        lv_point_t sz{0, 0};
        lv_text_get_size(&sz, t.c_str(), f, 0, 0, tw, LV_TEXT_FLAG_NONE);
        lv_obj_set_size(l, tw, std::min<int>(lines * lv_font_get_line_height(f), sz.y));
    };
    text_block("NOTE", p->note, 0xC8CCCD, 3);
    text_block(nullptr, t114_note(p->name), pal::kMuted, 5);

    lv_obj_update_layout(page_box_);
    list_top_ = body_y_ + lv_obj_get_height(page_box_);
    cp0::ui::CompactListEvents ev;
    ev.activate = [this](int, std::intptr_t id) { post([this, id] { place_activate(id); }); };
    ev.back = [this] { post([this] { back(); }); };
    make_list_below(std::move(ev));
    const cp0_ui_list_layout_t ll = list_->layout();
    (void)ll;
    std::vector<ListRow> rows;
    for (const atlas::DetailRow &r : atlas::detail_rows(*p, settings_.units)) {
        std::string value = r.value;
        /* the label is the fixed word: a created time that does not fit beside it is the date alone, then shortened */
        if (r.label == atlas::txt::kLabelCreated && value.size() > 10 && fit_value(ll, r.label, value) != value) value = value.substr(0, 10);
        rows.push_back(ListRow::item(r.label, fit_value(ll, r.label, value), ValueTone::Muted, kInfoRow, RowAffordance::Info));
    }
    rows.push_back(ListRow::item(txt::kActShow, "", ValueTone::Normal, kPlShow, RowAffordance::Action));
    rows.push_back(ListRow::item(txt::kActRename, "", ValueTone::Normal, kPlRename, RowAffordance::Open));
    rows.push_back(ListRow::item(txt::kActEditPos, "", ValueTone::Normal, kPlEditPos, RowAffordance::Open));
    rows.push_back(ListRow::item(txt::kActSendT114, "", ValueTone::Normal, kPlSend, RowAffordance::Action));
    rows.push_back(ListRow::item(txt::kActDelete, txt::kActAsks, ValueTone::Bad, kPlDelete, RowAffordance::Action));
    /* the highlight starts on the first action: Up reaches the information, Enter acts at once */
    list_->reset_rows(rows, 4);
    focus(list_->focus_object());
}

void AtlasApp::place_activate(std::intptr_t id)
{
    if (dialog_ || tdlg_ || sheet_) return;
    switch (id) {
    case kPlShow: show_place_on_map(place_id_); break;
    case kPlRename: ask_rename(place_id_); break;
    case kPlEditPos: open_edit_position(place_id_); break;
    case kPlDelete: confirm_delete(place_id_); break;
    case kPlSend: t114_send_place(place_id_, Origin::Place); break;
    default: break;
    }
}

void AtlasApp::place_back()
{
    if (place_from_map_) set_tab(Tab::Map);
    else open_places(true);
}

void AtlasApp::show_place_on_map(std::uint32_t id)
{
    const atlas::Place *p = places_->find(id);
    if (!p) return;
    const double lat = p->lat, lon = p->lon;
    if (follow_.on()) set_follow(false);
    set_tab(Tab::Map);
    sel_id_ = id;
    if (map_) {
        int zmin = 0, zmax = 18;
        cp0_map_get_zoom_range(map_, &zmin, &zmax);
        const int z = std::max(cp0_map_get_zoom(map_), std::min(16, zmax));
        cp0_map_set_zoom(map_, z);
        set_visible_center(lat, lon);
    }
    update_marker_style(true);
    if (gps_layer_) lv_obj_invalidate(gps_layer_);
}

/* ------------------------------------------------------------------------------------------------ delete */

void AtlasApp::confirm_delete(std::uint32_t id)
{
    const atlas::Place *p = places_->find(id);
    if (!p) return;
    close_dialog();
    cp0::ui::DialogSpec spec;
    spec.title = atlas::delete_title(p->name, 22);
    spec.page = page_.get();
    /* the focus is on Cancel: Enter alone cancels (it is the dialog's primary button), Esc cancels, Delete is touch or a deliberate Tab-free tap */
    spec.buttons.push_back({atlas::txt::kCancel, cp0::ui::ButtonRole::Primary, [this] { post([this] { close_dialog(); }); }});
    /* the scenes tap the red button by a name the page's own "Delete" row does not share: a blank at the end (demonstration mode only; nothing shows) */
    spec.buttons.push_back({demo_ ? std::string(atlas::txt::kActDelete) + " " : std::string(atlas::txt::kActDelete), cp0::ui::ButtonRole::Destructive, [this, id] {
                                post([this, id] {
                                    close_dialog();
                                    delete_place(id);
                                });
                            }});
    dialog_ = std::make_unique<cp0::ui::Dialog>(page_->root(), layout_, std::move(spec));
    dialog_->add_text(atlas::txt::kDeleteText1);
    dialog_->add_text(atlas::txt::kDeleteText2);
    dialog_->relayout();
    dialog_esc_ = [this] { close_dialog(); };
    delete_id_ = id;
    delete_focus_ = false;
    style_delete_focus();
    focus(dialog_->focus_object());
}

/* A ring on the delete dialog's focused button (the toolkit's dialog has only Enter and Esc). */
void AtlasApp::style_delete_focus()
{
    if (!dialog_) return;
    int n = 0;
    std::vector<lv_obj_t *> stack = {dialog_->root()};
    while (!stack.empty()) {
        lv_obj_t *o = stack.back();
        stack.pop_back();
        for (uint32_t i = 0; i < lv_obj_get_child_count(o); ++i) {
            lv_obj_t *c = lv_obj_get_child(o, static_cast<int32_t>(i));
            if (lv_obj_check_type(c, &lv_button_class)) {
                const bool focused = (n == 0) != delete_focus_;   /* button 0 is Cancel, button 1 Delete */
                lv_obj_set_style_outline_width(c, focused ? pal::kRingPx : 0, 0);
                lv_obj_set_style_outline_pad(c, -pal::kRingPx, 0);   /* inside the button: complete wherever it sits */
                lv_obj_set_style_outline_color(c, lv_color_hex(pal::kFocus), 0);
                lv_obj_set_style_outline_opa(c, LV_OPA_COVER, 0);
                ++n;
            } else {
                stack.push_back(c);
            }
        }
    }
}

void AtlasApp::delete_place(std::uint32_t id)
{
    const atlas::Place *p = places_->find(id);
    if (!p) return;
    const std::string name = p->name;
    const atlas::StoreResult r = places_->remove(id);
    if (r != atlas::StoreResult::Ok) {
        notice(atlas::txt::kNoticeReadOnly, true);
        return;
    }
    log_line("place deleted (%d left)", places_->size());
    notice(atlas::name_notice(name, "deleted", 22));
    places_changed();
    if (sub_ == Sub::Place) place_back();
}

/* ------------------------------------------------------------------------------------------------ the text dialog */

void AtlasApp::ask_text_dialog(const std::string &title, const std::vector<std::string> &lines, const std::string &text, bool select_all,
                               const std::string &hint, const std::string &primary, std::function<std::string(const std::string &)> submit)
{
    if (tdlg_) return;
    close_dialog();
    tsubmit_ = std::move(submit);
    cp0::ui::DialogSpec spec;
    spec.title = title;
    spec.page = page_.get();
    spec.message_line = true;
    spec.buttons.push_back({atlas::txt::kCancel, cp0::ui::ButtonRole::Cancel, [this] { post([this] { close_text_dialog(); }); }});
    spec.buttons.push_back({primary, cp0::ui::ButtonRole::Primary, [this] {
                                post([this] {
                                    if (!tdlg_ || !tfield_ || !tsubmit_) return;
                                    const std::string err = tsubmit_(tfield_->text());
                                    if (err.empty()) close_text_dialog();
                                    else text_dialog_message(err, true);
                                });
                            }});
    tdlg_ = std::make_unique<cp0::ui::Dialog>(page_->root(), layout_, std::move(spec));
    tinfo_.clear();
    tcompact_ = false;
    thint_ = hint;
    for (const std::string &l : lines)
        if (!l.empty()) tinfo_.push_back(tdlg_->add_text(l));
    cp0::ui::TextFieldSpec fs;
    fs.label = "";
    fs.text = text;
    fs.max_bytes = static_cast<std::size_t>(atlas::kNameMaxChars) * 4;
    cp0::ui::TextFieldEvents fe;
    fe.changed = [this, hint](const std::string &t) {
        post([this, hint, t] {
            if (!tdlg_) return;
            if (tcompact_) return;   /* the caption stays while the keyboard is up */
            const std::string note = tdlg_plain_ ? std::string() : atlas::t114_note(atlas::clean_name(t));
            text_dialog_message(note.empty() ? hint : note, false, !note.empty());
        });
    };
    fe.submit = [this](const std::string &t) {
        post([this, t] {
            if (!tdlg_ || !tsubmit_) return;
            const std::string err = tsubmit_(t);
            if (err.empty()) close_text_dialog();
            else text_dialog_message(err, true);
        });
    };
    fe.escape = [this] { post([this] { close_text_dialog(); }); };
    fe.back = [this] { post([this] { close_text_dialog(); }); };
    tfield_ = std::make_unique<cp0::ui::TextField>(tdlg_->body(), tdlg_->field_layout(), std::move(fs), std::move(fe));
    if (lv_obj_t *label = lv_obj_get_child(tfield_->row(), 0)) lv_obj_add_flag(label, LV_OBJ_FLAG_HIDDEN);
    {
        const std::string first_note = tdlg_plain_ ? std::string() : atlas::t114_note(atlas::clean_name(text));
        text_dialog_message(first_note.empty() ? hint : first_note, false, !first_note.empty());
    }
    if (lv_group_t *g = cdk::input_group()) {
        lv_group_add_obj(g, tfield_->focus_object());
        lv_group_focus_obj(tfield_->focus_object());
    }
    tfield_->begin_edit();   /* the on-screen keyboard shows by itself when no physical keyboard is connected */
    if (select_all) tfield_->select_all();
}

/* The line under the field (the toolkit's status line, the last child of the body): wrapped, so a long note (what the BLE GPS keeps of a name) is read whole;
 * one line with dots while the keyboard is up (the dialog is short then). The Routes rename has its own tones: the hint grey, the note amber. */
void AtlasApp::text_dialog_message(const std::string &text, bool error, bool note)
{
    if (!tdlg_) return;
    tdlg_->set_message(text, error);
    lv_obj_t *body = tdlg_->body();
    lv_obj_t *m = body ? lv_obj_get_child(body, -1) : nullptr;
    if (m && lv_obj_check_type(m, &lv_label_class)) {
        if (tcompact_) {
            lv_label_set_long_mode(m, LV_LABEL_LONG_MODE_DOTS);
            const lv_font_t *f = lv_obj_get_style_text_font(m, LV_PART_MAIN);
            lv_obj_set_height(m, f ? lv_font_get_line_height(f) : LV_SIZE_CONTENT);
        } else {
            lv_label_set_long_mode(m, LV_LABEL_LONG_MODE_WRAP);
            lv_obj_set_height(m, LV_SIZE_CONTENT);
        }
        if (tdlg_tones_ && !error) lv_obj_set_style_text_color(m, lv_color_hex(note ? pal::kWarn : pal::kMuted), 0);
    }
    tdlg_->relayout();
}

void AtlasApp::close_text_dialog()
{
    if (!tdlg_) return;
    /* never delete the box inside its own event: the objects go at the next LVGL cycle */
    auto *pending = new std::pair<std::unique_ptr<cp0::ui::TextField>, std::unique_ptr<cp0::ui::Dialog>>(std::move(tfield_), std::move(tdlg_));
    if (pending->second) lv_obj_add_flag(pending->second->root(), LV_OBJ_FLAG_HIDDEN);
    if (pending->first && pending->first->editing()) pending->first->end_edit();
    lv_async_call(
        [](void *p) { delete static_cast<std::pair<std::unique_ptr<cp0::ui::TextField>, std::unique_ptr<cp0::ui::Dialog>> *>(p); }, pending);
    tsubmit_ = nullptr;
    tinfo_.clear();
    tcompact_ = false;
    tdlg_plain_ = false;
    tdlg_tones_ = false;
    cross_on_ = false;
    request_markers_redraw();
    refocus();
}

void AtlasApp::ask_rename(std::uint32_t id)
{
    const atlas::Place *p = places_->find(id);
    if (!p) return;
    ask_text_dialog(atlas::txt::kRenameTitle, {}, p->name, true, atlas::txt::kRenameHint, atlas::txt::kSave, [this, id](const std::string &text) -> std::string {
        if (atlas::clean_name(text).empty()) return atlas::txt::kNameNeeded;
        const atlas::StoreResult r = places_->rename(id, text);
        if (r != atlas::StoreResult::Ok) return atlas::txt::kNoticeReadOnly;
        notice(atlas::txt::kNoticeRenamed);
        places_changed();
        if (sub_ == Sub::Place) {
            clear_page_objects();
            build_place_page();
        }
        return "";
    });
}

/* ------------------------------------------------------------------------------------------------ add */

void AtlasApp::ask_add(const std::vector<std::string> &lines, double lat, double lon, bool has_ele, double ele)
{
    ask_text_dialog(atlas::txt::kAddTitle, lines, places_->next_default_name(), true, "", atlas::txt::kAddButton,
                    [this, lat, lon, has_ele, ele](const std::string &text) -> std::string {
                        atlas::Place p;
                        p.name = text;                                  /* empty: the store gives "Place n" */
                        p.lat = lat;
                        p.lon = lon;
                        p.has_ele = has_ele;
                        p.ele = ele;
                        p.has_time = true;
                        p.time = wall_now();
                        std::uint32_t id = 0;
                        const atlas::StoreResult r = places_->add(p, &id);
                        if (r == atlas::StoreResult::Full) return atlas::txt::kFullDialogText;
                        if (r != atlas::StoreResult::Ok) return atlas::txt::kNoticeReadOnly;
                        const atlas::Place *q = places_->find(id);
                        const std::string name = q ? q->name : atlas::default_name(1);
                        notice(atlas::name_notice(name, "added", 22));
                        log_line("place added (%d of %d)", places_->size(), atlas::kPlacesMax);
                        sel_id_ = id;
                        places_changed();
                        return "";
                    });
}

void AtlasApp::begin_add(bool here)
{
    if (!places_ready_) {
        notice(atlas::txt::kLoading);
        return;
    }
    if (places_->full()) {
        message(atlas::txt::kFullTitle, atlas::txt::kFullDialogText);
        return;
    }
    if (here) {
        const atlas::AddHere st = atlas::add_here_state(settings_.gps, gps_status_.has_fix(), gps_status_.stale, gps_status_.age_ms);
        if (st != atlas::AddHere::Ok) {
            const atlas::AddWords wd = atlas::add_here_words(st);
            close_dialog();
            cp0::ui::DialogSpec spec;
            spec.title = wd.title;
            spec.page = page_.get();
            spec.buttons.push_back({atlas::txt::kAddAtCentre, cp0::ui::ButtonRole::Normal, [this] {
                                        post([this] {
                                            close_dialog();
                                            begin_add(false);
                                        });
                                    }});
            spec.buttons.push_back({atlas::txt::kOk, cp0::ui::ButtonRole::Primary, [this] { post([this] { close_dialog(); }); }});
            dialog_ = std::make_unique<cp0::ui::Dialog>(page_->root(), layout_, std::move(spec));
            dialog_->add_text(wd.text);
            dialog_->relayout();
            dialog_esc_ = [this] { close_dialog(); };
            focus(dialog_->focus_object());
            return;
        }
        const atlas::Fix &f = gps_status_.fix;
        const bool ele = f.has_alt && gps_status_.kind == atlas::GpsStatus::Kind::Fix3D;
        const double acc = f.hdop > 0 ? atlas::accuracy_from_hdop(f.hdop) : 0;
        ask_add({atlas::add_position_line(false, f.lat, f.lon), atlas::add_detail_line(false, ele, f.alt_m, acc, settings_.units)}, f.lat, f.lon, ele,
                f.alt_m);
        return;
    }
    double lat = 0, lon = 0;
    visible_center(lat, lon);
    cross_on_ = true;
    cross_lat_ = lat;
    cross_lon_ = lon;
    request_markers_redraw();
    ask_add({atlas::add_position_line(true, lat, lon), atlas::add_detail_line(true, false, 0, 0, settings_.units)}, lat, lon, false, 0);
}

void AtlasApp::add_at_point(double lat, double lon)
{
    if (!places_ready_) {
        notice(atlas::txt::kLoading);
        return;
    }
    if (places_->full()) {
        message(atlas::txt::kFullTitle, atlas::txt::kFullDialogText);
        return;
    }
    cross_on_ = true;
    cross_lat_ = lat;
    cross_lon_ = lon;
    request_markers_redraw();
    ask_add({std::string("Point:\n") + atlas::coord_label(lat, true) + "  " + atlas::coord_label(lon, false), atlas::txt::kNoElevation}, lat, lon, false, 0);
}

/* ------------------------------------------------------------------------------------------------ edit position */

void AtlasApp::open_edit_position(std::uint32_t id)
{
    const atlas::Place *p = places_->find(id);
    if (!p) return;
    close_sheet();
    clear_page_objects();
    lv_obj_add_flag(map_box_, LV_OBJ_FLAG_HIDDEN);
    sub_ = Sub::EditPos;
    place_id_ = id;
    show_tabs(false);
    set_title();
    pos_field_.reset();
    pos_err_ = false;
    lv_obj_t *col = page_->body();
    lv_obj_set_style_pad_row(col, space_s_, 0);
    const int half = (layout_.roller_w - space_s_) / 2;
    /* two buttons to a row, whatever the width (the page never grows a third row) */
    auto two = [&](lv_obj_t *parent) {
        lv_obj_t *row = lv_obj_create(parent);
        plain(row);
        lv_obj_set_size(row, layout_.roller_w, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_style_pad_column(row, space_s_, 0);
        return row;
    };
    auto fit_buttons = [&](lv_obj_t *row) {
        for (uint32_t i = 0; i < lv_obj_get_child_count(row); ++i) {
            lv_obj_t *b = lv_obj_get_child(row, static_cast<int32_t>(i));
            lv_obj_set_style_min_width(b, 0, 0);
            lv_obj_set_width(b, half);
            lv_obj_set_style_pad_hor(b, space_s_, 0);
        }
    };
    /* the two fills ABOVE the field: they stay in reach while the on-screen keyboard is up (owner: "Put the two buttons above the field") */
    lv_obj_t *fills = two(col);
    pos_use_a_ = make_button(fills, atlas::txt::kUseCentre, [](lv_event_t *e) {
        auto *self = static_cast<AtlasApp *>(lv_event_get_user_data(e));
        self->post([self] {
            double lat = 0, lon = 0;
            self->visible_center(lat, lon);
            self->edit_pos_set(lat, lon, false, 0);   /* the map centre has no elevation */
        });
    });
    pos_use_b_ = make_button(fills, atlas::txt::kUseMine, [](lv_event_t *e) {
        auto *self = static_cast<AtlasApp *>(lv_event_get_user_data(e));
        self->post([self] {
            double lat = 0, lon = 0;
            if (self->have_position(lat, lon)) {
                const atlas::Fix &f = self->gps_status_.fix;
                const bool ele = f.has_alt && self->gps_status_.kind == atlas::GpsStatus::Kind::Fix3D;   /* from the fix when it has one, else cleared */
                self->edit_pos_set(lat, lon, ele, f.alt_m);
                return;
            }
            const atlas::AddWords w = atlas::add_here_words(atlas::add_here_state(self->settings_.gps, self->gps_status_.has_fix(), self->gps_status_.stale,
                                                                                    self->gps_status_.age_ms));
            self->message(w.title, w.text);
        });
    });
    fit_buttons(fills);
    cp0::ui::TextFieldSpec spec;
    spec.label = atlas::txt::kPosLabel;
    spec.text = atlas::position_text(p->lat, p->lon);
    pos_orig_text_ = spec.text;
    pos_orig_has_ele_ = p->has_ele;
    pos_orig_ele_ = p->ele;
    pos_filled_ = false;
    spec.max_bytes = 80;
    cp0::ui::TextFieldEvents ev;
    ev.submit = [this](const std::string &) { post([this] { edit_pos_save(); }); };
    ev.back = [this] { post([this] { back(); }); };
    pos_field_ = std::make_unique<cp0::ui::TextField>(col, layout_, std::move(spec), std::move(ev));
    pos_status_ = make_label(col, caption_px_, pal::kMuted, true);
    lv_obj_set_width(pos_status_, layout_.roller_w);
    lv_label_set_text(pos_status_, atlas::txt::kPosHint);
    pos_act_ = two(col);
    pos_cancel_ = make_button(pos_act_, atlas::txt::kCancel, [](lv_event_t *e) {
        auto *self = static_cast<AtlasApp *>(lv_event_get_user_data(e));
        self->post([self] { self->back(); });
    });
    pos_save_ = make_button(pos_act_, atlas::txt::kSave, [](lv_event_t *e) {
        auto *self = static_cast<AtlasApp *>(lv_event_get_user_data(e));
        self->post([self] { self->edit_pos_save(); });
    });
    fit_buttons(pos_act_);
    /* the keyboard path (docs/decisions.md, "Edit position, by key"): the four buttons join the input group around the field, in the page's order, with a ring
     * where the focus is; the toolkit's field already steps the group with Tab, Up and Down while it edits */
    if (lv_group_t *g = cdk::input_group()) {
        for (lv_obj_t *b : {pos_use_a_, pos_use_b_, pos_cancel_, pos_save_}) {
            lv_obj_set_style_outline_width(b, pal::kRingPx, LV_STATE_FOCUS_KEY);
            lv_obj_set_style_outline_pad(b, -pal::kRingPx, LV_STATE_FOCUS_KEY);   /* inside the button: the button rows and the body clip nothing */
            lv_obj_set_style_outline_color(b, lv_color_hex(pal::kFocus), LV_STATE_FOCUS_KEY);
            lv_obj_set_style_outline_opa(b, LV_OPA_COVER, LV_STATE_FOCUS_KEY);
            lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLL_ON_FOCUS);   /* the page places itself (osk_cover): a focus must not push it up under the header */
            lv_obj_remove_flag(b, LV_OBJ_FLAG_CLICK_FOCUSABLE);   /* a tap must not take the focus from the field: the keyboard stays up, as before */
        }
        lv_group_add_obj(g, pos_use_a_);
        lv_group_add_obj(g, pos_use_b_);
        focus(pos_field_->focus_object());
        lv_group_add_obj(g, pos_cancel_);
        lv_group_add_obj(g, pos_save_);
    }
    focus(pos_field_->focus_object());   /* editing starts: the keyboard shows when the shared rule allows it */
}

void AtlasApp::edit_pos_set(double lat, double lon, bool has_ele, double ele)
{
    if (!pos_field_) return;
    pos_fill_text_ = atlas::position_text(lat, lon);
    pos_filled_ = true;
    pos_fill_has_ele_ = has_ele;
    pos_fill_ele_ = ele;
    pos_field_->set_text(pos_fill_text_);
    /* a tap on a fill took the focus from the field: it goes back, so the keyboard stays up for the next fill or Enter */
    focus(pos_field_->focus_object());
    if (!pos_field_->editing()) pos_field_->begin_edit();
    if (pos_status_) {
        lv_label_set_text(pos_status_, atlas::txt::kPosHint);
        lv_obj_set_style_text_color(pos_status_, lv_color_hex(pal::kMuted), 0);
        pos_err_ = false;
    }
}

void AtlasApp::edit_pos_save()
{
    if (!pos_field_ || sub_ != Sub::EditPos) return;
    const atlas::PosParse pp = atlas::parse_position(pos_field_->text());
    if (pp.err != atlas::PosError::None) {
        lv_label_set_text(pos_status_, atlas::pos_error_text(pp.err));
        lv_obj_set_style_text_color(pos_status_, lv_color_hex(pal::kBad), 0);
        pos_err_ = true;
        lv_obj_remove_flag(pos_status_, LV_OBJ_FLAG_HIDDEN);
        focus(pos_field_->focus_object());   /* the field stays: Enter stopped the editing, it goes on */
        if (!pos_field_->editing()) pos_field_->begin_edit();
        return;
    }
    const atlas::EleChoice ec = atlas::elevation_after_edit(pos_field_->text(), pos_orig_text_, pos_orig_has_ele_, pos_orig_ele_, pos_filled_, pos_fill_text_,
                                                            pos_fill_has_ele_, pos_fill_ele_);
    const atlas::StoreResult r = places_->set_position(place_id_, pp.lat, pp.lon, ec.has, ec.ele);
    if (r != atlas::StoreResult::Ok) {
        lv_label_set_text(pos_status_, atlas::txt::kNoticeReadOnly);
        lv_obj_set_style_text_color(pos_status_, lv_color_hex(pal::kBad), 0);
        return;
    }
    notice(atlas::txt::kNoticePosition);
    places_changed();
    open_place(place_id_, place_from_map_);
}

/* ------------------------------------------------------------------------------------------------ the sheet */

void AtlasApp::close_sheet(bool refocus_after)
{
    if (!sheet_) return;
    if (nav_sheet_open()) follow_sheet_closed();   /* the controls sheet (atlas_route_follow.cpp) */
    sheet_list_.reset();
    lv_obj_delete(sheet_);
    sheet_ = nullptr;
    sheet_action_ = nullptr;
    if (refocus_after) refocus();
}

/* A sheet of the launcher's look over the page: a title, rows (a chevron opens a page, a dot acts), a hint. A tap outside it, Esc or the
 * header's Esc closes it. */
void AtlasApp::open_sheet(const std::string &title, std::vector<cp0::ui::ListRow> rows, std::function<void(std::intptr_t)> on_row)
{
    close_sheet();
    sheet_action_ = std::move(on_row);
    const int body_h = h_ - body_y_;
    sheet_ = lv_obj_create(page_->root());
    plain(sheet_);
    lv_obj_add_flag(sheet_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(sheet_, 0, body_y_);
    lv_obj_set_size(sheet_, w_, body_h);
    lv_obj_set_style_bg_color(sheet_, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(sheet_, LV_OPA_50, 0);
    lv_obj_add_event_cb(sheet_, [](lv_event_t *e) {
        auto *self = static_cast<AtlasApp *>(lv_event_get_user_data(e));
        if (lv_event_get_target(e) == self->sheet_) self->post([self] { self->close_sheet(); });   /* a tap outside the panel */
    }, LV_EVENT_CLICKED, this);

    const int pw = std::min(w_ - 2 * space_s_, std::max(layout_.roller_w, std::min(w_ - 2 * space_s_, 360)));
    cp0_ui_list_layout_t probe{};
    cp0_ui_list_layout(cp0_ui_metrics_get(), CP0_UI_LIST_COMFORTABLE, 0, 0, pw, 1000, &probe);
    const lv_font_t *tf = fonts_ ? fonts_->label(body_px_) : cp0_ui_font_px(body_px_);
    const lv_font_t *cf = fonts_ ? fonts_->label(caption_px_) : cp0_ui_font_px(caption_px_);
    const int pad = space_m_;
    const int title_w = pw - 2 * pad;
    lv_point_t ts{0, 0};
    lv_text_get_size(&ts, title.c_str(), tf, 0, 0, title_w, LV_TEXT_FLAG_NONE);
    const int title_h = std::min<int>(2 * lv_font_get_line_height(tf), std::max<int>(lv_font_get_line_height(tf), ts.y));
    const int hint_h = lv_font_get_line_height(cf);
    const int rows_h = static_cast<int>(rows.size()) * probe.row_h;
    const int chrome = pad + title_h + space_s_ + space_s_ + hint_h + pad;
    const int max_h = body_h - 2 * space_s_;
    const int list_h = std::max(probe.row_h, std::min(rows_h, max_h - chrome));
    const int ph = chrome + list_h;
    lv_obj_t *panel = lv_obj_create(sheet_);
    plain(panel);
    lv_obj_add_flag(panel, LV_OBJ_FLAG_CLICKABLE);   /* a tap on the panel's chrome does nothing, and is not "outside" */
    lv_obj_set_size(panel, pw, ph);
    lv_obj_set_pos(panel, (w_ - pw) / 2, std::max(space_s_, (body_h - ph) / 2));
    lv_obj_set_style_bg_color(panel, lv_color_hex(0x1C1C1C), 0);
    lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(panel, layout_.esc_radius, 0);
    lv_obj_set_style_border_width(panel, 2, 0);
    lv_obj_set_style_border_color(panel, lv_color_hex(pal::kBar), 0);

    lv_obj_t *tl = lv_label_create(panel);
    lv_obj_set_style_text_font(tl, tf, 0);
    lv_obj_set_style_text_color(tl, lv_color_hex(pal::kWarn), 0);
    lv_label_set_long_mode(tl, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_remove_flag(tl, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(tl, title_w, title_h);
    lv_obj_set_pos(tl, pad, pad);
    lv_label_set_text(tl, title.c_str());

    cp0_ui_list_layout_t ll{};
    cp0_ui_list_layout(cp0_ui_metrics_get(), CP0_UI_LIST_COMFORTABLE, 0, pad + title_h + space_s_, pw, list_h, &ll);
    for (ListRow &r : rows) {   /* a key hint that would cut its label is left out: the label is the fixed word */
        if (r.value.empty() || r.tone != ValueTone::Muted) continue;
        auto width = [&](const std::string &s, int px) {
            lv_point_t p{0, 0};
            lv_text_get_size(&p, s.c_str(), fonts_ ? fonts_->label(px) : cp0_ui_font_px(px), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
            return static_cast<int>(p.x);
        };
        const int need = width(r.label, ll.text_px) * 112 / 100 + width(r.value, ll.value_px) + 3 * ll.gap + 2 * ll.inset;
        if (need > ll.w) r.value.clear();
    }
    cp0::ui::CompactListEvents ev;
    ev.activate = [this](int, std::intptr_t id) {
        post([this, id] {
            auto action = sheet_action_;
            close_sheet();
            if (action) action(id);
        });
    };
    ev.back = [this] { post([this] { close_sheet(); }); };
    sheet_list_ = std::make_unique<cp0::ui::CompactList>(panel, ll, std::move(ev));
    sheet_list_->reset_rows(rows, 0);

    lv_obj_t *hl = lv_label_create(panel);
    lv_obj_set_style_text_font(hl, cf, 0);
    lv_obj_set_style_text_color(hl, lv_color_hex(pal::kMuted), 0);
    lv_label_set_long_mode(hl, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_remove_flag(hl, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(hl, title_w, hint_h);
    lv_obj_set_pos(hl, pad, pad + title_h + space_s_ + list_h + space_s_);
    lv_label_set_text(hl, atlas::txt::kSheetHint);
    focus(sheet_list_->focus_object());
}

void AtlasApp::open_map_menu()
{
    if (dialog_ || tdlg_ || sheet_ || sub_ != Sub::None || tab_ != Tab::Map) return;
    const bool kb = physical_keyboard();
    auto key = [kb](const char *k) { return kb ? std::string(k) : std::string(); };
    std::vector<ListRow> rows;
    rows.push_back(ListRow::item(places_ready_ ? std::string(atlas::txt::kRowPlaces) + " (" + std::to_string(places_->size()) + ")" : std::string(atlas::txt::kRowPlaces),
                                 key("P"), ValueTone::Muted, kMnPlaces, RowAffordance::Open));
    rows.push_back(ListRow::item(trk_.ready ? std::string(atlas::txt::kRowTracks) + " (" + std::to_string(trk_.store->size()) + ")" : std::string(atlas::txt::kRowTracks), key("K"),
                                 ValueTone::Muted, kMnTracks, RowAffordance::Open));
    if (trk_.rec && trk_.rec->active())
        rows.push_back(ListRow::item(atlas::rec_menu_label(trk_.rec->elapsed_ms(rec_now())), key("R"), ValueTone::Muted, kMnRecord, RowAffordance::Open));
    else
        rows.push_back(ListRow::item(atlas::txt::kRowRecord, key("R"), ValueTone::Muted, kMnRecord, RowAffordance::Action));
    rows.push_back(ListRow::item(routes_ok() ? std::string(atlas::txt::kRowRoutes) + " (" + std::to_string(rte_.store->size()) + ")" : std::string(atlas::txt::kRowRoutes),
                                 key("U"), ValueTone::Muted, kMnRoutes, RowAffordance::Open));
    rows.push_back(ListRow::item(atlas::txt::kRowT114, key("T"), ValueTone::Muted, kMnT114, RowAffordance::Open));
    rows.push_back(ListRow::item(atlas::txt::kRowAddHere, key("N"), ValueTone::Muted, kMnAddHere, RowAffordance::Action));
    rows.push_back(ListRow::item(atlas::txt::kRowAddCentre, key("Shift+N"), ValueTone::Muted, kMnAddCentre, RowAffordance::Action));
    rows.push_back(ListRow::item(atlas::txt::kRowImport, "", ValueTone::Muted, kMnImport, RowAffordance::Open));
    if (places_ready_ && places_->size() > 0) rows.push_back(ListRow::item(atlas::txt::kRowExport, "", ValueTone::Muted, kMnExport, RowAffordance::Open));
    if (settings_.gps) {
        rows.push_back(ListRow::item(atlas::txt::kRowGpsStatus, key("S"), ValueTone::Muted, kMnStatus, RowAffordance::Open));
        rows.push_back(ListRow::item(atlas::txt::kRowFollow, key("G"), ValueTone::Muted, kMnFollow, RowAffordance::Action));
    }
    open_sheet(atlas::txt::kMenuTitle, std::move(rows), [this](std::intptr_t id) {
        switch (id) {
        case kMnPlaces: open_places(false); break;
        case kMnT114: open_t114(Origin::Map); break;
        case kMnTracks: open_tracks(false); break;
        case kMnRoutes: open_routes(false); break;
        case kMnRecord:
            if (trk_.rec && trk_.rec->active()) open_recording();
            else rec_begin();
            break;
        case kMnAddHere: begin_add(true); break;
        case kMnAddCentre: begin_add(false); break;
        case kMnImport: open_import(Origin::Map); break;
        case kMnExport: open_export(Origin::Map, 0); break;
        case kMnStatus: open_gps_status(atlas::StatusOrigin::Map); break;
        case kMnFollow: set_follow(!follow_.on()); break;
        default: break;
        }
    });
}

void AtlasApp::open_hold_sheet(double lat, double lon)
{
    if (dialog_ || tdlg_ || sheet_ || sub_ != Sub::None || tab_ != Tab::Map) return;
    hold_lat_ = lat;
    hold_lon_ = lon;
    const bool kb = physical_keyboard();
    std::vector<ListRow> rows;
    rows.push_back(ListRow::item(atlas::txt::kHoldAddHere, "", ValueTone::Muted, kHoldAdd, RowAffordance::Action));
    rows.push_back(ListRow::item(atlas::txt::kHoldAddMine, "", ValueTone::Muted, kHoldMine, RowAffordance::Action));
    rows.push_back(ListRow::item(places_ready_ ? std::string(atlas::txt::kRowPlaces) + " (" + std::to_string(places_->size()) + ")" : std::string(atlas::txt::kRowPlaces),
                                 kb ? "P" : "", ValueTone::Muted, kMnPlaces, RowAffordance::Open));
    char buf[96];
    std::snprintf(buf, sizeof buf, "%s: %.6f, %.6f", atlas::txt::kHoldTitle, lat, lon);
    open_sheet(buf, std::move(rows), [this](std::intptr_t id) {
        switch (id) {
        case kHoldAdd: add_at_point(hold_lat_, hold_lon_); break;
        case kHoldMine: begin_add(true); break;
        case kMnPlaces: open_places(false); break;
        default: break;
        }
    });
}

/* A row's options (id 0: the page's own, with nothing to act on): the place's actions, then the page's Import and Export. */
void AtlasApp::open_list_sheet(std::uint32_t id)
{
    if (dialog_ || tdlg_ || sheet_) return;
    const atlas::Place *p = id ? places_->find(id) : nullptr;
    const bool kb = physical_keyboard();
    std::vector<ListRow> rows;
    if (p) {
        rows.push_back(ListRow::item(atlas::txt::kActShow, "", ValueTone::Muted, kPlShow, RowAffordance::Action));
        rows.push_back(ListRow::item(atlas::txt::kActRename, kb ? "Ctrl+R" : "", ValueTone::Muted, kPlRename, RowAffordance::Open));
        rows.push_back(ListRow::item(atlas::txt::kActEditPos, "", ValueTone::Muted, kPlEditPos, RowAffordance::Open));
        rows.push_back(ListRow::item(atlas::txt::kActExportOne, "", ValueTone::Muted, kPlExportOne, RowAffordance::Action));
        rows.push_back(ListRow::item(atlas::txt::kActSendT114, kb ? "Ctrl+S" : "", ValueTone::Muted, kPlSend, RowAffordance::Action));
        rows.push_back(ListRow::item(atlas::txt::kActDelete, atlas::txt::kActAsks, ValueTone::Bad, kPlDelete, RowAffordance::Action));
    }
    rows.push_back(ListRow::item(atlas::txt::kRowImport, "", ValueTone::Muted, kPlImport, RowAffordance::Open));
    if (places_->size() > 0) rows.push_back(ListRow::item(atlas::txt::kActExportAll, "", ValueTone::Muted, kPlExportAll, RowAffordance::Open));
    open_sheet(p ? p->name : std::string(atlas::txt::kTitlePlaces), std::move(rows), [this, id](std::intptr_t row) {
        switch (row) {
        case kPlShow: show_place_on_map(id); break;
        case kPlRename: ask_rename(id); break;
        case kPlEditPos:
            place_from_map_ = false;
            open_edit_position(id);
            break;
        case kPlExportOne: open_export(Origin::List, id); break;
        case kPlSend: t114_send_place(id, Origin::List); break;
        case kPlDelete: confirm_delete(id); break;
        case kPlImport: open_import(Origin::List); break;
        case kPlExportAll: open_export(Origin::List, 0); break;
        default: break;
        }
    });
}

/* ------------------------------------------------------------------------------------------------ keys and the hold */

/* Keys of the Places pages. Ctrl+O: the Map menu (the map) or the options (the list); P, N, Shift+N, [ ], Enter on the map; Ctrl+R renames; typing
 * in the list goes to the search field. True when the key was used. */
bool AtlasApp::places_key(const key_item &item)
{
    const bool ctrl = (item.mods & KBD_MOD_CTRL) != 0, shift = (item.mods & KBD_MOD_SHIFT) != 0, alt = (item.mods & (KBD_MOD_ALT | KBD_MOD_LOGO)) != 0;
    const char ch = item.utf8[0] && !item.utf8[1] ? item.utf8[0] : 0;
    const bool editing = tdlg_ || (search_field_ && search_field_->editing()) || (pos_field_ && pos_field_->editing());
    /* a dialog whose Esc is ours */
    if (dialog_esc_ && dialog_ && item.key_code == KEY_ESC) {
        post([this] {
            if (dialog_esc_) dialog_esc_();
        });
        return true;
    }
    if (dialog_ && delete_id_ && dialog_esc_) {
        /* the delete dialog by key (owner: "Allow keys: Tab/Right moves to Delete, Enter confirms"): the focus starts on Cancel, so Enter alone cancels */
        const atlas::DlgKey k = atlas::delete_dialog_key_of(item.key_code, shift, ctrl, alt);   /* Alt+Tab is the launcher's, never the dialog's */
        if (k != atlas::DlgKey::Other) {
            const atlas::DeleteKeyResult r = atlas::delete_dialog_key(delete_focus_, k);
            delete_focus_ = r.on_delete;
            style_delete_focus();
            if (r.confirm) {
                const std::uint32_t id = delete_id_;
                post([this, id] {
                    close_dialog();
                    delete_place(id);
                });
            }
            return k != atlas::DlgKey::Enter;
        }
    }
    if (tracks_key(item)) return true;   /* the Tracks pages and the dialogs with a ring (atlas_tracks.cpp) */
    if (dialog_ || tdlg_) return false;
    if (!sheet_ && follow_key(item)) return true;   /* Follow on BLE GPS's pages (atlas_route_follow.cpp) */
    if (!sheet_ && routes_key(item)) return true;   /* the Routes pages and U on the map (atlas_routes.cpp) */
    if (!sheet_ && t114_key(item)) return true;   /* the T114 pages (atlas_t114.cpp) */
    if (demo_ && ctrl && alt && item.key_code == KEY_H && sub_ == Sub::None && tab_ == Tab::Map && map_) {
        /* the scenes' stand-in for a 3 s hold at the map's centre (the harness has no press at a point) */
        double lat = 0, lon = 0;
        visible_center(lat, lon);
        post([this, lat, lon] { open_hold_sheet(lat, lon); });
        return true;
    }
    if (sub_ == Sub::EditPos && pos_field_ && !alt && !ctrl && !sheet_) {
        /* Edit position by key: with the ring on a button every move is ours (the toolkit's field only steps while it is focused); on the field, not editing,
         * Tab is ours too (the field itself steps with Up and Down, and with all three while it edits) */
        lv_group_t *g = cdk::input_group();
        lv_obj_t *cur = g ? lv_group_get_focused(g) : nullptr;
        atlas::PosFocus f = atlas::PosFocus::Field;
        bool on_button = true;
        if (cur == pos_use_a_) f = atlas::PosFocus::Centre;
        else if (cur == pos_use_b_) f = atlas::PosFocus::Mine;
        else if (cur == pos_cancel_) f = atlas::PosFocus::Cancel;
        else if (cur == pos_save_) f = atlas::PosFocus::Save;
        else on_button = false;
        const bool actions = pos_cancel_ && lv_obj_get_group(pos_cancel_) == g;
        if (on_button && item.key_code == KEY_ESC) {
            post([this] { back(); });
            return true;
        }
        const bool tab = item.key_code == KEY_TAB;
        if ((on_button || (tab && !pos_field_->editing())) && cur) {
            bool known = true;
            atlas::PosKey k = atlas::PosKey::Tab;
            if (tab) k = shift ? atlas::PosKey::ShiftTab : atlas::PosKey::Tab;
            else if (item.key_code == KEY_UP) k = atlas::PosKey::Up;
            else if (item.key_code == KEY_DOWN) k = atlas::PosKey::Down;
            else if (item.key_code == KEY_LEFT) k = atlas::PosKey::Left;
            else if (item.key_code == KEY_RIGHT) k = atlas::PosKey::Right;
            else known = false;
            if (known) {
                const atlas::PosFocus to = atlas::pos_focus_key(f, k, actions);
                lv_obj_t *target = to == atlas::PosFocus::Centre ? pos_use_a_ : to == atlas::PosFocus::Mine ? pos_use_b_
                                   : to == atlas::PosFocus::Cancel ? pos_cancel_ : to == atlas::PosFocus::Save ? pos_save_ : pos_field_->focus_object();
                if (target && target != cur) lv_group_focus_obj(target);
                return true;
            }
        }
    }
    if (alt) return false;
    if (sheet_) return false;
    if (sub_ == Sub::None && tab_ == Tab::Map && map_) {
        if (ctrl && item.key_code == KEY_O) {
            post([this] { open_map_menu(); });
            return true;
        }
        if (ctrl) return false;
        if (item.key_code == KEY_P || ch == 'p' || ch == 'P') {
            post([this] { open_places(false); });
            return true;
        }
        if (item.key_code == KEY_T || ch == 't' || ch == 'T') {
            post([this] { open_t114(Origin::Map); });
            return true;
        }
        if (item.key_code == KEY_N || ch == 'n' || ch == 'N') {
            const bool centre = shift || ch == 'N';
            post([this, centre] { begin_add(!centre); });
            return true;
        }
        if (item.key_code == KEY_RIGHTBRACE || ch == ']') {
            step_selection(1);
            return true;
        }
        if (item.key_code == KEY_LEFTBRACE || ch == '[') {
            step_selection(-1);
            return true;
        }
        if (item.key_code == KEY_ENTER && sel_id_) {
            const std::uint32_t id = sel_id_;
            post([this, id] { open_place(id, true); });
            return true;
        }
        return false;
    }
    if (sub_ == Sub::Places && !editing) {
        if (ctrl && item.key_code == KEY_O) {
            const int sel = list_ ? list_->selected() : -1;
            std::uint32_t id = 0;
            if (sel >= 0 && list_) {
                const std::intptr_t rid = list_->row(sel).id;
                if (rid > 0) id = static_cast<std::uint32_t>(rid);
            }
            post([this, id] { open_list_sheet(id); });
            return true;
        }
        if (ctrl && item.key_code == KEY_N) {   /* the list's Add button, by key */
            post([this] { begin_add(false); });
            return true;
        }
        if (ctrl && item.key_code == KEY_R) {
            const int sel = list_ ? list_->selected() : -1;
            if (sel >= 0) {
                const std::intptr_t rid = list_->row(sel).id;
                if (rid > 0) post([this, rid] { ask_rename(static_cast<std::uint32_t>(rid)); });
            }
            return true;
        }
        if (ctrl && item.key_code == KEY_S) {   /* the T114 page's Send: the highlighted place only */
            const int sel = list_ ? list_->selected() : -1;
            if (sel >= 0) {
                const std::intptr_t rid = list_->row(sel).id;
                if (rid > 0) post([this, rid] { t114_send_place(static_cast<std::uint32_t>(rid), Origin::List); });
            }
            return true;
        }
        /* "just type": a printable key goes to the search field */
        if (search_field_ && !ctrl && item.utf8[0] && static_cast<unsigned char>(item.utf8[0]) >= 0x20 && !(item.utf8[0] == ' ' && search_.empty())) {
            const std::string typed = item.utf8;
            post([this, typed] {
                if (!search_field_ || sub_ != Sub::Places) return;
                focus(search_field_->focus_object());
                search_field_->begin_edit();
                search_field_->set_text(search_field_->text() + typed);
                places_search_changed(search_field_->text());
            });
            return true;
        }
        return false;
    }
    if (sub_ == Sub::Place && ctrl && item.key_code == KEY_R) {
        post([this] { ask_rename(place_id_); });
        return true;
    }
    if (sub_ == Sub::Place && ctrl && item.key_code == KEY_S) {
        post([this] { t114_send_place(place_id_, Origin::Place); });
        return true;
    }
    return false;
}

void AtlasApp::pointer_poll(std::int64_t now)
{
    const bool on_map = sub_ == Sub::None && tab_ == Tab::Map && map_ && !sheet_ && !dialog_ && !tdlg_;
    const bool on_list = ((sub_ == Sub::Places && places_ready_) || (sub_ == Sub::Tracks && trk_.ready) ||
                          ((sub_ == Sub::RouteList || sub_ == Sub::Route || sub_ == Sub::RoutePoints) && rte_.ready)) &&
                         list_ && !sheet_ && !dialog_ && !tdlg_;
    /* every pointer, not the first one listed: LVGL lists the newest first, and on a board that is the launcher
     * toolkit's own pointer (its compatibility window), which never presses for a full-screen app. The pressed one is
     * used, and the one a press started on is kept while it stays down, so the point always comes from that finger. */
    lv_indev_t *ind = nullptr;
    for (lv_indev_t *i = lv_indev_get_next(nullptr); i; i = lv_indev_get_next(i)) {
        if (lv_indev_get_type(i) != LV_INDEV_TYPE_POINTER || lv_indev_get_state(i) != LV_INDEV_STATE_PRESSED) continue;
        if (i == hold_indev_) {
            ind = i;
            break;
        }
        if (!ind) ind = i;
    }
    if (ind != hold_indev_) {   /* another pointer than the one a press started on: whatever it held is over */
        hold_.release();
        hold_latched_ = false;
        hold_indev_ = ind;
    }
    if (!ind || (!on_map && !on_list)) {
        hold_.release();
        hold_latched_ = false;
        if (gps_layer_ && pressing_map_) lv_obj_invalidate(gps_layer_);
        pressing_map_ = false;
        return;
    }
    lv_point_t p;
    lv_indev_get_point(ind, &p);
    if (hold_latched_) return;
    if (!hold_.active()) {
        /* a new press: only where a hold means something (the map's view without its controls, the list's rows) */
        lv_area_t a;
        bool ok = false;
        if (on_map) {
            lv_obj_get_coords(map_box_, &a);
            ok = p.x >= a.x1 && p.x <= a.x2 && p.y >= a.y1 && p.y <= a.y2;
            lv_area_t c;
            for (cp0_map_control_t k : {CP0_MAP_CONTROL_ZOOM_IN, CP0_MAP_CONTROL_ZOOM_OUT})
                if (cp0_map_control_area(map_, k, &c) == CP0_MAP_OK && p.x >= c.x1 && p.x <= c.x2 && p.y >= c.y1 && p.y <= c.y2) ok = false;
            for (lv_obj_t *o : {follow_btn_, gps_chip_, menu_btn_})
                if (o && !lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) {
                    lv_obj_get_coords(o, &c);
                    if (p.x >= c.x1 && p.x <= c.x2 && p.y >= c.y1 && p.y <= c.y2) ok = false;
                }
        } else {
            lv_obj_get_coords(list_->focus_object(), &a);
            ok = p.x >= a.x1 && p.x <= a.x2 && p.y >= a.y1 && p.y <= a.y2;
        }
        if (!ok) return;
        hold_.press(now, p.x, p.y);
        pressing_map_ = on_map;
        return;
    }
    hold_.move(p.x, p.y);
    if (gps_layer_ && on_map) lv_obj_invalidate(gps_layer_);
    if (hold_.update(now)) {
        hold_latched_ = true;
        hold_fired_at(p.x, p.y);
    }
}

void AtlasApp::hold_fired_at(int x, int y)
{
    if (gps_layer_) lv_obj_invalidate(gps_layer_);
    if (sub_ == Sub::None && tab_ == Tab::Map && map_) {
        double lat = 0, lon = 0;
        if (screen_to_latlon(x, y, lat, lon)) open_hold_sheet(lat, lon);
        return;
    }
    if (sub_ == Sub::Tracks && list_) {
        lv_area_t a;
        lv_obj_get_coords(list_->focus_object(), &a);
        const int row = (y - a.y1 + static_cast<int>(lv_obj_get_scroll_y(list_->focus_object()))) / std::max(1, list_->layout().row_h);
        std::string id;
        if (row >= 0 && row < list_->count() && row < static_cast<int>(trk_.row_ids.size()) && list_->row(row).id > 0) {
            id = trk_.row_ids[static_cast<std::size_t>(row)];
            list_->select(row, false);
        }
        open_tracks_sheet(id.empty() && row >= 0 && row < static_cast<int>(trk_.row_ids.size()) && list_->row(row).id > 0 ? std::string("*") : id);
        return;
    }
    if ((sub_ == Sub::RouteList || sub_ == Sub::Route || sub_ == Sub::RoutePoints) && list_) {
        routes_hold(x, y);
        return;
    }
    if (sub_ == Sub::Places && list_) {
        lv_area_t a;
        lv_obj_get_coords(list_->focus_object(), &a);
        const int row = (y - a.y1 + static_cast<int>(lv_obj_get_scroll_y(list_->focus_object()))) / std::max(1, list_->layout().row_h);
        if (row >= 0 && row < list_->count()) {
            const std::intptr_t rid = list_->row(row).id;
            if (rid > 0) {
                list_->select(row, false);
                open_list_sheet(static_cast<std::uint32_t>(rid));
                return;
            }
        }
        open_list_sheet(0);
    }
}

} // namespace atlasui
