# itch-lob design

## Phase 1 · ITCH 5.0 parser and dataset statistics

**How I’d explain it.** I map the uncompressed day file read-only and walk it one message at a time. Each two-byte big-endian length tells me where the next message starts. I check the boundary and the type’s [Nasdaq length](https://www.nasdaqtrader.com/content/technicalsupport/specifications/dataproducts/NQTVITCHspecification.pdf) before reading fields. If either check fails, I report the byte offset of the bad prefix. `itch-slice` uses that same check and copies the original bytes through the requested boundary.

`parse(bytes, handler)` builds small values for R, A, F, E, C, X, D and U. Explicit byte reads work at unaligned offsets and preserve six-byte timestamps and integer prices. A templated handler lets the compiler call each method directly. Known skipped types still require the specified length. Unrecognized types require a nonempty, in-bounds frame.

**Counting.** Each frame contributes to its type total. The common header supplies the stock locate, a number Nasdaq assigns to one symbol for the day. This lets us count even skipped messages without decoding their bodies. `itch-stats` ranks directory symbols by message count, breaks ties alphabetically and excludes locate zero. The maximum covers every decoded order reference, including both references in U.

**Measurement.** `bench_parse` maps once, warms up once and reports the median of five timed passes. A checksum consumes all decoded fields to keep the compiler from discarding work. The timer covers parsing, counting and checksum updates. It excludes mapping, checking the runs against each other and printing. The raw results in `results/first-million/` cover only the first million messages.

**Not done.** Full-day statistics and timings have not been run. Order book reconstruction and comparison against a reference are outside this phase.

### Run from the repository root

Use Linux x86-64, GCC 12+ or Clang 15+, CMake 3.20+, Bash, curl, md5sum and gzip. The tests build their own fixtures.

```sh
cmake -S . -B build-debug -DCMAKE_BUILD_TYPE=Debug
cmake --build build-debug -j
ctest --test-dir build-debug --output-on-failure
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
```

For the full day, allow space for both files listed in [the byte counts](../results/file_sizes.txt). If Nasdaq returns HTTP 404 for the checksum, the script uses the [MD5](../results/archive.md5) from a separate HTTPS download of the official archive that passed `gzip -t`. A checksum mismatch stops extraction.

```bash
set -eo pipefail
tools/machine_info.sh
tools/fetch_data.sh
day=data/12302019.NASDAQ_ITCH50
build/itch-stats "$day"
build/bench_parse "$day" | tee results/bench_parse.txt
build/itch-slice "$day" data/first-million.itch 1000000
```

`itch-stats` prints JSON and replaces `results/stats.json` in the working directory. `itch-slice` fails if the input ends before the requested count.
