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
    CHECK(has(hpp, "kVersion = \"0.4.1~draft.1\""));
    const std::string icon = test_read_file(app + "/root/usr/share/APPLaunch/share/images/deck-atlas.png");
    CHECK(!icon.empty());
    CHECK(icon == test_read_file(app + "/icon.png"));
    const std::string copyright = test_read_file(app + "/root/usr/share/doc/deck-atlas/copyright");
    CHECK(has(copyright, "License: MIT"));
    CHECK(has(copyright, "stb_image"));
    const std::string manifest = test_read_file(app + "/app.json");
    CHECK(has(manifest, "\"share_code\": \"deck-atlas\""));
    CHECK(has(manifest, "\"package\": \"deck-atlas\""));
    CHECK(has(manifest, "\"version\": \"0.4.1~draft.1\""));
    CHECK(has(manifest, "\"title\": \"Deck Atlas\""));
    CHECK(has(manifest, "\"license\": \"MIT\""));
    CHECK(has(manifest, "\"arch\": [\"arm64\", \"amd64\"]"));
    CHECK(has(manifest, "\"draft\": true"));   /* 0.4.1~draft.1 is a draft: no registry entry, no package in packages/ */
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
        for (const char *b : ble_banned) {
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
    /* Places (0.4.0): no Bluetooth, no socket, no network in any of its sources (it only reads and writes GPX files), and no "Send to T114" (P2) */
    const char *const places_files[] = {"place.hpp", "place.cpp", "places_gpx.hpp", "places_gpx.cpp", "places_store.hpp", "places_store.cpp",
                                        "places_geo.hpp", "places_geo.cpp", "places_model.hpp", "places_model.cpp", "places_text.hpp",
                                        "places_demo.hpp", "places_demo.cpp", "../ui/atlas_places.cpp", "../ui/atlas_places_io.cpp",
                                        "../ui/atlas_markers.cpp"};
    const char *const places_banned[] = {"bluez", "BlueZ", "ble_source", "ble_types", "GATT", "WriteValue", "socket(", "getaddrinfo", "curl_", "Send to T114",
                                         "popen(", "system(", "execv", "fork("};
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
    /* no tile server of the OSM Foundation anywhere in the app's sources */
    for (const char *f : {"/src/ui/atlas_app.cpp", "/src/ui/atlas_sources.cpp", "/src/ui/atlas_import.cpp",
                          "/src/ui/atlas_settings.cpp", "/src/core/source_model.cpp"})
        CHECK(!has(test_read_file(app + f), "tile.openstreetmap.org"));
}
