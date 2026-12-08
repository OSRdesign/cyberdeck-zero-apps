/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas: BlueZ over sd-bus, loaded at run time. The few sd-bus types are declared here as the C ABI of libsystemd.so.0
 * has them (sd_bus_error is public and stable), so no systemd header is needed to build. The pattern of Mesh Hop's
 * bluez_backend.cpp, cut down to what a listener needs (see bluez_backend.hpp).
 */
#include "bluez_backend.hpp"

#include "lns.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <deque>
#include <dlfcn.h>
#include <list>
#include <map>
#include <set>
#include <type_traits>

namespace atlas {
namespace ble {

namespace sd {
struct bus;
struct message;
struct slot;
struct error {
    const char *name;
    const char *message;
    int need_free;
};
using handler = int (*)(message *, void *, error *);
} // namespace sd

namespace {

constexpr const char *kBluez = "org.bluez";
constexpr const char *kObjMgr = "org.freedesktop.DBus.ObjectManager";
constexpr const char *kDevice = "org.bluez.Device1";
constexpr const char *kAdapter = "org.bluez.Adapter1";
constexpr const char *kChr = "org.bluez.GattCharacteristic1";
constexpr const char *kSvc = "org.bluez.GattService1";
constexpr std::uint64_t kSec = 1000000;   /* microseconds */
/* NavLink (docs/NAVLINK.md 4.1): the service of a T114, its RX characteristic (written) and TX characteristic (notified) */
constexpr const char *kNavSvc = "62d85b40-fb67-4348-9685-fee25e6a0001";
constexpr const char *kNavRx = "62d85b40-fb67-4348-9685-fee25e6a0002";
constexpr const char *kNavTx = "62d85b40-fb67-4348-9685-fee25e6a0003";

struct Api {
    void *lib = nullptr;
    int (*open_system)(sd::bus **) = nullptr;
    sd::bus *(*flush_close_unref)(sd::bus *) = nullptr;
    int (*process)(sd::bus *, sd::message **) = nullptr;
    int (*flush)(sd::bus *) = nullptr;
    int (*call_async)(sd::bus *, sd::slot **, sd::message *, sd::handler, void *, std::uint64_t) = nullptr;
    int (*add_match)(sd::bus *, sd::slot **, const char *, sd::handler, void *) = nullptr;
    sd::slot *(*slot_unref)(sd::slot *) = nullptr;
    int (*new_method_call)(sd::bus *, sd::message **, const char *, const char *, const char *, const char *) = nullptr;
    sd::message *(*msg_unref)(sd::message *) = nullptr;
    int (*append_basic)(sd::message *, char, const void *) = nullptr;
    int (*append_array)(sd::message *, char, const void *, size_t) = nullptr;
    int (*open_container)(sd::message *, char, const char *) = nullptr;
    int (*close_container)(sd::message *) = nullptr;
    int (*read_basic)(sd::message *, char, void *) = nullptr;
    int (*read_array)(sd::message *, char, const void **, size_t *) = nullptr;
    int (*enter_container)(sd::message *, char, const char *) = nullptr;
    int (*exit_container)(sd::message *) = nullptr;
    int (*skip)(sd::message *, const char *) = nullptr;
    int (*peek_type)(sd::message *, char *, const char **) = nullptr;
    int (*is_method_error)(sd::message *, const char *) = nullptr;
    const sd::error *(*get_error)(sd::message *) = nullptr;
    const char *(*get_path)(sd::message *) = nullptr;

