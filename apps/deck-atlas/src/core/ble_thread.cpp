/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas: the Bluetooth worker thread (see ble_thread.hpp).
 */
#include "ble_thread.hpp"

#include <chrono>

namespace atlas {
namespace ble {

BleThread::BleThread(std::unique_ptr<IBleGps> inner, int period_ms) : inner_(std::move(inner)), period_ms_(period_ms) {}

BleThread::~BleThread() { stop(); }

bool BleThread::start(std::string &)
{
    std::lock_guard<std::mutex> l(mu_);
    if (running_) return true;
    running_ = true;
    quit_ = false;
    snap_ = BleSnapshot();
    thread_ = std::thread([this] { run(); });
    return true;
}

void BleThread::stop()
{
    {
        std::lock_guard<std::mutex> l(mu_);
        if (!running_) return;
        quit_ = true;
    }
    cv_.notify_all();
    if (thread_.joinable()) thread_.join();
    std::lock_guard<std::mutex> l(mu_);
    running_ = false;
    commands_.clear();
    events_.clear();
    snap_ = BleSnapshot();
}

BleSnapshot BleThread::snapshot() const
{
    std::lock_guard<std::mutex> l(mu_);
    return snap_;
}

void BleThread::poll(std::vector<BleEvent> &out)
{
    std::lock_guard<std::mutex> l(mu_);
    for (BleEvent &e : events_) out.push_back(std::move(e));
    events_.clear();
}

void BleThread::submit(std::function<void(IBleGps &)> fn)
{
    {
        std::lock_guard<std::mutex> l(mu_);
        if (!running_) return;
        commands_.push_back(std::move(fn));
    }
    cv_.notify_all();
}

void BleThread::connect(const std::string &a) { submit([a](IBleGps &b) { b.connect(a); }); }
void BleThread::disconnect(const std::string &a) { submit([a](IBleGps &b) { b.disconnect(a); }); }
void BleThread::open_gatt(const std::string &a) { submit([a](IBleGps &b) { b.open_gatt(a); }); }
void BleThread::close_gatt() { submit([](IBleGps &b) { b.close_gatt(); }); }
void BleThread::open_navlink(const std::string &a) { submit([a](IBleGps &b) { b.open_navlink(a); }); }
void BleThread::navlink_put(const Bytes &f) { submit([f](IBleGps &b) { b.navlink_put(f); }); }
void BleThread::close_navlink() { submit([](IBleGps &b) { b.close_navlink(); }); }

void BleThread::run()
{
    std::string why;
    const bool ok = inner_->start(why);
    if (!ok) {
        std::lock_guard<std::mutex> l(mu_);
        snap_.started = false;
        snap_.error = why;
        BleEvent e;
        e.kind = BleEvent::Kind::Ready;
        e.ok = false;
        e.error = why;
        events_.push_back(e);
    }
    for (;;) {
        std::deque<std::function<void(IBleGps &)>> todo;
        {
            std::unique_lock<std::mutex> l(mu_);
            if (commands_.empty() && !quit_) cv_.wait_for(l, std::chrono::milliseconds(period_ms_));
            if (quit_) break;
            todo.swap(commands_);
        }
        if (!ok) continue;
        for (auto &fn : todo) fn(*inner_);
        std::vector<BleEvent> local;
        inner_->poll(local);
        const BleSnapshot s = inner_->snapshot();
        std::lock_guard<std::mutex> l(mu_);
        for (BleEvent &e : local) events_.push_back(std::move(e));
        snap_ = s;
    }
    if (ok) {
        std::deque<std::function<void(IBleGps &)>> rest;
        {
            std::lock_guard<std::mutex> l(mu_);
            rest.swap(commands_);
        }
        for (auto &fn : rest) fn(*inner_);   /* what was asked just before stop() (a Disconnect, StopNotify) still goes out */
        inner_->stop();
    }
}

} // namespace ble
} // namespace atlas
