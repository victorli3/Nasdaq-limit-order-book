#pragma once

#include "messages.hpp"

#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace itch {

struct Order {
    std::uint16_t locate;
    char side;
    std::uint32_t shares;
    std::uint32_t price;
};

struct Level {
    std::uint64_t shares = 0;
    std::uint64_t order_count = 0;

    bool operator==(const Level&) const = default;
};

struct Bbo {
    std::uint32_t bid_px = 0;
    std::uint64_t bid_sz = 0;
    std::uint32_t ask_px = 0;
    std::uint64_t ask_sz = 0;

    bool operator==(const Bbo&) const = default;
};

struct StockBook {
    std::string symbol;
    std::map<std::uint32_t, Level> bids;
    std::map<std::uint32_t, Level> asks;

    Bbo bbo() const;
};

class BookBaseline {
public:
    void on_directory(const StockDirectory& msg);

    // Return the resting order's locate, or zero if the update was rejected.
    std::uint16_t on_add(const AddOrder& msg);
    std::uint16_t on_add_mpid(const AddOrderWithMpid& msg) { return on_add(msg.order); }
    std::uint16_t on_execute(const OrderExecuted& msg) { return reduce(msg.order_ref, msg.shares); }
    std::uint16_t on_execute_price(const OrderExecutedWithPrice& msg) {
        return on_execute(msg.execution);
    }
    std::uint16_t on_cancel(const OrderCancel& msg) { return reduce(msg.order_ref, msg.shares); }
    std::uint16_t on_delete(const OrderDelete& msg);
    std::uint16_t on_replace(const OrderReplace& msg);

    const auto& orders() const { return orders_; }
    const auto& stocks() const { return stocks_; }
    std::size_t peak_live_orders() const { return peak_live_orders_; }
    std::uint64_t unresolved_order_references() const { return unresolved_; }
    std::uint64_t quantity_errors() const { return quantity_errors_; }

private:
    using Orders = std::unordered_map<std::uint64_t, Order>;
    Orders orders_;
    std::vector<StockBook> stocks_;
    std::size_t peak_live_orders_ = 0;
    std::uint64_t unresolved_ = 0;
    std::uint64_t quantity_errors_ = 0;

    StockBook& stock(std::uint16_t locate);
    std::uint16_t insert(std::uint64_t ref, Order order);
    std::uint16_t reduce(std::uint64_t ref, std::uint32_t shares);
    std::uint16_t subtract(Orders::iterator it, std::uint32_t shares);
};

} // namespace itch