    bool load(std::string &why)
    {
        if (lib) return true;
        lib = ::dlopen("libsystemd.so.0", RTLD_NOW | RTLD_LOCAL);
        if (!lib) {
            const char *e = ::dlerror();
            why = std::string("libsystemd.so.0 is missing (") + (e ? e : "dlopen failed") + ")";
            return false;
        }
        bool ok = true;
        auto sym = [&](auto &fn, const char *name) {
            void *p = ::dlsym(lib, name);
            if (!p) ok = false;
            fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(p);
        };
        sym(open_system, "sd_bus_open_system");
        sym(flush_close_unref, "sd_bus_flush_close_unref");
        sym(process, "sd_bus_process");
        sym(flush, "sd_bus_flush");
        sym(call_async, "sd_bus_call_async");
        sym(add_match, "sd_bus_add_match");
        sym(slot_unref, "sd_bus_slot_unref");
        sym(new_method_call, "sd_bus_message_new_method_call");
        sym(msg_unref, "sd_bus_message_unref");
        sym(append_basic, "sd_bus_message_append_basic");
        sym(append_array, "sd_bus_message_append_array");
        sym(open_container, "sd_bus_message_open_container");
        sym(close_container, "sd_bus_message_close_container");
        sym(read_basic, "sd_bus_message_read_basic");
        sym(read_array, "sd_bus_message_read_array");
        sym(enter_container, "sd_bus_message_enter_container");
        sym(exit_container, "sd_bus_message_exit_container");
        sym(skip, "sd_bus_message_skip");
        sym(peek_type, "sd_bus_message_peek_type");
        sym(is_method_error, "sd_bus_message_is_method_error");
        sym(get_error, "sd_bus_message_get_error");
        sym(get_path, "sd_bus_message_get_path");
        if (!ok) {
            ::dlclose(lib);
            lib = nullptr;
            why = "libsystemd.so.0 lacks sd-bus functions (too old)";
        }
        return ok;
    }
    ~Api()
    {
        if (lib) ::dlclose(lib);
    }
};

/* One value of an a{sv} dictionary, the types BlueZ uses for the properties read here. */
struct Val {
    std::string sig, s;
    std::int64_t i = 0;
    std::vector<std::string> as;
    Bytes ay;
};
using Props = std::map<std::string, Val>;

std::string lower(std::string s)
{
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

} // namespace

struct BluezBackend::Impl {
    enum class Op { Objects, Ignore, Connect, GattObjects, NotifyMain, NotifyOpt, Read, NavObjects, NavNotify, NavPut };
    struct Call {
        Impl *self = nullptr;
        Op op = Op::Ignore;
        std::string address, path;
        std::uint16_t chr = 0;
        std::uint32_t seq = 0;
        bool done = false;
        bool last = false;   /* NavPut: the last piece of its frame */
    };
    struct Svc {
        std::string uuid, device;
    };
    struct Chr {
        std::string uuid, service;
        int mtu = 0;         /* the characteristic's MTU property (BlueZ 5.62 and later), 0 when it did not say */
    };
    struct Piece {
        Bytes data;
        bool last = false;
    };

    Api api;
    sd::bus *bus = nullptr;
    std::vector<sd::slot *> slots;
    bool ready = false, powered = false;
    std::string adapter, error;
    std::map<std::string, BleDevice> devs;     /* by object path */
    std::map<std::string, Svc> svcs;
    std::map<std::string, Chr> chrs;
    std::vector<BleEvent> out;
    std::list<std::unique_ptr<Call>> calls;

    std::string gatt_dev;
    std::map<std::string, std::uint16_t> notifying;   /* characteristic path -> its short UUID, while notifications are on */
    std::uint32_t gatt_seq = 0;

    /* NavLink: the device, its two characteristics, whether the notifications are on, the pieces waiting to be written */
    std::string nl_dev, nl_tx, nl_rx;
    int nl_mtu = 23;
    bool nl_on = false, nl_busy = false;
    std::uint32_t nl_seq = 0;
    std::deque<Piece> nl_queue;

    std::function<void(const std::string &)> log;

    void say(const std::string &line) const
    {
        if (log) log("bluez: " + line);
    }
    void emit(BleEvent e) { out.push_back(std::move(e)); }
    void emit(BleEvent::Kind k, const std::string &addr, bool ok, const std::string &err = "")
    {
        BleEvent e;
        e.kind = k;
        e.address = addr;
        e.ok = ok;
        e.error = err;
        out.push_back(std::move(e));
    }

    /* ---------------------------------------------------------------- reading messages */

    bool read_props(sd::message *m, Props &p)
    {
        if (api.enter_container(m, 'a', "{sv}") <= 0) return false;
        while (api.enter_container(m, 'e', "sv") > 0) {
            const char *key = nullptr;
            if (api.read_basic(m, 's', &key) <= 0 || !key) return false;
            char t = 0;
            const char *contents = nullptr;
            if (api.peek_type(m, &t, &contents) <= 0 || t != 'v' || !contents) return false;
            Val v;
            v.sig = contents;
            if (api.enter_container(m, 'v', contents) <= 0) return false;
            const std::string c = contents;
            if (c == "s" || c == "o" || c == "g") {
                const char *s = nullptr;
                if (api.read_basic(m, c[0], &s) > 0 && s) v.s = s;
            } else if (c == "b" || c == "i") {
                int x = 0;
                api.read_basic(m, c[0], &x);
                v.i = x;
            } else if (c == "n") {
                std::int16_t x = 0;
                api.read_basic(m, 'n', &x);
                v.i = x;
            } else if (c == "q") {
                std::uint16_t x = 0;
                api.read_basic(m, 'q', &x);
                v.i = x;
            } else if (c == "u") {
                std::uint32_t x = 0;
                api.read_basic(m, 'u', &x);
                v.i = x;
            } else if (c == "y") {
                std::uint8_t x = 0;
                api.read_basic(m, 'y', &x);
                v.i = x;
            } else if (c == "as" || c == "ao") {
                if (api.enter_container(m, 'a', c.c_str() + 1) > 0) {
                    const char *s = nullptr;
                    while (api.read_basic(m, c[1], &s) > 0)
                        if (s) v.as.emplace_back(s);
                    api.exit_container(m);
                }
            } else if (c == "ay") {
                const void *ptr = nullptr;
                size_t n = 0;
                if (api.read_array(m, 'y', &ptr, &n) >= 0 && ptr)
                    v.ay.assign(static_cast<const std::uint8_t *>(ptr), static_cast<const std::uint8_t *>(ptr) + n);
            } else {
                api.skip(m, contents);
            }
            api.exit_container(m);   /* v */
            api.exit_container(m);   /* e */
            p[key] = std::move(v);
        }
        api.exit_container(m);       /* a */
        return true;
    }

