/*
 * SPDX-License-Identifier: MIT
 *
 * VHS tests, group netstore (report 066 9.1, task V4): network-cameras.json and the rules around it. The pure helpers
 * (names, addresses, tokens, ids, Picture quality and Frame rate, the EXIF model, the signal bars); the file: written
 * with mode 0600 (also over a stale temp file), atomic, a version field, the token there and only there; read
 * tolerantly (missing fields, bad values, unknown keys kept, an entry without an address left out, a damaged file, a
 * missing one), 16 cameras at most, read-only; Forget takes the token out of the file; per-camera settings kept by
 * "net:<id>" (cameras.json controls, settings.json sizes, the file's quality and rate). The group runs with stderr
 * captured: no token in it.
 */
#include "check.hpp"
#include "stderr_capture.hpp"

#include "camera/camera_store.hpp"
#include "net/net_cams.hpp"
#include "net/net_store.hpp"
#include "scenes/fileops.hpp"
#include "scenes/json.hpp"
#include "settings/settings.hpp"

#include <sys/stat.h>

#include <cerrno>
#include <fstream>
#include <sstream>

using namespace vhs;
using namespace vhs::net;

namespace {

const char *const kTok = "vhs-netstore-TOKEN-5e8d1b77";

std::string slurp(const std::string &p)
{
    std::ifstream f(p, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

int file_mode(const std::string &p)
{
    struct stat st;
    if (::stat(p.c_str(), &st) != 0) return -1;
    return static_cast<int>(st.st_mode & 0777);
}

SavedNetCam garden()
{
    SavedNetCam c;
    c.id = "a1b2c3";
    c.name = "Garden cam";
    c.host = "vhs-cam-b2c3";
    c.address = "192.168.1.50";
    c.token = kTok;
    c.sensor = "OV3660";
    c.fw = "0.1.0";
    c.mode = "wifi";
    c.added = 1765000000;
    return c;
}

void pure()
{
    std::string out;
    CHECK(clean_net_name("  Garden cam  ", out));
    CHECK_EQ(out, std::string("Garden cam"));
    CHECK(clean_net_name("\xe5\xba\xad\xe3\x81\xae\xe3\x82\xab\xe3\x83\xa1\xe3\x83\xa9", out)); /* CJK, 15 bytes */
    CHECK(clean_net_name(std::string(32, 'x'), out));
    CHECK(!clean_net_name(std::string(33, 'x'), out));
    CHECK(!clean_net_name("   ", out));
    CHECK(!clean_net_name("bad\x01name", out));
    CHECK(!clean_net_name("cut \xe5\xba", out));   /* a cut UTF-8 sequence */
    CHECK(!clean_net_name("\xc2\x85", out));       /* a C1 control */
    std::string h;
    int port = 0;
    CHECK(parse_net_address("192.168.1.50", h, port) && h == "192.168.1.50" && port == 80);
    CHECK(parse_net_address(" 10.44.0.1:8080 ", h, port) && h == "10.44.0.1" && port == 8080);
    CHECK(parse_net_address("http://vhs-cam-7f3a.local/", h, port) && h == "vhs-cam-7f3a.local" && port == 80);
    CHECK(!parse_net_address("", h, port));
    CHECK(!parse_net_address("192.168.1.50/info", h, port));
    CHECK(!parse_net_address("192.168.1.50:0", h, port));
    CHECK(!parse_net_address("192.168.1.50:99999", h, port));
    CHECK(!parse_net_address("my camera", h, port));
    CHECK(!parse_net_address("-bad.local", h, port));
    /* 0.9.0 (the board test): a typed address must be whole */
    for (const char *bad : {"192.168.68", "192.168.68.", "192.168.1.256", "1..2.3.4", "192.168.1.50.7", "1234.1.1.1", "cam-.local",
                            "cam..local", ".cam", "cam.5", "192.168.1.5x0:80x"})
        CHECK(!parse_net_address(bad, h, port));
    for (const char *good : {"0.0.0.0", "255.255.255.255", "vhs-cam-7f3a", "garden.local", "10.0.0.x1", "cam5.lan", "192.168.068.010"})
        CHECK(parse_net_address(good, h, port) && h == good);
    CHECK(parse_net_address("192.168.68.7:8080", h, port) && h == "192.168.68.7" && port == 8080);
    CHECK(clean_net_token(" 00112233445566778899aabbccddeeff ", out) && out.size() == 32);
    CHECK(!clean_net_token("two words", out));
    CHECK(!clean_net_token(std::string(65, 'a'), out));
    CHECK(!clean_net_token("", out));
    CHECK(valid_net_id("a1b2c3"));
    CHECK(!valid_net_id("a1/b2"));
    CHECK(!valid_net_id(""));
    CHECK_EQ(net_id_of_key("net:a1b2c3"), std::string("a1b2c3"));
    CHECK_EQ(net_id_of_key("a108:2240:SER"), std::string());
    CHECK_EQ(net_id_of_key("net:127.0.0.1:80"), std::string()); /* a path is not a key */
    /* Picture quality and Frame rate */
    CHECK_EQ(net_quality_value(NetQuality::High), 10);
    CHECK_EQ(net_quality_value(NetQuality::Normal), 12);
    CHECK_EQ(net_quality_value(NetQuality::Low), 15);
    CHECK(net_quality_of(8) == NetQuality::High);
    CHECK(net_quality_of(12) == NetQuality::Normal);
    CHECK(net_quality_of(30) == NetQuality::Low);
    NetQuality q;
    CHECK(parse_net_quality("low", q) && q == NetQuality::Low);
    CHECK(!parse_net_quality("ultra", q));
    CHECK_EQ(net_rate_cap(NetRate::Fastest), 20);
    CHECK_EQ(net_rate_cap(NetRate::Fps5), 5);
    NetRate r;
    CHECK(parse_net_rate(0, r) && r == NetRate::Fastest);
    CHECK(parse_net_rate(10, r) && r == NetRate::Fps10);
    CHECK(!parse_net_rate(12, r));
    CHECK(net_rate_of(0) == NetRate::Fastest);
    CHECK(net_rate_of(14) == NetRate::Fps15);
    CHECK(net_rate_of(9) == NetRate::Fps10);
    CHECK(net_rate_of(3) == NetRate::Fps5);
    /* the EXIF model and the bars */
    CHECK_EQ(net_exif_model("OV3660"), std::string("XIAO ESP32S3 Sense OV3660"));
    CHECK_EQ(net_exif_model(""), std::string("XIAO ESP32S3 Sense"));
    CHECK_EQ(rssi_bars(-48), 4);
    CHECK_EQ(rssi_bars(-60), 3);
    CHECK_EQ(rssi_bars(-70), 2);
    CHECK_EQ(rssi_bars(-90), 1);
    CHECK_EQ(rssi_bars(0), 0);
    CHECK_EQ(net_cameras_path("/home/me/.config/vhs/settings.json"), std::string("/home/me/.config/vhs/network-cameras.json"));
}

void file_round_trip()
{
    const std::string dir = make_temp_dir("netstore");
    const std::string path = dir + "/cfg/network-cameras.json"; /* the folder is made */
    {
        NetCamStore s(posix_file_ops());
        s.load(path);
        CHECK(!s.existed());
        CHECK_EQ(s.size(), std::size_t(0));
        SavedNetCam c = garden();
        c.have_quality = true;
        c.quality = NetQuality::High;
        c.have_rate = true;
        c.rate = NetRate::Fps10;
        CHECK_EQ(s.put(c), 0);
        CHECK_EQ(s.put(c), 1); /* unchanged: not written again */
        CHECK_EQ(s.writes(), 1);
    }
    CHECK_EQ(file_mode(path), 0600);
    CHECK(file_mode(path + ".tmp") < 0); /* the temp file is gone */
    const std::string text = slurp(path);
    CHECK(text.find(kTok) != std::string::npos); /* the token lives in this file */
    json::Value v;
    CHECK(json::parse(text, v));
    CHECK(v.get("version") && v.get("version")->n == 1);
    CHECK(!v.obj.empty() && v.obj.front().first == "version");
    const json::Value *e = v.get("cameras") ? v.get("cameras")->get("a1b2c3") : nullptr;
    CHECK(e != nullptr);
    if (e) {
        CHECK(e->get("quality") && e->get("quality")->s == "high");
        CHECK(e->get("frame_rate") && e->get("frame_rate")->n == 10);
        CHECK(e->get("port") && e->get("port")->n == 80);
        CHECK(e->get("model") && e->get("model")->s == "XIAO ESP32S3 Sense");
    }
    {
        NetCamStore s(posix_file_ops());
        s.load(path);
        CHECK(s.existed());
        SavedNetCam c;
        CHECK(s.get("a1b2c3", c));
        CHECK_EQ(c.name, std::string("Garden cam"));
        CHECK_EQ(c.token, std::string(kTok));
        CHECK(c.have_quality && c.quality == NetQuality::High);
        CHECK(c.have_rate && c.rate == NetRate::Fps10);
        CHECK_EQ(c.added, static_cast<std::int64_t>(1765000000));
        CHECK(c == [] {
            SavedNetCam g = garden();
            g.have_quality = true;
            g.quality = NetQuality::High;
            g.have_rate = true;
            g.rate = NetRate::Fps10;
            return g;
        }());
        /* a rename, then Forget: the token leaves the file */
        c.name = "Back yard";
        CHECK_EQ(s.put(c), 0);
        CHECK(slurp(path).find("Back yard") != std::string::npos);
        CHECK_EQ(s.remove("a1b2c3"), 0);
        CHECK_EQ(s.remove("a1b2c3"), 1);
        CHECK_EQ(s.size(), std::size_t(0));
    }
    CHECK(slurp(path).find(kTok) == std::string::npos);
    CHECK_EQ(file_mode(path), 0600);
    /* a stale temp file with a wide mode (a crash before 0.9.0's rename): never carried over */
    {
        std::ofstream t(path + ".tmp");
        t << "{}";
    }
    ::chmod((path + ".tmp").c_str(), 0644);
    ::chmod(path.c_str(), 0644); /* a user's copy with another mode: the next write is 0600 again */
    {
        NetCamStore s(posix_file_ops());
        s.load(path);
        CHECK_EQ(s.put(garden()), 0);
    }
    CHECK_EQ(file_mode(path), 0600);
    rm_tree(dir);
}

void tolerant()
{
    const std::string dir = make_temp_dir("netstore");
    const std::string path = dir + "/network-cameras.json";
    /* missing fields, bad values, unknown keys, an unusable entry, a bad id */
    CHECK(write_file(path, std::string("{\"version\":1,\"owner_note\":\"keep me\",\"cameras\":{"
                                       "\"a1b2c3\":{\"address\":\"192.168.1.50\",\"token\":\"") + kTok +
                               "\",\"port\":\"eighty\",\"quality\":\"ultra\",\"frame_rate\":12,\"mode\":\"moon\","
                               "\"future\":{\"x\":1}},"
                               "\"d4e5f6\":{\"name\":\"No address\",\"token\":\"abc\"},"
                               "\"bad/id\":{\"address\":\"10.0.0.2\"},"
                               "\"0a0b0c\":{\"name\":\"Porch\",\"ap_address\":\"10.44.0.1\",\"port\":8080,\"token\":5}}}"));
    NetCamStore s(posix_file_ops());
    s.load(path);
    CHECK(s.existed());
    CHECK_EQ(s.size(), std::size_t(2));
    CHECK_EQ(s.dropped(), 2);
    SavedNetCam c;
    CHECK(s.get("a1b2c3", c));
    CHECK_EQ(c.port, 80);                              /* a bad port: the default */
    CHECK(!c.have_quality);                             /* "ultra": the camera's own */
    CHECK(!c.have_rate);                                /* 12 is not a choice */
    CHECK(c.mode.empty());
    CHECK_EQ(c.name, std::string("Network camera b2c3")); /* no name: from the id */
    CHECK(s.get("0a0b0c", c));
    CHECK_EQ(c.port, 8080);
    CHECK(c.token.empty()); /* a number is no token: the camera must be paired again */
    CHECK_EQ(c.ap_address, std::string("10.44.0.1"));
    /* a write keeps what VHS does not know, and the entries it left out */
    SavedNetCam n = garden();
    n.id = "f00d01";
    CHECK_EQ(s.put(n), 0);
    json::Value v;
    CHECK(json::parse(slurp(path), v));
    CHECK(v.get("owner_note") && v.get("owner_note")->s == "keep me");
    const json::Value *cams = v.get("cameras");
    CHECK(cams && cams->get("d4e5f6") && cams->get("bad/id"));
    CHECK(cams && cams->get("a1b2c3") && cams->get("a1b2c3")->get("future"));
    /* Forget of an entry that was left out still takes its token away */
    CHECK_EQ(s.remove("d4e5f6"), 0);
    CHECK(json::parse(slurp(path), v));
    CHECK(v.get("cameras") && !v.get("cameras")->get("d4e5f6"));

    /* a damaged file: no cameras; the next save replaces it */
    CHECK(write_file(path, "{\"version\":1,\"cameras\":{\"a1b2c3\":{\"token\":\"" + std::string(kTok) + "\""));
    NetCamStore d(posix_file_ops());
    d.load(path);
    CHECK(!d.existed());
    CHECK_EQ(d.size(), std::size_t(0));
    CHECK_EQ(d.put(garden()), 0);
    CHECK(json::parse(slurp(path), v));
    /* not an object, an empty file, a missing file */
    for (const char *t : {"[1,2]", "", "null"}) {
        CHECK(write_file(path, t));
        NetCamStore x(posix_file_ops());
        x.load(path);
        CHECK_EQ(x.size(), std::size_t(0));
    }
    NetCamStore m(posix_file_ops());
    m.load(dir + "/none.json");
    CHECK(!m.existed());
    CHECK_EQ(m.size(), std::size_t(0));
    rm_tree(dir);
}

void limits_and_read_only()
{
    const std::string dir = make_temp_dir("netstore");
    const std::string path = dir + "/network-cameras.json";
    NetCamStore s(posix_file_ops());
    s.load(path);
    for (int i = 0; i < kMaxNetCameras; ++i) {
        SavedNetCam c = garden();
        c.id = "cam" + std::to_string(i);
        c.name = "Cam " + std::to_string(i);
        CHECK_EQ(s.put(c), 0);
    }
    SavedNetCam extra = garden();
    extra.id = "cam99";
    CHECK_EQ(s.put(extra), -ENOSPC);
    SavedNetCam again = garden();
    again.id = "cam3";
    again.name = "Renamed";
    CHECK_EQ(s.put(again), 0); /* a saved one still changes */
    SavedNetCam bad = garden();
    bad.id = "";
    CHECK_EQ(s.put(bad), -EINVAL);
    bad.id = "ok1";
    bad.address.clear();
    bad.host.clear();
    CHECK_EQ(s.put(bad), -EINVAL);
    std::vector<SavedNetCam> l = s.list();
    CHECK_EQ(l.size(), std::size_t(16));
    CHECK(!l.empty() && l.front().id == "cam0"); /* in the order saved */
    /* read-only: kept in memory, never written */
    const int writes = s.writes();
    const std::string before = slurp(path);
    s.set_read_only(true);
    CHECK_EQ(s.remove("cam0"), 0);
    CHECK_EQ(s.writes(), writes);
    CHECK_EQ(slurp(path), before);
    CHECK(!s.has("cam0"));
    /* a bad name is replaced, not stored */
    NetCamStore t(posix_file_ops());
    t.load(dir + "/other.json");
    SavedNetCam c = garden();
    c.name = std::string(40, 'n');
    CHECK_EQ(t.put(c), 0);
    SavedNetCam got;
    CHECK(t.get("a1b2c3", got) && got.name == "Network camera b2c3");
    rm_tree(dir);
}

void per_camera_settings()
{
    /* the controls (cameras.json) and the sizes (settings.json) of a network camera are kept under "net:<id>" whatever its
     * address; Picture quality and Frame rate under its id in network-cameras.json (file_round_trip) */
    const std::vector<std::string> keys = camera_control_keys_of("net:a1b2c3", "net:192.168.1.50:80");
    CHECK(!keys.empty() && keys.front() == "net:a1b2c3");
    CHECK_EQ(keys.size(), std::size_t(1));
    CamIdentity id;
    id.stable = "net:a1b2c3";
    id.product = "Garden cam";
    CHECK(camera_control_keys(id, "net:a1b2c3") == keys);
    const std::string dir = make_temp_dir("netstore");
    {
        CameraControlsStore cs(posix_file_ops());
        cs.load(dir + "/cameras.json");
        SavedControls sv;
        parse_saved_controls("wb_auto=0,wb_k=3200", sv);
        CHECK_EQ(cs.set(keys, "Garden cam", sv), 0);
    }
    {
        CameraControlsStore cs(posix_file_ops());
        cs.load(dir + "/cameras.json");
        SavedControls sv;
        CHECK(cs.get(camera_control_keys_of("net:a1b2c3", "net:10.44.0.1:80"), sv)); /* another address, the same camera */
        CHECK(!cs.get(camera_control_keys_of("net:ffffff", "net:192.168.1.50:80"), sv)); /* another camera, the same address */
    }
    Settings s;
    s.set_sizes("net:a1b2c3", Size{1024, 768}, Size{1280, 720});
    const Settings::CameraSizes *z = s.sizes_of("net:a1b2c3");
    CHECK(z && z->photo == (Size{1024, 768}) && z->video == (Size{1280, 720}));
    rm_tree(dir);
}

void composite_and_identity()
{
    const std::string dir = make_temp_dir("netstore");
    NetCams net(posix_file_ops());
    net.load(dir + "/network-cameras.json");
    CHECK_EQ(net.store().put(garden()), 0);
    /* the identity a photo's EXIF and the stores take */
    CameraRef ref;
    CHECK(net.ref_for("net:a1b2c3", ref));
    CHECK_EQ(ref.id.stable_key(), std::string("net:a1b2c3"));
    CHECK_EQ(ref.key(), std::string("net:a1b2c3"));
    CHECK_EQ(ref.id.manufacturer, std::string("Seeed Studio"));
    CHECK_EQ(ref.id.model, std::string("XIAO ESP32S3 Sense OV3660"));
    CHECK_EQ(ref.id.product, std::string("Garden cam"));
    CHECK_EQ(ref.path, std::string("net:192.168.1.50:80"));
    CHECK(!net.ref_for("net:ffffff", ref));
    /* the chooser's rows: a network camera named like a USB one gets a distinct label */
    std::vector<CameraEntry> all;
    CameraEntry usb;
    usb.key = "a108:2240:S";
    usb.name = usb.label = "Garden cam";
    all.push_back(usb);
    merge_net_entries(all, net.entries());
    CHECK_EQ(all.size(), std::size_t(2));
    if (all.size() == 2) {
        CHECK(all[1].network);
        CHECK_EQ(all[1].label, std::string("Garden cam #2"));
        CHECK(all[1].net == NetRowState::Checking); /* not checked yet */
        CHECK(!all[1].usable());
        CHECK(all[0].usable());
    }
    merge_net_entries(all, {}); /* Forget: the network rows go, the USB ones stay */
    CHECK_EQ(all.size(), std::size_t(1));
    rm_tree(dir);
}

} // namespace

void test_netstore()
{
    StderrToFile log;
    const bool capturing = log.begin("netstorelog");
    pure();
    file_round_trip();
    tolerant();
    limits_and_read_only();
    per_camera_settings();
    composite_and_identity();
    const std::string text = capturing ? log.end() : std::string();
    if (capturing) std::fputs(text.c_str(), stderr);
    CHECK(capturing);
    CHECK(text.find(kTok) == std::string::npos);
    CHECK(text.find("5e8d1b77") == std::string::npos);
}
