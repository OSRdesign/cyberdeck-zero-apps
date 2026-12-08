/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas: Bluetooth LE types and the backend interface (no D-Bus, no LVGL). The pattern of Mesh Hop's core/ble, written
 * again for this app (the owner's own MIT code; drift note in docs/decisions.md).
 *
 * Atlas only LISTENS to a Bluetooth GPS that the launcher paired (Settings > Bluetooth): it never pairs, trusts, removes a
 * device or switches the adapter on, it does not scan, and it writes nothing to the GPS except what BlueZ writes to switch
 * notifications on (and off again). IBleGps therefore has no pair, scan or remove call at all.
 * One exception, added in 0.5.0 (T114 waypoints): the NavLink service. open_navlink / navlink_put / close_navlink reach the
 * T114's NavLink characteristics (RX to write, TX to subscribe) and nothing else; the bytes written are the frames of
 * navlink_client, which only writes after the user has confirmed a preview. The LNS calls (open_gatt) still write nothing.
 * A NavLink session uses an IBleGps instance of its own (another sd-bus connection): the events of the two never mix.
 *
 * Every call returns at once; answers come back as events from poll(). The real backend (bluez_backend.cpp) talks to
 * BlueZ with sd-bus loaded at run time and runs on its own thread (ble_thread.hpp); the tests use FakeBle.
 */
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace atlas {
namespace ble {

using Bytes = std::vector<std::uint8_t>;

/* One device BlueZ knows. */
struct BleDevice {
    std::string address;      /* "AA:BB:CC:DD:EE:FF" */
    std::string path;         /* "/org/bluez/hci0/dev_AA_BB_CC_DD_EE_FF" */
    std::string name;         /* Name, else Alias when that is not the address; "" unknown */
    bool paired = false, bonded = false, connected = false, services_resolved = false;
    bool lns = false;         /* its UUIDs list holds the Location and Navigation service */
};

/* A device worth listing: paired in the launcher and offering a position. */
bool is_position_device(const BleDevice &d);
std::string address_from_path(const std::string &path);
std::string device_path(const std::string &adapter_path, const std::string &address);
bool valid_address(const std::string &address);
/* The name to show: the device's, else the address' last two bytes ("GPS 2D:E7"), never the whole address. */
std::string display_name(const BleDevice &d);

/* What the backend knows, as a copy (safe to read from the UI thread). */
struct BleSnapshot {
    bool started = false;        /* start() worked (libsystemd, the system bus) */
    bool ready = false;          /* BlueZ answered and an adapter is there */
    bool powered = false;
    std::string error;           /* why not started / not ready, plain words, "" when fine */
    std::vector<BleDevice> devices;
    const BleDevice *find(const std::string &address) const
    {
        for (const BleDevice &d : devices)
            if (d.address == address) return &d;
        return nullptr;
    }
};

struct BleEvent {
    enum class Kind {
        Ready,             /* the answer to start(): ok, or error ("BlueZ (bluetoothd) is not running", "no Bluetooth adapter") */
        DeviceUpdated,     /* dev: a device changed (paired, connected, name, UUIDs ...) */
        DeviceRemoved,     /* address: BlueZ forgot it (the bond is gone) */
        AdapterPowered,    /* ok = powered */
        ConnectResult,     /* address, ok, error (Device1.Connect answered) */
        ConnectionChanged, /* address, ok = connected */
        ServicesResolved,  /* address, ok */
        GattResult,        /* ok, error; missing = the device has no Location and Navigation service */
        Notify,            /* chr (0x2A67 ...), data */
        ReadResult,        /* chr, ok, data */
        NotifyClosed,      /* the notifications stopped (link lost, BlueZ gone) */
        NavlinkOpen,       /* answer to open_navlink: ok (mtu), missing (no NavLink service: old firmware), denied (not paired), error */
        NavlinkData,       /* data: bytes the T114 notified on its TX characteristic */
        NavlinkWritten,    /* the bytes of one navlink_put went out: ok, or error (denied: not authenticated) */
        NavlinkClosed,     /* the NavLink notifications stopped (link lost, BlueZ gone) */
    };
    Kind kind = Kind::DeviceUpdated;
    std::string address;
    bool ok = false;
    bool missing = false;
    bool denied = false;           /* NavlinkOpen / NavlinkWritten: the link is not authenticated (not bonded) */
    int mtu = 0;                   /* NavlinkOpen: ATT MTU of the link, 0 when BlueZ did not say */
    std::uint16_t chr = 0;
    std::string error;
    BleDevice dev;
    Bytes data;
};

class IBleGps {
public:
    virtual ~IBleGps() = default;
    /* Connects to the system bus and asks BlueZ for its objects. False at once when Bluetooth cannot be used here (no
     * libsystemd, no system bus); else the Ready event follows. */
    virtual bool start(std::string &why) = 0;
    virtual void stop() = 0;
    virtual BleSnapshot snapshot() const = 0;
    /* Without waiting: appends the events since the last call. */
    virtual void poll(std::vector<BleEvent> &out) = 0;
    /* Device1.Connect / Device1.Disconnect (the bond stays). */
    virtual void connect(const std::string &address) = 0;
    virtual void disconnect(const std::string &address) = 0;
    /* Finds the Location and Navigation service of the connected device, switches the notifications of Location and Speed
     * and Position Quality (and the battery's) on and reads the battery, LN Feature and the software revision. Answers with
     * GattResult once Location and Speed notifies, then ReadResult and Notify events. */
    virtual void open_gatt(const std::string &address) = 0;
    /* Notifications off again. */
    virtual void close_gatt() = 0;

    /* NavLink (0.5.0): finds the NavLink service of the connected device (62d85b40-fb67-4348-9685-fee25e6a0001), switches the
     * notifications of its TX characteristic on and remembers its RX characteristic. Answers with NavlinkOpen; then NavlinkData
     * for every notification. Not pure: a backend without NavLink (the GPS scripts) does nothing. */
    virtual void open_navlink(const std::string &address) { (void)address; }
    /* One frame for the RX characteristic, cut into pieces of MTU - 3 bytes and written in order; NavlinkWritten when the last
     * piece went out. Only the NavLink client calls it, and only after the user confirmed a preview. */
    virtual void navlink_put(const Bytes &frame) { (void)frame; }
    /* Notifications off again (the link is not touched). */
    virtual void close_navlink() {}
};

} // namespace ble
} // namespace atlas
