/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.5.0 (P3a): what the convert queue reads from the board, behind small interfaces so that the tests (and the scenes) use fakes:
 *   Thermal   the SoC temperature in degrees C (plan 5.3: pause above 75 C, resume under 65 C; /sys/class/thermal/thermal_zone0/temp)
 *   Power     mains or battery (the launcher's status.state: `battery` >= 0 and `battery_state` Discharging; a board without a battery is
 *             always on mains)
 *   Disk      the free bytes of the scenes folder (statvfs through FileOps)
 *   IoPrio    the worker thread's nice 10 and idle I/O class (plan 5.3), set once on the worker thread; its encoder threads inherit it
 * The real ones read the files; every call is cheap (the worker asks about once a second). LVGL-free.
 */
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>

namespace vhs {

class FileOps;

class ThermalSource {
public:
    virtual ~ThermalSource() = default;
    virtual int celsius() = 0; /* -1: unknown */
};

enum class PowerState { Unknown, Mains, Battery };

class PowerSource {
public:
    virtual ~PowerSource() = default;
    virtual PowerState state() = 0;
    virtual bool has_battery() = 0;
};

class DiskSource {
public:
    virtual ~DiskSource() = default;
    virtual std::int64_t free_bytes(const std::string &folder) = 0; /* -1: unknown */
};

/* the real thermal zone ("" = /sys/class/thermal/thermal_zone0/temp; a fixture path in tests) */
class SysThermal : public ThermalSource {
public:
    explicit SysThermal(std::string path = std::string()) : path_(path.empty() ? "/sys/class/thermal/thermal_zone0/temp" : std::move(path)) {}
    int celsius() override;

private:
    std::string path_;
};

/* the facts function gives the launcher's `battery` (-1 none) and `battery_state` text, read where the launcher's facts are kept */
class FactsPower : public PowerSource {
public:
    struct Reading {
        int battery = -1;          /* 0..100, -1 = no battery */
        std::string state;         /* "Charging", "Discharging", "Full", "Not charging", "Unknown", "" */
    };
    explicit FactsPower(std::function<Reading()> read) : read_(std::move(read)) {}
    PowerState state() override;
    bool has_battery() override;

private:
    std::function<Reading()> read_;
};

class StatvfsDisk : public DiskSource {
public:
    explicit StatvfsDisk(FileOps &ops) : ops_(ops) {}
    std::int64_t free_bytes(const std::string &folder) override;

private:
    FileOps &ops_;
};

/* Tests and the scenes: values set by hand (atomics: the worker thread reads while the test sets). */
class FakeThermal : public ThermalSource {
public:
    std::atomic<int> c{40};
    int celsius() override { return c.load(); }
};

class FakePower : public PowerSource {
public:
    std::atomic<int> s{static_cast<int>(PowerState::Mains)};
    std::atomic<bool> battery{false};
    PowerState state() override { return static_cast<PowerState>(s.load()); }
    bool has_battery() override { return battery.load(); }
};

class FakeDisk : public DiskSource {
public:
    std::atomic<std::int64_t> free{1000000000000LL};
    std::int64_t free_bytes(const std::string &) override { return free.load(); }
};

/* nice 10 and the idle I/O class for the calling thread (Linux; false where not allowed: the work then runs at normal priority) */
bool lower_this_thread();
/* The thread count a Fast job uses: the cores (at least 2). */
int fast_threads();

} // namespace vhs
