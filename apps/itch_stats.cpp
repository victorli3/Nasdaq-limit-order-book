#include "mapped_file.hpp"
#include "parse.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string_view>
#include <vector>

namespace {

struct Stats {
    std::map<std::string, std::uint16_t> symbols;
    std::uint64_t max_ref = 0;

    void on_directory(const itch::StockDirectory& msg) {
        std::string name(msg.stock.begin(), msg.stock.end());
        while (!name.empty() && name.back() == ' ') {
            name.pop_back();
        }
        if (!name.empty() && msg.header.stock_locate != 0) {
            symbols[name] = msg.header.stock_locate;
        }
    }

    void on_add(const itch::AddOrder& msg) { max_ref = std::max(max_ref, msg.order_ref); }
    void on_add_mpid(const itch::AddOrderWithMpid& msg) { on_add(msg.order); }
    void on_execute(const itch::OrderExecuted& msg) { max_ref = std::max(max_ref, msg.order_ref); }
    void on_execute_price(const itch::OrderExecutedWithPrice& msg) { on_execute(msg.execution); }
    void on_cancel(const itch::OrderCancel& msg) { max_ref = std::max(max_ref, msg.order_ref); }
    void on_delete(const itch::OrderDelete& msg) { max_ref = std::max(max_ref, msg.order_ref); }
    void on_replace(const itch::OrderReplace& msg) {
        max_ref = std::max({max_ref, msg.original_ref, msg.new_ref});
    }
};

struct SymbolCount {
    std::string symbol;
    std::uint64_t messages;
};

std::vector<SymbolCount> top_symbols(const Stats& stats, const itch::Counts& counts) {
    std::vector<SymbolCount> top;
    for (const auto& [name, locate] : stats.symbols) {
        top.push_back({name, counts.by_locate[locate]});
    }
    std::sort(top.begin(), top.end(), [](const SymbolCount& a, const SymbolCount& b) {
        if (a.messages != b.messages) {
            return a.messages > b.messages;
        }
        return a.symbol < b.symbol;
    });
    if (top.size() > 20) {
        top.resize(20);
    }
    return top;
}

// Symbols are ASCII. Escape unexpected bytes as well, including unknown types.
std::string json_string(std::string_view value) {
    constexpr char hex[] = "0123456789abcdef";
    std::string result = "\"";
    for (unsigned char c : value) {
        if (c < 32 || c >= 127 || c == '"' || c == '\\') {
            result += "\\u00";
            result += hex[c >> 4];
            result += hex[c & 15];
        } else {
            result += c;
        }
    }
    return result + '"';
}

std::string report(const Stats& stats, const itch::Counts& counts) {
    std::ostringstream out;
    const auto& types = counts.by_type;
    out << "{\n  \"total_messages\": " << itch::total_messages(counts)
        << ",\n  \"message_counts\": {";
    const char* separator = "";
    for (std::size_t i = 0; i < types.size(); ++i) {
        if (types[i] != 0) {
            out << separator << "\n    " << json_string(std::string(1, static_cast<char>(i)))
                << ": " << types[i];
            separator = ",";
        }
    }
    out << "\n  },\n  \"symbol_count\": " << stats.symbols.size()
        << ",\n  \"max_order_reference\": " << stats.max_ref << ",\n  \"top_symbols\": [";
    separator = "";
    for (const auto& entry : top_symbols(stats, counts)) {
        out << separator << "\n    {\"symbol\": " << json_string(entry.symbol)
            << ", \"messages\": " << entry.messages << "}";
        separator = ",";
    }
    out << "\n  ]\n}\n";
    return out.str();
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: itch-stats <file>\n";
        return 1;
    }
    try {
        const itch::MappedFile file(argv[1]);
        Stats stats;
        const auto counts = itch::parse(file.bytes(), stats);
        const auto json = report(stats, counts);

        std::filesystem::create_directories("results");
        std::ofstream output("results/stats.json");
        output << json;
        output.close();
        if (!output) {
            throw std::runtime_error("cannot write results/stats.json");
        }
        std::cout << json;
    } catch (const std::exception& error) {
        std::cerr << "itch-stats: " << error.what() << '\n';
        return 1;
    }
}
