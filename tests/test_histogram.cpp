#include "histogram.hpp"
#include "check.hpp"

#include <limits>

int main() {
    bench::Histogram h;
    CHECK(h.samples == 0 && h.maximum == 0);
    for (int i = 0; i < 500; ++i) h.add(63);
    for (int i = 0; i < 490; ++i) h.add(65);
    for (int i = 0; i < 9; ++i) h.add(131);
    h.add(1'234'567);
    CHECK(h.samples == 1000);
    CHECK(h.percentile(500) == 63);
    CHECK(h.percentile(990) == 64);
    CHECK(h.percentile(999) == 128);
    CHECK(h.maximum == 1'234'567);
    h.add(std::numeric_limits<std::uint64_t>::max());
    CHECK(h.buckets.back() == 1);
    CHECK(h.percentile(500) == 64);
    CHECK(h.percentile(990) == 128);
    CHECK(h.percentile(999) == 1'212'416);
}
