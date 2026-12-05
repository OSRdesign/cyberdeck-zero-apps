/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.5.0 (P3a): the board facts of the convert queue (see env.hpp).
 */
#include "env.hpp"

#include "scenes/fileops.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <thread>

#if defined(__linux__)
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace vhs {

int SysThermal::celsius()
{
    FILE *f = std::fopen(path_.c_str(), "r");
    if (!f) return -1;
    long v = -1;
    const int n = std::fscanf(f, "%ld", &v);
    std::fclose(f);
    if (n != 1 || v < 0) return -1;
    return static_cast<int>(v >= 1000 ? v / 1000 : v); /* millidegrees (a fixture may hold whole degrees) */
}

PowerState FactsPower::state()
{
    const Reading r = read_ ? read_() : Reading();
    if (r.battery < 0) return PowerState::Mains; /* no battery: always on mains */
    if (r.state == "Discharging") return PowerState::Battery;
    if (r.state.empty() || r.state == "Unknown") return PowerState::Unknown;
    return PowerState::Mains; /* Charging, Full, Not charging */
}

bool FactsPower::has_battery()
{
    const Reading r = read_ ? read_() : Reading();
    return r.battery >= 0;
}

std::int64_t StatvfsDisk::free_bytes(const std::string &folder)
{
    std::uint64_t avail = 0;
    if (ops_.free_space(folder, avail) < 0) return -1;
    return static_cast<std::int64_t>(avail);
}

bool lower_this_thread()
{
#if defined(__linux__) && defined(SYS_ioprio_set) && defined(SYS_gettid)
    const pid_t tid = static_cast<pid_t>(syscall(SYS_gettid));
    bool ok = setpriority(PRIO_PROCESS, static_cast<id_t>(tid), 10) == 0;
    constexpr int kIoprioWhoProcess = 1, kIoprioClassIdle = 3, kIoprioClassShift = 13;
    ok = syscall(SYS_ioprio_set, kIoprioWhoProcess, tid, kIoprioClassIdle << kIoprioClassShift) == 0 && ok;
    return ok;
#else
    return false;
#endif
}

int fast_threads()
{
    const unsigned n = std::thread::hardware_concurrency();
    return std::max(2, static_cast<int>(n == 0 ? 4 : n));
}

} // namespace vhs
