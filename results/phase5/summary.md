AMD EPYC 9V74 80-Core Processor with 3 logical CPUs visible. Parser on CPU 0, book on CPU 1. Each queue holds 1024 messages.

Each trial reads the first 10,000,000 messages and times 8,664,851 decoded updates.

| Queue | p50 (ns) | p99 (ns) | p99.9 (ns) | Max (ns) |
|---|---:|---:|---:|---:|
| SPSC | 286,720 | 2,555,904 | 6,815,744 | 51,422,990 |
| Mutex | 483,328 | 2,883,584 | 7,733,248 | 38,818,034 |

### Validation

Full session · 268,744,780 messages · itch-book 0.2.1 · Polars 2.2.0

All 5,792,624 BBO changes across 10 symbols matched in file order. All 160,308 snapshot rows across 8,906 symbols matched at the hourly cutoffs and at EOF.
