#include "check.hpp"
#include "spsc_ring.hpp"

#include <cstdint>
#include <thread>

struct Pair {
    std::uint64_t seq, inverse;
};

int main() {
    itch::SpscRing<int, 1> single;
    int value = -1;
    CHECK(!single.try_pop(value) && value == -1);
    CHECK(single.try_push(42) && !single.try_push(99));
    CHECK(single.try_pop(value) && value == 42);

    itch::SpscRing<int, 4> ring;
    for (int i = 0; i < 4; ++i) CHECK(ring.try_push(i));
    CHECK(!ring.try_push(4));
    for (int i = 0; i < 2; ++i) CHECK(ring.try_pop(value) && value == i);
    CHECK(ring.try_push(4) && ring.try_push(5));
    for (int i = 2; i < 6; ++i) CHECK(ring.try_pop(value) && value == i);
    CHECK(!ring.try_pop(value));

    // Force frequent slot reuse. Check both ordering and the rest of the payload.
    itch::SpscRing<Pair, 8> small;
    constexpr std::uint64_t count = 1'000'000;
    std::thread producer([&] {
        for (std::uint64_t i = 0; i < count; ++i) {
            while (!small.try_push({i, ~i})) std::this_thread::yield();
        }
    });
    Pair pair{};
    for (std::uint64_t i = 0; i < count; ++i) {
        while (!small.try_pop(pair)) std::this_thread::yield();
        CHECK(pair.seq == i && pair.inverse == ~i);
    }
    producer.join();
    CHECK(!small.try_pop(pair));
    std::cout << count << " messages received in order with intact payloads\n";
}
