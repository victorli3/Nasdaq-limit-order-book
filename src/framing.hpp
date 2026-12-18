#pragma once

#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>

namespace itch {

using Bytes = std::span<const std::uint8_t>;

inline std::uint16_t be16(const std::uint8_t* p) {
    return (p[0] << 8) | p[1];
}

// Nasdaq TotalView-ITCH 5.0, sections 1.1–1.8. Includes the type byte,
// excludes the day file's two-byte length prefix.
constexpr std::size_t message_length(std::uint8_t type) {
    switch (type) {
    case 'S': return 12;
    case 'R': return 39;
    case 'H': return 25;
    case 'Y': return 20;
    case 'L': return 26;
    case 'V': return 35;
    case 'W': return 12;
    case 'K': return 28;
    case 'J': return 35;
    case 'h': return 21;
    case 'A': return 36;
    case 'F': return 40;
    case 'E': return 31;
    case 'C': return 36;
    case 'X': return 23;
    case 'D': return 19;
    case 'U': return 35;
    case 'P': return 44;
    case 'Q': return 40;
    case 'B': return 19;
    case 'I': return 50;
    case 'N': return 20;
    case 'O': return 48;
    default:  return 0;
    }
}

// Advance only after the entire frame has been checked. Errors refer to
// the start of its prefix, so the offset can be used directly with a hex dump.
inline Bytes next_message(Bytes bytes, std::size_t& offset) {
    const auto remaining = bytes.subspan(offset);
    if (remaining.size() < 2) {
        throw std::runtime_error("truncated length at byte " + std::to_string(offset));
    }
    const auto length = be16(remaining.data());
    if (length == 0 || remaining.size() < 3) {
        throw std::runtime_error("missing message type at byte " + std::to_string(offset));
    }
    const auto type = remaining[2];
    const auto expected = message_length(type);
    if (expected != 0 && length != expected) {
        throw std::runtime_error("length mismatch at byte " + std::to_string(offset) +
                                 " for " + static_cast<char>(type) + ": expected " +
                                 std::to_string(expected) + ", got " + std::to_string(length));
    }
    if (length > remaining.size() - 2) {
        throw std::runtime_error("truncated message at byte " + std::to_string(offset));
    }
    offset += 2 + length;
    return remaining.subspan(2, length);
}

} // namespace itch
