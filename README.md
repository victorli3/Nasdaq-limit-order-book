# Replaying the Nasdaq limit order book

I started this passion project to find out what day-to-day work as a quant developer might look like. I built a C++20 program that replays Nasdaq TotalView-ITCH messages and reconstructs the displayed orders at every price for every stock. The part that hooked me was tracing a single change in the best bid or offer back to the order that caused it. Once I could check those changes against an independent implementation, I started experimenting with data structures and measuring the cost of passing updates between cores.

## Internal latency from a file replay

The parser sends each decoded message to a second thread that owns `BookFast`. I timed each update from the start of the successful push until the book finished applying it. That includes queueing, lock contention and scheduling delays. Parsing and earlier attempts that found the queue full are outside the timer.

Both the single-producer, single-consumer ring (SPSC) and the mutex-protected `std::queue` get a warm-up. The table shows the median of five trials for each column, including the per-trial maximum. Percentiles use histogram bucket lower bounds.

<!-- results:start -->
AMD EPYC 9V74 80-Core Processor with 3 logical CPUs visible. Parser on CPU 0, book on CPU 1. Each queue holds 1024 messages.

Each trial reads the first 10,000,000 messages and times 8,664,851 decoded updates.

| Queue | p50 (ns) | p99 (ns) | p99.9 (ns) | Max (ns) |
|---|---:|---:|---:|---:|
| SPSC | 286,720 | 2,555,904 | 6,815,744 | 51,422,990 |
| Mutex | 483,328 | 2,883,584 | 7,733,248 | 38,818,034 |

### Validation

Full session · 268,744,780 messages · itch-book 0.2.1 · Polars 2.2.0

All 5,792,624 BBO changes across 10 symbols matched in file order. All 160,308 snapshot rows across 8,906 symbols matched at the hourly cutoffs and at EOF.
<!-- results:end -->

See the [individual trials](results/phase5/pipeline.csv), [machine and compiler](results/machine.txt), and [validation by symbol and hour](results/validation.md).

## Reproduce

Use Linux x86-64 with two available cores, a recent GCC with ThreadSanitizer, CMake, Python, curl and gzip. Allow space for the uncompressed day, BBO CSV and reference tables.

```bash
python3 -m venv .venv
source .venv/bin/activate
python -m pip install 'itch-book[cli]==0.2.1' 'polars==2.2.0'
tools/fetch_data.sh
tools/run_all.sh data/12302019.NASDAQ_ITCH50
```

The script builds and tests the code, including the ring stress test under ThreadSanitizer. It runs the independent comparison, times both queues, and copies [the generated results](results/phase5/summary.md) into this page. On a shared machine, latency can vary between runs.

## Scope

One trading day of displayed orders. The program reads a historical file. There is no networking or matching engine.

[Design notes](docs/DESIGN.md) · [Single-threaded book benchmarks](results/benchmarks.md)
