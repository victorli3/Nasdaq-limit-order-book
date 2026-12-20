# Book update benchmarks

**2.15× median throughput** on `data/first-ten-million.itch` (10,000,000 messages, 1,636,266 peak live orders). Both books ran on logical CPU 2. See [machine details](machine.txt).

Median update latency went from 200 ns to 328 ns. The p99 went from 3,136 ns to 1,184 ns, and the p99.9 from 36,864 ns to 20,480 ns. The run ranges below show how much throughput varied on the shared VM.

## Throughput

Each pass starts with a new book and measures parsing and updates together. Setup, teardown, per-message clocks and CSV output are excluded.

| Book | Run 1 | Run 2 | Run 3 | Run 4 | Run 5 | Median messages/s |
|---|---:|---:|---:|---:|---:|---:|
| BookBaseline | 1,582,102 | 1,628,575 | 1,398,596 | 1,524,890 | 1,655,099 | 1,582,102 |
| BookFast | 3,414,424 | 2,559,385 | 4,126,235 | 3,694,118 | 2,686,484 | 3,414,424 |

## Update latency in nanoseconds

One warm-up precedes five measured passes of each kind. The latency pass times decoded callbacks with RDTSCP. Skipped types count only toward throughput. Empty intervals measure clock overhead, which remains in the update times.

Each percentile is the median of five nearest-rank bucket lower bounds. Maxima use individual readings. Both the median maximum and the worst single observation include any scheduling pauses.

| Type | Book | Samples/run | p50 | p99 | p99.9 | Median max | Worst |
|---|---|---:|---:|---:|---:|---:|---:|
| all | BookBaseline | 8,664,851 | 200 | 3,136 | 36,864 | 407,076,359 | 436,044,680 |
| all | BookFast | 8,664,851 | 328 | 1,184 | 20,480 | 38,982,173 | 84,812,070 |
| R | BookBaseline | 8,906 | 40 | 60 | 3,584 | 104,156 | 183,184 |
| R | BookFast | 8,906 | 40 | 60 | 4,480 | 161,611 | 416,672 |
| A | BookBaseline | 3,740,535 | 220 | 2,432 | 24,576 | 407,076,359 | 436,044,680 |
| A | BookFast | 3,740,535 | 344 | 1,056 | 23,552 | 8,182,469 | 33,575,538 |
| F | BookBaseline | 781,611 | 656 | 2,240 | 75,776 | 77,988,849 | 98,410,098 |
| F | BookFast | 781,611 | 368 | 928 | 22,016 | 4,124,368 | 12,830,870 |
| E | BookBaseline | 76,713 | 544 | 3,840 | 71,680 | 6,642,680 | 13,992,870 |
| E | BookFast | 76,713 | 248 | 1,120 | 17,920 | 1,814,018 | 8,156,620 |
| C | BookBaseline | 1,894 | 1,184 | 3,968 | 163,840 | 254,531 | 2,071,663 |
| C | BookFast | 1,894 | 376 | 1,216 | 19,456 | 32,348 | 2,593,593 |
| X | BookBaseline | 536,086 | 60 | 1,952 | 3,776 | 2,789,057 | 10,080,619 |
| X | BookFast | 536,086 | 50 | 768 | 1,408 | 1,863,723 | 2,904,367 |
| D | BookBaseline | 2,840,487 | 110 | 3,328 | 37,888 | 12,148,977 | 37,599,500 |
| D | BookFast | 2,840,487 | 80 | 1,184 | 8,704 | 38,982,173 | 84,812,070 |
| U | BookBaseline | 678,619 | 832 | 4,224 | 98,304 | 8,823,466 | 51,560,347 |
| U | BookFast | 678,619 | 480 | 1,632 | 63,488 | 7,462,483 | 12,496,691 |
| empty | BookBaseline | 100,000 | 20 | 30 | 30 | 258,346 | 2,604,821 |
| empty | BookFast | 100,000 | 20 | 30 | 30 | 203,483 | 1,053,122 |

![Latency distribution for both books](../docs/latency.png)

The chart pools the five overall histograms per book. The table takes medians across runs, so the two summaries can differ.

## Calibration and raw data

- [BookBaseline](phase4/baseline.txt) measured 519,588,914 TSC ticks over 200,141,682 ns. [Per-run quantiles](phase4/baseline.csv) · [Histogram](phase4/baseline_hist.csv)
- [BookFast](phase4/fast.txt) measured 519,664,834 TSC ticks over 200,170,007 ns. [Per-run quantiles](phase4/fast.csv) · [Histogram](phase4/fast_hist.csv)

See [Phase 4 in the design notes](../docs/DESIGN.md) for the intermediate measurement, profiling limitations and reproduction commands.
