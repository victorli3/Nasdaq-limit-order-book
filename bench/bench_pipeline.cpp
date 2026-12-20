#include "book_fast.hpp"
#include "histogram.hpp"
#include "mapped_file.hpp"
#include "parse.hpp"
#include "spsc_ring.hpp"

#include <atomic>
#include <chrono>
#include <exception>
#include <fstream>
#include <iostream>
#include <mutex>
#include <queue>
#include <sched.h>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <variant>

namespace {
using namespace itch;
using Clock = std::chrono::steady_clock;
constexpr std::size_t capacity = 1024;
using Message = std::variant<std::monostate, StockDirectory, AddOrder, AddOrderWithMpid,
                             OrderExecuted, OrderExecutedWithPrice, OrderCancel,
                             OrderDelete, OrderReplace>;

struct Item {
    Message message;
    std::uint64_t sequence;
    Clock::time_point start;
};

class MutexQueue {
    std::mutex mutex_;
    std::queue<Item> items_;
public:
    bool try_push(const Item& item) {
        std::lock_guard lock(mutex_);
        if (items_.size() == capacity) return false;
        items_.push(item);
        return true;
    }
    bool try_pop(Item& item) {
        std::lock_guard lock(mutex_);
        if (items_.empty()) return false;
        item = items_.front();
        items_.pop();
        return true;
    }
};

struct Cores { int producer, consumer; };

Cores cores() {
    cpu_set_t allowed;
    if (sched_getaffinity(0, sizeof(allowed), &allowed)) throw std::runtime_error("CPU affinity");
    int first = -1;
    std::string siblings;
    for (int i = 0; i < CPU_SETSIZE; ++i) {
        if (!CPU_ISSET(i, &allowed)) continue;
        std::ifstream file("/sys/devices/system/cpu/cpu" + std::to_string(i)
                           + "/topology/thread_siblings_list");
        std::string group;
        if (!(file >> group)) throw std::runtime_error("cannot read CPU topology");
        if (first == -1) {
            first = i;
            siblings = group;
        } else if (group != siblings) return {first, i};
    }
    throw std::runtime_error("two available cores required");
}

void pin(int cpu) {
    cpu_set_t mask;
    CPU_ZERO(&mask);
    CPU_SET(cpu, &mask);
    if (sched_setaffinity(0, sizeof(mask), &mask)) throw std::runtime_error("cannot pin thread");
}

template<class Queue>
struct Producer {
    Queue& queue;
    std::atomic<bool>& stop;
    std::uint64_t sent = 0;

    void send(Message msg) {
        Item item{msg, sent++, {}};
        do {
            // Include the successful push attempt, excluding prior full-queue retries.
            item.start = Clock::now();
            if (queue.try_push(item)) return;
            std::this_thread::yield();
        } while (!stop.load());
        throw std::runtime_error("consumer stopped");
    }

