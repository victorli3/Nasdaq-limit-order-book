#include "book_baseline.hpp"

#include <algorithm>
#include <stdexcept>

namespace itch {

Bbo StockBook::bbo() const {
    Bbo result;
    if (!bids.empty()) {
        const auto& [price, level] = *bids.rbegin();
        result.bid_px = price;
        result.bid_sz = level.shares;
    }
    if (!asks.empty()) {
        const auto& [price, level] = *asks.begin();
        result.ask_px = price;
        result.ask_sz = level.shares;
    }
    return result;
}

StockBook& BookBaseline::stock(std::uint16_t locate) {
    if (locate == 0) {
        throw std::runtime_error("stock locate zero is reserved for market-wide messages");
    }
    if (locate >= stocks_.size()) {
        stocks_.resize(locate + 1);
    }
    return stocks_[locate];
}

void BookBaseline::on_directory(const StockDirectory& msg) {
    stock(msg.header.stock_locate).symbol = stock_symbol(msg.stock);
}

std::uint16_t BookBaseline::on_add(const AddOrder& msg) {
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

std::uint16_t BookBaseline::insert(std::uint64_t ref, Order order) {
    if (!orders_.try_emplace(ref, order).second) {
        ++unresolved_;
        return 0;
    }
    auto& book = stocks_[order.locate];
    auto& levels = order.side == 'B' ? book.bids : book.asks;
    auto& level = levels[order.price];
    level.shares += order.shares;
    ++level.order_count;
    peak_live_orders_ = std::max(peak_live_orders_, orders_.size());
    return order.locate;
}

std::uint16_t BookBaseline::reduce(std::uint64_t ref, std::uint32_t shares) {
    const auto it = orders_.find(ref);
    if (it == orders_.end()) {
        ++unresolved_;
        return 0;
    }
    if (shares == 0 || shares > it->second.shares) {
        ++quantity_errors_;
        return 0;
    }
    return subtract(it, shares);
}

std::uint16_t BookBaseline::subtract(Orders::iterator it, std::uint32_t shares) {
    auto& order = it->second;
    const auto locate = order.locate;
    auto& book = stocks_[locate];
    auto& levels = order.side == 'B' ? book.bids : book.asks;
    const auto level = levels.find(order.price);
    level->second.shares -= shares;
    order.shares -= shares;
    if (order.shares == 0) {
        if (--level->second.order_count == 0) {
            levels.erase(level);
        }
        orders_.erase(it);
    }
    return locate;
}

std::uint16_t BookBaseline::on_delete(const OrderDelete& msg) {
    const auto it = orders_.find(msg.order_ref);
    if (it == orders_.end()) {
        ++unresolved_;
        return 0;
    }
    return subtract(it, it->second.shares);
}

std::uint16_t BookBaseline::on_replace(const OrderReplace& msg) {
    const auto it = orders_.find(msg.original_ref);
    // Reject a bad replacement before removing the still-valid resting order.
    if (it == orders_.end() || orders_.contains(msg.new_ref)) {
        ++unresolved_;
        return 0;
    }
    if (msg.shares == 0) {
        ++quantity_errors_;
        return 0;
    }
    const Order old = it->second;
    subtract(it, old.shares);
    return insert(msg.new_ref, {old.locate, old.side, msg.shares, msg.price});
}

} // namespace itch
