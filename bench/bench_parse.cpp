#include "mapped_file.hpp"
#include "parse.hpp"

#include <algorithm>
#include <bit>
#include <chrono>
#include <iostream>

namespace {

// Consume every decoded field so the optimizer can't reduce the benchmark
// to stepping over length prefixes. No order book, allocation or I/O here.
struct Checksum {
    std::uint64_t sum = 0;

    void include(const itch::Header& h) {
        sum += h.timestamp_ns + h.stock_locate + h.tracking_number;
    }

    void on_directory(const itch::StockDirectory& m) {
        include(m.header);
        sum += std::bit_cast<std::uint64_t>(m.stock);
    }
    void on_add(const itch::AddOrder& m) {
        include(m.header);
        sum += m.order_ref + m.side + m.shares + m.price + std::bit_cast<std::uint64_t>(m.stock);
    }
    void on_add_mpid(const itch::AddOrderWithMpid& m) {
        on_add(m.order);
        sum += std::bit_cast<std::uint32_t>(m.attribution);
    }
    void on_execute(const itch::OrderExecuted& m) {
        include(m.header);
        sum += m.order_ref + m.shares + m.match_number;
    }
    void on_execute_price(const itch::OrderExecutedWithPrice& m) {
        on_execute(m.execution);
        sum += m.execution_price + m.printable;
    }
    void on_cancel(const itch::OrderCancel& m) {
        include(m.header);
        sum += m.order_ref + m.shares;
    }
    void on_delete(const itch::OrderDelete& m) {
        include(m.header);
        sum += m.order_ref;
    }
    void on_replace(const itch::OrderReplace& m) {
        include(m.header);
        sum += m.original_ref + m.new_ref + m.shares + m.price;
    }
};

void benchmark(itch::Bytes bytes) {
    using Clock = std::chrono::steady_clock;
    Checksum warmup;
    const auto expected = itch::parse(bytes, warmup);
    const auto messages = itch::total_messages(expected);

    std::array<double, 5> rates{};
    for (double& rate : rates) {
        Checksum handler;
        const auto start = Clock::now();
        const auto counts = itch::parse(bytes, handler);
        const std::chrono::duration<double> elapsed = Clock::now() - start;
        if (handler.sum != warmup.sum || counts.by_type != expected.by_type ||
            counts.by_locate != expected.by_locate) {
            throw std::runtime_error("parse results changed between runs");
        }
        rate = messages / elapsed.count();
    }

    std::cout << "messages: " << messages << "\nchecksum: " << warmup.sum << "\nruns (messages/s):";
    for (double rate : rates) {
        std::cout << ' ' << static_cast<std::uint64_t>(rate);
    }
    std::sort(rates.begin(), rates.end());
    std::cout << "\nmedian: " << static_cast<std::uint64_t>(rates[rates.size() / 2])
              << " messages/s\n";
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: bench_parse <file>\n";
        return 1;
    }
    try {
        const itch::MappedFile file(argv[1]);
        benchmark(file.bytes());
    } catch (const std::exception& error) {
        std::cerr << "bench_parse: " << error.what() << '\n';
        return 1;
    }
}
