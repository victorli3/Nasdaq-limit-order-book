#include "book_baseline.hpp"
#include "mapped_file.hpp"
#include "parse.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string_view>
#include <sys/resource.h>
#include <vector>

namespace {

namespace fs = std::filesystem;
const fs::path snapshots_path = "results/snapshots.csv";
const fs::path report_path = "results/replay_baseline.json";
constexpr std::uint64_t hour_ns = 3'600'000'000'000;
constexpr std::string_view csv_header = "itch_ts_ns,locate,symbol,bid_px,bid_sz,ask_px,ask_sz\n";

std::ofstream output_file(const fs::path& path) {
    std::ofstream out(path);
    if (!out) {
        throw std::runtime_error("cannot write " + path.string());
    }
    out.exceptions(std::ios::failbit | std::ios::badbit);
    return out;
}

void write_bbo(std::ostream& out, std::uint64_t time, std::size_t locate,
               const std::string& symbol, const itch::Bbo& quote) {
    out << time << ',' << locate << ',' << symbol << ','
        << quote.bid_px << ',' << quote.bid_sz << ','
        << quote.ask_px << ',' << quote.ask_sz << '\n';
}

struct Replay {
    itch::BookBaseline book;
    std::ofstream snapshots = output_file(snapshots_path);
    std::ofstream changes;
    std::vector<itch::Bbo> previous;
    std::uint64_t now = 0;
    unsigned next_hour = 4;

    explicit Replay(const fs::path& bbo_path) {
        snapshots << "snapshot," << csv_header;
        if (!bbo_path.empty()) {
            changes = output_file(bbo_path);
            changes << csv_header;
            previous.resize(65536);
        }
    }

    void snapshot(std::string_view label, std::uint64_t time) {
        const auto& stocks = book.stocks();
        for (std::size_t locate = 1; locate < stocks.size(); ++locate) {
            const auto& stock = stocks[locate];
            if (!stock.symbol.empty()) {
                snapshots << label << ',';
                write_bbo(snapshots, time, locate, stock.symbol, stock.bbo());
            }
        }
    }

    void hours_before(std::uint64_t time) {
        // Wait for a strictly later message so all events at hh:00:00 are included.
        while (next_hour <= 20 && next_hour * hour_ns < time) {
            const auto label = (next_hour < 10 ? "0" : "") + std::to_string(next_hour) + ":00";
            snapshot(label, next_hour * hour_ns);
            ++next_hour;
        }
    }

    void on_timestamp(std::uint64_t time) {
        hours_before(time);
        now = time;
    }

    void changed(std::uint16_t locate) {
        if (!changes.is_open() || locate == 0) {
            return;
        }
        const auto& stock = book.stocks()[locate];
        const auto quote = stock.bbo();
        if (quote != previous[locate]) {
            write_bbo(changes, now, locate, stock.symbol, quote);
            previous[locate] = quote;
        }
    }

    void on_directory(const itch::StockDirectory& m) { book.on_directory(m); }
    void on_add(const itch::AddOrder& m) { changed(book.on_add(m)); }
    void on_add_mpid(const itch::AddOrderWithMpid& m) { changed(book.on_add_mpid(m)); }
    void on_execute(const itch::OrderExecuted& m) { changed(book.on_execute(m)); }
    void on_execute_price(const itch::OrderExecutedWithPrice& m) { changed(book.on_execute_price(m)); }
    void on_cancel(const itch::OrderCancel& m) { changed(book.on_cancel(m)); }
    void on_delete(const itch::OrderDelete& m) { changed(book.on_delete(m)); }
    void on_replace(const itch::OrderReplace& m) { changed(book.on_replace(m)); }

    void finish() {
        hours_before(now + 1);
        snapshot("EOF", now);
        snapshots.close();
        if (changes.is_open()) {
            changes.close();
        }
    }
};

long peak_memory_kib() {
    struct rusage usage {};
    if (getrusage(RUSAGE_SELF, &usage) != 0) {
        throw std::runtime_error("cannot read peak resident memory");
    }
    return usage.ru_maxrss;
}

std::string report(const itch::BookBaseline& book, std::uint64_t messages, double seconds) {
    const auto& stocks = book.stocks();
    const auto crossed = std::count_if(stocks.begin(), stocks.end(), [](const auto& stock) {
        const auto q = stock.bbo();
        return q.bid_sz && q.ask_sz && q.bid_px > q.ask_px;
    });
    const auto rate = static_cast<std::uint64_t>(messages / seconds);
    std::ostringstream out;
    out << "{\n  \"total_messages\": " << messages
        << ",\n  \"messages_per_second\": " << rate
        << ",\n  \"unresolved_order_references\": " << book.unresolved_order_references()
        << ",\n  \"quantity_errors\": " << book.quantity_errors()
        << ",\n  \"books_crossed_at_eof\": " << crossed
        << ",\n  \"peak_live_orders\": " << book.peak_live_orders()
        << ",\n  \"peak_memory_kib\": " << peak_memory_kib() << "\n}\n";
    return out.str();
}

void check_paths(const fs::path& input, const fs::path& bbo) {
    // Truncating the mapped input via an output path can cause SIGBUS.
    std::vector<fs::path> paths{input, snapshots_path, report_path};
    if (!bbo.empty()) {
        paths.push_back(bbo);
    }
    for (std::size_t i = 0; i < paths.size(); ++i) {
        auto& path = paths[i];
        path = fs::weakly_canonical(fs::absolute(path));
        for (std::size_t j = 0; j < i; ++j) {
            const auto& other = paths[j];
            if (path == other || (fs::exists(path) && fs::exists(other) && fs::equivalent(path, other))) {
                throw std::runtime_error("input and output files must be distinct");
            }
        }
    }
}

int run(const fs::path& input, const fs::path& bbo) {
    const itch::MappedFile file(input.c_str());
    fs::create_directories("results");
    check_paths(input, bbo);
    Replay replay(bbo);
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    const auto counts = itch::parse(file.bytes(), replay);
    replay.finish();
    const std::chrono::duration<double> elapsed = Clock::now() - start;

    const auto json = report(replay.book, itch::total_messages(counts), elapsed.count());
    auto output = output_file(report_path);
    output << json;
    output.close();
    std::cout << json;
    if (replay.book.unresolved_order_references() || replay.book.quantity_errors()) {
        std::cerr << "itch-replay: invalid order updates, see results/replay_baseline.json\n";
        return 1;
    }
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    const bool with_bbo = argc == 4 && std::string_view(argv[2]) == "--bbo-csv" && *argv[3];
    if (argc != 2 && !with_bbo) {
        std::cerr << "usage: itch-replay <file> [--bbo-csv PATH]\n";
        return 1;
    }
    try {
        return run(argv[1], with_bbo ? argv[3] : "");
    } catch (const std::exception& error) {
        std::cerr << "itch-replay: " << error.what() << '\n';
        return 1;
    }
}
