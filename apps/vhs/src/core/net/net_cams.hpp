/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the network cameras as the app sees them (report 066 5.2, 7.2, 7.3 and 8.1, tasks V4 and V7): the saved ones
 * (network-cameras.json, net_store.hpp) with the state of each, the cameras found on the network (mDNS, mdns.hpp), the
 * pairing (pairing.hpp), and the edits of the network camera page. The models here are what the screens of V8 bind to;
 * every request runs on a short-lived thread, never on the LVGL thread: step() starts them and takes their results.
 *
 *   Row state   each saved camera is checked with GET /info (its token, 1.5 s) at its last address, then at its own
 *               network's address, then where mDNS finds its id (the address is then saved): every 10 s while a page
 *               that shows the state is open (watch(true)), every 60 s otherwise, at once after start. A camera that
 *               streams now is not asked: its link status says it all. WiFi / CameraNetwork (/info's active_mode),
 *               NotReachable, Refused (401: the token is no longer the camera's), Checking (not known yet).
 *   Found list  while the Add page is open (find_start), mDNS every 5 s; a camera stays listed until two searches in a row
 *               miss it; each row says New or Saved (its id among the saved ones).
 *   Pairing     a found camera or a typed address (no token: pairing; a token: checked with GET /info). Paired: the camera
 *               is saved at once (the token in the file only), under its own id; a camera paired before keeps its name,
 *               Picture quality and Frame rate and gets the new token.
 *   Page        rename (VHS and the camera's own name, POST /settings), Picture quality and Frame rate (kept per camera
 *               id in the file and sent to the camera with POST /settings; sent again when a check finds the camera on
 *               other values), Forget (the entry and its token go; the camera's controls in cameras.json stay).
 *
 * The router (v4l2_router.hpp) gets each saved camera's token when the finder hands the camera out, and loses it at
 * Forget. Tokens are never logged. Thread-safe where noted (the finder runs on the capture thread). LVGL-free.
 */
#pragma once

#include "camera/camera.hpp"
#include "net/mdns.hpp"
#include "net/net_camera.hpp"
#include "net/net_store.hpp"
#include "net/pairing.hpp"

#include <atomic>
#include <cstdint>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace vhs {
namespace net {

class NetRouter;

/* Bars for the Wi-Fi glyph from the camera's RSSI (dBm): -55 and above 4, -65 3, -75 2, below 1; 0 (unknown) 0. */
int rssi_bars(int rssi);

/* A camera found on the network (the Add page's rows, 8.1.2). */
struct FoundCamera {
    std::string id;        /* mDNS TXT id ("" when the camera did not say) */
    std::string name;      /* TXT name, else the instance */
    std::string host;      /* "vhs-cam-7f3a" */
    std::string address;   /* "192.168.1.50" */
    int port = 80;
    std::string model = kNetBoardShort;
    std::string sensor, fw, mode; /* TXT */
    bool saved = false;    /* Saved (else New) */
    std::string key() const { return id.empty() ? std::string() : "net:" + id; }
};

struct NetFoundView {
    bool open = false;      /* find_start() .. find_stop() */
    bool searching = false; /* a search runs now */
    int rounds = 0;         /* searches done since find_start() */
    std::string error;      /* the last search's: "no interface", "no socket" ("" fine) */
    std::vector<FoundCamera> cameras;
};

/* The pairing page (8.1.3). */
struct NetPairView {
    PairState state = PairState::Idle;
    PairWhy why = PairWhy::None;
    int remaining_s = 0;   /* Waiting: the countdown */
    bool typed = false;    /* Enter an address */
    std::string name;      /* the camera's name: the found row's (or the address) until Paired, then the saved one */
    std::string address;
    std::string key;       /* Paired: "net:<id>" */
    bool known = false;    /* Paired: the camera was saved before (a new token for it) */
    int save_error = 0;    /* Paired: 0, else the file's -errno (the camera is kept in memory) */
};

/* A change sent to the camera (Picture quality, Frame rate, a rename). */
enum class NetApply { Idle, Sending, Done, Failed };

/* The network camera page (8.1.4). */
struct NetCamPage {
    bool found = false;
    std::string key, id, name, address, host, model, sensor, fw;
    int port = 80;
    std::string mode;            /* "wifi" (Home Wi-Fi) | "ap" (Camera network) | "" unknown */
    NetRowState state = NetRowState::Checking;
    int rssi = 0, bars = 0;      /* 0: unknown */
    double temp = -1000;         /* C, -1000 unknown */
    bool streaming = false;      /* the numbers below are live */
    double fps = -1, mbps = -1;  /* the stream's (STATS), -1 unknown */
    NetQuality quality = NetQuality::Normal;
    bool quality_chosen = false; /* the user's choice (else the camera's own value, or Normal) */
    NetRate rate = NetRate::Fastest;
    bool rate_chosen = false;
    NetApply apply = NetApply::Idle; /* the last change sent */
};

enum class NetResult { Ok, Unknown, Invalid, Busy, Full, WriteFailed };
const char *net_result_name(NetResult r);

struct NetCamsOptions {
    /* the search (null: mdns_browse); the scenes and tests give a fake */
    std::function<MdnsBrowseResult(const MdnsBrowseOptions &)> browse;
    MdnsBrowseOptions mdns;
    int find_every_ms = 5000;
    int probe_watch_ms = 10000;
    int probe_idle_ms = 60000;
    int probe_timeout_ms = 1500;
    int mdns_fallback_ms = 30000; /* a camera missing at its addresses is looked for by mDNS at most this often */
    int pair_connect_ms = 2000, pair_io_ms = 3000;
    std::function<std::int64_t()> wall_s; /* the "added" time (null: time()) */
    int video_bias_us = kNetVideoBiasUs;  /* V5: every network camera's picture-time correction (net_camera.hpp, B138) */
    /* V8: the headless scenes' cameras (scene_net.hpp), so that no socket is opened. info: GET /info at host:port (the token
     * stays here): the HTTP status (0: no answer), the parsed /info for a 200, the error code ("lan_only") otherwise. post:
     * POST /settings with this body (true: 200). pair: PairingSession::set_requester. Null: the network. */
    std::function<int(const std::string &host, int port, NetInfo &info, std::string &code)> info;
    std::function<bool(const std::string &host, int port, const std::string &body)> post;
    PairingSession::Requester pair;
    int pair_window_ms = kPairWindowMs, pair_no_answer_ms = kPairNoAnswerMs;
};

class NetCams {
public:
    explicit NetCams(FileOps &ops, NetCamsOptions o = NetCamsOptions());
    ~NetCams();
    NetCams(const NetCams &) = delete;
    NetCams &operator=(const NetCams &) = delete;

    void load(const std::string &path);
    void set_read_only(bool on);
    NetCamStore &store() { return store_; }
    /* The cameras in use reach the stream's live facts through it; Forget wipes their tokens. Not owned. */
    void set_router(NetRouter *r) { router_ = r; }

    /* The LVGL thread: starts due checks and searches, takes finished ones, steps the pairing. */
    void step(std::int64_t now_ms);
    /* A page that shows the row states is open: checks every 10 s (else every 60 s). */
    void watch(bool on);
    bool watching() const { return watch_; }
    /* A check of every saved camera at the next step (the Settings page opened). */
    void check_soon();

    /* ---- any thread (the finder) ---- */
    /* The saved cameras as chooser rows (key "net:<id>", the path at the address last reached), in the order saved. */
    std::vector<CameraEntry> entries() const;
    NetRowState state_of(const std::string &key) const;
    bool is_saved(const std::string &key) const;
    /* The camera to open for `key`: its path, its identity (stable "net:<id>", product = its name, manufacturer
     * "Seeed Studio", EXIF model from its sensor); the router gets its token. False when it is not saved. */
    bool ref_for(const std::string &key, CameraRef &out);
    /* A check of one camera now (blocking up to timeout_ms per address): its new state. The finder's fallback. */
    NetRowState probe_now(const std::string &key, int timeout_ms);

    /* ---- the Add page ---- */
    void find_start();
    void find_stop();
    void find_again();
    NetFoundView found() const;

    /* ---- pairing ---- */
    /* A found row (by id, else by name when the camera gave no id): false when it is not listed. */
    bool pair_found(const std::string &id_or_name, std::int64_t now_ms);
    /* A typed address and token (empty: pair with the button). Invalid: the address or the token is not usable. */
    NetResult pair_address(const std::string &address, const std::string &token, std::int64_t now_ms);
    /* V8: a saved camera again, at its address, with the button (the capture page's "Pair again"): Unknown when not saved. */
    NetResult pair_saved(const std::string &key, std::int64_t now_ms);
    /* The last target again (Try again). False when there is none, or it was a typed token (typed again). */
    bool pair_retry(std::int64_t now_ms);
    void pair_cancel();
    /* The page left: Idle again. */
    void pair_close();
    NetPairView pair_view(std::int64_t now_ms) const;

    /* ---- the camera page ---- */
    NetCamPage page(const std::string &key) const;
    NetResult rename(const std::string &key, const std::string &name);
    NetResult set_quality(const std::string &key, NetQuality q);
    NetResult set_rate(const std::string &key, NetRate r);
    /* Removes the camera, its token (file, memory, the router's cameras). */
    NetResult forget(const std::string &key);

    /* +1 whenever entries() would say something new (a state, a name, a camera added or gone): the chooser's copy is
     * refreshed then (LVGL thread). */
    int rows_gen() const { return rows_gen_.load(); }

    /* 066 V8: the last check's /info of a saved camera (the Format page's rate notes while Settings has released it) */
    bool last_info(const std::string &key, NetInfo &out) const;
    /* tests */
    int checks_done() const { return checks_; }
    int searches_done() const { return searches_; }
    bool idle() const; /* no request in flight */

private:
    struct Reach {
        NetRowState state = NetRowState::Checking;
        std::string address;   /* where it answered */
        NetInfo info;
        bool have_info = false;
        std::int64_t at_ms = 0;
    };
    struct ProbeOut {
        std::string id;
        NetRowState state = NetRowState::NotReachable;
        std::string address;
        bool by_mdns = false;
        NetInfo info;
        bool have_info = false;
        int applied = 0;       /* 1 quality / rate sent again and taken, -1 refused */
    };
    struct ApplyJob {
        std::string id;
        std::future<bool> done;
    };
    ProbeOut probe_one(const SavedNetCam &c, int timeout_ms, const std::vector<MdnsService> *found) const;
    std::vector<MdnsService> browse_now(int wait_ms) const;
    void start_probe(std::int64_t now_ms);
    void take_probe(std::vector<ProbeOut> out);
    void apply_probe(const ProbeOut &p);
    bool live_facts(const SavedNetCam &c, Reach &r) const;
    void start_find();
    void take_find(MdnsBrowseResult r);
    void take_pairing();
    void send_settings(const SavedNetCam &c, const std::string &body);
    std::string path_of(const SavedNetCam &c) const; /* m_ */
    std::int64_t wall_now() const;

    FileOps &ops_;
    NetCamsOptions o_;
    NetCamStore store_;
    NetRouter *router_ = nullptr;
    mutable std::mutex m_;              /* reach_, found_ */
    std::map<std::string, Reach> reach_;  /* by id */
    std::map<std::string, NetApply> apply_; /* by id (LVGL thread) */
    bool watch_ = false;
    std::int64_t next_probe_ = 0, last_fallback_ = -1000000000;
    bool probe_soon_ = true;
    std::future<std::vector<ProbeOut>> probe_job_;
    /* the Add page */
    bool find_open_ = false;
    std::int64_t next_find_ = 0;
    int rounds_ = 0;
    std::string find_error_;
    struct Seen {
        FoundCamera cam;
        int missed = 0;
    };
    std::vector<Seen> found_;
    std::future<MdnsBrowseResult> find_job_;
    /* pairing */
    PairingSession pair_;
    PairTarget last_target_;
    bool last_typed_ = false;
    std::string paired_key_;
    bool paired_known_ = false;
    int paired_error_ = 0;
    std::int64_t now_ = 0;
    std::vector<ApplyJob> applies_;
    std::atomic<int> checks_{0};
    std::atomic<int> rows_gen_{0};
    int searches_ = 0;
};

/* The chooser's list with the network rows replaced by `net` (after the USB rows, each label made distinct: " #2"). */
void merge_net_entries(std::vector<CameraEntry> &all, const std::vector<CameraEntry> &net);

/* USB and network cameras as one finder (report 066 7.2). list(): the USB cameras, then the saved network cameras with
 * their row state. find(): the remembered camera (settings camera_id) when it is a saved network camera, except that one
 * that does not answer within 1.5 s while a USB camera is there gives way to it (the CameraRef says fallback, as for a
 * USB camera not plugged in); otherwise the USB finder's pick; with no USB camera, the first saved network camera that
 * was last reached. Owns the USB finder; `net` must outlive it. */
std::unique_ptr<CameraFinder> make_composite_finder(std::unique_ptr<CameraFinder> usb, NetCams &net, int fallback_ms = 1500);

} // namespace net
} // namespace vhs
