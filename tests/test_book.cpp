#include "book_baseline.hpp"
#include "book_fast.hpp"
#include "check.hpp"

#include <limits>

namespace {

using namespace itch;

constexpr Header a{1, 0, 123};
constexpr Header b{3, 0, 456};
constexpr Stock alpha{'A', 'A', ' ', ' ', ' ', ' ', ' ', ' '};
constexpr Stock beta{'B', 'B', ' ', ' ', ' ', ' ', ' ', ' '};

void lifecycle() {
    BookBaseline book;
    book.on_directory({a, alpha});
    book.on_directory({b, beta});
    const auto& first = book.stocks()[1];
    CHECK(first.symbol == "AA");
    CHECK(first.bbo() == Bbo{});

    book.on_add({a, 1, 'B', 50, alpha, 99});
    book.on_add({a, 2, 'B', 100, alpha, 101});
    book.on_add_mpid({{a, 3, 'B', 20, alpha, 101}, {'N', 'S', 'D', 'Q'}});
    book.on_add_mpid({{a, 4, 'S', 40, alpha, 105}, {}});
    book.on_add({b, 5, 'S', 80, beta, 101});
    CHECK(first.bids.at(101) == Level{120, 2});
    CHECK(first.bbo() == Bbo{101, 120, 105, 40});
    CHECK(book.stocks()[3].bbo() == Bbo{0, 0, 101, 80});

    book.on_execute({a, 2, 30, 17});
    CHECK(first.bids.at(101) == Level{90, 2});
    // Non-printable C still reduces the resting bid, even at a different execution price.
    book.on_execute_price({{a, 2, 70, 18}, 'N', 99});
    CHECK(first.bids.at(101) == Level{20, 1});
    CHECK(first.bids.at(99) == Level{50, 1});
    CHECK(!book.orders().contains(2));

    book.on_cancel({a, 3, 15});
    CHECK(first.bbo() == Bbo{101, 5, 105, 40});
    book.on_cancel({a, 3, 5});
    CHECK(!first.bids.contains(101));
    CHECK(first.bbo() == Bbo{99, 50, 105, 40});
    book.on_delete({a, 1});
    CHECK(first.bids.empty());
    book.on_execute({a, 4, 40, 19});
    CHECK(first.bbo() == Bbo{});
    CHECK(book.orders().size() == 1);
    CHECK(book.peak_live_orders() == 5);
    CHECK(book.unresolved_order_references() == 0 && book.quantity_errors() == 0);
}

void replacements() {
    BookBaseline book;
    book.on_add({b, 1, 'S', 35, beta, 108});
    book.on_add({b, 2, 'S', 45, beta, 106});
    book.on_add({a, 3, 'B', 10, alpha, 105});
    const auto& second = book.stocks()[3];
    CHECK(second.symbol == "BB");
    book.on_replace({b, 2, 4, 65, 108});
    CHECK(!book.orders().contains(2));
    CHECK(book.orders().at(4).locate == 3 && book.orders().at(4).side == 'S');
    CHECK(second.asks.size() == 1);
    CHECK(second.asks.at(108) == Level{100, 2});
    book.on_replace({b, 4, 5, 10, 104});
    CHECK(second.bbo() == Bbo{0, 0, 104, 10});
    book.on_delete({b, 5});
    CHECK(second.bbo() == Bbo{0, 0, 108, 35});
    CHECK(book.stocks()[1].bbo() == Bbo{105, 10, 0, 0});
    CHECK(book.peak_live_orders() == 3);
    CHECK(book.unresolved_order_references() == 0 && book.quantity_errors() == 0);
}

void wide_totals() {
    BookBaseline book;
    constexpr auto ref = 1ULL << 40;
    constexpr auto shares = std::numeric_limits<std::uint32_t>::max();
    book.on_add({a, ref + 1, 'B', shares, alpha, 10});
    book.on_add({a, 1, 'B', 1, alpha, 10});
    CHECK(book.stocks()[1].bbo().bid_sz == 1ULL << 32);
    book.on_delete({a, ref + 1});
    CHECK(book.stocks()[1].bids.at(10) == Level{1, 1});
}

void bad_updates_leave_orders_intact(auto book) {
    book.on_add({a, 1, 'B', 50, alpha, 100});
    book.on_add({b, 2, 'S', 20, beta, 110});
    book.on_execute({a, 99, 1, 1});
    book.on_execute_price({{b, 99, 1, 2}, 'Y', 110});
    book.on_cancel({a, 99, 1});
    book.on_delete({a, 99});
    book.on_replace({a, 99, 3, 50, 99});
    book.on_add({b, 1, 'S', 1, beta, 120});
    book.on_replace({a, 1, 2, 50, 99});
    CHECK(book.unresolved_order_references() == 7);
    book.on_add({a, 3, 'B', 0, alpha, 100});
    book.on_execute({a, 1, 51, 3});
    book.on_cancel({b, 2, 21});
    book.on_replace({a, 1, 3, 0, 99});
    CHECK(book.quantity_errors() == 4);
    CHECK(book.orders().size() == 2 && book.peak_live_orders() == 2);
    CHECK(book.stocks()[1].bbo() == Bbo{100, 50, 0, 0});
    CHECK(book.stocks()[3].bbo() == Bbo{0, 0, 110, 20});
}

void collisions() {
    BookFast book(4);
    // In an eight-slot table these three keys all start in the last slot.
    for (auto ref : {8, 21, 29}) book.on_add({a, std::uint64_t(ref), 'B', 10, alpha, 100});
    book.on_delete({a, 8});
    CHECK(book.orders().contains(21) && book.orders().contains(29));
    book.on_replace({a, 21, 0, 30, 99});
    CHECK(book.orders().contains(0) && book.orders().contains(29));
    book.on_add({a, 1ULL << 40, 'S', 4, alpha, 104});
    book.on_add({a, 1, 'S', 5, alpha, 104});
    bool full = false;
    try {
        book.on_add({a, 2, 'S', 7, alpha, 104});
    } catch (const std::length_error&) {
        full = true;
    }
    CHECK(full && book.orders().size() == 4);
    CHECK(book.stocks()[1].bbo() == Bbo{100, 10, 104, 9});
    book.on_delete({a, 29});
    CHECK(book.stocks()[1].bbo() == Bbo{99, 30, 104, 9});
}

} // namespace

int main() {
    lifecycle();
    replacements();
    wide_totals();
    bad_updates_leave_orders_intact(BookBaseline{});
    bad_updates_leave_orders_intact(BookFast{8});
    collisions();
}
