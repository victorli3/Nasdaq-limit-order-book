# ITCH validation · 2019-12-30

Full session · 268,744,780 messages · itch-book 0.2.1 · Polars 2.2.0

Input `12302019.NASDAQ_ITCH50.gz` · MD5 `23514ef98821448a3f8f4c5b4095f3f5`

The reference stores UTC timestamps and uses a fixed price scale of 10,000. The comparison uses nanoseconds since Eastern midnight and integer ten-thousandths of a dollar. Percentages are truncated to four decimals.

## Commands

```sh
itch2parquet convert data/12302019.NASDAQ_ITCH50.gz data/reference --tables bbo --price-type fixed
python tools/validate.py data/reference data/bbo.csv.zst
```

## Symbol selection

- Busiest by message count in `results/stats.json` — QQQ, SPY, IWM, TQQQ, AAPL
- Drawn from the remaining sorted directory with seed 958 — MSFT, TME, HTBX, SECT, PH

## BBO changes in file order

One-based positions restart per symbol. Equal timestamps stay separate. A missing or extra row counts against the longer stream.

| Symbol | Replay | Reference | Matched | Compared | Match |
|---|---:|---:|---:|---:|---:|
| QQQ | 1,364,095 | 1,364,095 | 1,364,095 | 1,364,095 | 100.0000% |
| SPY | 1,146,229 | 1,146,229 | 1,146,229 | 1,146,229 | 100.0000% |
| IWM | 1,215,230 | 1,215,230 | 1,215,230 | 1,215,230 | 100.0000% |
| TQQQ | 968,143 | 968,143 | 968,143 | 968,143 | 100.0000% |
| AAPL | 424,660 | 424,660 | 424,660 | 424,660 | 100.0000% |
| MSFT | 600,038 | 600,038 | 600,038 | 600,038 | 100.0000% |
| TME | 56,782 | 56,782 | 56,782 | 56,782 | 100.0000% |
| HTBX | 562 | 562 | 562 | 562 | 100.0000% |
| SECT | 1,044 | 1,044 | 1,044 | 1,044 | 100.0000% |
| PH | 15,841 | 15,841 | 15,841 | 15,841 | 100.0000% |
| **Overall** | 5,792,624 | 5,792,624 | 5,792,624 | 5,792,624 | **100.0000%** |

## All-symbol snapshots

Each cutoff includes all changes through that Eastern time. Before a symbol’s first quote, both sides are empty.

| Eastern | Matched | Compared | Match |
|---|---:|---:|---:|
| 04:00 | 8,906 | 8,906 | 100.0000% |
| 05:00 | 8,906 | 8,906 | 100.0000% |
| 06:00 | 8,906 | 8,906 | 100.0000% |
| 07:00 | 8,906 | 8,906 | 100.0000% |
| 08:00 | 8,906 | 8,906 | 100.0000% |
| 09:00 | 8,906 | 8,906 | 100.0000% |
| 10:00 | 8,906 | 8,906 | 100.0000% |
| 11:00 | 8,906 | 8,906 | 100.0000% |
| 12:00 | 8,906 | 8,906 | 100.0000% |
| 13:00 | 8,906 | 8,906 | 100.0000% |
| 14:00 | 8,906 | 8,906 | 100.0000% |
| 15:00 | 8,906 | 8,906 | 100.0000% |
| 16:00 | 8,906 | 8,906 | 100.0000% |
| 17:00 | 8,906 | 8,906 | 100.0000% |
| 18:00 | 8,906 | 8,906 | 100.0000% |
| 19:00 | 8,906 | 8,906 | 100.0000% |
| 20:00 | 8,906 | 8,906 | 100.0000% |
| EOF | 8,906 | 8,906 | 100.0000% |

**Mismatch counts are 0 for BBO changes and 0 for snapshots.**