    static bool flag(const Props &p, const char *k, bool &o)
    {
        auto it = p.find(k);
        if (it == p.end()) return false;
        o = it->second.i != 0;
        return true;
    }

    void apply_device(BleDevice &d, const std::string &path, const Props &p, bool *conn_changed, bool *res_changed)
    {
        d.path = path;
        if (auto it = p.find("Address"); it != p.end()) d.address = it->second.s;
        if (d.address.empty()) d.address = address_from_path(path);
        if (auto it = p.find("Name"); it != p.end()) d.name = it->second.s;
        if (auto it = p.find("Alias"); it != p.end() && d.name.empty()) {
            std::string dashed = d.address;
            std::replace(dashed.begin(), dashed.end(), ':', '-');
            if (it->second.s != dashed && it->second.s != d.address) d.name = it->second.s;
        }
        if (auto it = p.find("UUIDs"); it != p.end()) {
            d.lns = false;
            for (const std::string &u : it->second.as)
                if (lns::uuid_is(u, lns::kServiceLns)) d.lns = true;
        }
        flag(p, "Paired", d.paired);
        flag(p, "Bonded", d.bonded);
        bool v = false;
        if (flag(p, "Connected", v)) {
            if (conn_changed) *conn_changed = v != d.connected;
            d.connected = v;
            if (!v) d.services_resolved = false;
        }
        if (flag(p, "ServicesResolved", v)) {
            if (res_changed) *res_changed = v != d.services_resolved;
            d.services_resolved = v;
        }
    }

    void apply_iface(const std::string &path, const std::string &iface, const Props &p, bool emit_events)
    {
        if (path.rfind("/org/bluez", 0) != 0) return;
        if (iface == kAdapter) {
            if (adapter.empty() || (path == "/org/bluez/hci0" && adapter != path)) adapter = path;
            bool on = false;
            if (path == adapter && flag(p, "Powered", on)) powered = on;
        } else if (iface == kDevice) {
            BleDevice &d = devs[path];
            apply_device(d, path, p, nullptr, nullptr);
            if (emit_events) {
                BleEvent e;
                e.kind = BleEvent::Kind::DeviceUpdated;
                e.address = d.address;
                e.dev = d;
                emit(std::move(e));
            }
        } else if (iface == kSvc) {
            Svc &s = svcs[path];
            if (auto it = p.find("UUID"); it != p.end()) s.uuid = lower(it->second.s);
            if (auto it = p.find("Device"); it != p.end()) s.device = it->second.s;
        } else if (iface == kChr) {
            Chr &c = chrs[path];
            if (auto it = p.find("UUID"); it != p.end()) c.uuid = lower(it->second.s);
            if (auto it = p.find("Service"); it != p.end()) c.service = it->second.s;
            if (auto it = p.find("MTU"); it != p.end()) c.mtu = static_cast<int>(it->second.i);
        }
    }

    void read_ifaces(sd::message *m, const std::string &path, bool emit_events)
    {
        if (api.enter_container(m, 'a', "{sa{sv}}") <= 0) return;
        while (api.enter_container(m, 'e', "sa{sv}") > 0) {
            const char *iface = nullptr;
            if (api.read_basic(m, 's', &iface) <= 0 || !iface) break;
            Props p;
            if (!read_props(m, p)) break;
            api.exit_container(m);
            apply_iface(path, iface, p, emit_events);
        }
        api.exit_container(m);
    }

    void read_objects(sd::message *m, bool emit_events)
    {
        if (api.enter_container(m, 'a', "{oa{sa{sv}}}") <= 0) return;
        while (api.enter_container(m, 'e', "oa{sa{sv}}") > 0) {
            const char *path = nullptr;
            if (api.read_basic(m, 'o', &path) <= 0 || !path) break;
            read_ifaces(m, path, emit_events);
            api.exit_container(m);
        }
        api.exit_container(m);
    }

    /* ---------------------------------------------------------------- calls */

    static int on_reply(sd::message *m, void *userdata, sd::error *)
    {
        Call *c = static_cast<Call *>(userdata);
        c->done = true;
        c->self->reply(*c, m);
        return 0;
    }

    using Builder = std::function<bool(sd::message *)>;

