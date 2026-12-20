#include "book_baseline.hpp"
#include "book_fast.hpp"
#include "check.hpp"

#include <algorithm>
#include <random>
#include <utility>
#include <vector>

namespace {

struct Entry {
    std::uint64_t ref;
    std::uint16_t locate;
    char side;
    std::uint32_t price;
    std::uint32_t shares;
};

// The reference has no index or cached totals. Every query scans the live orders.
struct NaiveBook {
    std::vector<Entry> orders;

    auto find(std::uint64_t ref) {
        return std::find_if(orders.begin(), orders.end(), [ref](const auto& o) {
            return o.ref == ref;
        });
    }

    itch::Level level(std::uint16_t locate, char side, std::uint32_t price) const {
        itch::Level result;
        for (const auto& o : orders) {
            if (o.locate == locate && o.side == side && o.price == price) {
                result.shares += o.shares;
                ++result.order_count;
            }
        }
        return result;
    }

    itch::Bbo best(std::uint16_t locate) const {
        itch::Bbo result;
        for (const auto& o : orders) {
            if (o.locate != locate) {
                continue;
            }
            const bool buy = o.side == 'B';
            auto& price = buy ? result.bid_px : result.ask_px;
            auto& size = buy ? result.bid_sz : result.ask_sz;
            if (!size || (buy ? o.price > price : o.price < price)) {
                price = o.price;
                size = o.shares;
            } else if (o.price == price) {
                size += o.shares;
            }
        }
        return result;
    }
};

template<class Book>
struct Sequence {
    std::mt19937 rng;
    Book book;
    NaiveBook naive;
    std::size_t peak = 0;
    std::uint64_t next_ref = 1ULL << 40;

    Sequence(unsigned seed, Book b) : rng(seed), book(std::move(b)) {}

    std::uint32_t draw(std::uint32_t n) {
        return std::uniform_int_distribution<std::uint32_t>(0, n - 1)(rng);
    }

    void add() {
        const auto locate = static_cast<std::uint16_t>(1 + draw(4));
        const char side = draw(2) ? 'B' : 'S';
        const itch::Stock symbol{static_cast<char>('A' + locate), ' ', ' ', ' ', ' ', ' ', ' ', ' '};
        // A short price range forces orders to share levels and replacements to collide on price.
        const auto price = 100 + draw(6);
        const auto shares = 1 + draw(500);
        const itch::AddOrder msg{{locate, 0, 0}, next_ref++, side, shares, symbol, price};
        if (draw(2)) {
            book.on_add(msg);
        } else {
            book.on_add_mpid({msg, {}});
        }
        naive.orders.push_back({msg.order_ref, locate, side, price, shares});
    }

    void modify() {
        const auto ref = naive.orders[draw(naive.orders.size())].ref;
        const auto it = naive.find(ref);
        const itch::Header header{it->locate, 0, 0};
        const auto shares = draw(3) ? 1 + draw(it->shares) : it->shares;
        switch (draw(5)) {
        case 0: book.on_execute({header, ref, shares, 1}); break;
        case 1: book.on_execute_price({{header, ref, shares, 2}, 'N', it->price + 10}); break;
        case 2: book.on_cancel({header, ref, shares}); break;
        case 3:
            book.on_delete({header, ref});
            naive.orders.erase(it);
            return;
        case 4:
            it->ref = next_ref++;
            it->shares = 1 + draw(500);
            it->price = 100 + draw(6);
            book.on_replace({header, ref, it->ref, it->shares, it->price});
            return;
        }
        it->shares -= shares;
        if (!it->shares) {
            naive.orders.erase(it);
        }
    }

    void compare() const {
        CHECK(book.unresolved_order_references() == 0 && book.quantity_errors() == 0);
        CHECK(book.orders().size() == naive.orders.size());
        CHECK(book.peak_live_orders() == peak);
        for (const auto& o : naive.orders) {
            CHECK(book.orders().contains(o.ref));
            const auto& actual = book.orders().at(o.ref);
            CHECK(actual.locate == o.locate && actual.side == o.side);
            CHECK(actual.price == o.price && actual.shares == o.shares);
        }
        std::size_t counted = 0;
        for (std::size_t i = 1; i < book.stocks().size(); ++i) {
            const auto& stock = book.stocks()[i];
            CHECK(stock.bbo() == naive.best(i));
            for (char side : {'B', 'S'}) {
                const auto& levels = side == 'B' ? stock.bids : stock.asks;
                for (const auto& [price, level] : levels) {
                    CHECK(level.order_count > 0 && level == naive.level(i, side, price));
                    counted += level.order_count;
                }
            }
        }
        CHECK(counted == naive.orders.size());
    }

    void run(unsigned steps) {
        for (unsigned i = 0; i < steps; ++i) {
            if (naive.orders.empty() || draw(100) < 35) {
                add();
            } else {
                modify();
            }
            peak = std::max(peak, naive.orders.size());
            compare();
        }
    }
};

} // namespace

int main() {
    constexpr unsigned sequences = 3000;
    constexpr unsigned steps = 100;
    for (unsigned seed = 0; seed < sequences; ++seed) {
        Sequence(seed, itch::BookBaseline{}).run(steps);
        Sequence(seed, itch::BookFast{steps}).run(steps);
    }
    std::cout << sequences << " sequences, " << sequences * steps << " updates checked per book\n";
}
