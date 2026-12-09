/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas tests: the package files. X-MinSize and X-Portrait of the .desktop file must equal AppSpec's numbers
 * (kMinW etc. in src/ui/atlas_app.hpp, read here as text because the UI needs LVGL); no X-Background (the app does not
 * answer the lifecycle protocol); the manifest's depends carry SQLite, libcurl and the CA certificates; the map engine
 * is switched on for this app only; the icon, the licence file; the OSM Foundation servers appear nowhere as a source.
 */
#include "check.hpp"

#include <string>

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
    CHECK(has(hpp, "kVersion = \"0.6.0~draft.2\""));
    const std::string icon = test_read_file(app + "/root/usr/share/APPLaunch/share/images/deck-atlas.png");
    CHECK(!icon.empty());
    CHECK(icon == test_read_file(app + "/icon.png"));
    const std::string copyright = test_read_file(app + "/root/usr/share/doc/deck-atlas/copyright");
    CHECK(has(copyright, "License: MIT"));
    CHECK(has(copyright, "stb_image"));
    const std::string manifest = test_read_file(app + "/app.json");
    CHECK(has(manifest, "\"share_code\": \"deck-atlas\""));
    CHECK(has(manifest, "\"package\": \"deck-atlas\""));
    CHECK(has(manifest, "\"version\": \"0.6.0~draft.2\""));
    CHECK(has(manifest, "\"title\": \"Deck Atlas\""));
    CHECK(has(manifest, "\"license\": \"MIT\""));
    CHECK(has(manifest, "\"arch\": [\"arm64\", \"amd64\"]"));
    CHECK(has(manifest, "\"draft\": true"));   /* 0.6.0~draft.2 is a draft: no registry entry, no package in packages/ */
    CHECK(has(manifest, "\"version\": \"0.6.0~draft.2\""));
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
    /* NavLink (0.5.0): only the five messages of the codec; no delete, route, navigation, configuration or track message anywhere; the
     * device's identity is never read into a field or logged; the client has one place that writes and nothing else calls the transport;
     * no log line carries an address or a name; no network, no pairing */
    {
        const char *const nl_files[] = {"navlink_codec.hpp", "navlink_codec.cpp", "navlink_plan.hpp", "navlink_plan.cpp", "navlink_client.hpp",
                                        "navlink_client.cpp", "navlink_bt.hpp", "navlink_bt.cpp", "../ui/atlas_navlink_bt.hpp", "../ui/atlas_navlink_bt.cpp"};
        const char *const nl_banned[] = {"WP_DEL", "RT_BEGIN", "RT_POINTS", "RT_END", "RT_ABORT", "RT_DEL", "RT_LIST", "RT_GET", "NAV_GOTO", "NAV_ROUTE", "NAV_CTRL",
                                         "NAV_STATE", "CFG_SET", "CFG_GET", "TRK_", "STREAM_SET", "device_id", "\"Pair\"", "RemoveDevice", "StartDiscovery",
                                         "\"Trusted\"", "RegisterAgent", "socket(", "getaddrinfo", "curl_", "popen(", "system(", "fork(", "ofstream", "fopen("};
        for (const char *f : nl_files) {
            const std::string text = test_read_file(app + "/src/core/" + f);
            CHECK(!text.empty());
            for (const char *b : nl_banned) {
                const bool found = has(text, b);
                if (found) std::fprintf(stderr, "navlink: %s contains %s\n", f, b);
                CHECK(!found);
            }
        }
        const std::string codec = test_read_file(app + "/src/core/navlink_codec.hpp");
        CHECK(has(codec, "kHello = 0x01,"));
        CHECK(has(codec, "kWpPut = 0x10,"));
        CHECK(has(codec, "kWpList = 0x12,"));
        CHECK(has(codec, "kWpPut2 = 0x13,"));
        CHECK(has(codec, "kWpList2 = 0x14,"));
        /* the one write path of the client */
        const std::string client = test_read_file(app + "/src/core/navlink_client.cpp");
        std::size_t writes = 0;
        for (std::size_t a = 0; (a = client.find("t.write(", a)) != std::string::npos; a += 8) ++writes;
        CHECK_EQ(writes, 1u);
        CHECK(has(client, "if (put && op != Op::Send) return false;"));
        for (const char *f : {"navlink_codec.cpp", "navlink_plan.cpp", "navlink_client.hpp", "navlink_plan.hpp", "navlink_codec.hpp"}) {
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
    /* no tile server of the OSM Foundation anywhere in the app's sources */
    for (const char *f : {"/src/ui/atlas_app.cpp", "/src/ui/atlas_sources.cpp", "/src/ui/atlas_import.cpp",
                          "/src/ui/atlas_settings.cpp", "/src/core/source_model.cpp"})
        CHECK(!has(test_read_file(app + f), "tile.openstreetmap.org"));
}
