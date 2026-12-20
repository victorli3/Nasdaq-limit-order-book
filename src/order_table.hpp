#pragma once

#include "book_baseline.hpp"

#include <bit>
#include <stdexcept>

namespace itch {

// One fixed array contains both the lookup keys and the orders. Valid resting
// orders always have shares, so every 64-bit reference (including zero) is usable.
class OrderTable {
    struct Slot {
        std::uint64_t ref;
        Order order;
    };

    std::vector<Slot> slots_;
    std::size_t mask_;
    int shift_;
    std::size_t live_ = 0;

    std::size_t home(std::uint64_t ref) const {
        // Use high bits of the product to spread sequential ITCH references.
        return (ref * 0x9e3779b97f4a7c15ULL) >> shift_;
    }

public:
    explicit OrderTable(std::uint32_t capacity)
        : slots_(std::bit_ceil(std::size_t{2} * capacity)), mask_(slots_.size() - 1),
          shift_(64 - std::countr_zero(slots_.size())) {
        if (!capacity) throw std::invalid_argument("zero order capacity");
    }

    std::size_t size() const { return live_; }

    // Find either the matching slot or the first vacant slot along its probe.
    std::size_t slot(std::uint64_t ref) const {
        auto i = home(ref);
        while (slots_[i].order.shares && slots_[i].ref != ref) i = (i + 1) & mask_;
        return i;
    }

    Order& order(std::size_t i) { return slots_[i].order; }
    bool contains(std::uint64_t ref) const { return slots_[slot(ref)].order.shares != 0; }

    const Order& at(std::uint64_t ref) const {
        const auto& value = slots_[slot(ref)].order;
        if (!value.shares) throw std::out_of_range("unknown reference");
        return value;
    }

    bool insert(std::uint64_t ref, Order value) {
        const auto i = slot(ref);
        if (slots_[i].order.shares) return false;
        if (live_ >= slots_.size() / 2) {
            throw std::length_error("BookFast order capacity exceeded");
        }
        slots_[i] = {ref, value};
        ++live_;
        return true;
    }

    void erase(std::size_t hole) {
        // Move a later entry back only if its probe would cross this hole.
        // Masked distances work across the end of the array, without tombstones.
        for (auto i = (hole + 1) & mask_; slots_[i].order.shares; i = (i + 1) & mask_) {
            const auto start = home(slots_[i].ref);
            if (((hole - start) & mask_) < ((i - start) & mask_)) {
                slots_[hole] = slots_[i];
                hole = i;
            }
        }
        slots_[hole].order.shares = 0;
        --live_;
    }
};

} // namespace itch
