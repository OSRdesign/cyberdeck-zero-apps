/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas tests: the package files. X-MinSize and X-Portrait of the .desktop file must equal AppSpec's numbers
 * (kMinW etc. in src/ui/atlas_app.hpp, read here as text because the UI needs LVGL); no X-Background (the app does not
 * answer the lifecycle protocol); the manifest's depends carry SQLite, libcurl and the CA certificates; the map engine
 * is switched on for this app only; the icon, the licence file; the OSM Foundation servers appear nowhere as a source; the NavLink, tracks and
 * routes invariants (what may be sent to a device, what each core may touch).
 */
#include "check.hpp"

#include <dirent.h>
#include <string>
#include <vector>

namespace {
bool has(const std::string &hay, const std::string &needle) { return hay.find(needle) != std::string::npos; }
} // namespace

void test_package()
{
    const std::string app = test_app_dir();
    const std::string desktop = test_read_file(app + "/root/usr/share/APPLaunch/applications/deck-atlas.desktop");
    CHECK(!desktop.empty());
    CHECK(has(desktop, "\nName=Deck Atlas\n"));
    CHECK(has(desktop, "\nTerminal=false\n"));
    CHECK(has(desktop, "\nX-Fullscreen=true\n"));
    CHECK(has(desktop, "\nX-MinSize=480x320\n"));
    CHECK(has(desktop, "\nX-Portrait=320x480\n"));
    CHECK(!has(desktop, "X-Background"));
    CHECK(has(desktop, "\nExec=/usr/share/APPLaunch/bin/deck-atlas\n"));
    CHECK(has(desktop, "\nIcon=share/images/deck-atlas.png\n"));
    CHECK(!has(desktop, "\r"));
    const std::string hpp = test_read_file(app + "/src/ui/atlas_app.hpp");
    CHECK(has(hpp, "kMinW = 480, kMinH = 320"));
    CHECK(has(hpp, "kPortraitW = 320, kPortraitH = 480"));
    CHECK(has(hpp, "kVersion = \"0.8.0~draft.1\""));
    const std::string icon = test_read_file(app + "/root/usr/share/APPLaunch/share/images/deck-atlas.png");
    CHECK(!icon.empty());
    CHECK(icon == test_read_file(app + "/icon.png"));
    const std::string copyright = test_read_file(app + "/root/usr/share/doc/deck-atlas/copyright");
    CHECK(has(copyright, "License: MIT"));
    CHECK(has(copyright, "stb_image"));
    const std::string manifest = test_read_file(app + "/app.json");
    CHECK(has(manifest, "\"share_code\": \"deck-atlas\""));
    CHECK(has(manifest, "\"package\": \"deck-atlas\""));
    CHECK(has(manifest, "\"version\": \"0.8.0~draft.1\""));
    CHECK(has(manifest, "\"title\": \"Deck Atlas\""));
    CHECK(has(manifest, "\"license\": \"MIT\""));
    CHECK(has(manifest, "\"arch\": [\"arm64\", \"amd64\"]"));
    CHECK(has(manifest, "\"draft\": true"));   /* 0.8.0~draft.1 is a draft: no registry entry, no package in packages/ */
    CHECK(has(manifest, "\"version\": \"0.8.0~draft.1\""));
    CHECK(has(manifest, "\"recommends\": \"bluez\""));
    CHECK(has(manifest, "libsqlite3-0"));
    CHECK(has(manifest, "libcurl4t64"));
    CHECK(has(manifest, "ca-certificates"));
    CHECK(!has(manifest, "libc6"));
    /* the engine's switch, for this app only */
    CHECK(has(test_read_file(app + "/cp0_config.mk"), "\nCONFIG_CP0_LVGL_MAP=y\n"));
    /* the user agent is the engine's rule with this app's id */
    CHECK(has(test_read_file(app + "/src/ui/atlas_app.cpp"), "cp0_map_user_agent(ua, sizeof ua, \"deck-atlas\", kVersion)"));
    /* the GPS reader is listen-only by construction: nothing in its sources can send a byte to a port, the device is
     * opened read-only, and the port interface has no send call at all (the way mmWave Radar's test checks its reader) */
    const char *const gps_files[] = {"nmea.hpp", "nmea.cpp", "gps_ids.hpp", "gps_ids.cpp", "gps_fix.hpp", "gps_fix.cpp", "gps_port.hpp", "gps_link.hpp",
                                     "gps_link.cpp", "gps_posix.hpp", "gps_posix.cpp", "gps_demo.hpp", "gps_demo.cpp",
                                     "gps_page.hpp", "gps_page.cpp", "gps_chip.hpp", "gps_chip.cpp", "follow.hpp", "follow.cpp",
                                     "../ui/atlas_gps.cpp", "../ui/atlas_gps_page.cpp", "../ui/atlas_chip.cpp",
                                     /* the Bluetooth GPS: the decoder, the state machine, the backend, the worker thread, the choice between
                                      * the sources, the scripted device and the pages (docs/decisions.md: subscribe only) */
                                     "lns.hpp", "lns.cpp", "ble_types.hpp", "ble_types.cpp", "ble_source.hpp", "ble_source.cpp",
                                     "ble_thread.hpp", "ble_thread.cpp", "bluez_backend.hpp", "bluez_backend.cpp", "position_source.hpp",
                                     "position_source.cpp", "fake_ble.hpp", "ble_demo.hpp", "ble_demo.cpp", "../ui/atlas_ble_pages.cpp",
                                     "../ui/atlas_notice.cpp"};
    const char *const banned[] = {"write(", "writev(", "pwrite", "fwrite(", "send(", "sendto(", "sendmsg", "O_RDWR", "O_WRONLY",
                                  "TIOCSTI", "TIOCM", "tcsendbreak", "tcdrain", "ofstream", "fputs(", "fprintf(", "dprintf("};
    for (const char *f : gps_files) {
        const std::string text = test_read_file(app + "/src/core/" + f);
        CHECK(!text.empty());
        for (const char *b : banned) {
            const bool found = has(text, b);
            if (found) std::fprintf(stderr, "listen-only: %s contains %s\n", f, b);
            CHECK(!found);
        }
    }
    /* the Bluetooth sources do more than listen to bytes, but only what BlueZ needs to switch notifications on and off: no pairing,
     * trusting, removing, scanning, agent, adapter setting or write to the device, and nothing that opens a socket */
    const char *const ble_files[] = {"lns.hpp", "lns.cpp", "ble_types.hpp", "ble_types.cpp", "ble_source.hpp", "ble_source.cpp",
                                     "ble_thread.hpp", "ble_thread.cpp", "bluez_backend.hpp", "bluez_backend.cpp", "position_source.hpp",
                                     "position_source.cpp", "fake_ble.hpp", "ble_demo.hpp", "ble_demo.cpp", "../ui/atlas_ble_pages.cpp",
                                     "../ui/atlas_notice.cpp"};
    const char *const ble_banned[] = {"WriteValue", "AcquireWrite", "AcquireNotify", "\"Pair\"", "CancelPairing", "RemoveDevice", "StartDiscovery",
                                      "StopDiscovery", "SetDiscoveryFilter", "RegisterAgent", "RequestDefaultAgent", "\"Trusted\"",
                                      "\"Set\"", "\"Blocked\"", "socket(", "getaddrinfo", "curl_", "sd_bus_call_method", "sd_bus_send",
                                      "sd_bus_emit", "add_object", "reply_method"};
    for (const char *f : ble_files) {
        const std::string text = test_read_file(app + "/src/core/" + f);
        CHECK(!text.empty());
        const bool backend_file = std::string(f) == "bluez_backend.cpp" || std::string(f) == "bluez_backend.hpp";
        for (const char *b : ble_banned) {
            if (backend_file && std::string(b) == "WriteValue") continue;   /* the one write of 0.5.0, checked below */
            const bool found = has(text, b);
            if (found) std::fprintf(stderr, "subscribe-only: %s contains %s\n", f, b);
            CHECK(!found);
        }
    }
    {
        const std::string backend = test_read_file(app + "/src/core/bluez_backend.cpp");
        CHECK(has(backend, "\"StartNotify\""));
        CHECK(has(backend, "\"StopNotify\""));
        CHECK(has(backend, "\"ReadValue\""));
        CHECK(has(backend, "\"Connect\""));
        CHECK(has(backend, "\"Disconnect\""));
        CHECK(has(backend, "dlopen(\"libsystemd.so.0\""));
        /* the only D-Bus members the backend calls */
        std::size_t at = 0;
        int calls = 0;
        while ((at = backend.find("kChr, \"", at)) != std::string::npos) {
            ++calls;
            at += 8;
        }
        CHECK(calls >= 3);
        /* 0.5.0 (T114 waypoints): the one write Atlas makes to a device. It is a single call, to the NavLink RX characteristic found by
         * open_navlink, with the NavPut operation; nothing else in the backend can write, and the LNS code path has no write at all. */
        std::size_t writes = 0;
        for (std::size_t a = 0; (a = backend.find("\"WriteValue\"", a)) != std::string::npos; a += 12) ++writes;
        CHECK_EQ(writes, 1u);
        CHECK(has(backend, "call(nl_rx, kChr, \"WriteValue\", Op::NavPut"));
        CHECK(has(backend, "constexpr const char *kNavSvc = \"62d85b40-fb67-4348-9685-fee25e6a0001\""));
        CHECK(has(backend, "constexpr const char *kNavRx = \"62d85b40-fb67-4348-9685-fee25e6a0002\""));
        CHECK(has(backend, "constexpr const char *kNavTx = \"62d85b40-fb67-4348-9685-fee25e6a0003\""));
        CHECK(!has(backend, "\"ReadValue\", Op::NavPut"));
    }
    /* NavLink (0.5.0, routes 0.7.0, navigation 0.8.0): only the fourteen messages of the codec (five for waypoints, six for routes: the upload
     * and the read-only listing, three for navigation: follow a held route, the controls, the state read); no delete, go-to, configuration,
     * track or stream message anywhere, nor the device's own navigation state frame; the route messages only in the codec, the client and the
     * route plan; the navigation messages only in the codec, the client and the follow plan; the device's identity is never read into a field
     * or logged; the client has one place that writes and nothing else calls the transport; no log line carries an address or a name; no
     * network, no pairing */
    {
        const char *const nl_files[] = {"navlink_codec.hpp", "navlink_codec.cpp", "navlink_plan.hpp", "navlink_plan.cpp", "navlink_route_plan.hpp",
                                        "navlink_route_plan.cpp", "navlink_follow_plan.hpp", "navlink_follow_plan.cpp", "navlink_client.hpp",
                                        "navlink_client.cpp", "navlink_bt.hpp", "navlink_bt.cpp", "../ui/atlas_navlink_bt.hpp", "../ui/atlas_navlink_bt.cpp"};
        /* 0.8.0: NAV_ROUTE, NAV_CTRL and NAV_STATE_GET left this list deliberately (Follow route); NAV_GOTO, STREAM_SET and the unsolicited
         * NAV_STATE frame (the bare name, checked below) stay out */
        const char *const nl_banned[] = {"WP_DEL", "RT_DEL", "kRtDel", "kWpDel", "NAV_GOTO", "kNavGoto", "CFG_SET", "CFG_GET", "CFG_", "TRK_", "STREAM_SET",
                                         "kStreamSet", "kNavState =", "kNavStateEvent", "kEvent", "device_id", "\"Pair\"", "RemoveDevice", "StartDiscovery",
                                         "\"Trusted\"", "RegisterAgent", "socket(", "getaddrinfo", "curl_", "popen(", "system(", "fork(", "ofstream", "fopen("};
        /* where the route messages may be named: the codec builds them, the client sends them, the route plan explains them */
        const char *const rt_names[] = {"RT_BEGIN", "RT_POINTS", "RT_END", "RT_ABORT", "RT_LIST", "RT_GET"};
        /* the bare NAV_STATE (the frame the device sends on its own after STREAM_SET), as opposed to NAV_STATE_GET */
        auto names_bare_nav_state = [](const std::string &text) {
            for (std::size_t a = 0; (a = text.find("NAV_STATE", a)) != std::string::npos; a += 9)
                if (text.compare(a, 13, "NAV_STATE_GET") != 0) return true;
            return false;
        };
        for (const char *f : nl_files) {
            const std::string text = test_read_file(app + "/src/core/" + f);
            CHECK(!text.empty());
            for (const char *b : nl_banned) {
                const bool found = has(text, b);
                if (found) std::fprintf(stderr, "navlink: %s contains %s\n", f, b);
                CHECK(!found);
            }
            if (names_bare_nav_state(text)) std::fprintf(stderr, "navlink: %s names the unsolicited NAV_STATE\n", f);
            CHECK(!names_bare_nav_state(text));
            const std::string fs = f;
            const bool route_file = fs.rfind("navlink_codec.", 0) == 0 || fs.rfind("navlink_client.", 0) == 0 || fs.rfind("navlink_route_plan.", 0) == 0;
            if (route_file) continue;
            for (const char *b : rt_names) {
                const bool found = has(text, b);
                if (found) std::fprintf(stderr, "navlink: %s names %s\n", f, b);
                CHECK(!found);
            }
        }
        /* the navigation messages (0.8.0) are named only in the codec, the client and the follow plan, in every source of the app (core and pages) */
        {
            const char *const nav_names[] = {"NAV_ROUTE", "NAV_CTRL", "NAV_STATE_GET", "kNavRoute", "kNavCtrl", "kNavStateGet"};
            int files = 0;
            for (const char *dir : {"/src/core", "/src/ui"}) {
                DIR *d = ::opendir((app + dir).c_str());
                CHECK(d != nullptr);
                if (!d) continue;
                while (struct dirent *e = ::readdir(d)) {
                    const std::string n = e->d_name;
                    if (n.size() < 5 || (n.compare(n.size() - 4, 4, ".cpp") != 0 && n.compare(n.size() - 4, 4, ".hpp") != 0)) continue;
                    ++files;
                    const bool nav_file = std::string(dir) == "/src/core" &&
                                          (n.rfind("navlink_codec.", 0) == 0 || n.rfind("navlink_client.", 0) == 0 || n.rfind("navlink_follow_plan.", 0) == 0);
                    const std::string text = test_read_file(app + dir + "/" + n);
                    for (const char *b : {"NAV_GOTO", "STREAM_SET", "kNavGoto", "kStreamSet"}) {
                        const bool found = has(text, b);
                        if (found) std::fprintf(stderr, "navigation: %s%s names %s\n", dir, n.c_str(), b);
                        CHECK(!found);
                    }
                    CHECK(!names_bare_nav_state(text));
                    if (nav_file) continue;
                    for (const char *b : nav_names) {
                        const bool found = has(text, b);
                        if (found) std::fprintf(stderr, "navigation: %s/%s names %s\n", dir, n.c_str(), b);
                        CHECK(!found);
                    }
                }
                ::closedir(d);
            }
            CHECK(files > 100);
        }
        /* the codec's request types: exactly these fourteen, in this order (a strict allowlist: 0x24, the route delete, and 0x30, the go-to, are
         * not among them; 0.8.0 added the last three deliberately) */
        const std::string codec = test_read_file(app + "/src/core/navlink_codec.hpp");
        const std::size_t enum_at = codec.find("enum Type : std::uint8_t {");
        CHECK(enum_at != std::string::npos);
        const std::size_t enum_end = codec.find("};", enum_at);
        CHECK(enum_end != std::string::npos);
        CHECK_EQ(codec.substr(enum_at, enum_end + 2 - enum_at),
                 std::string("enum Type : std::uint8_t {\n"
                             "    kHello = 0x01,\n"
                             "    kWpPut = 0x10,\n"
                             "    kWpList = 0x12,\n"
                             "    kWpPut2 = 0x13,\n"
                             "    kWpList2 = 0x14,\n"
                             "    kRtBegin = 0x20,\n"
                             "    kRtPoints = 0x21,\n"
                             "    kRtEnd = 0x22,\n"
                             "    kRtAbort = 0x23,\n"
                             "    kRtList = 0x25,\n"
                             "    kRtGet = 0x26,\n"
                             "    kNavRoute = 0x31,\n"
                             "    kNavCtrl = 0x32,\n"
                             "    kNavStateGet = 0x33,\n"
                             "};"));
        const std::string codec_cpp = test_read_file(app + "/src/core/navlink_codec.cpp");
        CHECK(has(codec_cpp, "    case kRtGet:\n    case kNavRoute:\n    case kNavCtrl:\n    case kNavStateGet: return true;\n    default: return false;"));
        /* the navigation messages Atlas builds: NAV_ROUTE with start mode 0 or 1 and start index 0, the six controls (never op 5, the lap
         * restart), NAV_STATE_GET empty */
        CHECK(has(codec_cpp, "    put_u16(o, 0);   /* start_index: only start mode 2 (not offered) reads it */"));
        CHECK(has(codec_cpp, "bool nav_op_valid(std::uint8_t op) { return op <= 4 || op == 6; }"));
        CHECK(has(codec, "enum class NavStart : std::uint8_t {\n    FirstPoint = 0,"));
        CHECK(!has(codec, "Restart"));
        /* the one write path of the client */
        const std::string client = test_read_file(app + "/src/core/navlink_client.cpp");
        std::size_t writes = 0;
        for (std::size_t a = 0; (a = client.find("t.write(", a)) != std::string::npos; a += 8) ++writes;
        CHECK_EQ(writes, 1u);
        CHECK(has(client, "if (put && op != Op::Send) return false;"));
        /* the one route write path: RT_BEGIN, RT_POINTS, RT_END and RT_ABORT go out only while send_route() runs, each from one place */
        CHECK(has(client, "const bool route_write = ptype == kRtBegin || ptype == kRtPoints || ptype == kRtEnd || ptype == kRtAbort;"));
        CHECK(has(client, "if (route_write && op != Op::SendRoute) return false;"));
        auto count_of = [](const std::string &hay, const std::string &needle) {
            std::size_t n = 0;
            for (std::size_t a = 0; (a = hay.find(needle, a)) != std::string::npos; a += needle.size()) ++n;
            return n;
        };
        CHECK_EQ(count_of(client, "begin_request(kRtBegin"), 1u);
        CHECK_EQ(count_of(client, "begin_request(kRtPoints"), 1u);
        CHECK_EQ(count_of(client, "begin_request(kRtEnd"), 1u);
        CHECK_EQ(count_of(client, "begin_request(kRtAbort"), 1u);   /* in route_abort_first: only after this upload's own RT_BEGIN */
        CHECK(has(client, "if (o == Outcome::Ok || !rt_staged || !t.connected()) return false;"));
        CHECK_EQ(count_of(client, "Op::SendRoute;"), 1u);              /* set by send_route() alone */
        /* a route upload needs the ConfirmedRouteSend that only confirm(const RoutePlan &) makes */
        const std::string rplan = test_read_file(app + "/src/core/navlink_route_plan.hpp");
        CHECK(has(rplan, "private:\n    ConfirmedRouteSend() = default;\n    friend std::optional<ConfirmedRouteSend> confirm(const RoutePlan &plan);"));
        const std::string client_hpp = test_read_file(app + "/src/core/navlink_client.hpp");
        CHECK(has(client_hpp, "bool send_route(const ConfirmedRouteSend &plan, ProgressFn progress"));
        /* Follow route (0.8.0): each navigation message goes out only while its own operation runs, from one place each; follow() and control()
         * take only what confirm() and press_control() make */
        CHECK(has(client, "if (ptype == kNavRoute && op != Op::Follow) return false;"));
        CHECK(has(client, "if (ptype == kNavCtrl && op != Op::Control) return false;"));
        CHECK(has(client, "if (ptype == kNavStateGet && op != Op::NavState) return false;"));
        CHECK_EQ(count_of(client, "begin_request(kNavRoute"), 1u);
        CHECK_EQ(count_of(client, "begin_request(kNavCtrl"), 1u);
        CHECK_EQ(count_of(client, "begin_request(kNavStateGet"), 1u);
        CHECK_EQ(count_of(client, "Op::Follow;"), 1u);                 /* set by follow() alone */
        CHECK_EQ(count_of(client, "Op::Control;"), 1u);                /* set by control() alone */
        CHECK_EQ(count_of(client, "d.op = Impl::Op::NavState;"), 1u);  /* set by nav_state() alone */
        CHECK(has(client_hpp, "bool follow(const ConfirmedFollow &plan, std::function<void(const NavWriteResult &)> done);"));
        CHECK(has(client_hpp, "bool control(const ConfirmedControl &ctl, std::function<void(const NavWriteResult &)> done);"));
        /* the no-retry rule: a navigation write is never resent after a timeout (it may have been done), never written while the last one is
         * unanswered, and its result says unknown when nothing answered it; only an answer BUSY (nothing done) lets it go out again */
        CHECK(has(client, "static bool nav_write_type(std::uint8_t type) { return type == kNavRoute || type == kNavCtrl; }"));
        CHECK(has(client, "if (nav_write || tries > cfg.retries) {\n            finish(Outcome::NoAnswer, 0);"));
        CHECK(has(client, "if (nav_write && nav_unanswered) return false;"));
        CHECK(has(client, "r.unknown = !r.done && nav_unknown;"));
        CHECK(has(client, "if (nav_op && cancel_flag) {   /* refused BUSY, not sent again yet: nothing was done */"));
        const std::string fplan = test_read_file(app + "/src/core/navlink_follow_plan.hpp");
        CHECK(has(fplan, "private:\n    ConfirmedFollow() = default;\n    friend std::optional<ConfirmedFollow> confirm(const FollowPlan &plan);"));
        CHECK(has(fplan, "private:\n    ConfirmedControl() = default;\n    friend std::optional<ConfirmedControl> press_control(NavOp op, const NavStateRead &nav);"));
        {   /* Stop is always possible */
            const std::string fcpp = test_read_file(app + "/src/core/navlink_follow_plan.cpp");
            CHECK(has(fcpp, "    if (op == NavOp::Stop) return true;\n    if (!nav.known || !nav.state.active()) return false;"));
            for (const char *b : {"lvgl", "lv_", "bluez", "BlueZ", "WriteValue", "Transport", "Client", "->send", ".write(", "socket(", "fopen(", "ofstream"}) {
                CHECK(!has(fcpp, b));
                CHECK(!has(fplan, b));
            }
        }
        /* phase B: the pages follow from one file. atlas_route_follow.cpp alone includes the follow plan, plans a follow, confirms it, presses a control,
         * starts a follow, sends a control and reads the navigation state; the confirm of a follow plan is made once (the Follow button's action), the
         * press of a control once (nav_press), each client call once; the Follow button is the only caller of follow_do and a sheet row the only caller
         * of nav_press. The pages' words, the follow model, are pure (no LVGL, no client, no confirm, no press). */
        {
            auto count_in = [](const std::string &hay, const std::string &needle) {
                std::size_t n = 0;
                for (std::size_t a = 0; (a = hay.find(needle, a)) != std::string::npos; a += needle.size()) ++n;
                return n;
            };
            std::size_t ui_n = 0, confirms = 0, presses = 0, follows = 0, controls = 0, states = 0, do_calls = 0, press_calls = 0, plans = 0;
            if (DIR *d = ::opendir((app + "/src/ui").c_str())) {
                while (struct dirent *e = ::readdir(d)) {
                    const std::string n = e->d_name;
                    if (n.size() < 5 || (n.compare(n.size() - 4, 4, ".cpp") != 0 && n.compare(n.size() - 4, 4, ".hpp") != 0)) continue;
                    ++ui_n;
                    const std::string text = test_read_file(app + "/src/ui/" + n);
                    const bool follow_file = n == "atlas_route_follow.cpp";
                    if (!follow_file)
                        for (const char *b : {"navlink_follow_plan", "plan_follow(", "press_control(", "ConfirmedFollow", "ConfirmedControl", "->follow(", "->control(",
                                              "->nav_state(", "NavWriteResult", "NavStateResult", "FollowPlan", "rfollow::", "route_follow_model"}) {
                            const bool found = has(text, b);
                            if (found) std::fprintf(stderr, "follow (phase B): %s names %s outside atlas_route_follow.cpp\n", n.c_str(), b);
                            CHECK(!found);
                        }
                    confirms += count_in(text, "f.conf = atlas::navlink::confirm(f.plan);");
                    presses += count_in(text, "atlas::navlink::press_control(");
                    follows += count_in(text, "t114_.client->follow(");
                    controls += count_in(text, "t114_.client->control(");
                    states += count_in(text, "t114_.client->nav_state(");
                    plans += count_in(text, "atlas::navlink::plan_follow(");
                    if (n != "atlas_app.hpp") do_calls += count_in(text, "follow_do();");
                    press_calls += count_in(text, "nav_press(r.op);");
                }
                ::closedir(d);
            }
            CHECK(ui_n > 20u);
            CHECK_EQ(confirms, 1u);      /* the one confirm of a follow plan */
            CHECK_EQ(presses, 1u);       /* the one press of a control */
            CHECK_EQ(follows, 1u);       /* the one start */
            CHECK_EQ(controls, 1u);      /* the one control write */
            CHECK_EQ(states, 1u);        /* the one read of the state */
            CHECK_EQ(plans, 1u);         /* the one plan (replan) */
            CHECK_EQ(do_calls, 1u);      /* follow_do() from the Follow button alone */
            CHECK_EQ(press_calls, 1u);   /* nav_press() from a sheet row alone */
            const std::string ff = test_read_file(app + "/src/ui/atlas_route_follow.cpp");
            CHECK(has(ff, "if (v.can_follow) acts[1] = [this] { follow_do(); };   /* the only way to a start */"));
            CHECK(has(ff, "void AtlasApp::follow_do()\n{\n    if (sub_ != Sub::FollowPreview || !fol_ || !fol_->plan.ok()) return;"));
            /* the focus of the preview starts on Cancel: Enter alone never starts */
            CHECK(has(ff, "if (!t114_.buttons.empty()) t114_focus_button(t114_.buttons[0]);   /* the focus starts on Cancel"));
            /* the confirm, the start: in follow_do; the press and the control write: in nav_press, nowhere else */
            {
                const std::size_t a = ff.find("void AtlasApp::follow_do()"), b = ff.find("void AtlasApp::follow_cancel()");
                CHECK(a != std::string::npos && b != std::string::npos && a < b);
                if (a != std::string::npos && b != std::string::npos && a < b) {
                    const std::string body = ff.substr(a, b - a);
                    CHECK(has(body, "f.conf = atlas::navlink::confirm(f.plan);") && has(body, "t114_.client->follow(*f.conf,"));
                }
                const std::size_t c = ff.find("void AtlasApp::nav_press(atlas::navlink::NavOp op)"), e = ff.find("void AtlasApp::nav_press_done()");
                CHECK(c != std::string::npos && e != std::string::npos && c < e);
                if (c != std::string::npos && e != std::string::npos && c < e) {
                    const std::string body = ff.substr(c, e - c);
                    CHECK(has(body, "atlas::navlink::press_control(op, f.sheet_nav);") && has(body, "t114_.client->control(*ctl,"));
                }
            }
            /* leaving the start page cancels only before the request went out; the sheet stays while a control waits for its answer */
            CHECK(has(ff, "    if (t114_.client->write_unanswered()) return;"));
            CHECK(has(ff, "if (!nav_sheet_open() || fol_->sending) return;   /* a control waits for its answer"));
            /* a navigation write is never offered again */
            for (const char *b : {"kBtnSendAgain", "kBtnTryAgain", "Try again", "retry"}) CHECK(!has(ff, b));
            /* the pages' words: pure */
            for (const char *f : {"route_follow_model.hpp", "route_follow_model.cpp"}) {
                const std::string text = test_read_file(app + "/src/core/" + f);
                CHECK(!text.empty());
                for (const char *b : {"lvgl", "lv_", "confirm(", "press_control(", "Client", "->send", "->follow(", "->control(", "->nav_state(", "bluez", "socket(", "fopen(",
                                      "ofstream", "T114\""}) {
                    const bool found = has(text, b);
                    if (found) std::fprintf(stderr, "follow model: %s contains %s\n", f, b);
                    CHECK(!found);
                }
            }
        }
        /* the words: BLE GPS, never the board's name */
        {
            const std::string nt = test_read_file(app + "/src/core/nav_text.hpp");
            CHECK(!nt.empty());
            CHECK(!has(nt, "T114") && has(nt, "BLE GPS"));
            CHECK(has(nt, "kActFollowGps = \"Follow on BLE GPS\""));
            CHECK(has(nt, "kFollowNothingBefore = \"Nothing starts before Follow\""));
            CHECK(has(nt, "kNavUnknownDone = \"unknown whether it was done: check the BLE GPS\""));
            CHECK(has(nt, "kNavStop = \"Stop navigation\""));
            for (const char *b : {"#include \"navlink", "lvgl", "lv_"}) CHECK(!has(nt, b));
        }
        /* settings.conf keeps the id a sent route got on the BLE GPS on a line of its own (0.7.0 reads routes_sent records of exactly three fields) */
        {
            const std::string st = test_read_file(app + "/src/core/settings.cpp");
            CHECK(has(st, "out += \"routes_sent_gps=\" + v + \"\\n\";"));
            CHECK(has(st, "v += (v.empty() ? \"\" : \",\") + r.id + \":\" + r.date + \":\" + hex;"));
            CHECK(has(test_read_file(app + "/src/ui/atlas_route_send.cpp"), "atlas::note_route_sent(settings_, i->id, atlas::rsend::sent_day(clock_now(demo_)), i->shape, r.id);"));
        }
        for (const char *f : {"navlink_codec.cpp", "navlink_plan.cpp", "navlink_client.hpp", "navlink_plan.hpp", "navlink_codec.hpp", "navlink_route_plan.hpp",
                              "navlink_route_plan.cpp", "navlink_follow_plan.hpp", "navlink_follow_plan.cpp"}) {
            const std::string text = test_read_file(app + "/src/core/" + f);
            CHECK(!has(text, ".write("));
            CHECK(!has(text, "navlink_put("));
        }
        CHECK(!has(test_read_file(app + "/src/core/navlink_bt.cpp"), ".write("));
        /* the pages of Places do not reach the transport: a write needs a confirmed plan, made by the NavLink pages of phase B */
        for (const char *f : {"../ui/atlas_places.cpp", "../ui/atlas_places_io.cpp", "../ui/atlas_markers.cpp", "places_model.cpp", "places_store.cpp"}) {
            const std::string text = test_read_file(app + "/src/core/" + f);
            CHECK(!has(text, "navlink"));
            CHECK(!has(text, "Navlink"));
        }
        /* no log line of the NavLink transport carries an address or a name */
        for (const char *f : {"navlink_bt.cpp", "../ui/atlas_navlink_bt.cpp"}) {
            const std::string text = test_read_file(app + "/src/core/" + f);
            std::size_t at = 0;
            while ((at = text.find("say(", at)) != std::string::npos) {
                const std::size_t end = text.find(";\n", at);
                const std::string call = text.substr(at, end - at);
                const bool leak = has(call, "address") || has(call, "name_") || has(call, "->name") || has(call, "device_name") || has(call, "ble.address");
                if (leak) std::fprintf(stderr, "navlink log leaks: %s\n", call.c_str());
                CHECK(!leak);
                at += 4;
            }
        }
        const std::string ui = test_read_file(app + "/src/ui/atlas_navlink_bt.cpp");
        CHECK(has(ui, "std::make_unique<atlas::NavlinkBt>(*backend_)"));
    }
    const std::string port_hpp = test_read_file(app + "/src/core/gps_port.hpp");
    CHECK(has(port_hpp, "virtual long read(int handle"));
    CHECK(has(port_hpp, "virtual int open(const std::string &path, PortErr &err) = 0;"));
    CHECK(has(test_read_file(app + "/src/core/gps_posix.cpp"), "O_RDONLY | O_NOCTTY | O_NONBLOCK"));
    /* the link and the UI see the port only through that interface; position.state and settings never touch a port */
    for (const char *f : {"position_state.hpp", "position_state.cpp", "settings.cpp"}) {
        const std::string text = test_read_file(app + "/src/core/" + f);
        CHECK(!has(text, "gps_port.hpp"));
        CHECK(!has(text, "gps_posix.hpp"));
    }
    /* T114 pages (0.5.0, phase B): the model is pure (no LVGL, no Bluetooth); the pages make exactly one write (Client::send with the ConfirmedSend that
     * confirm() makes, in t114_do_send), never delete, pair, trust, remove, scan or power; the scenes' scripted T114 exists only in the harness build
     * (CDK_APP_DIR), so no release path can pretend a device. */
    {
        for (const char *f : {"t114_model.hpp", "t114_model.cpp", "t114_text.hpp"}) {
            const std::string text = test_read_file(app + "/src/core/" + f);
            CHECK(!text.empty());
            for (const char *b : {"lvgl", "lv_", "bluez", "BlueZ", "WriteValue", "socket(", "fopen(", "ofstream", ".write(", "->send(", "confirm("}) {
                const bool found = has(text, b);
                if (found) std::fprintf(stderr, "t114 model: %s contains %s\n", f, b);
                CHECK(!found);
            }
        }
        const std::string ui = test_read_file(app + "/src/ui/atlas_t114.cpp");
        CHECK(!ui.empty());
        std::size_t sends = 0, confirms = 0;
        for (std::size_t a = 0; (a = ui.find("client->send(", a)) != std::string::npos; a += 13) ++sends;
        for (std::size_t a = 0; (a = ui.find("navlink::confirm(", a)) != std::string::npos; a += 17) ++confirms;
        CHECK_EQ(sends, 1u);
        CHECK_EQ(confirms, 1u);
        CHECK(has(ui, "t114_.conf = atlas::navlink::confirm(t114_.plan);"));
        for (const char *b : {"\"Pair\"", "\"Trusted\"", "RemoveDevice", "StartDiscovery", "SetDiscoveryFilter", "\"Powered\"", "WP_DEL", "RT_BEGIN", "RT_POINTS", "RT_DEL", "NAV_GOTO", "NAV_ROUTE", "NAV_CTRL", "CFG_SET", "popen(", "system(", "socket(", "fork(", "curl_", ".write(", "ofstream"}) {
            const bool found = has(ui, b);
            if (found) std::fprintf(stderr, "t114 pages contain %s\n", b);
            CHECK(!found);
        }
        /* leaving Atlas: a hidden or quitting app cancels the send in progress (the result says Cancelled), and ending the session waits for the request in flight */
        CHECK(has(ui, "cdk::hidden() || cdk::quit_requested()"));
        CHECK(has(ui, "t114_.client->cancel();\n        for (int waited = 0; waited < 1500"));
        /* the header titles are short: "BLE GPS", "Receive", "Send places" and "GPS backup" (the menu row keeps "BLE GPS waypoints"; wording 0.6.0: BLE GPS, not T114) */
        CHECK(has(test_read_file(app + "/src/core/t114_text.hpp"), "kTitleT114 = \"BLE GPS\""));
        CHECK(has(test_read_file(app + "/src/core/t114_text.hpp"), "kTitleReceiveT114 = \"Receive\""));
        CHECK(has(test_read_file(app + "/src/core/t114_text.hpp"), "kRowT114 = \"BLE GPS waypoints\""));
        CHECK(has(test_read_file(app + "/src/core/t114_text.hpp"), "kTitleSendT114 = \"Send places\""));
        CHECK(has(test_read_file(app + "/src/core/t114_text.hpp"), "kTitleBackupT114 = \"GPS backup\""));
        /* no log line of the T114 pages holds a name, an address, a path or a position (the journal of a deck is read by others) */
        {
            std::size_t at = 0;
            int lines = 0;
            while ((at = ui.find("log_line(", at)) != std::string::npos) {
                const std::size_t end = ui.find(";\n", at);
                const std::string call = ui.substr(at, end - at);
                ++lines;
                for (const char *b : {"gps_ble_name", "device_name", "address", "->name", ".name", ".current", "path", "export_dir_", "export_file_", "lat", "lon", ".fw"}) {
                    const bool leak = has(call, b);
                    if (leak) std::fprintf(stderr, "t114 log leaks (%s): %s\n", b, call.c_str());
                    CHECK(!leak);
                }
                at += 9;
            }
            CHECK(lines >= 5);
        }
        /* the one file write is the backup's GPX, through the same atomic writer as Export, after the preview-less read the user asked for */
        std::size_t writes = 0;
        for (std::size_t a = 0; (a = ui.find("write_atomic(", a)) != std::string::npos; a += 13) ++writes;
        CHECK_EQ(writes, 1u);
        /* the scripted T114 is harness-only: the name of its environment variable and its include live inside #ifdef CDK_APP_DIR */
        const std::string demo = test_read_file(app + "/src/ui/atlas_t114_demo.cpp");
        const std::size_t ifdef = demo.find("#ifdef CDK_APP_DIR");
        CHECK(ifdef != std::string::npos);
        CHECK(demo.find("fake_t114.hpp") > ifdef);
        CHECK(demo.find("#endif /* CDK_APP_DIR */") != std::string::npos);
        const std::size_t env_at = ui.find("DECKATLAS_T114");
        CHECK(env_at != std::string::npos);
        const std::size_t open = ui.rfind("#ifdef CDK_APP_DIR", env_at), close = ui.find("#endif", env_at);
        CHECK(open != std::string::npos && close != std::string::npos);
        CHECK(ui.find("DECKATLAS_T114", close) == std::string::npos);
        CHECK(ui.find("make_demo_t114", close) == std::string::npos);
        for (const char *f : {"atlas_app.cpp", "atlas_gps.cpp", "atlas_places.cpp", "atlas_navlink_bt.cpp", "atlas_settings.cpp"}) CHECK(!has(test_read_file(app + "/src/ui/" + f), "make_demo_t114"));
    }
    /* Places (0.4.0): no Bluetooth, no socket, no network in any of its sources (it only reads and writes GPX files). Since 0.5.0 (phase B) the Places pages
     * offer Send to T114, but only as a row that calls the T114 pages (t114_send_place, open_t114): the words are in core/t114_text.hpp, so the literal stays
     * banned here, and the sources above never name the NavLink transport (checked with "navlink" above). */
    const char *const places_files[] = {"place.hpp", "place.cpp", "places_gpx.hpp", "places_gpx.cpp", "places_store.hpp", "places_store.cpp",
                                        "places_geo.hpp", "places_geo.cpp", "places_model.hpp", "places_model.cpp", "places_text.hpp",
                                        "places_demo.hpp", "places_demo.cpp", "../ui/atlas_places.cpp", "../ui/atlas_places_io.cpp",
                                        "../ui/atlas_markers.cpp"};
    const char *const places_banned[] = {"bluez", "BlueZ", "ble_source", "ble_types", "GATT", "WriteValue", "socket(", "getaddrinfo", "curl_", "Send to BLE GPS",
                                         "popen(", "system(", "execv", "fork("};
    {
        const std::string pg = test_read_file(app + "/src/ui/atlas_places.cpp");
        CHECK(has(pg, "txt::kActSendT114"));
        CHECK(has(pg, "t114_send_place(place_id_, Origin::Place)"));
        CHECK(has(pg, "t114_send_place(id, Origin::List)"));
        CHECK(has(pg, "open_t114(Origin::Map)"));
        CHECK(has(pg, "txt::kRowT114"));
    }
    for (const char *f : places_files) {
        const std::string text = test_read_file(app + "/src/core/" + f);
        CHECK(!text.empty());
        for (const char *b : places_banned) {
            const bool found = has(text, b);
            if (found) std::fprintf(stderr, "places: %s contains %s\n", f, b);
            CHECK(!found);
        }
    }
    /* privacy: no log line of the Places pages holds a position, a name or a path (the journal of a deck is read by others) */
    for (const char *f : {"../ui/atlas_places.cpp", "../ui/atlas_places_io.cpp", "../ui/atlas_markers.cpp"}) {
        const std::string text = test_read_file(app + "/src/core/" + f);
        std::size_t at = 0;
        while ((at = text.find("log_line(", at)) != std::string::npos) {
            const std::size_t end = text.find(";\n", at);
            const std::string call = text.substr(at, end - at);
            const bool leak = has(call, "%.6f") || has(call, "c_str()") || has(call, ", lat") || has(call, ", lon") || has(call, "name") || has(call, "path");
            if (leak) std::fprintf(stderr, "places log leaks: %s\n", call.c_str());
            CHECK(!leak);
            at += 9;
        }
    }
    /* the sample file and the fixtures of the places are made up: the open sea, no real address */
    for (const char *f : {"sample.gpx", "golden-write.gpx", "broken.gpx", "tracks-only.gpx"}) CHECK(!test_read_file(app + "/tests/fixtures/places/" + f).empty());
    /* GPX tracks (0.6.0, phase A): the core reads the position source's status and reads and writes GPX files in the Tracks folder, nothing else: no Bluetooth,
     * no T114, no NavLink, no socket, no network, no process. (The recorder never starts the GPS or touches a device: it is handed samples.) */
    const char *const tracks_files[] = {"tracks_model.hpp", "tracks_model.cpp", "tracks_gpx.hpp", "tracks_gpx.cpp", "tracks_store.hpp", "tracks_store.cpp",
                                        "tracks_recorder.hpp", "tracks_recorder.cpp", "tracks_overlay.hpp", "tracks_overlay.cpp", "gpx_xml.hpp"};
    const char *const tracks_banned[] = {"bluez", "BlueZ", "ble_source", "ble_types", "GATT", "WriteValue", "socket(", "getaddrinfo", "curl_", "T114", "t114",
                                         "NavLink", "navlink", "popen(", "system(", "execv", "fork(", "gps_link", "GpsLink", "position_source"};
    for (const char *f : tracks_files) {
        const std::string text = test_read_file(app + "/src/core/" + f);
        CHECK(!text.empty());
        for (const char *b : tracks_banned) {
            const bool found = has(text, b);
            if (found) std::fprintf(stderr, "tracks: %s contains %s\n", f, b);
            CHECK(!found);
        }
    }
    /* GPX tracks (0.6.0, phase B): the pages and the recorder's tick make no Bluetooth call, no write to a device and no NavLink call, run no process, open no socket; the
     * words and the numbers (core/tracks_page.*, tracks_text.hpp) are pure; no log line holds a name, a path or a position; the scenes' scripted walk, its disk and its
     * environment variables exist only where CDK_APP_DIR is defined; Atlas has no background mode; the page titles are short. */
    {
        CHECK(!has(desktop, "X-Background"));
        for (const char *f : {"tracks_page.hpp", "tracks_page.cpp", "tracks_text.hpp"}) {
            const std::string text = test_read_file(app + "/src/core/" + f);
            CHECK(!text.empty());
            for (const char *b : {"lvgl", "lv_", "bluez", "BlueZ", "WriteValue", "socket(", "fopen(", "ofstream", ".write(", "->send(", "navlink", "NavLink", "popen(", "system("}) {
                const bool found = has(text, b);
                if (found) std::fprintf(stderr, "tracks page model: %s contains %s\n", f, b);
                CHECK(!found);
            }
        }
        const char *const ui_files[] = {"atlas_tracks.cpp", "atlas_rec.cpp", "atlas_track_page.cpp", "atlas_tracks_map.cpp", "atlas_tracks_io.cpp"};
        for (const char *f : ui_files) {
            const std::string text = test_read_file(app + "/src/ui/" + f);
            CHECK(!text.empty());
            for (const char *b : {"bluez", "BlueZ", "ble_source", "ble_types", "GATT", "WriteValue", "socket(", "getaddrinfo", "curl_", "navlink", "NavLink", "client->send(", "popen(", "system(", "execv", "fork(",
                                  "NAV_GOTO", "WP_PUT", "t114_send", "open_t114"}) {
                const bool found = has(text, b);
                if (found) std::fprintf(stderr, "tracks pages: %s contains %s\n", f, b);
                CHECK(!found);
            }
            /* no log line holds a name, a path or a position */
            std::size_t at = 0;
            int lines = 0;
            while ((at = text.find("log_line(", at)) != std::string::npos) {
                const std::size_t end = text.find(";\n", at);
                const std::string call = text.substr(at, end - at);
                ++lines;
                for (const char *b : {"c_str()", "%.6f", ", lat", ", lon", "->name", ".name", "path", "trk_.dir", "export_dir_", "export_file_", "import_path_", "track.name", "RecoverInfo", ".id"}) {
                    const bool leak = has(call, b);
                    if (leak) std::fprintf(stderr, "tracks log leaks (%s) in %s: %s\n", b, f, call.c_str());
                    CHECK(!leak);
                }
                at += 9;
            }
            if (std::string(f) != "atlas_tracks_map.cpp" && std::string(f) != "atlas_track_page.cpp") CHECK(lines >= 1);
        }
        /* the scripted walk and its disk: harness only (everything of atlas_tracks_demo.* lies inside #ifdef CDK_APP_DIR), and every use of it elsewhere too */
        const std::string demo_cpp = test_read_file(app + "/src/ui/atlas_tracks_demo.cpp"), demo_hpp = test_read_file(app + "/src/ui/atlas_tracks_demo.hpp");
        CHECK(!demo_cpp.empty() && !demo_hpp.empty());
        for (const std::string *d : {&demo_cpp, &demo_hpp}) {
            const std::size_t open = d->find("#ifdef CDK_APP_DIR");
            CHECK(open != std::string::npos);
            CHECK(d->find("DemoFaultIo") == std::string::npos || d->find("DemoFaultIo") > open);
            if (d == &demo_cpp) CHECK(d->find("DECKATLAS_TRACKS") == std::string::npos || d->find("DECKATLAS_TRACKS") > open);   /* (the header's own comment names them) */
            CHECK(d->rfind("#endif") != std::string::npos && d->rfind("#endif") > d->rfind("namespace atlasui"));
        }
        for (const char *f : {"atlas_tracks.cpp", "atlas_rec.cpp", "atlas_places_io.cpp"}) {
            const std::string text = test_read_file(app + "/src/ui/" + f);
            for (const char *tok : {"demo_tracks_", "DECKATLAS_TRACKS", "trk_.demo->"}) {
                for (std::size_t at = 0; (at = text.find(tok, at)) != std::string::npos; at += 8) {
                    const std::size_t o = text.rfind("#ifdef CDK_APP_DIR", at), c = text.rfind("#endif", at);
                    const bool inside = o != std::string::npos && (c == std::string::npos || o > c);
                    if (!inside) std::fprintf(stderr, "tracks demo outside #ifdef CDK_APP_DIR: %s %s\n", f, tok);
                    CHECK(inside);
                }
            }
        }
        for (const char *f : {"atlas_app.cpp", "atlas_gps.cpp", "atlas_tracks_map.cpp", "atlas_track_page.cpp", "atlas_tracks_io.cpp", "atlas_settings.cpp"}) {
            const std::string text = test_read_file(app + "/src/ui/" + f);
            CHECK(!has(text, "demo_tracks_") && !has(text, "DECKATLAS_TRACKS") && !has(text, "DemoTracks"));
        }
        const std::string tt = test_read_file(app + "/src/core/tracks_text.hpp");
        CHECK(has(tt, "kTitleTracks = \"Tracks\"") && has(tt, "kTitleTrack = \"Track\"") && has(tt, "kTitleRecording = \"Recording\""));
        CHECK(has(tt, "kRowTracks = \"Tracks\"") && has(tt, "kRowRecord = \"Record track\""));
        /* the lines on the map are drawn in the app's own layer: the engine has no polyline; no change of cp0_lvgl */
        const std::string map = test_read_file(app + "/src/ui/atlas_tracks_map.cpp");
        CHECK(has(map, "lv_draw_line(") && has(map, "kBluePx = 3") && has(map, "kRedPx = 5"));
    }
    /* the track fixtures are made up: the open sea (12.3 N, 65.4 E), every file has content */
    for (const char *f : {"walk-basic.gpx", "three-segments.gpx", "no-ele-no-time.gpx", "cjk-names.gpx", "preview.gpx", "routes-only.gpx", "damaged.gpx", "README.md"})
        CHECK(!test_read_file(app + "/tests/fixtures/tracks/" + f).empty());
    /* Routes (0.7.0, P5a phase A): the core reads and writes GPX files in the Routes folder and does arithmetic, nothing else: no Bluetooth, no
     * NavLink code (its device limits are numbers with their source in a comment), no socket, no network, no process, no LVGL. The user-visible words say
     * "BLE GPS", never the board's name. Phase B puts it on the screen: the pages' words and the Send preview are pure core (routes_page, route_send_model);
     * one file of the pages (atlas_route_send.cpp) lists the device's routes, plans and sends; the only write is Client::send_route with the
     * ConfirmedRouteSend that confirm() makes, from the Send preview's Send button alone. */
    {
        const char *const routes_files[] = {"routes_model.hpp", "routes_model.cpp", "routes_text.hpp", "routes_gpx.hpp", "routes_gpx.cpp", "routes_store.hpp",
                                            "routes_store.cpp", "routes_fit.hpp", "routes_fit.cpp"};
        const char *const routes_banned[] = {"#include \"navlink", "#include \"t114", "#include \"ble", "#include \"bluez", "#include \"gps_", "#include \"position_",
                                             "#include <lvgl", "#include \"lvgl", "lv_obj", "bluez", "BlueZ", "GATT", "WriteValue", "socket(", "getaddrinfo",
                                             "curl_", "popen(", "system(", "execv", "fork(", "Transport", "->send("};
        for (const char *f : routes_files) {
            const std::string text = test_read_file(app + "/src/core/" + f);
            CHECK(!text.empty());
            for (const char *b : routes_banned) {
                const bool found = has(text, b);
                if (found) std::fprintf(stderr, "routes: %s contains %s\n", f, b);
                CHECK(!found);
            }
        }
        const std::string rt = test_read_file(app + "/src/core/routes_text.hpp");
        CHECK(!has(rt, "T114") && has(rt, "BLE GPS"));
        CHECK(has(rt, "kRouteAutoPrefix = \"Route\""));
        /* the limits: one block, each number with its source */
        const std::string rm = test_read_file(app + "/src/core/routes_model.hpp");
        CHECK(has(rm, "constexpr int kRoutesMax = 100;"));
        CHECK(has(rm, "constexpr std::size_t kDevRouteNameBytes = 24;   /* NAVLINK.md 5.4,"));
        CHECK(has(rm, "constexpr std::size_t kDevPointLabelBytes = 12;  /* NAVLINK.md 5.4,"));
        CHECK(has(rm, "constexpr double kDevLegMaxM = 200000.0;         /* NAVLINK.md 5.5 and 6.1"));
        /* the pages' words and the Send preview: pure (no LVGL, no Bluetooth, no transport, no confirm) */
        for (const char *f : {"routes_page.hpp", "routes_page.cpp", "route_send_model.hpp", "route_send_model.cpp"}) {
            const std::string text = test_read_file(app + "/src/core/" + f);
            CHECK(!text.empty());
            for (const char *b : {"lvgl", "lv_", "bluez", "BlueZ", "WriteValue", "socket(", "fopen(", "ofstream", ".write(", "->send", "confirm(", "Client", "popen(",
                                  "system(", "T114\""}) {
                const bool found = has(text, b);
                if (found) std::fprintf(stderr, "routes pages model: %s contains %s\n", f, b);
                CHECK(!found);
            }
        }
        /* the pages */
        std::vector<std::string> ui_files;
        if (DIR *d = ::opendir((app + "/src/ui").c_str())) {
            while (struct dirent *e = ::readdir(d)) {
                const std::string n = e->d_name;
                if (n.size() > 4 && (n.compare(n.size() - 4, 4, ".cpp") == 0 || n.compare(n.size() - 4, 4, ".hpp") == 0)) ui_files.push_back(n);
            }
            ::closedir(d);
        }
        CHECK(ui_files.size() > 20u);
        auto count_in = [](const std::string &hay, const std::string &needle) {
            std::size_t n = 0;
            for (std::size_t a = 0; (a = hay.find(needle, a)) != std::string::npos; a += needle.size()) ++n;
            return n;
        };
        std::size_t confirms = 0, sends = 0, lists = 0, do_sends = 0;
        for (const std::string &f : ui_files) {
            const std::string text = test_read_file(app + "/src/ui/" + f);
            const bool send_file = f == "atlas_route_send.cpp";
            /* the device's route messages and the operations the app does not have are named nowhere in the pages */
            for (const char *b : {"get_route(", "RT_BEGIN", "RT_POINTS", "RT_END", "RT_ABORT", "RT_LIST", "RT_GET", "RT_DEL", "NAV_", "CFG_"}) {
                const bool found = has(text, b);
                if (found) std::fprintf(stderr, "routes pages: %s names %s\n", f.c_str(), b);
                CHECK(!found);
            }
            /* planning and sending: in atlas_route_send.cpp only; the device's routes are read there and in atlas_route_follow.cpp (0.8.0) */
            if (!send_file && f != "atlas_route_follow.cpp" && has(text, "list_routes(")) {
                std::fprintf(stderr, "routes pages: %s reads the device's routes\n", f.c_str());
                CHECK(false);
            }
            if (!send_file)
                for (const char *b : {"plan_route_send(", "send_route(", "rte_.conf ="}) {
                    const bool found = has(text, b);
                    if (found) std::fprintf(stderr, "routes pages: %s calls %s outside atlas_route_send.cpp\n", f.c_str(), b);
                    CHECK(!found);
                }
            /* the confirmed send is a type of atlas_app.hpp's state and of the send file, nowhere else */
            if (f != "atlas_app.hpp" && !send_file) CHECK(!has(text, "ConfirmedRouteSend"));
            confirms += count_in(text, "rte_.conf = atlas::navlink::confirm(rte_.plan);");
            sends += count_in(text, "client->send_route(");
            lists += count_in(text, "client->list_routes(");
            if (f != "atlas_app.hpp") do_sends += count_in(text, "route_do_send();");
        }
        CHECK_EQ(confirms, 1u);   /* the one confirm of a route plan */
        CHECK_EQ(sends, 1u);      /* the one route write */
        CHECK_EQ(lists, 2u);      /* the listings of the device's routes (read only): one for Send, one for Follow */
        CHECK_EQ(do_sends, 1u);   /* route_do_send() is called from the Send preview's Send button alone */
        const std::string rsend = test_read_file(app + "/src/ui/atlas_route_send.cpp");
        CHECK(has(rsend, "if (!v.blocked) acts[1] = [this] { route_do_send(); };   /* the only way to a write */"));
        CHECK(has(rsend, "void AtlasApp::route_do_send()\n{\n    if (sub_ != Sub::RoutePreview || !rte_.plan.ok()) return;"));
        CHECK(!has(rsend, "client->send(") && !has(rsend, "WP_"));
        CHECK(has(test_read_file(app + "/src/ui/atlas_app.hpp"), "void route_do_send();"));
        /* the focus of the Send preview starts on Cancel: Enter alone never sends */
        CHECK(has(rsend, "if (!t114_.buttons.empty()) t114_focus_button(t114_.buttons[0]);"));
        /* the waypoint pages stay as they were: no route operation in them */
        {
            const std::string t114ui = test_read_file(app + "/src/ui/atlas_t114.cpp");
            for (const char *b : {"send_route(", "list_routes(", "plan_route_send(", "ConfirmedRouteSend", "rte_.conf"}) CHECK(!has(t114ui, b));
        }
        /* the Routes pages: no Bluetooth, no transport, no network, no process; the scenes' made-up routes exist only in the harness build */
        const char *const route_ui[] = {"atlas_routes.cpp", "atlas_route_edit.cpp", "atlas_routes_map.cpp", "atlas_route_send.cpp", "atlas_routes_io.cpp",
                                        "atlas_routes_demo.hpp", "atlas_routes_demo.cpp", "atlas_route_follow.cpp"};
        for (const char *f : route_ui) {
            const std::string text = test_read_file(app + "/src/ui/" + f);
            CHECK(!text.empty());
            for (const char *b : {"bluez", "BlueZ", "socket(", "popen(", "system(", "fork(", "curl_", "navlink_put(", ".write(", "Transport"}) {
                const bool found = has(text, b);
                if (found) std::fprintf(stderr, "routes pages: %s contains %s\n", f, b);
                CHECK(!found);
            }
            if (std::string(f) != "atlas_route_send.cpp" && std::string(f) != "atlas_route_follow.cpp") CHECK(!has(text, "client->"));
            /* no log line holds a name, a path or a position: counts only */
            std::size_t at = 0;
            while ((at = text.find("log_line(", at)) != std::string::npos) {
                const std::size_t end = text.find(";\n", at);
                const std::string call = text.substr(at, end - at);
                const bool leak = has(call, ".c_str()") || has(call, "name") || has(call, "path") || has(call, "dir") || has(call, "lat") || has(call, "lon");
                if (leak) std::fprintf(stderr, "routes log leaks: %s\n", call.c_str());
                CHECK(!leak);
                at += 9;
            }
        }
        CHECK(has(test_read_file(app + "/src/ui/atlas_routes_demo.cpp"), "#ifdef CDK_APP_DIR"));
        CHECK(has(test_read_file(app + "/src/ui/atlas_routes.cpp"), "#ifdef CDK_APP_DIR\n    if (demo_) {   /* the scenes: made-up routes"));
        /* the lines on the map: magenta with a white edge, in the app's own layer */
        const std::string rmap = test_read_file(app + "/src/ui/atlas_routes_map.cpp");
        CHECK(has(rmap, "lv_draw_line(") && has(rmap, "kMagentaPx = 5") && has(rmap, "constexpr std::uint32_t kMagenta = 0xD946EF;"));
        /* the menu row and its key */
        CHECK(has(rt, "kRowRoutes = \"Routes\""));
        CHECK(has(test_read_file(app + "/src/ui/atlas_places.cpp"), "key(\"U\"), ValueTone::Muted, kMnRoutes, RowAffordance::Open"));
        /* the route fixtures are made up: the open sea (12.3 N, 65.4 E) */
        for (const char *f : {"coast-walk.gpx", "mixed.gpx", "README.md"}) CHECK(!test_read_file(app + "/tests/fixtures/routes/" + f).empty());
    }
    /* no tile server of the OSM Foundation anywhere in the app's sources */
    for (const char *f : {"/src/ui/atlas_app.cpp", "/src/ui/atlas_sources.cpp", "/src/ui/atlas_import.cpp",
                          "/src/ui/atlas_settings.cpp", "/src/core/source_model.cpp"})
        CHECK(!has(test_read_file(app + f), "tile.openstreetmap.org"));
}
