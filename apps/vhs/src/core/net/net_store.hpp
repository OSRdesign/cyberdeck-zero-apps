/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the saved network cameras (report 066 5.3 and 7.2, task V4): ~/.config/vhs/network-cameras.json, next to
 * settings.json ($VHS_NET_CAMERAS names another file for tests). The token of each camera is kept here and nowhere else
 * (never in settings.json, never in a log line). The file is written atomically with mode 0600, and only when something
 * changed; it is read tolerantly: a missing or damaged file means no cameras, an entry without an id or an address is left
 * out (kept in the file untouched), a bad value means that field's default; keys VHS does not know are kept, at the top and
 * in an entry.
 *
 *   { "version": 1,
 *     "cameras": { "a1b2c3": { "name": "Garden cam", "host": "vhs-cam-b2c3", "address": "192.168.1.50", "port": 80,
 *                              "ap_address": "10.44.0.1", "token": "<32 hex digits>", "model": "XIAO ESP32S3 Sense",
 *                              "sensor": "OV3660", "fw": "0.1.0", "mode": "wifi", "added": 1765000000,
 *                              "quality": "normal", "frame_rate": 0 } } }
 *
 * The key of a camera is the camera's own id (GET /info, POST /pair, mDNS TXT "id"); VHS knows it as "net:<id>"
 * (CamIdentity::stable), the key settings.json's camera_id and camera_sizes and cameras.json's controls use, so a
 * network camera's controls, sizes, Picture quality and Frame rate are remembered per camera, whatever its address.
 * At most 16 cameras. Thread-safe (the capture thread's finder reads it). LVGL-free.
 */
#pragma once

#include "scenes/fileops.hpp"
#include "scenes/json.hpp"

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace vhs {
namespace net {

constexpr int kMaxNetCameras = 16;
constexpr int kNetFileMode = 0600;
constexpr int kNetNameMax = 32; /* bytes, as the firmware's name (POST /settings) */

/* EXIF and the stores (report 066 7.2): the maker, the board, and the model for a photo ("XIAO ESP32S3 Sense OV3660"). */
constexpr const char *kNetMake = "Seeed Studio";
constexpr const char *kNetBoard = "XIAO ESP32S3 Sense";
constexpr const char *kNetBoardShort = "XIAO ESP32S3"; /* the Add page's found rows (the owner's mockup) */
std::string net_exif_model(const std::string &sensor);

/* Picture quality (8.1.4): the camera's JPEG quality (4 best .. 63), High 10, Normal 12 (the firmware's default), Low 15. */
enum class NetQuality { High, Normal, Low };
int net_quality_value(NetQuality q);
const char *net_quality_word(NetQuality q); /* "high", "normal", "low" (the file) */
bool parse_net_quality(const std::string &word, NetQuality &out);
/* The nearest of the three for a camera's own value (another deck or the console may have set 8 or 20). */
NetQuality net_quality_of(int jpeg_quality);

/* Frame rate (8.1.4): the camera's fps_cap. Fastest is 20, the firmware's default cap (the thermal margin of 066 4.6); the
 * others 15, 10, 5. */
enum class NetRate { Fastest, Fps15, Fps10, Fps5 };
int net_rate_cap(NetRate r);
bool parse_net_rate(int fps_cap, NetRate &out); /* 0 or 20: Fastest; 15, 10, 5 (the file's frame_rate, 0 = Fastest) */
int net_rate_file_value(NetRate r);             /* 0, 15, 10, 5 */
NetRate net_rate_of(int fps_cap);               /* the nearest (0 = as fast as the size allows: Fastest) */

struct SavedNetCam {
    std::string id;           /* the camera's own id ("a1b2c3"): [A-Za-z0-9_-], 1-32 */
    std::string name;         /* what VHS shows; renamed in VHS and on the camera */
    std::string host;         /* the mDNS host name without ".local" ("vhs-cam-b2c3"), "" unknown */
    std::string address;      /* the last address it answered at ("192.168.1.50") */
    int port = 80;
    std::string ap_address;   /* its own network's address when it was last seen there ("10.44.0.1"), "" none */
    std::string token;        /* memory and this file only: never logged */
    std::string model = kNetBoard;
    std::string sensor;       /* "OV3660" */
    std::string fw;           /* "0.1.0" */
    std::string mode;         /* "wifi" | "ap" as last seen */
    std::int64_t added = 0;   /* seconds since the epoch */
    bool have_quality = false; /* the user chose one (else the camera's own is left alone) */
    NetQuality quality = NetQuality::Normal;
    bool have_rate = false;
    NetRate rate = NetRate::Fastest;

    std::string key() const { return "net:" + id; } /* CamIdentity::stable */
    bool operator==(const SavedNetCam &o) const;
    bool operator!=(const SavedNetCam &o) const { return !(*this == o); }
};

/* "net:a1b2c3" -> "a1b2c3"; "" for a key that is not a network camera's. */
std::string net_id_of_key(const std::string &key);
bool valid_net_id(const std::string &id);
/* A name as VHS and the camera keep it: trimmed, 1-32 bytes of UTF-8, no control characters. False (out untouched) else. */
bool clean_net_name(const std::string &text, std::string &out);
/* A typed address: "192.168.1.50", "192.168.1.50:8080", "vhs-cam-7f3a.local", "http://10.44.0.1/" (the scheme and a final
 * slash are dropped). False for anything else (spaces, a path, a bad port; 0.9.0: an incomplete or out-of-range IPv4 address
 * such as "192.168.68" or "192.168.1.256", an empty or bad name label such as "1..2.3.4" or "cam-.local"). */
bool parse_net_address(const std::string &text, std::string &host, int &port);
/* A typed token: trimmed, 1-64 printable ASCII characters without spaces. */
bool clean_net_token(const std::string &text, std::string &out);

/* $VHS_NET_CAMERAS, else network-cameras.json next to the settings file. */
std::string net_cameras_path(const std::string &settings_file);

class NetCamStore {
public:
    explicit NetCamStore(FileOps &ops);
    void load(const std::string &path);
    void set_read_only(bool on);
    std::vector<SavedNetCam> list() const; /* in file order (the order they were added) */
    bool get(const std::string &id, SavedNetCam &out) const;
    bool has(const std::string &id) const;
    std::size_t size() const;
    /* Adds or replaces the camera c.id: 0 saved (or kept in memory when read-only), 1 unchanged, -EINVAL (no valid id or
     * address), -ENOSPC (16 cameras saved and c is new), -errno (the write; memory keeps the change). */
    int put(const SavedNetCam &c);
    /* Removes the camera and its token: 0 saved, 1 not saved here, -errno. */
    int remove(const std::string &id);
    int writes() const;
    bool existed() const;  /* load() found a cameras object */
    int dropped() const;   /* entries load() left out */
    std::string path() const;

private:
    int save_locked();
    FileOps &ops_;
    mutable std::mutex m_;
    std::string path_;
    json::Value raw_;
    std::vector<SavedNetCam> cams_;
    bool existed_ = false, read_only_ = false;
    int writes_ = 0, dropped_ = 0;
};

} // namespace net
} // namespace vhs
