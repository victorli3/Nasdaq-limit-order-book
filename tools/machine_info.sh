#!/usr/bin/env bash
set -euo pipefail
export LC_ALL=C

cd "$(dirname "$0")/.."
mkdir -p results
compiler=${CXX:-c++}
if [[ -f build/CMakeCache.txt ]]; then
    compiler=$(sed -n 's/^CMAKE_CXX_COMPILER:[^=]*=//p' build/CMakeCache.txt)
fi

{
    lscpu | grep -E '^(Model name|CPU\(s\)|Thread\(s\) per core|Core\(s\) per socket|Socket\(s\)):'
    grep '^MemTotal:' /proc/meminfo
    uname -srm
    "${compiler:-c++}" --version | sed -n '1p'
    if [[ -f build/CMakeFiles/bench_parse.dir/flags.make ]]; then
        grep '^CXX_FLAGS =' build/CMakeFiles/bench_parse.dir/flags.make
    else
        echo 'Release defaults: -O3 -march=native -DNDEBUG -std=c++20 -Wall -Wextra -Wpedantic'
    fi
} > results/machine.txt
