/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas: a scripted IBleGps (header only). The tests drive the state machine with it and the demonstration mode (the
 * scenes, never a board) uses it as the Bluetooth GPS. It records every call as a line ("connect AA:..", "open_gatt AA:..",
 * "close_gatt", "disconnect AA:.."), hands out the events a script pushes, and is safe to call from two threads (the
 * BleThread test runs it behind a worker). With auto_answer it plays a well behaved BlueZ and GPS: connect works, the GATT
 * opens, the battery and the feature read, and the owner of the script pushes the position notifications.
 */
#pragma once

#include "ble_types.hpp"

#include <algorithm>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace atlas {
namespace ble {

class FakeBle : public IBleGps {
public:
    /* knobs (set before use, or under script_*) */
    bool start_ok = true;
    std::string start_why = "no system D-Bus";
    bool ready_ok = true;
    std::string ready_error = "no Bluetooth adapter";
    bool powered = true;
    bool auto_answer = true;
    std::string connect_error;         /* "": connect works; else Device1.Connect fails with this */
    bool lns_present = true;           /* open_gatt finds the Location and Navigation service */
    int battery = 95;                  /* -1: the device has no battery service */
    std::string firmware = "0.10.0";
    bool hold_ready = false;           /* start() works but BlueZ answers late: release_ready() sends the Ready event */

    bool start(std::string &why) override
    {
        std::lock_guard<std::mutex> l(mu_);
        calls_.push_back("start");
        if (!start_ok) {
            why = start_why;
            return false;
        }
        started_ = true;
        BleEvent e;
        e.kind = BleEvent::Kind::Ready;
        e.ok = ready_ok;
        e.error = ready_ok ? "" : ready_error;
        ready_ = ready_ok && !hold_ready;
        if (!hold_ready) q_.push_back(e);
        return true;
    }
    void release_ready()
    {
        std::lock_guard<std::mutex> l(mu_);
        hold_ready = false;
        ready_ = ready_ok;
        BleEvent e;
        e.kind = BleEvent::Kind::Ready;
        e.ok = ready_ok;
        e.error = ready_ok ? "" : ready_error;
        q_.push_back(e);
    }
    void stop() override
    {
        std::lock_guard<std::mutex> l(mu_);
        calls_.push_back("stop");
        started_ = ready_ = false;
        q_.clear();
    }
    BleSnapshot snapshot() const override
    {
        std::lock_guard<std::mutex> l(mu_);
        BleSnapshot s;
        s.started = started_;
        s.ready = ready_;
        s.powered = powered;
        s.error = !started_ ? start_why : (ready_ ? "" : ready_error);
        s.devices = devs_;
        return s;
    }
    void poll(std::vector<BleEvent> &out) override
    {
        std::lock_guard<std::mutex> l(mu_);
        for (BleEvent &e : q_) out.push_back(std::move(e));
        q_.clear();
    }
    void connect(const std::string &address) override
    {
        std::lock_guard<std::mutex> l(mu_);
        calls_.push_back("connect " + address);
        if (!auto_answer) return;
        BleEvent e;
        e.kind = BleEvent::Kind::ConnectResult;
        e.address = address;
        e.ok = connect_error.empty();
        e.error = connect_error;
        if (e.ok) set_connected_locked(address, true);
        q_.push_back(e);
    }
    void disconnect(const std::string &address) override
    {
        std::lock_guard<std::mutex> l(mu_);
        calls_.push_back("disconnect " + address);
        set_connected_locked(address, false);
    }
    void open_gatt(const std::string &address) override
    {
        std::lock_guard<std::mutex> l(mu_);
        calls_.push_back("open_gatt " + address);
        gatt_ = address;
        if (!auto_answer) return;
        BleEvent e;
        e.kind = BleEvent::Kind::GattResult;
        e.address = address;
        e.ok = lns_present;
        e.missing = !lns_present;
        e.error = lns_present ? "" : "no Location and Navigation service on the device";
        q_.push_back(e);
        if (!lns_present) return;
        if (battery >= 0) read_result_locked(0x2A19, Bytes{static_cast<std::uint8_t>(battery)});
        read_result_locked(0x2A6A, Bytes{0xDD, 0x8E, 0x10, 0x00});
        read_result_locked(0x2A28, Bytes(firmware.begin(), firmware.end()));
    }
    void close_gatt() override
    {
        std::lock_guard<std::mutex> l(mu_);
        calls_.push_back("close_gatt");
        gatt_.clear();
    }