    bool call(const std::string &path, const char *iface, const char *member, Op op, const std::string &address, const Builder &build,
              std::uint64_t timeout_us, std::uint16_t chr = 0, bool last = false)
    {
        if (!bus) return false;
        sd::message *m = nullptr;
        int r = api.new_method_call(bus, &m, kBluez, path.c_str(), iface, member);
        if (r < 0 || !m) {
            say(std::string(member) + ": " + std::strerror(-r));
            return false;
        }
        if (build && !build(m)) {
            api.msg_unref(m);
            say(std::string(member) + ": could not build the call");
            return false;
        }
        auto c = std::make_unique<Call>();
        c->self = this;
        c->op = op;
        c->address = address;
        c->path = path;
        c->chr = chr;
        c->seq = (op == Op::NavObjects || op == Op::NavNotify || op == Op::NavPut) ? nl_seq : gatt_seq;
        c->last = last;
        r = api.call_async(bus, nullptr, m, &Impl::on_reply, c.get(), timeout_us);
        api.msg_unref(m);
        if (r < 0) {
            say(std::string(member) + ": " + std::strerror(-r));
            return false;
        }
        calls.push_back(std::move(c));
        return true;
    }

    bool append_empty_dict(sd::message *m) { return api.open_container(m, 'a', "{sv}") >= 0 && api.close_container(m) >= 0; }

    std::string error_text(sd::message *m)
    {
        if (!api.is_method_error(m, nullptr)) return "";
        const sd::error *e = api.get_error(m);
        std::string s = e && e->name ? e->name : "error";
        if (e && e->message && *e->message) s += std::string(": ") + e->message;
        return s;
    }

    void gatt_result(const std::string &address, bool ok, bool missing, const std::string &err)
    {
        BleEvent e;
        e.kind = BleEvent::Kind::GattResult;
        e.address = address;
        e.ok = ok;
        e.missing = missing;
        e.error = err;
        emit(std::move(e));
    }

    /* the characteristic of a service of the device: "" when the device has none */
    std::string find_chr(const std::string &dev_path, std::uint16_t service, std::uint16_t chr) const
    {
        for (const auto &s : svcs) {
            if (s.second.device != dev_path || !lns::uuid_is(s.second.uuid, service)) continue;
            for (const auto &c : chrs)
                if (c.second.service == s.first && lns::uuid_is(c.second.uuid, chr)) return c.first;
        }
        return "";
    }

    /* the characteristic with this (lower case, 128 bit) UUID of the service with this UUID of the device: "" when there is none */
    std::string find_chr_uuid(const std::string &dev_path, const char *service, const char *chr) const
    {
        for (const auto &s : svcs) {
            if (s.second.device != dev_path || s.second.uuid != service) continue;
            for (const auto &c : chrs)
                if (c.second.service == s.first && c.second.uuid == chr) return c.first;
        }
        return "";
    }

    static bool is_denied(const std::string &err)
    {
        const std::string e = lower(err);
        for (const char *w : {"permit", "authori", "authentic", "encrypt"})
            if (e.find(w) != std::string::npos) return true;
        return false;
    }

    void nav_open_result(const std::string &address, bool ok, bool missing, bool denied, const std::string &err, int mtu)
    {
        BleEvent e;
        e.kind = BleEvent::Kind::NavlinkOpen;
        e.address = address;
        e.ok = ok;
        e.missing = missing;
        e.denied = denied;
        e.error = err;
        e.mtu = mtu;
        emit(std::move(e));
    }

    void nav_written(bool ok, bool denied, const std::string &err)
    {
        BleEvent e;
        e.kind = BleEvent::Kind::NavlinkWritten;
        e.address = nl_dev;
        e.ok = ok;
        e.denied = denied;
        e.error = err;
        emit(std::move(e));
    }

    /* the next piece of a frame to the RX characteristic (one at a time, in order) */
    void nav_pump()
    {
        if (nl_queue.empty() || nl_rx.empty()) {
            nl_busy = false;
            return;
        }
        nl_busy = true;
        Piece p = std::move(nl_queue.front());
        nl_queue.pop_front();
        const bool last = p.last;
        Bytes data = std::move(p.data);
        const bool sent = call(nl_rx, kChr, "WriteValue", Op::NavPut, nl_dev,
                               [this, data](sd::message *m) {
                                   if (api.append_array(m, 'y', data.data(), data.size()) < 0) return false;
                                   if (api.open_container(m, 'a', "{sv}") < 0 || api.open_container(m, 'e', "sv") < 0) return false;
                                   if (api.append_basic(m, 's', "type") < 0 || api.open_container(m, 'v', "s") < 0) return false;
                                   if (api.append_basic(m, 's', "request") < 0) return false;
                                   return api.close_container(m) >= 0 && api.close_container(m) >= 0 && api.close_container(m) >= 0;
                               },
                               15 * kSec, 0, last);
        if (!sent) {
            nl_queue.clear();
            nl_busy = false;
            nav_written(false, false, "the D-Bus call failed");
        }
    }

