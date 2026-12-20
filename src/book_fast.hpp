#pragma once

#include "order_table.hpp"

namespace itch {

class BookFast {
public:
    explicit BookFast(std::uint32_t capacity = 1u << 21) : orders_(capacity) {}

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
    OrderTable orders_;
    std::vector<StockBook> stocks_;
    std::size_t peak_live_orders_ = 0;
    std::uint64_t unresolved_ = 0;
    std::uint64_t quantity_errors_ = 0;

    StockBook& stock(std::uint16_t locate);
    std::uint16_t insert(std::uint64_t ref, Order order);
    std::uint16_t reduce(std::uint64_t ref, std::uint32_t shares);
    std::uint16_t subtract(std::size_t index, std::uint32_t shares);
};

} // namespace itch
