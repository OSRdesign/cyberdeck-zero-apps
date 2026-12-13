/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the fake camera (see fake_camera.hpp).
 */
#include "fake_camera.hpp"

#include "controls.hpp"
#include "basic_controls.hpp"
#include "exposure.hpp"
#include "jpeg/turbojpeg.hpp"
#include "live/clock.hpp"
#include "live/convert.hpp"

#include <linux/videodev2.h>
#include <poll.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <thread>

namespace vhs {
namespace {

constexpr int kFakeFd = FakeCamera::kFd;
constexpr off_t kOffsetStep = 0x1000000; /* QUERYBUF offsets: index * step */
constexpr int kMaxBufs = 8;

CamMode cm(std::uint32_t f, int w, int h, std::vector<int> fps)
{
    CamMode m;
    m.fourcc = f;
    m.w = w;
    m.h = h;
    m.fps = std::move(fps);
    return m;
}

std::uint64_t key(std::uint32_t f, int w, int h, int gain_q = 0)
{
    return ((static_cast<std::uint64_t>(f) << 32) | (static_cast<std::uint64_t>(w & 0xFFFF) << 16) |
            static_cast<std::uint64_t>(h & 0xFFFF)) ^
           (static_cast<std::uint64_t>(gain_q + 1000) * 0x9E3779B97F4A7C15ull);
}

void copy_name(std::uint8_t *dst, std::size_t n, const char *s)
{
    std::memset(dst, 0, n);
    std::memcpy(dst, s, std::min(std::strlen(s), n - 1)); /* the rest stays 0: always terminated */
}

class FakeFinder final : public CameraFinder {
public:
    explicit FakeFinder(FakeCamera &cam) : cam_(cam) {}
    bool find(CameraRef &out) override
    {
        if (!cam_.plugged()) return false;
        out = CameraRef();
        out.path = cam_.path();
        out.name = "fake-camera-video-index0";
        out.id = cam_.identity();
        out.card = cam_.card();
        return true;
    }

private:
    FakeCamera &cam_;
};

class FakeBusFinder final : public CameraFinder {
public:
    explicit FakeBusFinder(std::vector<FakeCamera *> cams) : cams_(std::move(cams)) {}
    bool find(CameraRef &out) override
    {
        const std::vector<Candidate> c = candidates();
        std::string pref;
        {
            std::lock_guard<std::mutex> lock(m_);
            pref = prefer_;
        }
        const int i = pick_camera(c, pref);
        if (i < 0) return false;
        out = c[static_cast<std::size_t>(i)].ref;
        if (camera_fell_back(c, pref)) {
            out.fallback = true;
            out.wanted = pref;
        }
        return true;
    }
    void prefer(const std::string &key) override
    {
        std::lock_guard<std::mutex> lock(m_);
        prefer_ = key;
    }
    std::vector<CameraEntry> list() override { return camera_entries(candidates()); }

private:
    std::vector<Candidate> candidates() const
    {
        std::vector<Candidate> out;
        for (FakeCamera *cam : cams_) {
            if (!cam->plugged()) continue;
            Candidate c;
            c.ref.path = cam->path();
            c.ref.name = "fake-camera-" + std::to_string(out.size()) + "-video-index0";
            c.ref.id = cam->identity();
            c.ref.card = cam->card();
            c.ref.orientation = cam->orientation();
            c.by_id = true;
            c.capture = true;
            c.mjpg = lists_format(cam->modes(), kMJPG);
            c.yuyv = lists_format(cam->modes(), kYUYV);
            out.push_back(c);
        }
        return out;
    }
    std::vector<FakeCamera *> cams_;
    std::mutex m_;
    std::string prefer_;
};

} // namespace

void fake_test_card(int w, int h, int k, int n, std::vector<std::uint8_t> &out)
{
    static const std::uint8_t kBars[8][3] = {/* B G R */ {235, 235, 235}, {16, 235, 235}, {235, 235, 16}, {16, 235, 16},
                                             {235, 16, 235}, {16, 16, 235}, {235, 16, 16}, {16, 16, 16}};
    out.assign(static_cast<std::size_t>(w) * h * 4, 0);
    const int bars_h = h * 7 / 10;
    const int side = std::max(4, std::min(w, h) / 5);
    const int span = std::max(1, w - side);
    const int bx = n > 1 ? (k % n) * span / (n - 1) : 0;
    const int by = h * 35 / 100;
    std::uint32_t seed = 2463534242u + static_cast<std::uint32_t>(k) * 7919u;
    for (int y = 0; y < h; ++y) {
        std::uint8_t *p = out.data() + static_cast<std::size_t>(y) * w * 4;
        for (int x = 0; x < w; ++x, p += 4) {
            int b, g, r;
            if (y < bars_h) {
                const std::uint8_t *c = kBars[std::min(7, x * 8 / std::max(1, w))];
                b = c[0];
                g = c[1];
                r = c[2];
            } else {
                b = g = r = 16 + (x * 219) / std::max(1, w - 1);
            }
            if (x >= bx && x < bx + side && y >= by && y < by + side) b = g = r = 250;
            seed ^= seed << 13;
            seed ^= seed >> 17;
            seed ^= seed << 5;
            const int noise = static_cast<int>(seed % 21) - 10;
            p[0] = static_cast<std::uint8_t>(std::max(0, std::min(255, b + noise)));
            p[1] = static_cast<std::uint8_t>(std::max(0, std::min(255, g + noise)));
            p[2] = static_cast<std::uint8_t>(std::max(0, std::min(255, r + noise)));
            p[3] = 0xFF;
        }
    }
}

bool parse_fake_profile(const std::string &s, FakeOptions &o)
{
    if (s == "1" || s == "finecam") {
        o.profile = FakeProfile::FineCam;
        o.portrait = false;
    } else if (s == "portrait") {
        o.profile = FakeProfile::FineCam;
        o.portrait = true;
    } else if (s == "c270") {
        o.profile = FakeProfile::C270;
        o.portrait = false;
    } else if (s == "yuyv") {
        o.profile = FakeProfile::YuyvOnly;
        o.portrait = false;
    } else if (s == "usbfhd") {
        o.profile = FakeProfile::UsbFhd;
        o.portrait = false;
    } else if (s == "usb2") {
        o.profile = FakeProfile::Usb2;
        o.portrait = false;
    } else if (s == "back8mp") {
        o.profile = FakeProfile::Back8mp;
        o.portrait = false;
    } else {
        return false;
    }
    return true;
}

bool parse_fake_ctls(const std::string &list, FakeOptions &o)
{
    std::size_t i = 0;
    bool ok = true;
    while (i <= list.size()) {
        std::size_t j = list.find(',', i);
        if (j == std::string::npos) j = list.size();
        const std::string w = list.substr(i, j - i);
        i = j + 1;
        if (w.empty()) continue;
        if (w == "exposure") o.exposure = true;
        else if (w == "wb") o.wb = true;
        else if (w == "zoom") o.zoom = true;
        else if (w == "power") o.power = true;
        else if (w == "power_auto") o.power = o.power_auto = true;
        else if (w == "wb_no_auto") o.wb = o.wb_no_auto = true;
        else if (w == "focus") o.focus = o.autofocus = true;
        else if (w == "brightness") o.brightness = true;
        else if (w == "contrast") o.contrast = true;
        else if (w == "saturation") o.saturation = true;
        else if (w == "sharpness") o.sharpness = true;
        else if (w == "gain") o.gain_listed = true;
        else if (w == "autogain") o.autogain = o.gain_listed = true;
        else if (w == "backlight") o.backlight = true;
        else if (w == "hue") o.hue = true;
        else if (w == "mirror") o.mirror = true;
        else if (w == "effects") o.effects = true;
        else if (w == "unknown") o.unknown = true;
        else if (w == "junk") o.junk = true;
        else if (w == "cjk") o.cjk = true;
        else if (w == "longnames") o.longnames = true;
        else if (w == "many") o.many = 30;
        else if (w == "extras")
            o.focus = o.autofocus = o.brightness = o.contrast = o.saturation = o.sharpness = o.gain_listed = o.backlight = true;
        else if (w == "none") {
            o.exposure = o.wb = o.zoom = o.power = o.power_auto = o.wb_no_auto = false;
            o.focus = o.brightness = o.contrast = o.saturation = o.sharpness = o.gain_listed = o.autogain = o.backlight = o.hue = o.mirror =
                o.effects = o.unknown = o.junk = o.cjk = o.longnames = false;
            o.many = 0;
        } else ok = false;
    }
    return ok;
}

std::unique_ptr<CameraFinder> make_fake_finder(FakeCamera &cam)
{
    return std::make_unique<FakeFinder>(cam);
}

std::unique_ptr<CameraFinder> make_fake_bus_finder(std::vector<FakeCamera *> cams)
{
    return std::make_unique<FakeBusFinder>(std::move(cams));
}

FakeCamera *FakeCameraBus::of(int fd) const
{
    for (FakeCamera *c : cams_) {
        const int base = FakeCamera::kFd + c->options_index();
        if (fd == base || fd == base + FakeCamera::kProbeFd) return c;
    }
    return nullptr;
}

int FakeCameraBus::open(const char *path)
{
    for (FakeCamera *c : cams_)
        if (path && c->path() == path) return c->open(path);
    errno = ENOENT;
    return -1;
}

int FakeCameraBus::close(int fd)
{
    FakeCamera *c = of(fd);
    if (!c) {
        errno = EBADF;
        return -1;
    }
    return c->close(fd);
}

int FakeCameraBus::ioctl(int fd, unsigned long req, void *arg)
{
    FakeCamera *c = of(fd);
    if (!c) {
        errno = EBADF;
        return -1;
    }
    return c->ioctl(fd, req, arg);
}

void *FakeCameraBus::map(std::size_t len, int fd, off_t offset)
{
    FakeCamera *c = of(fd);
    if (!c) {
        errno = EBADF;
        return nullptr;
    }
    return c->map(len, fd, offset);
}

int FakeCameraBus::unmap(void *addr, std::size_t len)
{
    return cams_.empty() ? -1 : cams_.front()->unmap(addr, len);
}

int FakeCameraBus::poll_in(int fd, int timeout_ms)
{
    FakeCamera *c = of(fd);
    if (!c) {
        errno = EBADF;
        return -1;
    }
    return c->poll_in(fd, timeout_ms);
}

FakeCamera::FakeCamera(FakeOptions o) : opt_(std::move(o))
{
    if (opt_.frames < 1) opt_.frames = 1;
    wb_auto_ = opt_.wb_auto0;
    wb_temp_ = opt_.wb_temp0;
    /* the encoder is made here, on the constructing thread: libjpeg-turbo reads the environment (JPEGMEM, JSIMD_*) when
     * a handle is made and on its first use, which must not race with a setenv of the main thread (the harness's
     * lifecycle scenes) */
    enc_ = std::make_unique<JpegEncoder>();
    if (enc_->ok()) {
        std::vector<std::uint8_t> card, jpeg;
        fake_test_card(16, 16, 0, 1, card);
        enc_->encode_bgrx(card.data(), 16, 16, 50, jpeg);
    }
    if (opt_.profile == FakeProfile::C270) {
        id_.vid = "046d";
        id_.pid = "0825";
        id_.serial = "FAKEC270";
        id_.manufacturer = "Logitech";
        id_.product = "C270 HD WEBCAM";
        ctrl_ = FakeCtrl::Present;
    } else if (opt_.profile == FakeProfile::YuyvOnly) {
        id_.vid = "1234";
        id_.pid = "5678";
        id_.product = "Fake YUYV Camera";
    } else if (opt_.profile == FakeProfile::UsbFhd) {
        id_.vid = "13d3";
        id_.pid = "5224";
        id_.manufacturer = "IMC Networks";
        id_.product = "USB FHD Webcam";
    } else if (opt_.profile == FakeProfile::Usb2 || opt_.profile == FakeProfile::Back8mp) {
        id_.vid = "5986";
        id_.pid = "0656";
        id_.manufacturer = "Bison Electronics";
        id_.product = "USB2.0 Camera";
    } else {
        id_.vid = "a108";
        id_.pid = "2240";
        id_.serial = "FAKE0001";
        id_.manufacturer = "Ingenic Semiconductor Co.,Ltd";
        id_.product = "UGREEN FineCam 1080P CM969";
    }
    id_.devpath = "1-1.2";
    if (opt_.profile == FakeProfile::UsbFhd) id_.devpath = "1-9.3";
    if (opt_.profile == FakeProfile::Usb2 || opt_.profile == FakeProfile::Back8mp) id_.devpath = "1-9.4";
    exposure_ = opt_.exposure || opt_.profile == FakeProfile::Back8mp;
    autofocus_ = opt_.autofocus;
    id_.hc_driver = opt_.hc_driver;
    path_ = opt_.path.empty() ? std::string(kPath) : opt_.path;
    if (opt_.ctrl >= 0 && opt_.ctrl <= 3) ctrl_ = static_cast<FakeCtrl>(opt_.ctrl);
    build_extras();
    if (!opt_.canned_file.empty()) {
        std::ifstream f(opt_.canned_file, std::ios::binary);
        std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        canned_ = split_mjpeg(bytes);
        if (canned_.empty()) canned_error_ = "no JPEG frame in " + opt_.canned_file;
    }
    build_modes();
}

FakeCamera::~FakeCamera() = default;

int FakeCamera::wb_auto() const
{
    std::lock_guard<std::mutex> lock(m_);
    return wb_auto_;
}
int FakeCamera::wb_temp() const
{
    std::lock_guard<std::mutex> lock(m_);
    return wb_temp_;
}
int FakeCamera::zoom_value() const
{
    std::lock_guard<std::mutex> lock(m_);
    return zoom_;
}
int FakeCamera::power_value() const
{
    std::lock_guard<std::mutex> lock(m_);
    return power_;
}
std::vector<std::pair<std::uint32_t, int>> FakeCamera::ctl_history() const
{
    std::lock_guard<std::mutex> lock(m_);
    return ctl_hist_;
}
void FakeCamera::forget_controls()
{
    std::lock_guard<std::mutex> lock(m_);
    wb_auto_ = 1;
    wb_temp_ = 4600;
    zoom_ = 100;
    power_ = 1;
    reset_extras();
}

void FakeCamera::build_extras()
{
    auto add = [this](std::uint32_t id, std::uint32_t type, const char *name, int lo, int hi, int step, int def, std::uint32_t flags = 0,
                      std::uint32_t auto_id = 0, std::vector<std::string> menu = {}) {
        XCtl x;
        x.type = type;
        x.name = name;
        x.min = lo;
        x.max = hi;
        x.step = step;
        x.def = def;
        x.flags = flags;
        x.auto_id = auto_id;
        x.menu = std::move(menu);
        xctl_[id] = x;
    };
    const bool exp_gain = exposure_ && !opt_.no_gain; /* the exposure option's own gain (answered by its own code) */
    if (opt_.focus) add(kCidFocusAbsolute, V4L2_CTRL_TYPE_INTEGER, "Focus, Absolute", 0, 250, 5, 0, 0, kCidFocusAutoCont);
    if (opt_.brightness) add(kCidBrightness, V4L2_CTRL_TYPE_INTEGER, "Brightness", 0, 255, 1, 128);
    if (opt_.contrast) add(kCidContrast, V4L2_CTRL_TYPE_INTEGER, "Contrast", 0, 255, 1, 32);
    if (opt_.saturation) add(kCidSaturation, V4L2_CTRL_TYPE_INTEGER, "Saturation", 0, 255, 1, 32);
    if (opt_.sharpness) add(kCidSharpness, V4L2_CTRL_TYPE_INTEGER, "Sharpness", 0, 255, 1, 24);
    if (opt_.gain_listed && !exp_gain) add(kCidGainCtl, V4L2_CTRL_TYPE_INTEGER, "Gain", 0, 255, 1, 0, 0, opt_.autogain ? kCidAutoGain : 0);
    if (opt_.autogain && !exp_gain) add(kCidAutoGain, V4L2_CTRL_TYPE_BOOLEAN, "Gain, Automatic", 0, 1, 1, 1);
    if (opt_.backlight) add(kCidBacklight, V4L2_CTRL_TYPE_INTEGER, "Backlight Compensation", 0, 1, 1, 0);
    if (opt_.hue) add(kCidHue, V4L2_CTRL_TYPE_INTEGER, "Hue", -180, 180, 1, 0);
    if (opt_.mirror) add(kCidHflip, V4L2_CTRL_TYPE_BOOLEAN, "Horizontal Flip", 0, 1, 1, 0);
    if (opt_.effects) add(kCidColorFx, V4L2_CTRL_TYPE_MENU, "Color Effects", 0, 3, 1, 0, 0, 0, {"None", "Black & White", "Sepia", "Negative"});
    if (opt_.unknown) add(0x00981901, V4L2_CTRL_TYPE_INTEGER, "  LED1   Frequency ", 0, 255, 1, 0);
    if (opt_.cjk) add(0x00981907, V4L2_CTRL_TYPE_MENU, "画像モード", 0, 2, 1, 1, 0, 0, {"標準", "鮮やか", "夜景モード"});
    if (opt_.longnames) {
        add(0x009a0914, V4L2_CTRL_TYPE_MENU, "White Balance, Preset", 0, 3, 1, 1, 0, 0, {"Auto", "Daylight", "Incandescent", "Fluorescent"});
        add(0x009a0915, V4L2_CTRL_TYPE_BOOLEAN, "Wide Dynamic Range", 0, 1, 1, 0);
        add(0x00981908, V4L2_CTRL_TYPE_MENU, "Low Light Compensation Mode", 0, 2, 1, 1, 0, 0, {"Off", "Automatic", "Always on"});
    }
    if (opt_.junk) {
        add(0x009a0906, V4L2_CTRL_TYPE_BUTTON, "Pan, Reset", 0, 0, 0, 0);
        add(0x00981902, V4L2_CTRL_TYPE_INTEGER, "Sensor Temperature", 0, 100, 1, 40, V4L2_CTRL_FLAG_READ_ONLY);
        add(0x00981903, V4L2_CTRL_TYPE_INTEGER, "Old Setting", 0, 10, 1, 0, V4L2_CTRL_FLAG_DISABLED);
        add(0x009a090e, V4L2_CTRL_TYPE_INTEGER, "Zoom, Relative", -1, 1, 1, 0, V4L2_CTRL_FLAG_WRITE_ONLY);
        add(0x00981904, V4L2_CTRL_TYPE_STRING, "Label", 0, 32, 1, 0);
        add(0x00981905, V4L2_CTRL_TYPE_INTEGER, "Fixed", 5, 5, 1, 5);
        add(0x00981906, V4L2_CTRL_TYPE_MENU, "One Choice", 0, 0, 1, 0, 0, 0, {"Only"});
    }
    for (int i = 0; i < opt_.many && i < 64; ++i) {
        const std::string n = "Extra " + std::to_string(i + 1);
        add(0x00981910u + static_cast<std::uint32_t>(i), V4L2_CTRL_TYPE_INTEGER, n.c_str(), 0, 100, 1, 50);
    }
    reset_extras();
}

void FakeCamera::reset_extras()
{
    xval_.clear();
    for (const auto &kv : xctl_) xval_[kv.first] = kv.second.def;
    if (opt_.focus) focus_auto_ = 1;
}

bool FakeCamera::x_inactive(const XCtl &x) const
{
    if (!x.auto_id) return false;
    if (x.auto_id == kCidFocusAutoCont) return focus_auto_ != 0;
    auto it = xval_.find(x.auto_id);
    return it != xval_.end() && it->second != 0;
}

std::vector<std::uint32_t> FakeCamera::listed_ids() const
{
    std::vector<std::uint32_t> ids;
    if (exposure_) {
        ids.push_back(kCidExposureAuto);
        ids.push_back(kCidExposureAbsolute);
        if (!opt_.no_gain && opt_.gain_listed) ids.push_back(kCidGain);
    }
    if (ctrl_ != FakeCtrl::Absent) ids.push_back(kCidExposureAutoPriority);
    if (opt_.wb) {
        ids.push_back(kCidWhiteBalanceTemperature);
        if (!opt_.wb_no_auto) ids.push_back(kCidAutoWhiteBalance);
    }
    if (opt_.zoom) ids.push_back(kCidZoomAbsolute);
    if (opt_.power) ids.push_back(kCidPowerLineFrequency);
    if (autofocus_) ids.push_back(kCidFocusAuto);
    for (const auto &kv : xctl_) ids.push_back(kv.first);
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    return ids;
}

int FakeCamera::extra_value(std::uint32_t cid) const
{
    std::lock_guard<std::mutex> lock(m_);
    if (cid == kCidFocusAuto) return autofocus_ ? focus_auto_ : -1;
    if (cid == kCidGain && exposure_ && !opt_.no_gain) return gain_;
    auto it = xval_.find(cid);
    return it == xval_.end() ? -1 : it->second;
}

void FakeCamera::build_modes()
{
    modes_.clear();
    int cw = 0, ch = 0;
    bool dht = false;
    if (!canned_.empty() && jpeg_peek(canned_[0].data(), canned_[0].size(), cw, ch, dht)) {
        modes_.push_back(cm(kMJPG, cw, ch, {30}));
        mjpeg_ok_ = true;
        if (!opt_.portrait) {
            modes_.push_back(cm(kYUYV, 640, 480, {30}));
            modes_.push_back(cm(kYUYV, 640, 360, {30}));
        }
        return;
    }
    if (!canned_.empty()) canned_error_ = "the first frame of " + opt_.canned_file + " has no readable size";
    canned_.clear();
    mjpeg_ok_ = TurboJpeg::get().can_encode();
    switch (opt_.profile) {
    case FakeProfile::C270:
        for (const auto &s : {std::make_pair(1280, 960), std::make_pair(1280, 720), std::make_pair(1024, 576),
                              std::make_pair(960, 720), std::make_pair(800, 600), std::make_pair(640, 480),
                              std::make_pair(640, 360), std::make_pair(320, 240)})
            modes_.push_back(cm(kMJPG, s.first, s.second, {30, 25, 20, 15, 10, 5}));
        modes_.push_back(cm(kYUYV, 640, 480, {30, 25, 20, 15, 10, 5}));
        modes_.push_back(cm(kYUYV, 1280, 960, {7, 5}));
        break;
    case FakeProfile::YuyvOnly:
        modes_.push_back(cm(kYUYV, 640, 480, {30, 15}));
        modes_.push_back(cm(kYUYV, 320, 240, {30, 15}));
        break;
    case FakeProfile::UsbFhd:
        for (const auto &s : {std::make_pair(1920, 1080), std::make_pair(1280, 720), std::make_pair(640, 480),
                              std::make_pair(640, 360), std::make_pair(320, 240), std::make_pair(160, 120)})
            modes_.push_back(cm(kMJPG, s.first, s.second, {30}));
        for (const auto &s : {std::make_pair(1920, 1080), std::make_pair(1280, 720), std::make_pair(800, 600),
                              std::make_pair(640, 480), std::make_pair(640, 360)})
            modes_.push_back(cm(kYUYV, s.first, s.second, {30}));
        break;
    case FakeProfile::Usb2:
        for (const auto &s : {std::make_pair(640, 480), std::make_pair(320, 240), std::make_pair(160, 120)})
            modes_.push_back(cm(kMJPG, s.first, s.second, {30}));
        for (const auto &s : {std::make_pair(1280, 720), std::make_pair(640, 480)})
            modes_.push_back(cm(kYUYV, s.first, s.second, {10}));
        break;
    case FakeProfile::Back8mp:
        for (const auto &s : {std::make_pair(3264, 2448), std::make_pair(2592, 1944), std::make_pair(2048, 1536)})
            modes_.push_back(cm(kMJPG, s.first, s.second, {15}));
        for (const auto &s : {std::make_pair(1920, 1080), std::make_pair(1600, 1200), std::make_pair(1280, 720),
                              std::make_pair(640, 480)})
            modes_.push_back(cm(kMJPG, s.first, s.second, {30}));
        modes_.push_back(cm(kYUYV, 640, 480, {10}));
        break;
    case FakeProfile::FineCam:
        if (opt_.portrait) {
            for (const auto &s : {std::make_pair(1080, 1920), std::make_pair(960, 1280), std::make_pair(720, 1280),
                                  std::make_pair(600, 800), std::make_pair(576, 1024), std::make_pair(480, 640)})
                modes_.push_back(cm(kMJPG, s.first, s.second, {30}));
        } else {
            for (const auto &s : {std::make_pair(1920, 1080), std::make_pair(1280, 960), std::make_pair(1280, 720),
                                  std::make_pair(1024, 576), std::make_pair(800, 600), std::make_pair(640, 480)})
                modes_.push_back(cm(kMJPG, s.first, s.second, {60, 30}));
            modes_.push_back(cm(kYUYV, 640, 480, {30}));
            modes_.push_back(cm(kYUYV, 640, 360, {30}));
        }
        break;
    }
}

int FakeCamera::fail(int err) const
{
    errno = err;
    return -1;
}

std::vector<CamMode> FakeCamera::modes() const
{
    std::lock_guard<std::mutex> lock(m_);
    return modes_;
}

bool FakeCamera::is_open() const
{
    std::lock_guard<std::mutex> lock(m_);
    return fd_ >= 0;
}

bool FakeCamera::plugged() const
{
    std::lock_guard<std::mutex> lock(m_);
    return !unplugged_;
}

CamIdentity FakeCamera::identity() const
{
    std::lock_guard<std::mutex> lock(m_);
    return id_;
}

std::string FakeCamera::card() const
{
    std::lock_guard<std::mutex> lock(m_);
    return (opt_.card_name.empty() ? id_.product : opt_.card_name).substr(0, 31); /* QUERYCAP's card holds 31 characters */
}

int FakeCamera::ctrl_value() const
{
    std::lock_guard<std::mutex> lock(m_);
    return ctrl_value_;
}

int FakeCamera::exp_auto() const
{
    std::lock_guard<std::mutex> lock(m_);
    return exp_auto_;
}

int FakeCamera::exp_abs() const
{
    std::lock_guard<std::mutex> lock(m_);
    return exp_abs_;
}

int FakeCamera::gain() const
{
    std::lock_guard<std::mutex> lock(m_);
    return gain_;
}

std::vector<int> FakeCamera::exp_abs_history() const
{
    std::lock_guard<std::mutex> lock(m_);
    return abs_hist_;
}

std::vector<int> FakeCamera::gain_history() const
{
    std::lock_guard<std::mutex> lock(m_);
    return gain_hist_;
}

int FakeCamera::focus_auto() const
{
    std::lock_guard<std::mutex> lock(m_);
    return focus_auto_;
}

void FakeCamera::set_refuse_area(int area)
{
    std::lock_guard<std::mutex> lock(m_);
    opt_.refuse_area = area;
}

/* the brightness in quarter stops: manual = log2(value / nominal), automatic = 0 (it picks the nominal exposure) */
int FakeCamera::gain_q_now() const
{
    if (!exposure_ || exp_auto_ != 1) return 0;
    double gm = 1.0;
    if (!opt_.no_gain) gm = gain_ >= 64 ? 1.0 + (opt_.gain_mult - 1.0) * (gain_ - 64) / 64.0 : std::max(0.05, gain_ / 64.0);
    const double g = gm * static_cast<double>(std::max(1, exp_abs_)) / std::max(1, opt_.exp_nominal);
    const int q = static_cast<int>(std::lround(std::log2(g) * 4.0));
    return std::max(-28, std::min(8, q));
}

double FakeCamera::exp_gain() const
{
    std::lock_guard<std::mutex> lock(m_);
    return std::pow(2.0, gain_q_now() / 4.0);
}

int FakeCamera::pace_fps() const
{
    /* the C270 left at exposure_auto_priority 1 slows itself to 15 fps (indoor light, C14) */
    if (opt_.profile == FakeProfile::C270 && ctrl_ != FakeCtrl::Absent && ctrl_value_ != 0) return std::min(fps_, 15);
    /* a manual shutter longer than a frame period slows the camera down (10000 / value frames a second) */
    if (exposure_ && exp_auto_ == 1) return std::max(1, std::min(fps_, 10000 / std::max(1, exp_abs_)));
    return fps_;
}

int FakeCamera::fps_now() const
{
    std::lock_guard<std::mutex> lock(m_);
    return pace_fps();
}

void FakeCamera::unplug()
{
    std::lock_guard<std::mutex> lock(m_);
    unplugged_ = true;
}

void FakeCamera::replug()
{
    std::lock_guard<std::mutex> lock(m_);
    if (unplugged_) {
        replugged_ = true;
        wb_auto_ = 1; /* a UVC camera that re-enumerates forgets its controls */
        wb_temp_ = 4600;
        zoom_ = 100;
        power_ = 1;
        reset_extras(); /* 0.6.0 */
    }
    unplugged_ = false;
}

void FakeCamera::set_portrait(bool on)
{
    std::lock_guard<std::mutex> lock(m_);
    if (opt_.portrait == on) return;
    opt_.portrait = on;
    cache_.clear();
    build_modes();
}

void FakeCamera::set_busy(bool on)
{
    std::lock_guard<std::mutex> lock(m_);
    busy_ = on;
}

void FakeCamera::set_no_access(bool on)
{
    std::lock_guard<std::mutex> lock(m_);
    no_access_ = on;
}

void FakeCamera::skip_sequence_every(int n)
{
    std::lock_guard<std::mutex> lock(m_);
    skip_every_ = std::max(0, n);
}

void FakeCamera::error_flag_every(int n)
{
    std::lock_guard<std::mutex> lock(m_);
    error_every_ = std::max(0, n);
}

void FakeCamera::eio_every_dqbuf(bool on)
{
    std::lock_guard<std::mutex> lock(m_);
    eio_ = on;
}

void FakeCamera::set_identity(const CamIdentity &id)
{
    std::lock_guard<std::mutex> lock(m_);
    id_ = id;
}

void FakeCamera::set_ctrl_value(int v)
{
    std::lock_guard<std::mutex> lock(m_);
    ctrl_value_ = v;
}

int FakeCamera::open(const char *path)
{
    std::lock_guard<std::mutex> lock(m_);
    if (!path || path_ != path || unplugged_) return fail(ENOENT);
    if (no_access_) return fail(EACCES);
    if (fd_ >= 0 && opt_.probe_ok && !probe_open_) { /* uvcvideo lets a second open ask (the chooser's scan) */
        probe_open_ = true;
        return kFakeFd + opt_.index + kProbeFd;
    }
    if (fd_ >= 0) return fail(EBUSY);
    fd_ = kFakeFd + opt_.index;
    opens_.fetch_add(1);
    return fd_;
}

int FakeCamera::close(int fd)
{
    std::lock_guard<std::mutex> lock(m_);
    if (probe_open_ && fd == kFakeFd + opt_.index + kProbeFd) {
        probe_open_ = false;
        return 0;
    }
    if (fd != fd_ || fd_ < 0) return fail(EBADF);
    fd_ = -1;
    streaming_ = false;
    bufs_.clear();
    queued_.clear();
    done_.clear();
    return 0;
}

std::size_t FakeCamera::buf_size() const
{
    return static_cast<std::size_t>(w_) * h_ * 2 + 4096; /* uvcvideo: the frame's worst case */
}

const std::vector<std::vector<std::uint8_t>> &FakeCamera::frames_for(std::uint32_t f, int w, int h, int gain_q)
{
    auto it = cache_.find(key(f, w, h, gain_q));
    const double gain = std::pow(2.0, gain_q / 4.0);
    auto lit = [gain, gain_q](std::vector<std::uint8_t> &bgrx) {
        if (gain_q == 0) return;
        for (std::size_t i = 0; i < bgrx.size(); i += 4)
            for (int c = 0; c < 3; ++c)
                bgrx[i + c] = static_cast<std::uint8_t>(std::min(255.0, std::floor(bgrx[i + c] * gain + 0.5)));
    };
    if (it != cache_.end()) return it->second;
    std::vector<std::vector<std::uint8_t>> frames;
    if (f == kMJPG && !canned_.empty()) {
        frames = canned_;
    } else if (f == kMJPG) {
        JpegEncoder &enc = *enc_;
        std::vector<std::uint8_t> card;
        for (int k = 0; k < opt_.frames; ++k) {
            std::vector<std::uint8_t> jpeg;
            if (enc.ok()) {
                fake_test_card(w, h, k, opt_.frames, card);
                lit(card);
                enc.encode_bgrx(card.data(), w, h, opt_.jpeg_quality, jpeg);
            }
            if (jpeg.empty()) jpeg = {0xFF, 0xD8, 0xFF, 0xD9};
            frames.push_back(std::move(jpeg));
        }
    } else {
        std::vector<std::uint8_t> card;
        for (int k = 0; k < opt_.frames; ++k) {
            fake_test_card(w, h, k, opt_.frames, card);
            lit(card);
            std::vector<std::uint8_t> yuyv(static_cast<std::size_t>(w) * h * 2);
            for (int y = 0; y < h; ++y) {
                const std::uint8_t *s = card.data() + static_cast<std::size_t>(y) * w * 4;
                std::uint8_t *d = yuyv.data() + static_cast<std::size_t>(y) * w * 2;
                for (int x = 0; x + 1 < w; x += 2, s += 8, d += 4) {
                    int y0, u0, v0, y1, u1, v1;
                    rgb_to_yuv601(s[2], s[1], s[0], y0, u0, v0);
                    rgb_to_yuv601(s[6], s[5], s[4], y1, u1, v1);
                    d[0] = static_cast<std::uint8_t>(y0);
                    d[1] = static_cast<std::uint8_t>((u0 + u1) / 2);
                    d[2] = static_cast<std::uint8_t>(y1);
                    d[3] = static_cast<std::uint8_t>((v0 + v1) / 2);
                }
            }
            frames.push_back(std::move(yuyv));
        }
    }
    return cache_.emplace(key(f, w, h, gain_q), std::move(frames)).first->second;
}

void FakeCamera::produce(std::int64_t now)
{
    ++produced_;
    const std::uint32_t seq = seq_++;
    if (skip_every_ > 0 && produced_ % static_cast<std::uint64_t>(skip_every_) == 0) ++seq_; /* a lost frame */
    /* a frame goes to the oldest buffer queued before its time; none: the frame is lost (as the driver does) */
    if (queued_.empty() || queued_.front().second > now) return;
    const int i = queued_.front().first;
    queued_.pop_front();
    Buf &b = bufs_[static_cast<std::size_t>(i)];
    const auto &frames = frames_for(pf_, w_, h_, gain_q_now());
    const auto &src = frames[static_cast<std::size_t>(produced_ - 1) % frames.size()];
    std::size_t n = std::min(src.size(), b.mem.size());
    std::memcpy(b.mem.data(), src.data(), n);
    if (autofocus_ && hunt_left_ > 0 && pf_ == kMJPG) { /* the focus hunting: every other frame's size jumps (zeros after EOI) */
        const std::size_t extra = (produced_ % 2) ? n / 3 : 0;
        const std::size_t pad = std::min(extra, b.mem.size() - n);
        std::memset(b.mem.data() + n, 0, pad);
        n += pad;
        if (hunt_left_ < 1000000) --hunt_left_;
    }
    b.bytes = static_cast<std::uint32_t>(n);
    b.seq = seq;
    b.ts_us = now;
    b.flags = (error_every_ > 0 && produced_ % static_cast<std::uint64_t>(error_every_) == 0) ? V4L2_BUF_FLAG_ERROR : 0;
    b.queued = false;
    b.done = true;
    done_.push_back(i);
}

void FakeCamera::advance(std::int64_t now)
{
    if (!streaming_ || unplugged_) return;
    if (!opt_.realtime) {
        if (done_.empty() && !queued_.empty() && now >= next_due_us_) produce(now);
        return;
    }
    const std::int64_t period = 1000000 / std::max(1, pace_fps());
    if (now - next_due_us_ > 1000000) { /* a long stall (debugger, suspend): skip ahead */
        const std::int64_t missed = (now - next_due_us_) / period;
        seq_ += static_cast<std::uint32_t>(missed);
        next_due_us_ += missed * period;
    }
    while (next_due_us_ <= now) {
        produce(next_due_us_);
        next_due_us_ += period;
    }
}

int FakeCamera::poll_in(int fd, int timeout_ms)
{
    const std::int64_t deadline = mono_us() + static_cast<std::int64_t>(std::max(0, timeout_ms)) * 1000;
    for (;;) {
        std::int64_t wake;
        {
            std::lock_guard<std::mutex> lock(m_);
            if (fd != fd_ || fd_ < 0) return fail(EBADF);
            if (unplugged_) return POLLERR | POLLHUP; /* uvcvideo after a disconnect */
            if (!streaming_) return POLLERR;          /* vb2: poll while not streaming */
            if (eio_) return POLLIN;                  /* DQBUF fails with EIO */
            const std::int64_t now = mono_us();
            advance(now);
            if (!done_.empty()) return POLLIN;
            if (now >= deadline) return 0;
            wake = opt_.realtime ? std::min(deadline, next_due_us_) : std::min(deadline, std::max(now + 2000, next_due_us_));
        }
        const std::int64_t now = mono_us();
        std::this_thread::sleep_for(std::chrono::microseconds(std::max<std::int64_t>(100, wake - now)));
    }
}

void *FakeCamera::map(std::size_t len, int fd, off_t offset)
{
    std::lock_guard<std::mutex> lock(m_);
    if (fd != fd_ || fd_ < 0 || offset % kOffsetStep != 0) {
        errno = EINVAL;
        return nullptr;
    }
    const std::size_t i = static_cast<std::size_t>(offset / kOffsetStep);
    if (i >= bufs_.size() || len > bufs_[i].mem.size()) {
        errno = EINVAL;
        return nullptr;
    }
    return bufs_[i].mem.data();
}

int FakeCamera::unmap(void *addr, std::size_t len)
{
    (void)len;
    return addr ? 0 : fail(EINVAL);
}

int FakeCamera::ioctl(int fd, unsigned long req, void *arg)
{
    std::lock_guard<std::mutex> lock(m_);
    const bool probe = probe_open_ && fd == kFakeFd + opt_.index + kProbeFd;
    if (!probe && (fd != fd_ || fd_ < 0)) return fail(EBADF);
    if (unplugged_) return fail(ENODEV);
    if (probe && req != VIDIOC_QUERYCAP && req != VIDIOC_ENUM_FMT && req != VIDIOC_ENUM_FRAMESIZES &&
        req != VIDIOC_ENUM_FRAMEINTERVALS && req != VIDIOC_G_CTRL && req != VIDIOC_QUERYCTRL && req != VIDIOC_QUERYMENU)
        return fail(EBUSY);
    switch (req) {
    case VIDIOC_QUERYCAP: {
        auto *c = static_cast<struct v4l2_capability *>(arg);
        std::memset(c, 0, sizeof *c);
        copy_name(c->driver, sizeof c->driver, "uvcvideo");
        copy_name(c->card, sizeof c->card, (opt_.card_name.empty() ? id_.product : opt_.card_name).c_str());
        copy_name(c->bus_info, sizeof c->bus_info, "fake:usb-1.2");
        c->version = 0x060c00;
        c->device_caps = V4L2_CAP_VIDEO_CAPTURE | V4L2_CAP_STREAMING;
        c->capabilities = c->device_caps | V4L2_CAP_DEVICE_CAPS;
        return 0;
    }
    case VIDIOC_ENUM_FMT: {
        auto *f = static_cast<struct v4l2_fmtdesc *>(arg);
        if (f->type != V4L2_BUF_TYPE_VIDEO_CAPTURE) return fail(EINVAL);
        std::vector<std::uint32_t> fmts;
        for (const CamMode &m : modes_)
            if (std::find(fmts.begin(), fmts.end(), m.fourcc) == fmts.end()) fmts.push_back(m.fourcc);
        if (f->index >= fmts.size()) return fail(EINVAL);
        f->pixelformat = fmts[f->index];
        f->flags = f->pixelformat == kMJPG ? V4L2_FMT_FLAG_COMPRESSED : 0;
        copy_name(f->description, sizeof f->description, f->pixelformat == kMJPG ? "Motion-JPEG" : "YUYV 4:2:2");
        return 0;
    }
    case VIDIOC_ENUM_FRAMESIZES: {
        auto *s = static_cast<struct v4l2_frmsizeenum *>(arg);
        std::uint32_t n = 0;
        for (const CamMode &m : modes_) {
            if (m.fourcc != s->pixel_format) continue;
            if (n++ == s->index) {
                s->type = V4L2_FRMSIZE_TYPE_DISCRETE;
                s->discrete.width = static_cast<std::uint32_t>(m.w);
                s->discrete.height = static_cast<std::uint32_t>(m.h);
                return 0;
            }
        }
        return fail(EINVAL);
    }
    case VIDIOC_ENUM_FRAMEINTERVALS: {
        auto *iv = static_cast<struct v4l2_frmivalenum *>(arg);
        for (const CamMode &m : modes_) {
            if (m.fourcc != iv->pixel_format || m.w != static_cast<int>(iv->width) || m.h != static_cast<int>(iv->height))
                continue;
            if (iv->index >= m.fps.size()) return fail(EINVAL);
            iv->type = V4L2_FRMIVAL_TYPE_DISCRETE;
            iv->discrete.numerator = 1;
            iv->discrete.denominator = static_cast<std::uint32_t>(m.fps[iv->index]);
            return 0;
        }
        return fail(EINVAL);
    }
    case VIDIOC_G_FMT:
    case VIDIOC_S_FMT:
    case VIDIOC_TRY_FMT: {
        auto *f = static_cast<struct v4l2_format *>(arg);
        if (f->type != V4L2_BUF_TYPE_VIDEO_CAPTURE) return fail(EINVAL);
        if (req == VIDIOC_G_FMT) {
            if (!pf_) return fail(EINVAL);
        } else {
            if (req == VIDIOC_S_FMT && (busy_ || streaming_ || !bufs_.empty())) return fail(EBUSY);
            /* as uvcvideo: the nearest listed size of that format (the first format when it is not listed) */
            const CamMode *best = nullptr;
            for (const CamMode &m : modes_) {
                if (m.fourcc != f->fmt.pix.pixelformat) continue;
                if (!best || std::abs(m.w - static_cast<int>(f->fmt.pix.width)) + std::abs(m.h - static_cast<int>(f->fmt.pix.height)) <
                                 std::abs(best->w - static_cast<int>(f->fmt.pix.width)) + std::abs(best->h - static_cast<int>(f->fmt.pix.height)))
                    best = &m;
            }
            if (!best) best = &modes_.front();
            if (req == VIDIOC_TRY_FMT) {
                f->fmt.pix.pixelformat = best->fourcc;
                f->fmt.pix.width = static_cast<std::uint32_t>(best->w);
                f->fmt.pix.height = static_cast<std::uint32_t>(best->h);
                return 0;
            }
            pf_ = best->fourcc;
            w_ = best->w;
            h_ = best->h;
            fps_ = best->fps.empty() ? 30 : best->fps.back();
            for (int f2 : best->fps)
                if (f2 == 30) fps_ = 30;
        }
        f->fmt.pix.pixelformat = pf_;
        f->fmt.pix.width = static_cast<std::uint32_t>(w_);
        f->fmt.pix.height = static_cast<std::uint32_t>(h_);
        f->fmt.pix.field = V4L2_FIELD_NONE;
        f->fmt.pix.bytesperline = pf_ == kYUYV ? static_cast<std::uint32_t>(w_ * 2) : 0;
        f->fmt.pix.sizeimage = static_cast<std::uint32_t>(buf_size());
        f->fmt.pix.colorspace = V4L2_COLORSPACE_SRGB;
        return 0;
    }
    case VIDIOC_S_PARM:
    case VIDIOC_G_PARM: {
        auto *p = static_cast<struct v4l2_streamparm *>(arg);
        if (p->type != V4L2_BUF_TYPE_VIDEO_CAPTURE) return fail(EINVAL);
        if (req == VIDIOC_S_PARM) {
            const int want = interval_fps(p->parm.capture.timeperframe.numerator, p->parm.capture.timeperframe.denominator);
            for (const CamMode &m : modes_)
                if (m.fourcc == pf_ && m.w == w_ && m.h == h_)
                    for (int f2 : m.fps)
                        if (f2 == want) fps_ = want;
        }
        p->parm.capture.capability = V4L2_CAP_TIMEPERFRAME;
        p->parm.capture.timeperframe.numerator = 1;
        p->parm.capture.timeperframe.denominator = static_cast<std::uint32_t>(fps_);
        return 0;
    }
    case VIDIOC_QUERYMENU: {
        auto *m = static_cast<struct v4l2_querymenu *>(arg);
        if (auto xi = xctl_.find(m->id); xi != xctl_.end()) {
            const XCtl &x = xi->second;
            if (x.type != V4L2_CTRL_TYPE_MENU || static_cast<int>(m->index) < x.min || static_cast<int>(m->index) > x.max ||
                m->index >= x.menu.size())
                return fail(EINVAL);
            copy_name(m->name, sizeof m->name, x.menu[m->index].c_str());
            return 0;
        }
        if (m->id == kCidPowerLineFrequency && opt_.power) {
            const int top = opt_.power_auto ? 3 : 2;
            if (m->index > static_cast<std::uint32_t>(top)) return fail(EINVAL);
            static const char *const names[] = {"Disabled", "50 Hz", "60 Hz", "Auto"};
            copy_name(m->name, sizeof m->name, names[m->index]);
            return 0;
        }
        if (m->id != kCidExposureAuto || !exposure_ || (m->index != 1 && m->index != 3)) return fail(EINVAL);
        copy_name(m->name, sizeof m->name, m->index == 1 ? "Manual Mode" : "Aperture Priority Mode");
        return 0;
    }
    case VIDIOC_QUERYCTRL: {
        auto *q = static_cast<struct v4l2_queryctrl *>(arg);
        if (q->id & V4L2_CTRL_FLAG_NEXT_CTRL) { /* 0.6.0: the enumeration, as uvcvideo answers it: the next control by id */
            const std::uint32_t base = q->id & ~(V4L2_CTRL_FLAG_NEXT_CTRL | V4L2_CTRL_FLAG_NEXT_COMPOUND);
            std::uint32_t next = 0;
            for (std::uint32_t id : listed_ids())
                if (id > base) {
                    next = id;
                    break;
                }
            if (!next) return fail(EINVAL);
            q->id = next;
        }
        if (auto xi = xctl_.find(q->id); xi != xctl_.end()) {
            const XCtl &x = xi->second;
            const std::uint32_t id = q->id;
            std::memset(q, 0, sizeof *q);
            q->id = id;
            q->type = x.type;
            copy_name(q->name, sizeof q->name, x.name.c_str());
            q->minimum = x.min;
            q->maximum = x.max;
            q->step = static_cast<std::uint32_t>(x.step);
            q->default_value = x.def;
            q->flags = x.flags;
            if (x_inactive(x)) q->flags |= V4L2_CTRL_FLAG_INACTIVE;
            return 0;
        }
        if ((opt_.wb && (q->id == kCidWhiteBalanceTemperature || (q->id == kCidAutoWhiteBalance && !opt_.wb_no_auto))) ||
            (opt_.zoom && q->id == kCidZoomAbsolute) || (opt_.power && q->id == kCidPowerLineFrequency)) {
            const std::uint32_t id = q->id;
            std::memset(q, 0, sizeof *q);
            q->id = id;
            q->step = 1;
            if (id == kCidAutoWhiteBalance) {
                q->type = V4L2_CTRL_TYPE_BOOLEAN;
                copy_name(q->name, sizeof q->name, "White Balance, Automatic");
                q->maximum = 1;
                q->default_value = 1;
            } else if (id == kCidWhiteBalanceTemperature) {
                q->type = V4L2_CTRL_TYPE_INTEGER;
                copy_name(q->name, sizeof q->name, "White Balance Temperature");
                q->minimum = opt_.wb_min;
                q->maximum = opt_.wb_max;
                q->step = 100;
                q->default_value = 4600;
                if (wb_auto_ != 0 && !opt_.wb_no_auto) q->flags |= V4L2_CTRL_FLAG_INACTIVE;
            } else if (id == kCidZoomAbsolute) {
                q->type = V4L2_CTRL_TYPE_INTEGER;
                copy_name(q->name, sizeof q->name, "Zoom, Absolute");
                q->minimum = 100;
                q->maximum = 400;
                q->default_value = 100;
            } else {
                q->type = V4L2_CTRL_TYPE_MENU;
                copy_name(q->name, sizeof q->name, "Power Line Frequency");
                q->minimum = 0;
                q->maximum = opt_.power_auto ? 3 : 2;
                q->default_value = 1;
            }
            return 0;
        }
        if (exposure_ && (q->id == kCidExposureAuto || q->id == kCidExposureAbsolute)) {
            const std::uint32_t id = q->id;
            std::memset(q, 0, sizeof *q);
            q->id = id;
            if (id == kCidExposureAuto) {
                q->type = V4L2_CTRL_TYPE_MENU;
                copy_name(q->name, sizeof q->name, "Auto Exposure");
                q->minimum = 0;
                q->maximum = 3;
                q->step = 1;
                q->default_value = 3;
            } else {
                q->type = V4L2_CTRL_TYPE_INTEGER;
                copy_name(q->name, sizeof q->name, "Exposure Time, Absolute");
                q->minimum = 50;
                q->maximum = 10000;
                q->step = 1;
                q->default_value = 166;
                if (exp_auto_ != 1) q->flags |= V4L2_CTRL_FLAG_INACTIVE;
            }
            return 0;
        }
        if (exposure_ && !opt_.no_gain && q->id == kCidGain) {
            std::memset(q, 0, sizeof *q);
            q->id = kCidGain;
            q->type = V4L2_CTRL_TYPE_INTEGER;
            copy_name(q->name, sizeof q->name, "Gain");
            q->minimum = 0;
            q->maximum = 128;
            q->step = 1;
            q->default_value = 64;
            if (exp_auto_ != 1) q->flags |= V4L2_CTRL_FLAG_INACTIVE;
            return 0;
        }
        if (autofocus_ && q->id == kCidFocusAuto) {
            std::memset(q, 0, sizeof *q);
            q->id = kCidFocusAuto;
            q->type = V4L2_CTRL_TYPE_BOOLEAN;
            copy_name(q->name, sizeof q->name, "Focus, Automatic Continuous");
            q->minimum = 0;
            q->maximum = 1;
            q->step = 1;
            q->default_value = 1;
            return 0;
        }
        if (q->id != kCidExposureAutoPriority || ctrl_ == FakeCtrl::Absent) return fail(EINVAL);
        const std::uint32_t id = q->id;
        std::memset(q, 0, sizeof *q);
        q->id = id;
        q->type = V4L2_CTRL_TYPE_BOOLEAN;
        copy_name(q->name, sizeof q->name, "Exposure, Dynamic Framerate");
        q->minimum = 0;
        q->maximum = 1;
        q->step = 1;
        q->default_value = 0;
        if (ctrl_ == FakeCtrl::Inactive) q->flags |= V4L2_CTRL_FLAG_INACTIVE;
        if (ctrl_ == FakeCtrl::ReadOnly) q->flags |= V4L2_CTRL_FLAG_READ_ONLY;
        return 0;
    }
    case VIDIOC_G_CTRL:
    case VIDIOC_S_CTRL: {
        auto *c = static_cast<struct v4l2_control *>(arg);
        if ((opt_.wb && (c->id == kCidWhiteBalanceTemperature || (c->id == kCidAutoWhiteBalance && !opt_.wb_no_auto))) ||
            (opt_.zoom && c->id == kCidZoomAbsolute) || (opt_.power && c->id == kCidPowerLineFrequency)) {
            int &v = c->id == kCidAutoWhiteBalance ? wb_auto_ : c->id == kCidWhiteBalanceTemperature ? wb_temp_
                     : c->id == kCidZoomAbsolute ? zoom_ : power_;
            if (req == VIDIOC_G_CTRL) {
                c->value = v;
                return 0;
            }
            if (probe) return fail(EBUSY);
            if (c->id == kCidWhiteBalanceTemperature && wb_auto_ != 0 && !opt_.wb_no_auto) return fail(EACCES); /* inactive in automatic */
            const int lo = c->id == kCidWhiteBalanceTemperature ? opt_.wb_min : c->id == kCidZoomAbsolute ? 100 : 0;
            const int hi = c->id == kCidWhiteBalanceTemperature ? opt_.wb_max : c->id == kCidZoomAbsolute ? 400
                           : c->id == kCidAutoWhiteBalance ? 1 : (opt_.power_auto ? 3 : 2);
            if (c->value < lo || c->value > hi) return fail(ERANGE);
            v = c->value;
            ctl_hist_.emplace_back(c->id, c->value);
            return 0;
        }
        if (c->id == 0x009a0922 && req == VIDIOC_G_CTRL && opt_.orientation >= 0) { /* V4L2_CID_CAMERA_ORIENTATION */
            c->value = opt_.orientation;
            return 0;
        }
        if (c->id == kCidGain && exposure_ && !opt_.no_gain) {
            if (req == VIDIOC_G_CTRL) {
                c->value = gain_;
                return 0;
            }
            if (exp_auto_ != 1) return fail(EACCES); /* inactive in aperture priority */
            if (c->value < 0 || c->value > 128) return fail(ERANGE);
            gain_ = c->value;
            gain_hist_.push_back(c->value);
            exp_writes_.fetch_add(1);
            return 0;
        }
        if (auto xi = xctl_.find(c->id); xi != xctl_.end()) { /* 0.6.0: the other controls */
            const XCtl &x = xi->second;
            if (x.flags & V4L2_CTRL_FLAG_DISABLED) return fail(EINVAL);
            if (req == VIDIOC_G_CTRL) {
                if (x.flags & V4L2_CTRL_FLAG_WRITE_ONLY) return fail(EACCES);
                c->value = xval_[c->id];
                return 0;
            }
            if (probe) return fail(EBUSY);
            if (x.flags & V4L2_CTRL_FLAG_READ_ONLY) return fail(EACCES);
            if (x_inactive(x)) return fail(EACCES); /* inactive while its automatic switch is on */
            if (x.type == V4L2_CTRL_TYPE_BUTTON) return 0;
            if (c->value < x.min || c->value > x.max) return fail(ERANGE);
            if (x.type == V4L2_CTRL_TYPE_MENU && static_cast<std::size_t>(c->value) >= x.menu.size()) return fail(EINVAL);
            xval_[c->id] = c->value;
            ctl_hist_.emplace_back(c->id, c->value);
            return 0;
        }
        if (c->id == kCidExposureAuto || c->id == kCidExposureAbsolute || c->id == kCidFocusAuto) {
            const bool is_focus = c->id == kCidFocusAuto;
            if (is_focus ? !autofocus_ : !exposure_) return fail(EINVAL);
            int &v = is_focus ? focus_auto_ : (c->id == kCidExposureAuto ? exp_auto_ : exp_abs_);
            if (req == VIDIOC_G_CTRL) {
                c->value = v;
                return 0;
            }
            if (c->id == kCidExposureAuto && c->value != 1 && c->value != 3) return fail(EINVAL);
            if (c->id == kCidExposureAbsolute && exp_auto_ != 1) return fail(EACCES); /* inactive in aperture priority */
            if (c->id == kCidExposureAbsolute && (c->value < 50 || c->value > 10000)) return fail(ERANGE);
            v = c->value;
            if (c->id == kCidExposureAbsolute) abs_hist_.push_back(c->value);
            exp_writes_.fetch_add(1);
            return 0;
        }
        if (c->id != kCidExposureAutoPriority || ctrl_ == FakeCtrl::Absent) return fail(EINVAL);
        if (req == VIDIOC_G_CTRL) {
            c->value = ctrl_value_;
            return 0;
        }
        if (ctrl_ == FakeCtrl::ReadOnly) return fail(EACCES);
        if (c->value < 0 || c->value > 1) return fail(ERANGE);
        ctrl_value_ = c->value;
        ctrl_sets_.fetch_add(1);
        return 0;
    }
    case VIDIOC_REQBUFS: {
        auto *r = static_cast<struct v4l2_requestbuffers *>(arg);
        if (r->type != V4L2_BUF_TYPE_VIDEO_CAPTURE || r->memory != V4L2_MEMORY_MMAP) return fail(EINVAL);
        if (streaming_) return fail(EBUSY);
        if (busy_) return fail(EBUSY);
        bufs_.clear();
        queued_.clear();
        done_.clear();
        const std::uint32_t n = std::min<std::uint32_t>(r->count, kMaxBufs);
        for (std::uint32_t i = 0; i < n; ++i) {
            Buf b;
            b.mem.assign(buf_size(), 0);
            bufs_.push_back(std::move(b));
        }
        r->count = n;
        return 0;
    }
    case VIDIOC_QUERYBUF:
    case VIDIOC_QBUF:
    case VIDIOC_DQBUF: {
        auto *b = static_cast<struct v4l2_buffer *>(arg);
        if (b->type != V4L2_BUF_TYPE_VIDEO_CAPTURE || b->memory != V4L2_MEMORY_MMAP) return fail(EINVAL);
        if (req == VIDIOC_DQBUF) {
            if (!streaming_) return fail(EINVAL);
            if (eio_) return fail(EIO);
            advance(mono_us());
            if (done_.empty()) return fail(EAGAIN);
            const int i = done_.front();
            done_.pop_front();
            Buf &x = bufs_[static_cast<std::size_t>(i)];
            x.done = false;
            b->index = static_cast<std::uint32_t>(i);
            b->bytesused = x.bytes;
            b->sequence = x.seq;
            b->flags = x.flags | V4L2_BUF_FLAG_TIMESTAMP_MONOTONIC;
            b->field = V4L2_FIELD_NONE;
            b->timestamp.tv_sec = static_cast<time_t>(x.ts_us / 1000000);
            b->timestamp.tv_usec = static_cast<suseconds_t>(x.ts_us % 1000000);
            b->length = static_cast<std::uint32_t>(x.mem.size());
            return 0;
        }
        if (b->index >= bufs_.size()) return fail(EINVAL);
        Buf &x = bufs_[b->index];
        if (req == VIDIOC_QUERYBUF) {
            b->length = static_cast<std::uint32_t>(x.mem.size());
            b->m.offset = static_cast<std::uint32_t>(b->index * kOffsetStep);
            b->flags = (x.queued ? V4L2_BUF_FLAG_QUEUED : 0) | (x.done ? V4L2_BUF_FLAG_DONE : 0);
            return 0;
        }
        if (x.queued || x.done) return fail(EINVAL);
        x.queued = true;
        queued_.emplace_back(static_cast<int>(b->index), mono_us());
        return 0;
    }
    case VIDIOC_STREAMON: {
        if (bufs_.empty() || !pf_) return fail(EINVAL);
        if (busy_) return fail(EBUSY);
        if (opt_.refuse_area > 0 && static_cast<long>(w_) * h_ > opt_.refuse_area)
            return fail(opt_.refuse_errno ? opt_.refuse_errno : ENOSPC);
        if (!streaming_) {
            hunt_left_ = opt_.focus_hunt_frames;
            frames_for(pf_, w_, h_, gain_q_now()); /* made (encoded) now, not inside the first frame's time slot */
            streaming_ = true;
            streamons_.fetch_add(1);
            std::int64_t first = opt_.realtime ? 1000000 / std::max(1, pace_fps()) : 0;
            if (opt_.start_delay_ms > 0) first = static_cast<std::int64_t>(opt_.start_delay_ms) * 1000;
            if (replugged_ && opt_.restart_delay_ms > 0) first = static_cast<std::int64_t>(opt_.restart_delay_ms) * 1000;
            replugged_ = false;
            next_due_us_ = mono_us() + first;
        }
        return 0;
    }
    case VIDIOC_STREAMOFF: {
        streaming_ = false;
        for (Buf &x : bufs_) x.queued = x.done = false;
        queued_.clear();
        done_.clear();
        return 0;
    }
    default: return fail(ENOTTY);
    }
}

} // namespace vhs