    /* ---- the script */
    void add_device(const std::string &address, const std::string &name, bool paired = true, bool lns = true, bool connected = false)
    {
        std::lock_guard<std::mutex> l(mu_);
        BleDevice d;
        d.address = address;
        d.path = device_path("/org/bluez/hci0", address);
        d.name = name;
        d.paired = d.bonded = paired;
        d.lns = lns;
        d.connected = d.services_resolved = connected;
        devs_.erase(std::remove_if(devs_.begin(), devs_.end(), [&](const BleDevice &x) { return x.address == address; }), devs_.end());
        devs_.push_back(d);
    }
    /* a notification of a characteristic */
    void notify(std::uint16_t chr, const Bytes &data)
    {
        std::lock_guard<std::mutex> l(mu_);
        if (gatt_.empty()) return;   /* notifications are off */
        BleEvent e;
        e.kind = BleEvent::Kind::Notify;
        e.address = gatt_;
        e.chr = chr;
        e.data = data;
        q_.push_back(e);
    }
    /* the GPS goes away: the link drops, the notifications stop */
    void drop_link(const std::string &address)
    {
        std::lock_guard<std::mutex> l(mu_);
        set_connected_locked(address, false);
        BleEvent e;
        e.kind = BleEvent::Kind::NotifyClosed;
        e.address = address;
        q_.push_back(e);
        gatt_.clear();
    }
    void set_powered(bool on)
    {
        std::lock_guard<std::mutex> l(mu_);
        powered = on;
        BleEvent e;
        e.kind = BleEvent::Kind::AdapterPowered;
        e.ok = on;
        q_.push_back(e);
        if (!on) {
            for (BleDevice &d : devs_) d.connected = d.services_resolved = false;
            BleEvent c;
            c.kind = BleEvent::Kind::NotifyClosed;
            q_.push_back(c);
            gatt_.clear();
        }
    }
    /* BlueZ forgets the device (the user removed it in the launcher) */
    void remove_device(const std::string &address)
    {
        std::lock_guard<std::mutex> l(mu_);
        devs_.erase(std::remove_if(devs_.begin(), devs_.end(), [&](const BleDevice &x) { return x.address == address; }), devs_.end());
        BleEvent e;
        e.kind = BleEvent::Kind::DeviceRemoved;
        e.address = address;
        q_.push_back(e);
        if (gatt_ == address) {
            gatt_.clear();
            BleEvent c;
            c.kind = BleEvent::Kind::NotifyClosed;
            q_.push_back(c);
        }
    }
    void update_device(const std::string &address, bool paired)
    {
        std::lock_guard<std::mutex> l(mu_);
        for (BleDevice &d : devs_)
            if (d.address == address) {
                d.paired = d.bonded = paired;
                BleEvent e;
                e.kind = BleEvent::Kind::DeviceUpdated;
                e.address = address;
                e.dev = d;
                q_.push_back(e);
            }
    }
    std::vector<std::string> calls() const
    {
        std::lock_guard<std::mutex> l(mu_);
        return calls_;
    }
    int count(const std::string &prefix) const
    {
        std::lock_guard<std::mutex> l(mu_);
        int n = 0;
        for (const std::string &c : calls_)
            if (c.compare(0, prefix.size(), prefix) == 0) ++n;
        return n;
    }
    void clear_calls()
    {
        std::lock_guard<std::mutex> l(mu_);
        calls_.clear();
    }
    bool gatt_open() const
    {
        std::lock_guard<std::mutex> l(mu_);
        return !gatt_.empty();
    }
    bool connected(const std::string &address) const
    {
        std::lock_guard<std::mutex> l(mu_);
        for (const BleDevice &d : devs_)
            if (d.address == address) return d.connected;
        return false;
    }

private:
    void set_connected_locked(const std::string &address, bool on)
    {
        for (BleDevice &d : devs_)
            if (d.address == address) {
                if (d.connected == on) return;
                d.connected = d.services_resolved = on;
                BleEvent e;
                e.kind = BleEvent::Kind::ConnectionChanged;
                e.address = address;
                e.ok = on;
                q_.push_back(e);
            }
    }
    void read_result_locked(std::uint16_t chr, const Bytes &data)
    {
        BleEvent e;
        e.kind = BleEvent::Kind::ReadResult;
        e.address = gatt_;
        e.chr = chr;
        e.ok = true;
        e.data = data;
        q_.push_back(e);
    }

    mutable std::mutex mu_;
    bool started_ = false, ready_ = false;
    std::vector<BleDevice> devs_;
    std::vector<BleEvent> q_;
    std::vector<std::string> calls_;
    std::string gatt_;
};

} // namespace ble
} // namespace atlas
