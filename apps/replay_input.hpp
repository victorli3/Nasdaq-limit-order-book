#pragma once

#include "parse.hpp"

#include <cstdio>
#include <vector>

namespace itch {

// The compressed-day comparison cannot stage two uncompressed files here.
// Retain only a partial frame between reads. The same parser checks every frame.
template<class Handler>
std::uint64_t replay_stdin(Handler& handler) {
    std::vector<std::uint8_t> buffer(4 << 20);
    std::size_t carry = 0;
    std::uint64_t messages = 0;
    while (true) {
        const auto n = std::fread(buffer.data() + carry, 1, buffer.size() - carry, stdin);
        if (!n) {
            if (std::ferror(stdin)) throw std::runtime_error("cannot read input stream");
            if (carry) throw std::runtime_error("truncated final ITCH frame");
            return messages;
        }

        const auto available = n + carry;
        std::size_t end = 0;
        while (end + 2 <= available) {
            const auto next = end + 2 + be16(buffer.data() + end);
            if (next > available) break;
            end = next;
        }
        messages += total_messages(parse(Bytes(buffer.data(), end), handler));
        carry = available - end;
        std::memmove(buffer.data(), buffer.data() + end, carry);
    }
}

} // namespace itch