    /* the NavLink side forgotten (the link or BlueZ went away, or the session ended); StopNotify only when asked to */
    void nav_reset(bool stop_notify)
    {
        ++nl_seq;
        if (stop_notify && nl_on && !nl_tx.empty()) call(nl_tx, kChr, "StopNotify", Op::Ignore, "", nullptr, 5 * kSec);
        nl_on = false;
        nl_busy = false;
        nl_queue.clear();
        nl_tx.clear();
        nl_rx.clear();
        nl_dev.clear();
    }

    void reply(Call &c, sd::message *m)
    {
        const std::string err = error_text(m);
        switch (c.op) {
        case Op::Objects: {
            if (!err.empty()) {
                ready = false;
                const bool absent = err.find("ServiceUnknown") != std::string::npos || err.find("NameHasNoOwner") != std::string::npos;
                error = absent ? "BlueZ (bluetoothd) is not running" : err;
                emit(BleEvent::Kind::Ready, "", false, error);
                return;
            }
            read_objects(m, false);
            if (adapter.empty()) {
                ready = false;
                error = "no Bluetooth adapter";
                emit(BleEvent::Kind::Ready, "", false, error);
                return;
            }
            ready = true;
            error.clear();
            say("ready: " + adapter + (powered ? " powered" : " off") + ", " + std::to_string(devs.size()) + " devices known");
            emit(BleEvent::Kind::Ready, "", true);
            emit(BleEvent::Kind::AdapterPowered, "", powered);
            return;
        }
        case Op::Ignore:
            if (!err.empty()) say(err);
            return;
        case Op::Connect: emit(BleEvent::Kind::ConnectResult, c.address, err.empty(), err); return;
        case Op::GattObjects: {
            if (c.seq != gatt_seq) return;
            if (!err.empty()) {
                gatt_result(c.address, false, false, err);
                return;
            }
            read_objects(m, false);
            const std::string dev = device_path(adapter, c.address);
            const std::string loc = find_chr(dev, lns::kServiceLns, lns::kCharLocationSpeed);
            if (loc.empty()) {
                gatt_result(c.address, false, true, "no Location and Navigation service on the device");
                return;
            }
            start_notify(loc, lns::kCharLocationSpeed, c.address, Op::NotifyMain);
            return;
        }
        case Op::NotifyMain: {
            if (c.seq != gatt_seq) {                 /* closed meanwhile: undo */
                if (err.empty()) call(c.path, kChr, "StopNotify", Op::Ignore, "", nullptr, 5 * kSec);
                notifying.erase(c.path);
                return;
            }
            if (!err.empty()) {
                notifying.erase(c.path);
                gatt_result(c.address, false, false, "StartNotify: " + err);
                return;
            }
            gatt_result(c.address, true, false, "");
            const std::string dev = device_path(adapter, c.address);
            const std::string pq = find_chr(dev, lns::kServiceLns, lns::kCharPositionQuality);
            if (!pq.empty()) start_notify(pq, lns::kCharPositionQuality, c.address, Op::NotifyOpt);
            const std::string ft = find_chr(dev, lns::kServiceLns, lns::kCharFeature);
            if (!ft.empty()) read_chr(ft, lns::kCharFeature, c.address);
            const std::string bt = find_chr(dev, lns::kServiceBattery, lns::kCharBatteryLevel);
            if (!bt.empty()) {
                read_chr(bt, lns::kCharBatteryLevel, c.address);
                start_notify(bt, lns::kCharBatteryLevel, c.address, Op::NotifyOpt);
            }
            const std::string sw = find_chr(dev, lns::kServiceDeviceInfo, lns::kCharSoftwareRev);
            if (!sw.empty()) read_chr(sw, lns::kCharSoftwareRev, c.address);
            return;
        }
        case Op::NotifyOpt:
            if (c.seq != gatt_seq) {
                if (err.empty()) call(c.path, kChr, "StopNotify", Op::Ignore, "", nullptr, 5 * kSec);
                notifying.erase(c.path);
                return;
            }
            if (!err.empty()) {
                notifying.erase(c.path);
                say("StartNotify of 0x" + hex4(c.chr) + " refused: " + err);
            }
            return;
        case Op::NavObjects: {
            if (c.seq != nl_seq) return;
            if (!err.empty()) {
                nav_open_result(c.address, false, false, is_denied(err), err, 0);
                return;
            }
            read_objects(m, false);
            const std::string dev = device_path(adapter, c.address);
            const std::string tx = find_chr_uuid(dev, kNavSvc, kNavTx), rx = find_chr_uuid(dev, kNavSvc, kNavRx);
            if (tx.empty() || rx.empty()) {
                nav_open_result(c.address, false, true, false, "no NavLink service on the device", 0);
                return;
            }
            nl_tx = tx;
            nl_rx = rx;
            const int mtu = chrs[rx].mtu >= 23 ? chrs[rx].mtu : (chrs[tx].mtu >= 23 ? chrs[tx].mtu : 23);
            nl_mtu = mtu > 517 ? 517 : mtu;
            if (!call(tx, kChr, "StartNotify", Op::NavNotify, c.address, nullptr, 15 * kSec))
                nav_open_result(c.address, false, false, false, "the D-Bus call failed", 0);
            return;
        }
        case Op::NavNotify:
            if (c.seq != nl_seq) {                   /* closed meanwhile: undo */
                if (err.empty()) call(c.path, kChr, "StopNotify", Op::Ignore, "", nullptr, 5 * kSec);
                return;
            }
            if (!err.empty()) {
                nl_tx.clear();
                nl_rx.clear();
                nav_open_result(c.address, false, false, is_denied(err), "StartNotify: " + err, 0);
                return;
            }
            nl_on = true;
            nav_open_result(c.address, true, false, false, "", nl_mtu);
            return;
        case Op::NavPut:
            if (c.seq != nl_seq) return;
            if (!err.empty()) {
                nl_queue.clear();
                nl_busy = false;
                nav_written(false, is_denied(err), err);
                return;
            }
            if (c.last) nav_written(true, false, "");
            nav_pump();
            return;
        case Op::Read: {
            if (c.seq != gatt_seq) return;
            BleEvent e;
            e.kind = BleEvent::Kind::ReadResult;
            e.address = c.address;
            e.chr = c.chr;
            e.ok = false;
            if (err.empty()) {
                const void *ptr = nullptr;
                size_t n = 0;
                if (api.read_array(m, 'y', &ptr, &n) >= 0 && ptr) {
                    e.ok = true;
                    e.data.assign(static_cast<const std::uint8_t *>(ptr), static_cast<const std::uint8_t *>(ptr) + n);
                }
            } else {
                e.error = err;
            }
            emit(std::move(e));
            return;
        }
        }
    }

