#pragma once

#include <array>
#include <atomic>
#include <bit>
#include <cstddef>

namespace itch {

// One producer owns head, one consumer owns tail. Both counters wrap unsigned.
// Only the array subscript wraps at Capacity, so all slots are usable.
template<class T, std::size_t Capacity>
class SpscRing {
    static_assert(std::has_single_bit(Capacity));
    static constexpr std::size_t mask = Capacity - 1;

    alignas(64) std::atomic<std::size_t> head_{0};
    alignas(64) std::atomic<std::size_t> tail_{0};
    alignas(64) std::array<T, Capacity> slots_{};

public:
    bool try_push(const T& item) {
        // Only this thread advances head, so its own load needs no fence.
        const auto head = head_.load(std::memory_order_relaxed);
        // Acquire pairs with the consumer's release before we reuse a slot.
        if (head - tail_.load(std::memory_order_acquire) == Capacity) return false;
        slots_[head & mask] = item;
        // Publish only after the slot contains the complete message.
        head_.store(head + 1, std::memory_order_release);
        return true;
    }

    bool try_pop(T& item) {
        // Only this thread advances tail, so its own load needs no fence.
        const auto tail = tail_.load(std::memory_order_relaxed);
        // Acquire makes the producer's slot write visible before we read.
        if (tail == head_.load(std::memory_order_acquire)) return false;
        item = slots_[tail & mask];
        // Release the slot only after the copy has finished.
        tail_.store(tail + 1, std::memory_order_release);
        return true;
    }
};

} // namespace itch
