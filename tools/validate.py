#!/usr/bin/env python3
"""Compare itch-replay CSVs with an unfiltered, fixed-price itch2parquet export."""

import argparse
import json
import random
import shlex
import sys
from pathlib import Path

import polars as pl

RESULTS = Path("results")
# First nonnegative seed whose five-name draw includes MSFT on 2019-12-30.
SEED = 958
HOUR = 3_600_000_000_000
SCALE = 10_000
TIME = "itch_ts_ns"
QUOTE = ["bid_px", "bid_sz", "ask_px", "ask_sz"]
ROW = [TIME, "locate", "symbol", *QUOTE]


def percent(matches, total):
    if not total:
        return "N/A"
    units = matches * 1_000_000 // total
    return f"{units // 10_000}.{units % 10_000:04d}%"


def select_symbols(stats, directory):
    available = set(directory["symbol"])
    busiest = [entry["symbol"] for entry in stats["top_symbols"][:5]]
    if not set(busiest) <= available:
        raise ValueError("stats and reference disagree on the busiest symbols")
    pool = sorted(available.difference(busiest))
    slots = min(5, len(pool))
    draw = random.Random(SEED).sample(pool, slots)
    required = [s for s in ("AAPL", "MSFT") if s in pool]
    if all(s in draw for s in required):
        return busiest, [], draw
    # A shorter slice can have different leaders. Reserve the requested names.
    pool = sorted(available.difference(busiest, required))
    return busiest, required, random.Random(SEED).sample(pool, slots - len(required))


def local_time(meta):
    # Converting through Python datetime would discard sub-microsecond differences.
    eastern = pl.col("ts_event").dt.convert_time_zone(meta["tz"])
    return eastern.dt.time().cast(pl.Int64).alias(TIME)


def session_clock(reference, meta, messages, snapshots):
    # In 0.2.1 end_of_session was false even with a final C in the export.
    events = pl.read_parquet(reference / "system_events.parquet")
    close = events.filter((pl.col("event") == "C") & (pl.col("seq") == messages))
    if len(close):
        end = close.select(local_time(meta)).item()
        full = events["seq"][0] == 1 and events["event"].to_list() == list("OSQMEC")
        return end, full
    # In a slice the last input message need not change a quote or be a system event.
    return snapshots.filter(pl.col("snapshot") == "EOF")[TIME].unique().item(), False


