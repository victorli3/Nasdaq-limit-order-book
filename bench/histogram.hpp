#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>

namespace bench {

// Exact through 63 ns, then 32 equal-width buckets per doubling.
// Quantiles report the inclusive lower bound. Keep exact extremes separately.
struct Histogram {
    std::array<std::uint64_t, 60 * 32> buckets{};
    std::uint64_t samples = 0;
    std::uint64_t maximum = 0;

    void add(std::uint64_t ns) {
        const int shift = std::max(0, static_cast<int>(std::bit_width(ns)) - 6);
        ++buckets[32 * shift + (ns >> shift)];
        ++samples;
        maximum = std::max(maximum, ns);
    }

    static std::uint64_t lower(std::size_t index) {
        if (index < 32) return index;
        return std::uint64_t{32 + index % 32} << (index / 32 - 1);
    }

    std::uint64_t percentile(unsigned per_thousand) const {
        const auto rank = (samples * per_thousand + 999) / 1000;
        std::uint64_t count = 0;
        for (std::size_t i = 0; i < buckets.size(); ++i) {
            count += buckets[i];
            if (count >= rank) return lower(i);
        }
        return maximum;
    }
};

} // namespace bench
