#pragma once

#include <array>
#include <cstdint>
#include <string>

namespace itch {

using Stock = std::array<char, 8>;

inline std::string stock_symbol(const Stock& stock) {
    std::string name(stock.begin(), stock.end());
    while (!name.empty() && name.back() == ' ') {
        name.pop_back();
    }
    return name;
}

struct Header {
    std::uint16_t stock_locate;
    std::uint16_t tracking_number;
    std::uint64_t timestamp_ns;
};

struct StockDirectory {
    Header header;
    Stock stock;
};

struct AddOrder {
    Header header;
    std::uint64_t order_ref;
    char side;
    std::uint32_t shares;
    Stock stock;
    std::uint32_t price; // All prices are in ten-thousandths of a dollar.
};

struct AddOrderWithMpid {
    AddOrder order;
    std::array<char, 4> attribution;
};

struct OrderExecuted {
    Header header;
    std::uint64_t order_ref;
    std::uint32_t shares;
    std::uint64_t match_number;
};

struct OrderExecutedWithPrice {
    OrderExecuted execution;
    char printable;
    std::uint32_t execution_price;
};

struct OrderCancel {
    Header header;
    std::uint64_t order_ref;
    std::uint32_t shares;
};

struct OrderDelete {
    Header header;
    std::uint64_t order_ref;
};

struct OrderReplace {
    Header header;
    std::uint64_t original_ref;
    std::uint64_t new_ref;
    std::uint32_t shares;
    std::uint32_t price;
};

} // namespace itch