    static std::string hex4(std::uint16_t v)
    {
        char b[8];
        std::snprintf(b, sizeof b, "%04X", v);
        return b;
    }

    void start_notify(const std::string &path, std::uint16_t chr, const std::string &address, Op op)
    {
        notifying[path] = chr;
        if (!call(path, kChr, "StartNotify", op, address, nullptr, 15 * kSec, chr)) {
            notifying.erase(path);
            if (op == Op::NotifyMain) gatt_result(address, false, false, "the D-Bus call failed");
        }
    }

    void read_chr(const std::string &path, std::uint16_t chr, const std::string &address)
    {
        call(path, kChr, "ReadValue", Op::Read, address, [this](sd::message *m) { return append_empty_dict(m); }, 10 * kSec, chr);
    }

    /* ---------------------------------------------------------------- signals */

    static int on_props(sd::message *m, void *userdata, sd::error *)
    {
        static_cast<Impl *>(userdata)->props_changed(m);
        return 0;
    }
    void props_changed(sd::message *m)
    {
        const char *p = api.get_path(m);
        if (!p) return;
        const std::string path = p;
        if (path.rfind("/org/bluez", 0) != 0) return;
        const char *iface = nullptr;
        if (api.read_basic(m, 's', &iface) <= 0 || !iface) return;
        Props changed;
        if (!read_props(m, changed)) return;
        const std::string i = iface;
        if (i == kDevice) {
            BleDevice &d = devs[path];
            bool conn = false, res = false;
            apply_device(d, path, changed, &conn, &res);
            BleEvent e;
            e.kind = BleEvent::Kind::DeviceUpdated;
            e.address = d.address;
            e.dev = d;
            emit(std::move(e));
            if (conn) emit(BleEvent::Kind::ConnectionChanged, d.address, d.connected);
            if (conn && !d.connected && !nl_dev.empty() && d.address == nl_dev) {
                const bool was_on = nl_on;
                const std::string addr = nl_dev;
                nav_reset(false);
                if (was_on) emit(BleEvent::Kind::NavlinkClosed, addr, false);
            }
            if (res) emit(BleEvent::Kind::ServicesResolved, d.address, d.services_resolved);
        } else if (i == kAdapter && path == adapter) {
            bool on = false;
            if (flag(changed, "Powered", on) && on != powered) {
                powered = on;
                emit(BleEvent::Kind::AdapterPowered, "", on);
            }
        } else if (i == kChr) {
            auto it = changed.find("Value");
            if (nl_on && path == nl_tx) {
                if (it != changed.end() && !it->second.ay.empty()) {
                    BleEvent e;
                    e.kind = BleEvent::Kind::NavlinkData;
                    e.address = nl_dev;
                    e.data = it->second.ay;
                    emit(std::move(e));
                }
                return;
            }
            auto n = notifying.find(path);
            if (n != notifying.end() && it != changed.end() && !it->second.ay.empty()) {
                BleEvent e;
                e.kind = BleEvent::Kind::Notify;
                e.address = gatt_dev;
                e.chr = n->second;
                e.data = it->second.ay;
                emit(std::move(e));
            }
        }
    }

