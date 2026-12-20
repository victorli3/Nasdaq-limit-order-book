#include "book_fast.hpp"

#include <algorithm>
#include <stdexcept>

namespace itch {

Bbo FastStock::bbo() const {
    Bbo result;
    if (!bids.empty()) {
        result.bid_px = bids.back().first;
        result.bid_sz = bids.back().second.shares;
    }
    if (!asks.empty()) {
        result.ask_px = asks.back().first;
        result.ask_sz = asks.back().second.shares;
    }
    return result;
}

// Both sides put the best price at the back. Search only for deeper levels.
static auto position(FastStock::Levels& levels, char side, std::uint32_t price) {
    const auto before = [side](const auto& level, std::uint32_t key) {
        return side == 'B' ? level.first < key : level.first > key;
    };
    if (levels.empty() || before(levels.back(), price)) return levels.end();
    if (levels.back().first == price) return levels.end() - 1;
    return std::lower_bound(levels.begin(), levels.end(), price, before);
}

FastStock& BookFast::stock(std::uint16_t locate) {
    if (locate == 0) {
        throw std::runtime_error("stock locate zero is reserved for market-wide messages");
    }
    if (locate >= stocks_.size()) {
        stocks_.resize(locate + 1);
    }
    return stocks_[locate];
}

void BookFast::on_directory(const StockDirectory& msg) {
    stock(msg.header.stock_locate).symbol = stock_symbol(msg.stock);
}

std::uint16_t BookFast::on_add(const AddOrder& msg) {
    if (msg.side != 'B' && msg.side != 'S') {
        throw std::runtime_error("invalid order side");
    }
    if (msg.shares == 0) {
        ++quantity_errors_;
        return 0;
    }
    const auto locate = msg.header.stock_locate;
    auto& book = stock(locate);
    const auto added = insert(msg.order_ref, {locate, msg.side, msg.shares, msg.price});
    if (added && book.symbol.empty()) {
        book.symbol = stock_symbol(msg.stock);
    }
    return added;
}

std::uint16_t BookFast::insert(std::uint64_t ref, Order order) {
    if (!orders_.insert(ref, order)) {
        ++unresolved_;
        return 0;
    }
    auto& book = stocks_[order.locate];
    auto& levels = order.side == 'B' ? book.bids : book.asks;
    auto level = position(levels, order.side, order.price);
    if (level == levels.end() || level->first != order.price) {
        level = levels.emplace(level, order.price, Level{});
    }
    level->second.shares += order.shares;
    ++level->second.order_count;
    peak_live_orders_ = std::max(peak_live_orders_, orders_.size());
    return order.locate;
}

std::uint16_t BookFast::reduce(std::uint64_t ref, std::uint32_t shares) {
    const auto index = orders_.slot(ref);
    if (!orders_.order(index).shares) {
        ++unresolved_;
        return 0;
    }
    if (shares == 0 || shares > orders_.order(index).shares) {
        ++quantity_errors_;
        return 0;
    }
    return subtract(index, shares);
}

std::uint16_t BookFast::subtract(std::size_t index, std::uint32_t shares) {
    auto& order = orders_.order(index);
    const auto locate = order.locate;
    auto& book = stocks_[locate];
    auto& levels = order.side == 'B' ? book.bids : book.asks;
    const auto level = position(levels, order.side, order.price);
    level->second.shares -= shares;
    order.shares -= shares;
    if (order.shares == 0) {
        if (--level->second.order_count == 0) {
            levels.erase(level);
        }
        orders_.erase(index);
    }
    return locate;
}

std::uint16_t BookFast::on_delete(const OrderDelete& msg) {
    const auto index = orders_.slot(msg.order_ref);
    if (!orders_.order(index).shares) {
        ++unresolved_;
        return 0;
    }
    return subtract(index, orders_.order(index).shares);
}

std::uint16_t BookFast::on_replace(const OrderReplace& msg) {
    const auto index = orders_.slot(msg.original_ref);
    // Reject a bad replacement before removing the still-valid resting order.
    if (!orders_.order(index).shares || orders_.contains(msg.new_ref)) {
        ++unresolved_;
        return 0;
    }
    if (msg.shares == 0) {
        ++quantity_errors_;
        return 0;
    }
    const Order old = orders_.order(index);
    subtract(index, old.shares);
    return insert(msg.new_ref, {old.locate, old.side, msg.shares, msg.price});
}

} // namespace itch
