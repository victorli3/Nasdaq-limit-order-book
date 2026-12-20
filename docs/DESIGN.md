# itch-lob design

## Phase 1 · ITCH 5.0 parser and dataset statistics

**How I’d explain it.** I map the uncompressed day file read-only and walk it one message at a time. Each two-byte big-endian length tells me where the next message starts. I check the boundary and the type’s [Nasdaq length](https://www.nasdaqtrader.com/content/technicalsupport/specifications/dataproducts/NQTVITCHspecification.pdf) before reading fields. If either check fails, I report the byte offset of the bad prefix. `itch-slice` uses that same check and copies the original bytes through the requested boundary.

`parse(bytes, handler)` builds small values for R, A, F, E, C, X, D and U. Explicit byte reads work at unaligned offsets and preserve six-byte timestamps and integer prices. A templated handler lets the compiler call each method directly. Known skipped types still require the specified length. Unrecognized types require a nonempty, in-bounds frame.

**Counting.** Each frame contributes to its type total. The common header supplies the stock locate, a number Nasdaq assigns to one symbol for the day. This lets us count even skipped messages without decoding their bodies. `itch-stats` ranks directory symbols by message count, breaks ties alphabetically and excludes locate zero. The maximum covers every decoded order reference, including both references in U.

**Measurement.** `bench_parse` maps once, warms up once and reports the median of five timed passes. A checksum consumes all decoded fields to keep the compiler from discarding work. The timer covers parsing, counting and checksum updates. It excludes mapping, checking the runs against each other and printing. The raw results in `results/first-million/` cover only the first million messages.

**Not done in Phase 1.** The parser benchmark used only the prefix. Later phases cover order book reconstruction, full-day statistics and reference validation.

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

## Phase 2 · Baseline order book and replay

**How I’d explain it.** I keep two views of the same resting orders. One `std::unordered_map` finds a live order by its day-wide reference. Each stock locate has a `std::map` per side with total shares and order count at each price. The last bid and first ask are the best prices. When an order reaches zero shares, I remove it and drop its price level if it was the last order there.

**Updates.** Following [Nasdaq sections 1.3 and 1.4](https://www.nasdaqtrader.com/content/technicalsupport/specifications/dataproducts/NQTVITCHspecification.pdf), A and F add orders. E, C and X subtract shares at the resting price, even when C reports a different execution price. D removes all remaining shares. U replaces the reference, quantity and price while keeping the original side and locate. Replay compares the best bid and offer (BBO) once after the whole update, so a replacement produces at most one CSV row.

**Time and validity.** The clock uses ITCH nanoseconds since Eastern midnight, including timestamps on skipped messages. `results/snapshots.csv` includes every known symbol in locate order at each hour reached from 04:00 through 20:00. An hour includes every update stamped exactly at that hour. EOF is separate, even at the same timestamp. Empty sides have zero price and size. A crossed book has both sides and a bid strictly above the ask.

Missing or conflicting live references count as unresolved. A zero quantity or a reduction larger than the remaining shares increments the quantity error counter. Replay skips those updates, writes the counts and exits unsuccessfully if either count is nonzero.

**Checks and timing.** The [tests](../results/tests.txt) compare every order, level and best quote with a vector scan after each random update. The [baseline](../results/first-million/replay_baseline.json) and [BBO export](../results/first-million/replay_with_bbo.json) runs use the first million messages only. Timing includes parsing, book updates and CSV writes through close. Peak memory is Linux process peak RSS in KiB, including resident pages of the mapped input.

**Not done in Phase 2.** Full-day validation follows in Phase 3. The baseline performance measurements here cover the prefix only.

### Full-day replay

Use the build and tests above. Run from the repository root. The optional BBO log can be large. For both runs, export it first and save that timing separately.

```bash
set -euo pipefail
day=data/12302019.NASDAQ_ITCH50
if [[ ! -f "$day" ]]; then tools/fetch_data.sh; fi
tools/machine_info.sh

# Optional quote export
build/itch-replay "$day" --bbo-csv results/bbo.csv
mv results/replay_baseline.json results/replay_with_bbo.json

# Baseline without per-change CSV output
build/itch-replay "$day"
```

Each run replaces `results/snapshots.csv` and prints the same JSON it writes to `results/replay_baseline.json`.

## Phase 3 · Independent BBO validation

**Result.** The [full-day report](../results/validation.md) shows exact agreement on 5,792,624 quote changes for ten symbols. All 8,906 symbols matched at every hourly cutoff and EOF. No replay fix or timestamp grouping was needed.

**How I’d explain it.** I fed the same session to our replay and the `itch2parquet` command. I paired quote changes by position within each symbol because a timestamp can identify several updates. The [first-million inspection](../results/first-million/reference.txt) shows two consecutive MT bids at the same nanosecond, with sizes of 1,200 and 1,000 shares. Both count.

**Reference format.** The sample had 8,906 entries in `symbols.parquet` and only 868 locates in `bbo.parquet`. I used the whole directory. The reference stores UTC timestamps in nanoseconds, sequence numbers, integer prices at scale 10,000, sizes and order counts. Empty sides have zero price and size. The validator converts timestamps to nanoseconds since midnight in `America/New_York`, reads the price scale from metadata and rejects inexact conversions.

**Session boundaries.** In the [full export](../results/reference.txt), itch-book 0.2.1 reported `end_of_session=false` despite the complete O, S, Q, M, E, C sequence. The archive MD5 matched, O was the first message, C was the final message and there were no pending bytes. I used C’s timestamp for EOF. For a partial slice without that event the validator uses the replay’s EOF timestamp.

**Selection.** [Message counts](../results/stats.json) put AAPL fifth and MSFT seventh. I kept all five leaders. Before comparing their rows, I fixed the seed at 958, the first nonnegative seed for which Python’s `random.sample` drew MSFT among five names from the remaining alphabetized directory. The only condition on the draw was MSFT’s inclusion.

**Checks.** I compare time, locate, symbol and both prices and sizes. The overall denominator sums the larger row count for each symbol. For snapshots, I keep each locate’s last change per hour, including changes exactly at the cutoff. A backward lookup carries quotes through quiet hours. Both sides start empty. The last partial interval supplies EOF. A full join by cutoff and locate catches missing snapshots even for empty books.

**Convention.** The [single-book check](../results/locked_book.txt) varies only the ask. With a bid of 100 and an ask of 100, itch-book counts the locked book as crossed. Our counter requires a strictly higher bid. This difference affects the diagnostic counter only.

**How the data fit.** The uncompressed day exceeded available disk space. A temporary reader fed complete messages in batches to the existing C++ parser, stats and replay handlers. Their state persisted across batches. I compressed the BBO CSV as it was written. On the million-message slice, [byte comparisons](../results/validation_checks.txt) confirmed that the BBO, snapshots and stats were identical to the regular executables’ output.

**Not done.** This checks the best prices and sizes. It does not independently verify every resting order or deeper level. The streamed run provides no timing for the memory-mapped baseline.

### Reproduce the full-day check

Use the Release build above. Run from the repository root with a fresh reference directory. The validator accepts an optional second argument for the replay BBO CSV and returns a nonzero status on differences.

```bash
set -euo pipefail
python3 -m venv data/venv
source data/venv/bin/activate
python -m pip install 'itch-book[cli]==0.2.1' 'polars==2.2.0'
day=data/12302019.NASDAQ_ITCH50
if [[ ! -f "$day" ]]; then tools/fetch_data.sh; fi
build/itch-stats "$day"
build/itch-replay "$day" --bbo-csv results/bbo.csv
itch2parquet convert "$day" data/reference --tables bbo --price-type fixed
python tools/validate.py data/reference
```

The reference can also read the original `.gz` archive directly. For a slice whose name lacks the session date, add `--date 2019-12-30` to the conversion command.

## Phase 4 · Measuring and speeding up the book

**Profile before changes.** I pinned the unchanged Release replay from Phase 3 to CPU 2 and used the first ten million messages, including the market open. The host denied [perf stat](../results/phase4/perf-stat.txt) and [perf record](../results/phase4/perf-record.txt), even for user-space events. [GNU gprofng clock sampling](../results/phase4/gprofng.txt) placed `BookBaseline::insert` and `subtract` first and second in both profiles. Order deletion and hash-table insertion also appeared near the top. The samples are sparse. They point to order and level maintenance, but they cannot establish a cache-miss rate.

**First change.** The day’s [maximum reference](../results/stats.json) was 308,631,072 and the [peak live count](../results/phase4/peak.txt) was 1,924,078. A direct index would reserve an entry for every reference through the maximum. Instead, a single preallocated vector holds both keys and orders. The table rounds twice the peak up to a power of two and caps occupancy at half. An index locates an order. On deletion, moving entries back along their probe paths keeps later orders findable. The first measurement kept both price maps.
