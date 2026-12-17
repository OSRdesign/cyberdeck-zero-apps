/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.9.0 (report 066, task V8): the Camera pick list and the network camera's pages of VhsApp, as the owner's mockups draw them
 * (approved 2026-12-15 with D1 to D5).
 *
 * Camera (Settings > Camera, title "Camera"): the section CAMERA, the USB cameras ("USB 9.3" at the right), the saved network cameras
 * (their state at the right: Wi-Fi, Camera network, Not reachable, with the Wi-Fi bars glyph, and a chevron), then "+ Add network
 * camera". The row in use is marked (the radio ring). A tap on a row (Enter, Space) uses that camera and goes back to Settings; the
 * chevron (a tap on it, or Right) opens the camera's page. A camera that is not reachable is dimmed: its row does nothing, its chevron
 * opens. With a network camera saved, the note under the list says so.
 *
 * Add camera (title "Add camera"): FOUND ON THIS NETWORK, each camera with "XIAO ESP32S3" and its New or Saved tag (a tap pairs it),
 * then "Enter an address"; the note "Searching... - USB set-up: see the camera help". When a search found none: "No network camera
 * found." with its line, "Search again", "Enter an address". Enter an address is the toolkit's dialog with Address and Token (the
 * token hidden) and the note "No token yet? Leave it empty and pair with the BOOT button." (the labels beside the fields where the
 * note would not show whole under labels above them: 640x480, 480x480); Connect pairs (the keyboard first; the
 * on-screen keyboard only when none is connected: the toolkit's policy).
 *
 * Pairing (title "Pairing", fixed; the page's text names the camera): NetPairPage. Paired: the dialog "Paired." with the Name field
 * and Save; then back to the Camera page (or to the capture page when "Pair again" started it there).
 *
 * The camera's page (title its name): CAMERA (Name with a chevron: the rename field; Address; Mode; Signal with the bars; Speed;
 * Temperature: each only when known), PICTURE (Picture quality, Frame rate: their pick lists), "Forget this camera" in red with its
 * question ("Forget Garden cam?", Cancel / Forget).
 */
#include "vhs_app.hpp"

#include "app.hpp"
#include "cp0_font_service.hpp"
#include "cp0_ui_metrics_lvgl.h"
#include "input_keys.h"
#include "net/net_store.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstdio>

namespace vhs {
namespace ui {

namespace {

constexpr const char *kCamPickNote = "The marked row is in use. Tap a row to use that camera, the chevron to open its page.";
constexpr const char *kAddNote = "Searching... - USB set-up: see the camera help";
constexpr const char *kAddressNote = "No token yet? Leave it empty and pair with the BOOT button.";
constexpr const char *kForgetText = "VHS deletes its saved token. You can pair it again later. Your scenes stay.";

std::string strip_open(const std::string &id, bool &open)
{
    static const std::string kOpen = "#open";
    open = id.size() > kOpen.size() && id.compare(id.size() - kOpen.size(), kOpen.size(), kOpen) == 0;
    return open ? id.substr(0, id.size() - kOpen.size()) : id;
}

} // namespace

bool VhsApp::net_view() const
{
    return view_ == View::CamPick || view_ == View::NetAdd || view_ == View::NetPair || view_ == View::NetCam || view_ == View::NetCamPick;
}

/* ------------------------------------------------------------------------------------------------ the Camera pick list */

std::vector<PageRow> VhsApp::cam_pick_rows() const
{
    std::vector<PageRow> rows;
    PageRow sec;
    sec.kind = PageRow::Section;
    sec.label = "Camera";
    rows.push_back(sec);
    const Settings &st = ctl_->settings();
    std::string now = st.camera_id;
    if (ctl_->camera_label_of(now).empty()) now = ctl_->current_camera_key();
    /* the USB cameras first, then the network ones (the camera in use may be listed last: it could not be asked while it streamed) */
    std::vector<CameraEntry> cams = ctl_->cameras();
    std::stable_partition(cams.begin(), cams.end(), [](const CameraEntry &e) { return !e.network; });
    for (const CameraEntry &e : cams) {
        PageRow r;
        r.kind = PageRow::Radio;
        r.id = "cam:" + e.key;
        r.label = e.label;
        r.chosen = e.key == now;
        if (e.network) {
            r.value = net_row_state_text(e.net);
            r.bars = (e.net == NetRowState::WiFi || e.net == NetRowState::CameraNetwork) && e.bars > 0 ? e.bars : -1;
            r.open = true;
            r.dimmed = e.net == NetRowState::NotReachable;
        } else {
            r.value = e.port.empty() ? std::string() : "USB " + e.port;
        }
        rows.push_back(r);
    }
    PageRow add;
    add.kind = PageRow::Item;
    add.id = "add";
    add.lead = "+";
    add.label = "Add network camera";
    add.mark = PageRow::Chevron;
    rows.push_back(add);
    return rows;
}

void VhsApp::open_cam_pick()
{
    if (view_ != View::Settings) return;
    settings_->show(false);
    view_ = View::CamPick;
    cam_pick_from_chip_ = false; /* Settings > Camera: back to Settings (capture_cam_pick() sets it after) */
    ctl_->net_watch(true); /* the rows' states: a check every 10 s while the page shows */
    const std::vector<PageRow> rows = cam_pick_rows();
    bool network = false;
    for (const PageRow &r : rows) network = network || r.open;
    cam_pick_->set_footer(network ? std::vector<std::string>{kCamPickNote} : std::vector<std::string>());
    cam_pick_->set_rows(rows);
    cam_pick_->show(true);
    page_->set_title({"Camera"});
    later([] {});
    std::fprintf(stderr, "[vhs] camera: pick list opened (%zu rows)\n", rows.size());
}

void VhsApp::close_cam_pick()
{
    if (view_ != View::CamPick) return;
    cam_pick_->show(false);
    ctl_->net_watch(false);
    view_ = View::Settings;
    settings_->set_rows(settings_rows());
    settings_->show(true);
    page_->set_title({"Settings"});
    if (cam_pick_from_chip_) { /* opened by a lone network camera's chip: back to the Capture page, the camera opens again */
        cam_pick_from_chip_ = false;
        close_settings();
    }
}

void VhsApp::capture_cam_pick()
{
    if (view_ != View::Capture) return;
    open_settings(); /* the camera is released as for Settings (refused while recording or during a time-lapse) */
    if (view_ != View::Settings) return;
    open_cam_pick();
    if (view_ != View::CamPick) return;
    cam_pick_from_chip_ = true;
    std::fprintf(stderr, "[vhs] camera: pick list opened from the chip (a lone network camera)\n");
}

void VhsApp::cam_pick_act(const std::string &id)
{
    if (guard_ || view_ != View::CamPick) return;
    bool open = false;
    const std::string bare = strip_open(id, open);
    if (bare == "add") {
        open_net_add();
        return;
    }
    if (bare.compare(0, 4, "cam:") != 0) return;
    const std::string key = bare.substr(4);
    if (open) {
        open_net_cam(key);
        return;
    }
    ctl_->select_camera(key); /* remembered at once; the camera opens when Settings closes (0.1.2) */
    close_cam_pick();
}

/* ------------------------------------------------------------------------------------------------ Add camera */

void VhsApp::open_net_add()
{
    if (view_ != View::CamPick) return;
    cam_pick_->show(false);
    view_ = View::NetAdd;
    ctl_->net_find_start();
    net_add_footer_ = "-";
    net_add_refresh(true);
    net_add_->show(true);
    page_->set_title({"Add camera"});
    later([] {});
    std::fprintf(stderr, "[vhs] network camera: Add camera opened (searching)\n");
}

void VhsApp::close_net_add()
{
    if (view_ != View::NetAdd) return;
    ctl_->net_find_stop();
    net_add_->show(false);
    view_ = View::CamPick;
    cam_pick_->update_rows(cam_pick_rows());
    cam_pick_->show(true);
    page_->set_title({"Camera"});
}

void VhsApp::net_add_refresh(bool fresh)
{
    const net::NetFoundView v = ctl_->net_found();
    std::vector<PageRow> rows;
    PageRow sec;
    sec.kind = PageRow::Section;
    sec.label = "Found on this network";
    rows.push_back(sec);
    const bool empty = v.cameras.empty() && v.rounds >= 1;
    if (empty) { /* the mockup's empty state */
        PageRow n;
        n.kind = PageRow::Note;
        n.id = "none";
        n.label = "No network camera found.";
        n.detail = "Check that the camera is on and on the same Wi-Fi.";
        rows.push_back(n);
        PageRow again;
        again.kind = PageRow::Item;
        again.id = "again";
        again.label = "Search again";
        again.mark = PageRow::Dot; /* an action that stays on the page (the row rule) */
        rows.push_back(again);
    }
    for (const net::FoundCamera &c : v.cameras) {
        PageRow r;
        r.kind = PageRow::Item;
        r.id = "found:" + (c.id.empty() ? c.name : c.id);
        r.label = c.name;
        r.value = c.model; /* the tag follows (the mockup's middle dot: not in the built-in font) */
        r.tag = c.saved ? "Saved" : "New";
        r.tag_new = !c.saved;
        r.mark = PageRow::Chevron;
        rows.push_back(r);
    }
    PageRow addr;
    addr.kind = PageRow::Item;
    addr.id = "address";
    addr.label = "Enter an address";
    addr.mark = PageRow::Chevron;
    rows.push_back(addr);
    const std::string footer = empty ? std::string() : std::string(kAddNote);
    if (footer != net_add_footer_) {
        net_add_footer_ = footer;
        net_add_->set_footer(footer.empty() ? std::vector<std::string>() : std::vector<std::string>{footer});
        fresh = true;
    }
    if (fresh) net_add_->set_rows(rows);
    else net_add_->update_rows(rows);
}

void VhsApp::net_add_act(const std::string &id)
{
    if (guard_ || view_ != View::NetAdd || net_dlg_) return;
    if (id == "again") {
        ctl_->net_find_again();
        net_add_refresh(false);
        return;
    }
    /* a dialog or the pairing page opens after the key that asked for it is over (its release would press their first button) */
    if (id == "address") {
        later([this] { ask_net_address(""); });
        return;
    }
    if (id.compare(0, 6, "found:") == 0) {
        const net::NetResult r = ctl_->net_pair_found(id.substr(6));
        if (r == net::NetResult::Ok) later([this] { open_net_pair(View::NetAdd); });
        else if (r == net::NetResult::Full) ctl_->push_notice(Notice{"VHS keeps 16 network cameras: forget one first.", false});
        std::fprintf(stderr, "[vhs] network camera: pair a found camera: %s\n", net::net_result_name(r));
    }
}

/* ------------------------------------------------------------------------------------------------ the dialogs */

void VhsApp::close_net_dlg()
{
    if (!net_dlg_) return;
    if (net_f2_) net_f2_->wipe(); /* the token leaves memory with the dialog */
    struct Pending {
        std::unique_ptr<cp0::ui::TextField> a, b;
        std::unique_ptr<cp0::ui::Dialog> d;
    };
    auto *p = new Pending{std::move(net_f1_), std::move(net_f2_), std::move(net_dlg_)};
    if (p->d) lv_obj_add_flag(p->d->root(), LV_OBJ_FLAG_HIDDEN);
    for (cp0::ui::TextField *f : {p->a.get(), p->b.get()})
        if (f && f->editing()) f->end_edit();
    /* never inside the dialog's own event (Cassette's text box) */
    lv_async_call([](void *x) { delete static_cast<Pending *>(x); }, p);
    const bool name = net_dlg_name_;
    net_dlg_name_ = false;
    if (view_ == View::NetAdd && !name) net_add_->show(true);
}

void VhsApp::ask_net_address(const std::string &address)
{
    if (dlg_ || text_dlg_ || net_dlg_) return;
    /* the labels above the fields where the note shows whole under them; else (V8 design QA: 640x480, 480x480, where the toolkit's
     * dialog is at its full height and its body would cut the note) the labels beside the fields, as on the SSH form: one column as
     * wide as the wider label at the BODY size and a gap */
    lv_obj_t *note = build_net_address(address, 0);
    lv_obj_update_layout(net_dlg_->body());
    if (note && lv_obj_get_y(note) + lv_obj_get_height(note) > net_dlg_->geometry().body_h) {
        int label_w = 0;
        if (const lv_font_t *font = cp0_fonts().get("Montserrat-Medium.ttf", static_cast<uint16_t>(cp0_ui_metrics_get()->text_px[CP0_TEXT_BODY])))
            for (const char *l : {"Address", "Token"}) {
                lv_point_t size{0, 0};
                lv_text_get_size(&size, l, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
                label_w = std::max(label_w, static_cast<int>(size.x) + net_dlg_->field_layout().gap);
            }
        /* nothing of it was shown or focused yet: the fields go first (their objects are in the dialog's body), then the dialog */
        net_f2_.reset();
        net_f1_.reset();
        net_dlg_.reset();
        build_net_address(address, label_w);
    }
    if (lv_group_t *g = cdk::input_group()) {
        lv_group_add_obj(g, net_f1_->focus_object());
        lv_group_add_obj(g, net_f2_->focus_object());
        lv_group_focus_obj(net_f1_->focus_object());
    }
    net_f1_->begin_edit();
    net_add_->show(false); /* nothing of the page under the toolkit's keyboard */
}

lv_obj_t *VhsApp::build_net_address(const std::string &address, int label_w)
{
    cp0::ui::DialogSpec spec;
    spec.title = "Enter an address";
    spec.page = page_.get();
    spec.message_line = true; /* a wrong address says so here */
    spec.buttons.push_back({"Connect", cp0::ui::ButtonRole::Primary, [this] { later([this] { net_address_connect(); }); }});
    spec.buttons.push_back({"Cancel", cp0::ui::ButtonRole::Cancel, [this] { later([this] { close_net_dlg(); }); }});
    net_dlg_ = std::make_unique<cp0::ui::Dialog>(page_->root(), page_->layout(), spec);
    net_dlg_name_ = false;
    net_dlg_msg_ = false;
    cp0::ui::TextFieldSpec a;
    a.label = "Address";
    a.text = address;
    a.placeholder = "192.168.1.50";
    a.max_bytes = 64;
    a.label_w = label_w;
    cp0::ui::TextFieldEvents ae;
    ae.submit = [this](const std::string &) { /* Enter: on to the token */
        if (net_f1_ && net_f1_->editing()) net_f1_->end_edit();
        if (net_f2_) {
            if (cdk::input_group()) lv_group_focus_obj(net_f2_->focus_object());
            net_f2_->begin_edit();
        }
    };
    ae.escape = [this] { later([this] { close_net_dlg(); }); };
    ae.back = ae.escape;
    /* 0.9.0 (the board test, phase C: "Check the address." stayed while the address was being corrected): an edit of either
     * field clears the dialog's message; Connect checks the address again */
    ae.changed = [this](const std::string &) { net_address_edited(); };
    net_f1_ = std::make_unique<cp0::ui::TextField>(net_dlg_->body(), net_dlg_->field_layout(), a, ae);
    cp0::ui::TextFieldSpec t;
    t.label = "Token";
    t.type = cp0::ui::TextType::Password;
    t.max_bytes = 64;
    t.clipboard_keys = true;
    t.label_w = label_w;
    cp0::ui::TextFieldEvents te;
    te.submit = [this](const std::string &) { later([this] { net_address_connect(); }); };
    te.escape = ae.escape;
    te.back = ae.escape;
    te.changed = ae.changed;
    net_f2_ = std::make_unique<cp0::ui::TextField>(net_dlg_->body(), net_dlg_->field_layout(), t, te);
    lv_obj_t *note = net_dlg_->add_text(kAddressNote);
    net_dlg_->relayout();
    return note;
}

void VhsApp::net_address_edited()
{
    if (!net_dlg_ || net_dlg_name_ || !net_dlg_msg_) return;
    net_dlg_msg_ = false;
    net_dlg_->set_message("", false);
}

void VhsApp::net_address_connect()
{
    if (!net_dlg_ || net_dlg_name_ || !net_f1_ || !net_f2_) return;
    std::string address = net_f1_->text();
    {
        /* 0.9.0 (the board test: "192.168.68" started a pairing): an incomplete address is said here, nothing starts */
        std::string host;
        int port = 0;
        if (!net::parse_net_address(address, host, port)) {
            std::fprintf(stderr, "[vhs] network camera: pair at a typed address: the address is not whole\n");
            net_dlg_msg_ = true;
            net_dlg_->set_message("Check the address.", true); /* one line in every class (the dialog's message is cut, not wrapped) */
            return;
        }
    }
    std::string token = net_f2_->text();
    const net::NetResult r = ctl_->net_pair_address(address, token);
    net::wipe(token);
    std::fprintf(stderr, "[vhs] network camera: pair at a typed address: %s\n", net::net_result_name(r)); /* never the token */
    if (r == net::NetResult::Invalid) {
        net_dlg_msg_ = true;
        net_dlg_->set_message("Check the address, for example 192.168.1.50, and the token.", true);
        return;
    }
    if (r == net::NetResult::Full) {
        net_dlg_msg_ = true;
        net_dlg_->set_message("VHS keeps 16 network cameras: forget one first.", true);
        return;
    }
    close_net_dlg();
    if (r == net::NetResult::Ok) open_net_pair(View::NetAdd);
}

void VhsApp::ask_net_name()
{
    if (dlg_ || text_dlg_ || net_dlg_) return;
    const net::NetPairView v = ctl_->net_pair();
    net_paired_key_ = v.key;
    cp0::ui::DialogSpec spec;
    spec.title = "Paired.";
    spec.page = page_.get();
    spec.buttons.push_back({"Save", cp0::ui::ButtonRole::Primary, [this] { later([this] { net_name_save(); }); }});
    net_dlg_ = std::make_unique<cp0::ui::Dialog>(page_->root(), page_->layout(), spec);
    net_dlg_name_ = true;
    cp0::ui::TextFieldSpec n;
    n.label = "Name";
    n.text = v.name;
    n.max_bytes = net::kNetNameMax;
    cp0::ui::TextFieldEvents ne;
    ne.submit = [this](const std::string &) { later([this] { net_name_save(); }); };
    ne.escape = ne.back = [this] { later([this] { net_name_save(); }); }; /* Save is the dialog's one button: Esc keeps the name */
    net_f1_ = std::make_unique<cp0::ui::TextField>(net_dlg_->body(), net_dlg_->field_layout(), n, ne);
    net_dlg_->relayout();
    if (lv_group_t *g = cdk::input_group()) {
        lv_group_add_obj(g, net_f1_->focus_object());
        lv_group_focus_obj(net_f1_->focus_object());
    }
    net_f1_->begin_edit();
    net_pair_->show(false);
    page_->set_title({"Paired"});
}

void VhsApp::net_name_save()
{
    if (!net_dlg_ || !net_dlg_name_) return;
    const std::string name = net_f1_ ? net_f1_->text() : std::string();
    const std::string key = net_paired_key_;
    close_net_dlg();
    if (!key.empty() && !name.empty() && name != ctl_->net_page(key).name) {
        const net::NetResult r = ctl_->net_rename(key, name);
        if (r == net::NetResult::Invalid) ctl_->push_notice(Notice{"Not renamed: use up to 32 characters.", false});
    }
    close_net_pair(true);
}

/* ------------------------------------------------------------------------------------------------ pairing */

void VhsApp::open_net_pair(View back)
{
    if (view_ != View::NetAdd && view_ != View::Settings) return;
    net_pair_back_ = back;
    if (view_ == View::NetAdd) {
        ctl_->net_find_stop();
        net_add_->show(false);
    } else {
        settings_->show(false);
    }
    view_ = View::NetPair;
    net_paired_asked_ = false;
    net_pair_->show(true);
    net_pair_update();
    later([] {});
}

void VhsApp::net_pair_update()
{
    if (view_ != View::NetPair) return;
    const net::NetPairView v = ctl_->net_pair();
    net_pair_->set(v.state, net_pair_text(v), v.remaining_s);
    if (!net_dlg_) page_->set_title({"Pairing"}); /* fixed and short, never cut: the text names the camera */
    if (v.state == net::PairState::Paired && !net_paired_asked_ && !v.key.empty()) {
        net_paired_asked_ = true;
        std::fprintf(stderr, "[vhs] network camera: paired %s (%s)\n", v.key.c_str(), v.known ? "saved before" : "new");
        ask_net_name();
    }
}

void VhsApp::close_net_pair(bool paired)
{
    if (view_ != View::NetPair) return;
    if (!paired) ctl_->net_pair_cancel();
    ctl_->net_pair_close();
    net_pair_->show(false);
    if (net_pair_back_ == View::Capture || net_pair_back_ == View::Settings) {
        /* "Pair again" on the capture page: back there, the camera opens again */
        view_ = View::Settings;
        settings_->set_rows(settings_rows());
        settings_->show(true);
        page_->set_title({"Settings"});
        if (net_pair_back_ == View::Capture) close_settings();
        return;
    }
    if (paired) { /* the new camera is on the Camera page */
        view_ = View::CamPick;
        cam_pick_->set_footer({kCamPickNote});
        cam_pick_->set_rows(cam_pick_rows());
        cam_pick_->show(true);
        page_->set_title({"Camera"});
        return;
    }
    view_ = View::NetAdd;
    ctl_->net_find_start();
    net_add_footer_ = "-";
    net_add_refresh(true);
    net_add_->show(true);
    page_->set_title({"Add camera"});
}

void VhsApp::capture_pair_again()
{
    const std::string key = cap_net_key_;
    if (view_ != View::Capture || key.empty()) return;
    open_settings();
    if (view_ != View::Settings) return;
    const net::NetResult r = ctl_->net_pair_saved(key);
    std::fprintf(stderr, "[vhs] network camera: Pair again %s: %s\n", key.c_str(), net::net_result_name(r));
    if (r == net::NetResult::Ok) open_net_pair(View::Capture);
}

/* ------------------------------------------------------------------------------------------------ the camera's page */

std::vector<PageRow> VhsApp::net_cam_rows() const
{
    const net::NetCamPage p = ctl_->net_page(net_cam_key_);
    std::vector<PageRow> rows;
    auto sec = [&rows](const char *t) {
        PageRow r;
        r.kind = PageRow::Section;
        r.label = t;
        rows.push_back(r);
    };
    auto info = [&rows](const char *id, const char *label, const std::string &value) {
        PageRow r;
        r.kind = PageRow::Item;
        r.id = id;
        r.label = label;
        r.value = value;
        r.mark = PageRow::None; /* grey info, nothing to open (the mockup draws no chevron) */
        rows.push_back(r);
        return &rows.back();
    };
    sec("Camera");
    {
        PageRow r;
        r.kind = PageRow::Item;
        r.id = "name";
        r.label = "Name";
        r.value = p.name;
        r.mark = PageRow::Chevron;
        rows.push_back(r);
    }
    info("address", "Address", p.address.empty() ? (p.host.empty() ? std::string("Unknown") : p.host + ".local") : p.address);
    const std::string mode = net_mode_text(p.mode);
    if (!mode.empty()) info("mode", "Mode", mode);
    if (p.bars > 0) {
        PageRow *r = info("signal", "Signal", net_signal_text(p.bars));
        r->bars = p.bars;
        r->bars_hi = true;
    }
    const std::string speed = net_speed_text(p.fps, p.mbps);
    if (!speed.empty()) info("speed", "Speed", speed);
    const std::string temp = net_temp_text(p.temp);
    if (!temp.empty()) info("temp", "Temperature", temp);
    sec("Picture");
    {
        PageRow q;
        q.kind = PageRow::Item;
        q.id = "quality";
        q.label = "Picture quality";
        q.value = net_quality_text(p.quality);
        q.mark = PageRow::Chevron;
        rows.push_back(q);
        PageRow f = q;
        f.id = "rate";
        f.label = "Frame rate";
        f.value = net_rate_text(p.rate);
        rows.push_back(f);
    }
    PageRow forget;
    forget.kind = PageRow::Item;
    forget.id = "forget";
    forget.label = "Forget this camera";
    forget.danger = true;
    forget.mark = PageRow::Dot;
    rows.push_back(forget);
    return rows;
}

void VhsApp::open_net_cam(const std::string &key)
{
    if (view_ != View::CamPick && view_ != View::NetCamPick) return;
    if (view_ == View::CamPick) cam_pick_->show(false);
    else net_cam_pick_->show(false);
    const bool back = view_ == View::NetCamPick;
    view_ = View::NetCam;
    net_cam_key_ = key;
    const std::vector<PageRow> rows = net_cam_rows();
    if (back) {
        net_cam_->update_rows(rows);
        net_cam_->select_id(net_pick_quality_ ? "quality" : "rate");
    } else {
        net_cam_->set_rows(rows);
    }
    net_cam_->show(true);
    page_->set_title({ctl_->net_page(key).name});
    later([] {});
    std::fprintf(stderr, "[vhs] network camera: page of %s opened\n", key.c_str());
}

void VhsApp::close_net_cam()
{
    if (view_ != View::NetCam) return;
    net_cam_->show(false);
    view_ = View::CamPick;
    cam_pick_->update_rows(cam_pick_rows());
    cam_pick_->select_id("cam:" + net_cam_key_);
    cam_pick_->show(true);
    page_->set_title({"Camera"});
}

void VhsApp::net_cam_act(const std::string &id)
{
    if (guard_ || view_ != View::NetCam || dlg_ || text_dlg_) return;
    if (id == "name") {
        const std::string key = net_cam_key_;
        later([this, key] { /* after the key that asked for it (its release would reach the field) */
            if (view_ != View::NetCam) return;
            ask_text(
                "Camera name", "Name", ctl_->net_page(key).name,
                [this, key](const std::string &t) {
                    const net::NetResult r = ctl_->net_rename(key, t);
                    if (r == net::NetResult::Invalid) ctl_->push_notice(Notice{"Not renamed: use 1 to 32 characters.", false});
                    if (view_ == View::NetCam) {
                        net_cam_->update_rows(net_cam_rows());
                        page_->set_title({ctl_->net_page(key).name});
                    }
                },
                net::kNetNameMax);
        });
    } else if (id == "quality" || id == "rate") {
        open_net_cam_pick(id == "quality");
    } else if (id == "forget") {
        later([this] {
            if (view_ == View::NetCam) ask_net_forget();
        });
    }
}

void VhsApp::open_net_cam_pick(bool quality)
{
    if (view_ != View::NetCam) return;
    const net::NetCamPage p = ctl_->net_page(net_cam_key_);
    net_pick_quality_ = quality;
    std::vector<PageRow> rows;
    if (quality) {
        for (net::NetQuality q : {net::NetQuality::High, net::NetQuality::Normal, net::NetQuality::Low}) {
            PageRow r;
            r.kind = PageRow::Radio;
            r.id = net::net_quality_word(q);
            r.label = net_quality_text(q);
            r.chosen = q == p.quality;
            rows.push_back(r);
        }
    } else {
        for (net::NetRate q : {net::NetRate::Fastest, net::NetRate::Fps15, net::NetRate::Fps10, net::NetRate::Fps5}) {
            PageRow r;
            r.kind = PageRow::Radio;
            r.id = std::to_string(net::net_rate_file_value(q));
            r.label = net_rate_text(q);
            r.chosen = q == p.rate;
            rows.push_back(r);
        }
    }
    net_cam_->show(false);
    view_ = View::NetCamPick;
    net_cam_pick_->set_rows(rows);
    net_cam_pick_->show(true);
    page_->set_title({quality ? "Picture quality" : "Frame rate"});
    later([] {});
}

void VhsApp::close_net_cam_pick()
{
    if (view_ != View::NetCamPick) return;
    open_net_cam(net_cam_key_);
}

void VhsApp::net_cam_pick_act(const std::string &id)
{
    if (guard_ || view_ != View::NetCamPick) return;
    net::NetResult r = net::NetResult::Invalid;
    if (net_pick_quality_) {
        net::NetQuality q;
        if (net::parse_net_quality(id, q)) r = ctl_->net_set_quality(net_cam_key_, q);
    } else {
        net::NetRate q;
        if (net::parse_net_rate(std::atoi(id.c_str()), q)) r = ctl_->net_set_rate(net_cam_key_, q);
    }
    std::fprintf(stderr, "[vhs] network camera: %s %s: %s\n", net_pick_quality_ ? "Picture quality" : "Frame rate", id.c_str(), net::net_result_name(r));
    close_net_cam_pick(); /* one tap picks it and goes back */
}

void VhsApp::ask_net_forget()
{
    if (dlg_ || text_dlg_ || net_dlg_) return;
    const std::string key = net_cam_key_;
    const std::string name = ctl_->net_page(key).name;
    on_dialog_ = [this, key, name](bool yes) {
        if (!yes) return;
        const net::NetResult r = ctl_->net_forget(key);
        std::fprintf(stderr, "[vhs] network camera: forget %s: %s\n", key.c_str(), net::net_result_name(r));
        if (r != net::NetResult::Ok && r != net::NetResult::WriteFailed) {
            ctl_->push_notice(Notice{"VHS could not forget " + name + ".", false});
            return;
        }
        if (view_ == View::NetCam) {
            net_cam_->show(false);
            view_ = View::CamPick;
            const std::vector<PageRow> rows = cam_pick_rows();
            bool network = false;
            for (const PageRow &x : rows) network = network || x.open;
            cam_pick_->set_footer(network ? std::vector<std::string>{kCamPickNote} : std::vector<std::string>());
            cam_pick_->set_rows(rows);
            cam_pick_->show(true);
            page_->set_title({"Camera"});
        }
    };
    /* the toolkit's dialog, as Delete's: Enter and Esc cancel, the red Forget button forgets */
    cp0::ui::DialogSpec spec;
    spec.title = "Forget " + name + "?";
    spec.buttons.push_back({"Cancel", cp0::ui::ButtonRole::Primary, [this] { lv_async_call(dialog_cancel_cb, this); }});
    spec.buttons.push_back({"Forget", cp0::ui::ButtonRole::Destructive, [this] { lv_async_call(dialog_yes_cb, this); }});
    spec.page = page_.get();
    dlg_ = std::make_unique<cp0::ui::Dialog>(page_->root(), layout_, std::move(spec));
    dlg_->add_text(kForgetText);
    dlg_->relayout();
    if (lv_group_t *g = cdk::input_group()) {
        lv_group_add_obj(g, dlg_->focus_object());
        lv_group_focus_obj(dlg_->focus_object());
    }
}

/* ------------------------------------------------------------------------------------------------ the status tick, keys, back */

void VhsApp::net_status(const Snapshot &s)
{
    switch (view_) {
    case View::CamPick:
        cam_pick_->update_rows(cam_pick_rows());
        cam_pick_->set_notice(s.notice);
        break;
    case View::NetAdd:
        if (!net_dlg_) net_add_refresh(false);
        net_add_->set_notice(s.notice);
        break;
    case View::NetPair:
        net_pair_update();
        net_pair_->set_notice(s.notice);
        break;
    case View::NetCam:
        if (!text_dlg_ && !dlg_) net_cam_->update_rows(net_cam_rows());
        net_cam_->set_notice(s.notice);
        break;
    case View::NetCamPick: net_cam_pick_->set_notice(s.notice); break;
    default: break;
    }
}

void VhsApp::net_back()
{
    switch (view_) {
    case View::CamPick: later([this] { close_cam_pick(); }); break;
    case View::NetAdd: later([this] { close_net_add(); }); break;
    case View::NetPair: later([this] { close_net_pair(false); }); break;
    case View::NetCam: later([this] { close_net_cam(); }); break;
    case View::NetCamPick: later([this] { close_net_cam_pick(); }); break;
    default: break;
    }
}

void VhsApp::net_key(std::uint32_t code)
{
    if (guard_) return;
    switch (view_) {
    case View::CamPick: /* Enter / Space use the camera, Right opens its page, Left goes back */
        if (code == KEY_UP) cam_pick_->move(-1);
        else if (code == KEY_DOWN) cam_pick_->move(1);
        else if (code == KEY_ENTER || code == KEY_KPENTER || code == KEY_SPACE) cam_pick_->act_selected();
        else if (code == KEY_RIGHT) {
            const int i = cam_pick_->selected();
            const std::vector<PageRow> &rows = cam_pick_->rows();
            if (i >= 0 && i < static_cast<int>(rows.size()) && rows[static_cast<std::size_t>(i)].kind == PageRow::Item) cam_pick_->act_selected();
            else cam_pick_->open_selected();
        } else if (code == KEY_LEFT) net_back();
        break;
    case View::NetAdd: rows_key(*net_add_, code, [this] { net_back(); }); break;
    case View::NetCam: rows_key(*net_cam_, code, [this] { net_back(); }); break;
    case View::NetCamPick: rows_key(*net_cam_pick_, code, [this] { net_back(); }); break;
    case View::NetPair: /* the buttons: the keypad group's (Enter presses the focused one) */
        if (code == KEY_LEFT || code == KEY_UP) net_pair_->move_focus(-1);
        else if (code == KEY_RIGHT || code == KEY_DOWN || code == KEY_TAB) net_pair_->move_focus(1);
        break;
    default: break;
    }
}

} // namespace ui
} // namespace vhs
