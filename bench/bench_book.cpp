#include "book_baseline.hpp"
#include "book_fast.hpp"
#include "mapped_file.hpp"
#include "parse.hpp"
#include "timing.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string_view>

namespace {

constexpr std::array<std::string_view, 10> names{"all", "R", "A", "F", "E", "C", "X", "D", "U", "empty"};
constexpr int trials = 5;
using Histograms = std::array<bench::Histogram, names.size()>;

template<class Book>
struct Timed {
    Book& book;
    bench::Calibration clock;
    Histograms& hist;

    template<auto update, class Message>
    void measure(unsigned type, const Message& msg) {
        // Force the parser to finish materializing the message before the first stamp.
        asm volatile("" : : "m"(msg) : "memory");
        const auto start = bench::stamp();
        (book.*update)(msg);
        const auto end = bench::stamp();
        const auto ns = clock.elapsed(end - start);
        hist[type].add(ns);
        hist[0].add(ns);
    }

    void on_directory(const auto& m)     { measure<&Book::on_directory>(1, m); }
    void on_add(const auto& m)           { measure<&Book::on_add>(2, m); }
    void on_add_mpid(const auto& m)      { measure<&Book::on_add_mpid>(3, m); }
    void on_execute(const auto& m)       { measure<&Book::on_execute>(4, m); }
    void on_execute_price(const auto& m) { measure<&Book::on_execute_price>(5, m); }
    void on_cancel(const auto& m)        { measure<&Book::on_cancel>(6, m); }
    void on_delete(const auto& m)        { measure<&Book::on_delete>(7, m); }
    void on_replace(const auto& m)       { measure<&Book::on_replace>(8, m); }
};

struct Run {
    Histograms hist;
    std::uint64_t messages;
    std::uint64_t rate;
    std::size_t peak;
};

void check(const auto& book) {
    if (book.unresolved_order_references() || book.quantity_errors()) {
        throw std::runtime_error("invalid order update during benchmark");
    }
}

template<class Book>
void throughput(itch::Bytes bytes, Run& run) {
    using namespace std::chrono;
    Book book;
    const auto start = steady_clock::now();
    const auto counts = itch::parse(bytes, book);
    const auto elapsed = duration_cast<nanoseconds>(steady_clock::now() - start).count();
    check(book);
    if (elapsed <= 0) throw std::runtime_error("empty timing interval");
    run.messages = itch::total_messages(counts);
    run.rate = run.messages * 1'000'000'000 / elapsed;
    run.peak = book.peak_live_orders();
}

template<class Book>
void latency(itch::Bytes bytes, bench::Calibration clock, Run& run) {
    bench::measure_empty(run.hist.back(), clock);
    Book book;
    Timed<Book> handler{book, clock, run.hist};
    const auto counts = itch::parse(bytes, handler);
    check(book);
    if (run.messages != itch::total_messages(counts) || run.peak != book.peak_live_orders()) {
        throw std::runtime_error("replay passes disagree");
    }
    for (std::size_t i = 1; i + 1 < names.size(); ++i) {
        if (run.hist[i].samples != counts.by_type[static_cast<unsigned>(names[i][0])]) {
            throw std::runtime_error("missing latency samples");
        }
    }
}

struct Summary {
    std::uint64_t count, p50, p99, p999, maximum;
};

Summary summarize(const bench::Histogram& h) {
    return {h.samples, h.percentile(500), h.percentile(990), h.percentile(999), h.maximum};
}

std::uint64_t median(std::array<std::uint64_t, trials> values) {
    std::sort(values.begin(), values.end());
    return values[trials / 2];
}

void row(std::ostream& out, std::string_view run, std::string_view type, Summary s) {
    out << run << ',' << type << ',' << s.count << ',';
    if (s.count) out << s.p50 << ',' << s.p99 << ',' << s.p999 << ',' << s.maximum;
    else out << ",,,";
    out << '\n';
}

using Runs = std::array<Run, trials>;

void write_latency(std::ostream& out, const Runs& runs) {
    out << "run,type,samples,p50_ns,p99_ns,p999_ns,max_ns\n";
    for (std::size_t i = 0; i < names.size(); ++i) {
        std::array<std::uint64_t, trials> p50, p99, p999, maximum;
        const auto count = runs[0].hist[i].samples;
        for (int r = 0; r < trials; ++r) {
            const auto s = summarize(runs[r].hist[i]);
            if (s.count != count) throw std::runtime_error("sample counts differ");
            row(out, std::to_string(r + 1), names[i], s);
            p50[r] = s.p50;
            p99[r] = s.p99;
            p999[r] = s.p999;
            maximum[r] = s.maximum;
        }
        const Summary summary{count, median(p50), median(p99), median(p999), median(maximum)};
        row(out, "median", names[i], summary);
        row(std::cout, "median", names[i], summary);
    }
}

void write_distribution(std::ostream& out, const Runs& runs) {
    out << "run,lower_ns,samples\n";
    for (int r = 0; r < trials; ++r) {
        const auto& h = runs[r].hist[0];
        for (std::size_t i = 0; i < h.buckets.size(); ++i) {
            if (h.buckets[i]) out << r + 1 << ',' << h.lower(i) << ',' << h.buckets[i] << '\n';
        }
    }
}

template<class Book>
void benchmark(const char* path, const std::string& name) {
    const int cpu = bench::pin_cpu();
    const auto clock = bench::calibrate();
    const itch::MappedFile input(path);
    Run warmup{};
    throughput<Book>(input.bytes(), warmup);
    latency<Book>(input.bytes(), clock, warmup);

    Runs runs{};
    std::array<std::uint64_t, trials> rates;
    for (int i = 0; i < trials; ++i) {
        throughput<Book>(input.bytes(), runs[i]);
        rates[i] = runs[i].rate;
    }
    for (auto& run : runs) latency<Book>(input.bytes(), clock, run);

    std::filesystem::create_directories("results/phase4");
    const auto base = "results/phase4/" + name;
    std::ofstream latency_csv(base + ".csv"), distribution(base + "_hist.csv");
    latency_csv.exceptions(std::ios::failbit | std::ios::badbit);
    distribution.exceptions(std::ios::failbit | std::ios::badbit);
    std::cout << "file " << path << "\nbook " << name << "\ncpu " << cpu
              << "\ncalibration_ticks " << clock.ticks << "\ncalibration_ns " << clock.ns
              << "\nmessages " << warmup.messages << "\npeak_live_orders " << warmup.peak
              << "\nmessages_per_second";
    for (auto rate : rates) std::cout << ' ' << rate;
    std::cout << "\nmedian_messages_per_second " << median(rates)
              << "\nrun,type,samples,p50_ns,p99_ns,p999_ns,max_ns\n";
    write_latency(latency_csv, runs);
    write_distribution(distribution, runs);
    latency_csv.close();
    distribution.close();
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 3 && std::string_view(argv[2]) == "baseline") {
            benchmark<itch::BookBaseline>(argv[1], argv[2]);
            return 0;
        }
        if (argc == 3 && std::string_view(argv[2]) == "fast") {
            benchmark<itch::BookFast>(argv[1], argv[2]);
            return 0;
        }
        std::cerr << "usage: bench_book <file> baseline|fast\n";
    } catch (const std::exception& error) {
        std::cerr << "bench_book: " << error.what() << '\n';
    }
    return 1;
}
