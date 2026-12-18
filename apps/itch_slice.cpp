#include "framing.hpp"
#include "mapped_file.hpp"

#include <charconv>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string_view>

namespace {

std::size_t message_count(std::string_view text) {
    std::size_t count = 0;
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, count);
    if (result.ec != std::errc{} || result.ptr != end) {
        throw std::runtime_error("N must be a non-negative integer");
    }
    return count;
}

void slice(itch::Bytes bytes, const char* path, std::size_t count) {
    std::size_t offset = 0;
    for (std::size_t i = 0; i < count; ++i) {
        if (offset == bytes.size()) {
            throw std::runtime_error("input ends after " + std::to_string(i) + " messages");
        }
        itch::next_message(bytes, offset);
    }

    std::ofstream output(path, std::ios::binary);
    if (offset != 0) {
        output.write(reinterpret_cast<const char*>(bytes.data()), offset);
    }
    output.close();
    if (!output) {
        throw std::runtime_error(std::string("cannot write ") + path);
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 4) {
        std::cerr << "usage: itch-slice <in> <out> <N>\n";
        return 1;
    }
    try {
        const itch::MappedFile file(argv[1]);
        if (std::filesystem::exists(argv[2]) && std::filesystem::equivalent(argv[1], argv[2])) {
            throw std::runtime_error("input and output must be different files");
        }
        slice(file.bytes(), argv[2], message_count(argv[3]));
    } catch (const std::exception& error) {
        std::cerr << "itch-slice: " << error.what() << '\n';
        return 1;
    }
}
