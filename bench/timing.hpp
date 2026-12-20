#pragma once

#include "histogram.hpp"

#include <chrono>
#include <cpuid.h>
#include <sched.h>
#include <stdexcept>
#include <thread>

namespace bench {

inline int pin_cpu() {
    cpu_set_t allowed;
    if (sched_getaffinity(0, sizeof(allowed), &allowed) != 0) {
        throw std::runtime_error("cannot read CPU affinity");
    }
    for (int cpu = 0; cpu < CPU_SETSIZE; ++cpu) {
        if (!CPU_ISSET(cpu, &allowed)) continue;
        CPU_ZERO(&allowed);
        CPU_SET(cpu, &allowed);
        if (sched_setaffinity(0, sizeof(allowed), &allowed) == 0) return cpu;
        break;
    }
    throw std::runtime_error("cannot pin benchmark to an allowed CPU");
}

inline std::uint64_t stamp() {
    // RDTSCP waits for preceding instructions. LFENCE keeps later work outside it.
    unsigned lo, hi;
    asm volatile("rdtscp\n\tlfence" : "=a"(lo), "=d"(hi) : : "rcx", "memory");
    return (std::uint64_t{hi} << 32) | lo;
}

struct Calibration {
    std::uint64_t ticks;
    std::uint64_t ns;

    std::uint64_t elapsed(std::uint64_t delta) const {
        return static_cast<__uint128_t>(delta) * ns / ticks;
    }
};

inline Calibration calibrate() {
    unsigned a, b, c, d;
    if (!__get_cpuid(0x80000001, &a, &b, &c, &d) || !(d & (1u << 27))) {
        throw std::runtime_error("RDTSCP is unavailable");
    }
    using namespace std::chrono;
    const auto start = steady_clock::now();
    const auto first = stamp();
    std::this_thread::sleep_for(milliseconds(200));
    const auto last = stamp();
    const auto ns = duration_cast<nanoseconds>(steady_clock::now() - start).count();
    if (last <= first || ns <= 0) throw std::runtime_error("invalid TSC calibration");
    return {last - first, static_cast<std::uint64_t>(ns)};
}

inline void measure_empty(Histogram& histogram, Calibration clock) {
    for (int i = 0; i < 100000; ++i) {
        const auto start = stamp();
        const auto end = stamp();
        histogram.add(clock.elapsed(end - start));
    }
}

} // namespace bench