def reference_rows(path, meta):
    if meta["symbols"] != "all" or meta["price_type"] != "fixed":
        raise ValueError("use --price-type fixed and omit --symbols for all-symbol snapshots")
    raw = pl.scan_parquet(path)
    scale = int(meta["price_scale"])
    if scale <= 0:
        raise ValueError("invalid reference price scale")
    if scale != SCALE:
        prices = pl.col("bid_px", "ask_px") * SCALE
        if any(raw.select(((prices % scale) != 0).any()).collect().row(0)):
            raise ValueError("reference contains prices off the ITCH integer grid")
        raw = raw.with_columns(prices // scale)
    return raw.select(local_time(meta), "locate", pl.col("symbol").cast(pl.String), *QUOTE)


def read_csv(path):
    # itch-replay already writes local nanoseconds and integer 1/10,000 prices.
    return pl.scan_csv(path, schema_overrides={"locate": pl.UInt16, "symbol": pl.String})


def matches(columns):
    equal = [pl.col(c) == pl.col(c + "_ref") for c in columns]
    return pl.all_horizontal(equal).fill_null(False).alias("matches")


def context(symbol, ours, ref, first):
    lines = [f"### {symbol} · first difference at row {first + 1:,}", "",
             "```text", "row source " + " ".join(ROW)]
    for i in range(max(0, first - 2), min(max(len(ours), len(ref)), first + 3)):
        for label, frame in (("ours", ours), ("ref", ref)):
            values = " ".join(map(str, frame.row(i))) if i < len(frame) else "<missing>"
            lines.append(f"{i + 1} {label:4s} {values}")
    return [*lines, "```", ""]


def row_counts(symbol, ours, ref, differences):
    # Compare only the shared prefix by position. Any unmatched tail is an error.
    n = min(len(ours), len(ref))
    total = max(len(ours), len(ref))
    right = ref.head(n).select(pl.all().name.suffix("_ref"))
    pairs = pl.concat([ours.head(n), right], how="horizontal")
    same = pairs.select(matches(ROW)).to_series()
    good = same.sum()
    if good != total:
        first = same.arg_min() if good < n else n
        differences.extend(context(symbol, ours, ref, first))
    return len(ours), len(ref), good, total


def compare_rows(ours, ref, symbols, report):
    report.extend(["## BBO changes in file order", "",
                   "One-based positions restart per symbol. Equal timestamps stay separate. "
                   "A missing or extra row counts against the longer stream.", "",
                   "| Symbol | Replay | Reference | Matched | Compared | Match |",
                   "|---|---:|---:|---:|---:|---:|"])
    counts = []
    differences = []
    for symbol in symbols:
        keep = pl.col("symbol") == symbol
        counts.append(row_counts(symbol, ours.filter(keep), ref.filter(keep), differences))
        a, b, good, total = counts[-1]
        report.append(f"| {symbol} | {a:,} | {b:,} | {good:,} | {total:,} | "
                      f"{percent(good, total)} |")
    a, b, good, total = map(sum, zip(*counts))
    report.extend([f"| **Overall** | {a:,} | {b:,} | {good:,} | {total:,} | "
                   f"**{percent(good, total)}** |", "", *differences])
    return total - good


def reference_snapshots(ref, directory, end):
    hours = [(f"{h:02d}:00", h * HOUR) for h in range(4, 21) if h * HOUR <= end]
    clock = pl.DataFrame([*hours, ("EOF", end)], schema=["snapshot", TIME], orient="row")
    grid = clock.join(directory, how="cross").sort(TIME)

    # Only the last change per locate in (previous hour, hour] can survive
    # to a snapshot. Keep the final partial hour for EOF as well.
    bucket = ((pl.col(TIME) + HOUR - 1) // HOUR).alias("hour")
    last = (ref.group_by("locate", bucket)
            .agg(pl.col(TIME, *QUOTE).last())
            .collect(engine="streaming").sort(TIME))
    if len(last) and last[TIME].max() > end:
        raise ValueError("the reference contains changes after replay EOF")
    state = grid.join_asof(last, on=TIME, by="locate", strategy="backward",
                           check_sortedness=False)
    return state.with_columns(pl.col(*QUOTE).fill_null(0)).select("snapshot", *ROW)


def compare_snapshots(ours, ref, report):
    keys = ["snapshot", "locate"]
    pairs = ours.join(ref, on=keys, how="full", coalesce=True, validate="1:1", suffix="_ref")
    pairs = pairs.with_columns(matches([TIME, "symbol", *QUOTE]))
    counts = pairs.group_by("snapshot").agg(pl.col("matches").sum(), pl.len()).sort("snapshot")
    report.extend(["## All-symbol snapshots", "",
                   "Each cutoff includes all changes through that Eastern time. "
                   "Before a symbol’s first quote, both sides are empty.", "",
                   "| Eastern | Matched | Compared | Match |", "|---|---:|---:|---:|"])
    for label, good, total in counts.iter_rows():
        report.append(f"| {label} | {good:,} | {total:,} | {percent(good, total)} |")
    bad = pairs.filter(~pl.col("matches")).sort(keys)
    if len(bad):
        report.extend(["", "First differing snapshots", "", "```text", " ".join(bad.columns)])
        for row in bad.head(5).iter_rows():
            report.append(" ".join(map(str, row)))
        report.append("```")
    return len(bad)


def header(meta, reference, messages, full, busiest, required, sample):
    complete = "Full session" if full else "Partial session"
    source = Path("data") / meta["source"]
    convert = ["itch2parquet", "convert", str(source), str(reference),
               "--tables", "bbo", "--price-type", "fixed"]
    if not source.name[:8].isdigit():
        convert.extend(["--date", meta["session_date"]])
    lines = [f"# ITCH validation · {meta['session_date']}", "",
             f"{complete} · {messages:,} messages · "
             f"itch-book {meta['version']} · Polars {pl.__version__}", "",
             f"Input `{meta['source']}` · MD5 `{meta['source_md5']}`", "",
             "The reference stores UTC timestamps and uses a fixed price scale of "
             f"{int(meta['price_scale']):,}. The comparison uses nanoseconds since Eastern "
             "midnight and integer ten-thousandths of a dollar. Percentages are truncated "
             "to four decimals.", "",
             "## Commands", "", "```sh", shlex.join(convert),
             shlex.join(["python", *sys.argv]), "```", "",
             "## Symbol selection", "",
             f"- Busiest by message count in `results/stats.json` — {', '.join(busiest)}"]
    if required:
        lines.append(f"- Required outside the busiest group — {', '.join(required)}")
    if sample:
        lines.append(f"- Drawn from the remaining sorted directory with seed {SEED} — "
                     f"{', '.join(sample)}")
    return [*lines, ""]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reference", type=Path, help="itch2parquet output directory")
    parser.add_argument("bbo", type=Path, nargs="?", default=RESULTS / "bbo.csv")
    args = parser.parse_args()
    path = args.reference / "bbo.parquet"
    meta = {k.removeprefix("itch_book."): v for k, v in pl.read_parquet_metadata(path).items()}
    messages = json.loads(meta["stats"])["messages"]
    stats = json.loads((RESULTS / "stats.json").read_text())
    directory = pl.read_parquet(args.reference / "symbols.parquet", columns=["locate", "symbol"])
    if stats["total_messages"] != messages or stats["symbol_count"] != len(directory):
        raise ValueError("stats and reference cover different inputs")
    snapshots = read_csv(RESULTS / "snapshots.csv").collect()
    end, full = session_clock(args.reference, meta, messages, snapshots)
    busiest, required, sample = select_symbols(stats, directory)
    report = header(meta, args.reference, messages, full, busiest, required, sample)
    symbols = busiest + required + sample
    selected = pl.col("symbol").is_in(symbols)
    ref = reference_rows(path, meta)
    ours = read_csv(args.bbo).select(ROW).filter(selected).collect(engine="streaming")
    changes = ref.filter(selected).collect(engine="streaming")
    row_errors = compare_rows(ours, changes, symbols, report)

    expected = reference_snapshots(ref, directory, end)
    snapshot_errors = compare_snapshots(snapshots, expected, report)
    summary = f"Mismatch counts are {row_errors:,} for BBO changes and {snapshot_errors:,} for snapshots."
    report.extend(["", f"**{summary}**"])
    (RESULTS / "validation.md").write_text("\n".join(report) + "\n")
    print(f"{summary} See results/validation.md")
    return int(bool(row_errors or snapshot_errors))


if __name__ == "__main__":
    sys.exit(main())