    static int on_added(sd::message *m, void *userdata, sd::error *)
    {
        Impl *self = static_cast<Impl *>(userdata);
        const char *path = nullptr;
        if (self->api.read_basic(m, 'o', &path) <= 0 || !path) return 0;
        self->read_ifaces(m, path, true);
        return 0;
    }

    static int on_removed(sd::message *m, void *userdata, sd::error *)
    {
        Impl *self = static_cast<Impl *>(userdata);
        const char *p = nullptr;
        if (self->api.read_basic(m, 'o', &p) <= 0 || !p) return 0;
        const std::string path = p;
        if (path.rfind("/org/bluez", 0) != 0) return 0;
        if (self->api.enter_container(m, 'a', "s") <= 0) return 0;
        const char *s = nullptr;
        while (self->api.read_basic(m, 's', &s) > 0) {
            if (!s) continue;
            const std::string iface = s;
            if (iface == kDevice) {
                auto it = self->devs.find(path);
                const std::string addr = it != self->devs.end() ? it->second.address : address_from_path(path);
                if (it != self->devs.end()) self->devs.erase(it);
                self->emit(BleEvent::Kind::DeviceRemoved, addr, true);
            } else if (iface == kSvc) {
                self->svcs.erase(path);
            } else if (iface == kChr) {
                self->chrs.erase(path);
                self->notifying.erase(path);
                if (path == self->nl_tx || path == self->nl_rx) {
                    const bool was_on = self->nl_on;
                    const std::string addr = self->nl_dev;
                    self->nav_reset(false);
                    if (was_on) self->emit(BleEvent::Kind::NavlinkClosed, addr, false);
                }
            } else if (iface == kAdapter && path == self->adapter) {
                self->adapter.clear();
                self->ready = self->powered = false;
                self->emit(BleEvent::Kind::AdapterPowered, "", false);
            }
        }
        self->api.exit_container(m);
        return 0;
    }

    static int on_owner(sd::message *m, void *userdata, sd::error *)
    {
        Impl *self = static_cast<Impl *>(userdata);
        const char *name = nullptr, *old_owner = nullptr, *new_owner = nullptr;
        if (self->api.read_basic(m, 's', &name) <= 0 || self->api.read_basic(m, 's', &old_owner) <= 0 ||
            self->api.read_basic(m, 's', &new_owner) <= 0)
            return 0;
        if (!name || std::strcmp(name, kBluez) != 0) return 0;
        if (!new_owner || !*new_owner) {
            self->say("bluetoothd went away");
            self->bluez_gone();
        } else {
            self->say("bluetoothd is back");
            self->call("/", kObjMgr, "GetManagedObjects", Op::Objects, "", nullptr, 10 * kSec);
        }
        return 0;
    }

    void bluez_gone()
    {
        const bool had_notify = !notifying.empty();
        const bool nav_was_on = nl_on;
        const std::string nav_addr = nl_dev;
        nav_reset(false);
        notifying.clear();
        devs.clear();
        svcs.clear();
        chrs.clear();
        ready = powered = false;
        adapter.clear();
        error = "BlueZ (bluetoothd) is not running";
        if (had_notify) emit(BleEvent::Kind::NotifyClosed, gatt_dev, false);
        if (nav_was_on) emit(BleEvent::Kind::NavlinkClosed, nav_addr, false);
        emit(BleEvent::Kind::AdapterPowered, "", false);
    }