    void on_directory(const StockDirectory& m) { send(m); }
    void on_add(const AddOrder& m) { send(m); }
    void on_add_mpid(const AddOrderWithMpid& m) { send(m); }
    void on_execute(const OrderExecuted& m) { send(m); }
    void on_execute_price(const OrderExecutedWithPrice& m) { send(m); }
    void on_cancel(const OrderCancel& m) { send(m); }
    void on_delete(const OrderDelete& m) { send(m); }
    void on_replace(const OrderReplace& m) { send(m); }
};

struct Apply {
    BookFast& book;
    void operator()(std::monostate) const {}
    void operator()(const StockDirectory& m) const { book.on_directory(m); }
    void operator()(const AddOrder& m) const { book.on_add(m); }
    void operator()(const AddOrderWithMpid& m) const { book.on_add_mpid(m); }
    void operator()(const OrderExecuted& m) const { book.on_execute(m); }
    void operator()(const OrderExecutedWithPrice& m) const { book.on_execute_price(m); }
    void operator()(const OrderCancel& m) const { book.on_cancel(m); }
    void operator()(const OrderDelete& m) const { book.on_delete(m); }
    void operator()(const OrderReplace& m) const { book.on_replace(m); }
};

void consume(auto& queue, std::atomic<bool>& stop, BookFast& book, bench::Histogram& latency) {
    Item item{};
    while (!stop.load()) {
        if (!queue.try_pop(item)) {
            std::this_thread::yield();
            continue;
        }
        if (item.sequence != latency.samples) throw std::runtime_error("out-of-order message");
        if (std::holds_alternative<std::monostate>(item.message)) return;
        std::visit(Apply{book}, item.message);
        const auto elapsed = Clock::now() - item.start;
        latency.add(std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count());
    }
}

void compare(const BookFast& actual, const BookFast& expected) {
    if (actual.unresolved_order_references() || actual.quantity_errors() ||
        actual.peak_live_orders() != expected.peak_live_orders() ||
        actual.orders().size() != expected.orders().size() ||
        actual.stocks().size() != expected.stocks().size()) {
        throw std::runtime_error("pipeline replay failed");
    }
    for (std::size_t i = 0; i < actual.stocks().size(); ++i) {
        const auto& a = actual.stocks()[i];
        const auto& b = expected.stocks()[i];
        if (a.symbol != b.symbol || a.bids != b.bids || a.asks != b.asks) {
            throw std::runtime_error("pipeline levels differ from serial replay");
        }
    }
}

template<class Queue>
bench::Histogram run(Bytes input, int cpu, const BookFast& expected) {
    BookFast book;
    Queue queue;
    bench::Histogram latency;
    std::atomic<bool> stop{false};
    std::exception_ptr error;
    std::atomic<bool> ready{false};
    std::thread consumer([&] {
        try {
            pin(cpu);
            ready.store(true);
            ready.notify_one();
            consume(queue, stop, book, latency);
        } catch (...) {
            error = std::current_exception();
            stop.store(true);
            ready.store(true);
            ready.notify_one();
        }
    });
    ready.wait(false);
    Producer<Queue> producer{queue, stop};
    try {
        parse(input, producer);
        producer.send(std::monostate{});
    } catch (...) {
        stop.store(true);
        consumer.join();
        if (error) std::rethrow_exception(error);
        throw;
    }
    consumer.join();
    if (error) std::rethrow_exception(error);
    compare(book, expected);
    return latency;
}

void benchmark(Bytes bytes) {
    const auto cpus = cores();
    pin(cpus.producer);
    BookFast expected;
    const auto counts = parse(bytes, expected);
    if (expected.unresolved_order_references() || expected.quantity_errors()) {
        throw std::runtime_error("invalid input orders");
    }
    std::uint64_t updates = 0;
    for (char type : std::string_view("RAFECXDU")) updates += counts.by_type[type];
    if (!updates) throw std::runtime_error("no book messages");
    std::cout << "queue,run,producer_cpu,consumer_cpu,capacity,frames,updates,p50_ns,p99_ns,p999_ns,max_ns\n";
    // One warm-up pair, then alternate the order of the five measured pairs.
    for (int trial = 0; trial <= 5; ++trial) {
        for (int step = 0; step < 2; ++step) {
            const bool ring = (trial + step) % 2 == 0;
            auto h = ring ? run<SpscRing<Item, capacity>>(bytes, cpus.consumer, expected)
                          : run<MutexQueue>(bytes, cpus.consumer, expected);
            if (h.samples != updates) throw std::runtime_error("wrong update count");
            if (!trial) continue;
            std::cout << (ring ? "SPSC" : "Mutex") << ',' << trial << ',' << cpus.producer
                      << ',' << cpus.consumer << ',' << capacity << ',' << total_messages(counts)
                      << ',' << h.samples << ',' << h.percentile(500) << ',' << h.percentile(990)
                      << ',' << h.percentile(999) << ',' << h.maximum << std::endl;
        }
    }
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc != 2) throw std::runtime_error("usage: bench_pipeline <file>");
        const itch::MappedFile file(argv[1]);
        benchmark(file.bytes());
    } catch (const std::exception& e) {
        std::cerr << "bench_pipeline: " << e.what() << '\n';
        return 1;
    }
}
