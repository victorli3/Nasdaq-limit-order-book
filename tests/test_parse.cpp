#include "parse.hpp"

#include <cstdlib>
#include <iostream>
#include <string_view>
#include <vector>

namespace {

void check(bool passed, const char* expression, int line) {
    if (!passed) {
        std::cerr << "line " << line << ": failed " << expression << '\n';
        std::exit(1);
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

using Buffer = std::vector<std::uint8_t>;

void append(Buffer& data, char type, std::initializer_list<std::uint8_t> body) {
    data.insert(data.end(), {0, static_cast<std::uint8_t>(11 + body.size()),
                             static_cast<std::uint8_t>(type), 0x12, 0x34, 0xab, 0xcd,
                             0x01, 0x02, 0x03, 0x04, 0x05, 0x06});
    data.insert(data.end(), body);
}

void check_header(const itch::Header& h) {
    CHECK(h.stock_locate == 0x1234);
    CHECK(h.tracking_number == 0xabcd);
    CHECK(h.timestamp_ns == 0x010203040506ULL);
}

constexpr std::uint64_t reference = 0xfedcba9876543210ULL;
constexpr std::uint32_t shares = 0x89abcdef;
constexpr std::uint32_t price = 0x12345678;
constexpr itch::Stock stock = {'A','B','C','D',' ',' ',' ',' '};

void check_add(const itch::AddOrder& m) {
    check_header(m.header);
    CHECK(m.order_ref == reference);
    CHECK(m.shares == shares);
    CHECK(m.stock == stock);
    CHECK(m.price == price);
}

void check_execution(const itch::OrderExecuted& m) {
    check_header(m.header);
    CHECK(m.order_ref == reference);
    CHECK(m.shares == shares);
    CHECK(m.match_number == 0x1020304050607080ULL);
}

struct Handler {
    std::string seen;

    void on_directory(const itch::StockDirectory& m) {
        seen += 'R';
        check_header(m.header);
        CHECK(m.stock == stock);
    }
    void on_add(const itch::AddOrder& m) {
        seen += 'A';
        check_add(m);
        CHECK(m.side == 'B');
    }
    void on_add_mpid(const itch::AddOrderWithMpid& m) {
        seen += 'F';
        check_add(m.order);
        CHECK(m.order.side == 'S');
        CHECK(std::string_view(m.attribution.data(), 4) == "NSDQ");
    }
    void on_execute(const itch::OrderExecuted& m) {
        seen += 'E';
        check_execution(m);
    }
    void on_execute_price(const itch::OrderExecutedWithPrice& m) {
        seen += 'C';
        check_execution(m.execution);
        CHECK(m.printable == 'N');
        CHECK(m.execution_price == price);
    }
    void on_cancel(const itch::OrderCancel& m) {
        seen += 'X';
        check_header(m.header);
        CHECK(m.order_ref == reference);
        CHECK(m.shares == shares);
    }
    void on_delete(const itch::OrderDelete& m) {
        seen += 'D';
        check_header(m.header);
        CHECK(m.order_ref == reference);
    }
    void on_replace(const itch::OrderReplace& m) {
        seen += 'U';
        check_header(m.header);
        CHECK(m.original_ref == reference);
        CHECK(m.new_ref == 0x0102030405060708ULL);
        CHECK(m.shares == shares);
        CHECK(m.price == price);
    }
};

void test_decoded() {
    Buffer data;
    append(data, 'R', {'A','B','C','D',' ',' ',' ',' ', 'Q','N',0,0,0,100,'N','C',
                       'Z',' ','P','N',' ','1','N',0,0,0,0,'N'});
    append(data, 'A', {0xfe,0xdc,0xba,0x98,0x76,0x54,0x32,0x10, 'B', 0x89,0xab,0xcd,0xef,
                       'A','B','C','D',' ',' ',' ',' ', 0x12,0x34,0x56,0x78});
    append(data, 'F', {0xfe,0xdc,0xba,0x98,0x76,0x54,0x32,0x10, 'S', 0x89,0xab,0xcd,0xef,
                       'A','B','C','D',' ',' ',' ',' ', 0x12,0x34,0x56,0x78, 'N','S','D','Q'});
    append(data, 'E', {0xfe,0xdc,0xba,0x98,0x76,0x54,0x32,0x10, 0x89,0xab,0xcd,0xef,
                       0x10,0x20,0x30,0x40,0x50,0x60,0x70,0x80});
    append(data, 'C', {0xfe,0xdc,0xba,0x98,0x76,0x54,0x32,0x10, 0x89,0xab,0xcd,0xef,
                       0x10,0x20,0x30,0x40,0x50,0x60,0x70,0x80, 'N', 0x12,0x34,0x56,0x78});
    append(data, 'X', {0xfe,0xdc,0xba,0x98,0x76,0x54,0x32,0x10, 0x89,0xab,0xcd,0xef});
    append(data, 'D', {0xfe,0xdc,0xba,0x98,0x76,0x54,0x32,0x10});
    append(data, 'U', {0xfe,0xdc,0xba,0x98,0x76,0x54,0x32,0x10, 1,2,3,4,5,6,7,8,
                       0x89,0xab,0xcd,0xef, 0x12,0x34,0x56,0x78});

    Handler handler;
    const auto counts = itch::parse(data, handler);
    CHECK(handler.seen == "RAFECXDU");
    CHECK(counts.by_locate[0x1234] == 8);
    for (unsigned char type : handler.seen) {
        CHECK(counts.by_type[type] == 1);
    }
}

void test_skipped() {
    struct Entry { std::uint8_t type, length; };
    constexpr Entry skipped[] = {
        {'S',12}, {'H',25}, {'Y',20}, {'L',26}, {'V',35}, {'W',12}, {'K',28}, {'J',35},
        {'h',21}, {'P',44}, {'Q',40}, {'B',19}, {'I',50}, {'N',20}, {'O',48},
    };
    Buffer data;
    for (const auto [type, length] : skipped) {
        data.insert(data.end(), {0, length, type, 0x01, 0x02});
        data.insert(data.end(), length - 3, 0);
    }
    // Unknown type with a length whose upper byte is nonzero.
    data.insert(data.end(), {1, 2, 0xff});
    data.insert(data.end(), 257, 0);
    append(data, 'D', {0xfe,0xdc,0xba,0x98,0x76,0x54,0x32,0x10});

    Handler handler;
    const auto counts = itch::parse(data, handler);
    CHECK(handler.seen == "D");
    CHECK(counts.by_locate[0x0102] == std::size(skipped));
    CHECK(counts.by_type[0xff] == 1);
    for (const auto& entry : skipped) {
        CHECK(counts.by_type[entry.type] == 1);
    }
}

void expect_error(const Buffer& bytes, std::string_view detail) {
    Handler handler;
    try {
        itch::parse(bytes, handler);
    } catch (const std::runtime_error& error) {
        CHECK(std::string_view(error.what()).find(detail) != std::string_view::npos);
        CHECK(handler.seen.empty());
        return;
    }
    CHECK(false);
}

void test_errors() {
    expect_error({0}, "truncated length at byte 0");
    expect_error({0, 0}, "byte 0");
    expect_error({0, 36}, "byte 0");
    expect_error({0, 36, 'A'}, "truncated message at byte 0");
    expect_error({0, 5, '?'}, "truncated message at byte 0");
    expect_error({0, 43, 'P'}, "length mismatch at byte 0");

    Buffer data = {0, 12, 'S', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 'O'};
    data.insert(data.end(), {0, 18, 'D'});
    data.insert(data.end(), 17, 0);
    expect_error(data, "length mismatch at byte 14 for D: expected 19, got 18");
}

} // namespace

int main() {
    test_decoded();
    test_skipped();
    test_errors();
}