    void stop_all()
    {
        if (!bus) return;
        for (const auto &n : notifying) call(n.first, kChr, "StopNotify", Op::Ignore, "", nullptr, 2 * kSec);
        notifying.clear();
        nav_reset(true);
        api.flush(bus);
        for (sd::slot *s : slots) api.slot_unref(s);
        slots.clear();
        bus = api.flush_close_unref(bus);
        bus = nullptr;
        calls.clear();
        devs.clear();
        svcs.clear();
        chrs.clear();
        out.clear();
        ready = powered = false;
        adapter.clear();
        gatt_dev.clear();
        ++gatt_seq;
        nl_dev.clear();
        ++nl_seq;
    }
};

/* ================================================================== */

BluezBackend::BluezBackend() : d_(std::make_unique<Impl>()) {}

BluezBackend::~BluezBackend() { d_->stop_all(); }

bool BluezBackend::start(std::string &why)
{
    Impl &d = *d_;
    if (d.bus) return true;
    if (!d.api.load(why)) return false;
    sd::bus *b = nullptr;
    const int r = d.api.open_system(&b);
    if (r < 0 || !b) {
        why = std::string("no system D-Bus (") + std::strerror(-r) + ")";
        return false;
    }
    d.bus = b;
    struct M {
        const char *rule;
        sd::handler fn;
    };
    const M rules[] = {
        {"type='signal',interface='org.freedesktop.DBus.Properties',member='PropertiesChanged',path_namespace='/org/bluez'", &Impl::on_props},
        {"type='signal',interface='org.freedesktop.DBus.ObjectManager',member='InterfacesAdded',path='/'", &Impl::on_added},
        {"type='signal',interface='org.freedesktop.DBus.ObjectManager',member='InterfacesRemoved',path='/'", &Impl::on_removed},
        {"type='signal',sender='org.freedesktop.DBus',path='/org/freedesktop/DBus',interface='org.freedesktop.DBus',"
         "member='NameOwnerChanged',arg0='org.bluez'",
         &Impl::on_owner},
    };
    for (const M &m : rules) {
        sd::slot *s = nullptr;
        const int rr = d.api.add_match(d.bus, &s, m.rule, m.fn, &d);
        if (rr < 0) d.say(std::string("match: ") + std::strerror(-rr));
        else d.slots.push_back(s);
    }
    if (!d.call("/", kObjMgr, "GetManagedObjects", Impl::Op::Objects, "", nullptr, 10 * kSec)) {
        why = "cannot ask BlueZ for its objects";
        d.stop_all();
        return false;
    }
    return true;
}

void BluezBackend::stop() { d_->stop_all(); }

BleSnapshot BluezBackend::snapshot() const
{
    BleSnapshot s;
    const Impl &d = *d_;
    s.started = d.bus != nullptr;
    s.ready = d.ready;
    s.powered = d.powered;
    s.error = d.error;
    for (const auto &kv : d.devs)
        if (!d.adapter.empty() && kv.first.rfind(d.adapter + "/", 0) == 0) s.devices.push_back(kv.second);
    return s;
}

void BluezBackend::set_log(std::function<void(const std::string &)> log) { d_->log = std::move(log); }

void BluezBackend::poll(std::vector<BleEvent> &out)
{
    Impl &d = *d_;
    if (d.bus) {
        for (int i = 0; i < 256; ++i) {
            const int r = d.api.process(d.bus, nullptr);
            if (r < 0) {
                d.say(std::string("D-Bus: ") + std::strerror(-r));
                d.bluez_gone();
                break;
            }
            if (r == 0) break;
        }
        d.calls.remove_if([](const std::unique_ptr<Impl::Call> &c) { return c->done; });
    }
    for (BleEvent &e : d.out) out.push_back(std::move(e));
    d.out.clear();
}

void BluezBackend::connect(const std::string &address)
{
    Impl &d = *d_;
    if (!d.call(device_path(d.adapter, address), kDevice, "Connect", Impl::Op::Connect, address, nullptr, 40 * kSec))
        d.emit(BleEvent::Kind::ConnectResult, address, false, "the D-Bus call failed");
}

void BluezBackend::disconnect(const std::string &address)
{
    Impl &d = *d_;
    d.call(device_path(d.adapter, address), kDevice, "Disconnect", Impl::Op::Ignore, address, nullptr, 10 * kSec);
}

void BluezBackend::open_gatt(const std::string &address)
{
    Impl &d = *d_;
    close_gatt();
    d.gatt_dev = address;
    if (!d.call("/", kObjMgr, "GetManagedObjects", Impl::Op::GattObjects, address, nullptr, 10 * kSec))
        d.gatt_result(address, false, false, "the D-Bus call failed");
}

void BluezBackend::close_gatt()
{
    Impl &d = *d_;
    ++d.gatt_seq;
    for (const auto &n : d.notifying) d.call(n.first, kChr, "StopNotify", Impl::Op::Ignore, "", nullptr, 5 * kSec);
    d.notifying.clear();
    d.gatt_dev.clear();
}

void BluezBackend::open_navlink(const std::string &address)
{
    Impl &d = *d_;
    close_navlink();
    d.nl_dev = address;
    if (!d.call("/", kObjMgr, "GetManagedObjects", Impl::Op::NavObjects, address, nullptr, 10 * kSec))
        d.nav_open_result(address, false, false, false, "the D-Bus call failed", 0);
}

/* The only write to a device Atlas makes: a frame of the NavLink client, to the RX characteristic found by open_navlink, in pieces of
 * MTU - 3 bytes (a write with response each, one after the other). */
void BluezBackend::navlink_put(const Bytes &frame)
{
    Impl &d = *d_;
    if (!d.nl_on || d.nl_rx.empty() || frame.empty()) {
        d.nav_written(false, false, "NavLink is not open");
        return;
    }
    const std::size_t piece = static_cast<std::size_t>(d.nl_mtu > 23 ? d.nl_mtu - 3 : 20);
    for (std::size_t at = 0; at < frame.size(); at += piece) {
        Impl::Piece p;
        const std::size_t n = std::min(piece, frame.size() - at);
        p.data.assign(frame.begin() + static_cast<std::ptrdiff_t>(at), frame.begin() + static_cast<std::ptrdiff_t>(at + n));
        p.last = at + n >= frame.size();
        d.nl_queue.push_back(std::move(p));
    }
    if (!d.nl_busy) d.nav_pump();
}

void BluezBackend::close_navlink() { d_->nav_reset(true); }

} // namespace ble
} // namespace atlas
