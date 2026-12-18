#pragma once

#include "framing.hpp"
#include "messages.hpp"

#include <cstring>
#include <numeric>

namespace itch {

inline std::uint32_t be32(const std::uint8_t* p) {
    return (std::uint32_t{be16(p)} << 16) | be16(p + 2);
}

inline std::uint64_t be48(const std::uint8_t* p) {
    return (std::uint64_t{be16(p)} << 32) | be32(p + 2);
}

inline std::uint64_t be64(const std::uint8_t* p) {
    return (std::uint64_t{be32(p)} << 32) | be32(p + 4);
}

template<std::size_t N>
std::array<char, N> text_field(const std::uint8_t* p) {
    std::array<char, N> field;
    std::memcpy(field.data(), p, N);
    return field;
}

inline Header header(const std::uint8_t* p) {
    return {be16(p + 1), be16(p + 3), be48(p + 5)};
}

inline AddOrder add_order(const std::uint8_t* p) {
    return {header(p), be64(p + 11), static_cast<char>(p[19]), be32(p + 20),
            text_field<8>(p + 24), be32(p + 32)};
}

inline OrderExecuted execution(const std::uint8_t* p) {
    return {header(p), be64(p + 11), be32(p + 19), be64(p + 23)};
}

struct Counts {
    std::array<std::uint64_t, 256> by_type{};
    std::array<std::uint64_t, 65536> by_locate{};
};

inline std::uint64_t total_messages(const Counts& counts) {
    return std::accumulate(counts.by_type.begin(), counts.by_type.end(), std::uint64_t{0});
}

template<class Handler>
Counts parse(Bytes bytes, Handler& handler) {
    Counts counts;
    std::size_t offset = 0;
    while (offset < bytes.size()) {
        const auto message = next_message(bytes, offset);
        const auto* p = message.data();
        ++counts.by_type[p[0]];
        // Stock locate is common to all ITCH headers, even on skipped messages.
        if (message.size() >= 11) {
            ++counts.by_locate[be16(p + 1)];
            // Even a skipped system event can advance the replay past an hour.
            if constexpr (requires { handler.on_timestamp(be48(p + 5)); }) {
                handler.on_timestamp(be48(p + 5));
            }
        }

        switch (p[0]) {
        case 'R': handler.on_directory(StockDirectory{header(p), text_field<8>(p + 11)}); break;
        case 'A': handler.on_add(add_order(p)); break;
        case 'F': handler.on_add_mpid(AddOrderWithMpid{add_order(p), text_field<4>(p + 36)}); break;
        case 'E': handler.on_execute(execution(p)); break;
        case 'C':
            handler.on_execute_price(OrderExecutedWithPrice{
                execution(p), static_cast<char>(p[31]), be32(p + 32)});
            break;
        case 'X': handler.on_cancel(OrderCancel{header(p), be64(p + 11), be32(p + 19)}); break;
        case 'D': handler.on_delete(OrderDelete{header(p), be64(p + 11)}); break;
        case 'U':
            handler.on_replace(OrderReplace{header(p), be64(p + 11), be64(p + 19),
                                            be32(p + 27), be32(p + 31)});
            break;
        }
    }
    return counts;
}

} // namespace itch
