/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas: runs an IBleGps on a thread of its own, so no D-Bus call and no wait for BlueZ ever happens on the UI thread.
 * The UI side (BleGpsSource, the choose page) calls the IBleGps interface from the LVGL thread only; the calls are queued,
 * the worker executes them in order, polls the inner backend every 50 ms, and hands the events and a copy of the snapshot
 * back under a mutex (the toolkit's own rule: LVGL objects are touched on the LVGL thread only; this carries plain data).
 */
#pragma once

#include "ble_types.hpp"

#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>

namespace atlas {
namespace ble {

class BleThread : public IBleGps {
public:
    explicit BleThread(std::unique_ptr<IBleGps> inner, int period_ms = 50);
    ~BleThread() override;
    BleThread(const BleThread &) = delete;
    BleThread &operator=(const BleThread &) = delete;

    /* True at once; when the inner backend cannot start, the snapshot says started=false with the reason and Ready fails. */
    bool start(std::string &why) override;
    void stop() override;
    BleSnapshot snapshot() const override;
    void poll(std::vector<BleEvent> &out) override;
    void connect(const std::string &address) override;
    void disconnect(const std::string &address) override;
    void open_gatt(const std::string &address) override;
    void close_gatt() override;
    void open_navlink(const std::string &address) override;
    void navlink_put(const Bytes &frame) override;
    void close_navlink() override;

private:
    void run();
    void submit(std::function<void(IBleGps &)> fn);

    std::unique_ptr<IBleGps> inner_;
    int period_ms_;
    mutable std::mutex mu_;
    std::condition_variable cv_;
    std::deque<std::function<void(IBleGps &)>> commands_;
    std::vector<BleEvent> events_;
    BleSnapshot snap_;
    bool running_ = false, quit_ = false;
    std::thread thread_;
};

} // namespace ble
} // namespace atlas
