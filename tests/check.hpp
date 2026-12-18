#pragma once

#include <cstdlib>
#include <iostream>

inline void check(bool passed, const char* expression, const char* file, int line) {
    if (!passed) {
        std::cerr << file << ':' << line << ": failed " << expression << '\n';
        std::exit(1);
    }
}

// Keep checks active in Release, including expressions with braced values.
#define CHECK(...) check((__VA_ARGS__), #__VA_ARGS__, __FILE__, __LINE__)
