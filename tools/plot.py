#!/usr/bin/env python3
"""Build the benchmark report and one latency chart from bench_book outputs."""

import csv
from collections import Counter
from pathlib import Path
from statistics import median

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.ticker import FixedLocator, NullLocator

RAW = Path("results/phase4")
BOOKS = {"baseline": "BookBaseline", "fast": "BookFast"}
COLORS = {"baseline": "#BB4D25", "fast": "#006D81"}
FIELDS = ["p50_ns", "p99_ns", "p999_ns", "max_ns"]


def records(name):
    with (RAW / name).open() as source:
        return list(csv.DictReader(source))


def read_run(book):
    text = (RAW / f"{book}.txt").read_text().split("run,type,")[0]
    info = dict(line.split(" ", 1) for line in text.splitlines())
    rates = [int(n) for n in info["messages_per_second"].split()]
    if len(rates) != 5 or median(rates) != int(info["median_messages_per_second"]):
        raise ValueError(f"inconsistent throughput data for {book}")

    rows = records(f"{book}.csv")
    summary = {}
    for row in rows:
        if row["run"] != "median":
            continue
        kind = row["type"]
        samples = int(row["samples"])
        runs = [r for r in rows if r["type"] == kind and r["run"] != "median"]
        if len(runs) != 5 or any(int(r["samples"]) != samples for r in runs):
            raise ValueError(f"inconsistent sample counts for {book} {kind}")
        if samples:
            values = [median(int(r[k]) for r in runs) for k in FIELDS]
            if values != [int(row[k]) for k in FIELDS]:
                raise ValueError(f"inconsistent quantiles for {book} {kind}")
            values.append(max(int(r["max_ns"]) for r in runs))
            summary[kind] = [f"{n:,}" for n in [samples, *values]]
        else:
            summary[kind] = ["0"] + ["—"] * 5
    return info, rates, summary


def survival(book, expected):
    counts = Counter()
    totals = Counter()
    for row in records(f"{book}_hist.csv"):
        n = int(row["samples"])
        counts[int(row["lower_ns"])] += n
        totals[int(row["run"])] += n
    if totals != Counter({i: expected for i in range(1, 6)}):
        raise ValueError(f"incomplete histogram for {book}")
    # At each lower edge, include every observation in that bucket and above.
    remaining = sum(counts.values())
    points = []
    for ns, n in sorted(counts.items()):
        if ns > 0:
            points.append((ns, remaining * 100 / (5 * expected)))
        remaining -= n
    return zip(*points)


def plot(data):
    fig, ax = plt.subplots(figsize=(11, 6.2))
    fig.subplots_adjust(left=.115, right=.96, top=.76, bottom=.19)
    fig.text(.04, .92, "Order book latency across five runs", fontsize=20,
             fontweight="bold", color="#182938")
    fig.text(.04, .855, "Book updates only   /   All timed updates pooled   /   "
             "Both axes use logarithmic scales", fontsize=11, color="#425769")
    ax.set_xscale("log")
    ax.set_yscale("log")
    for book, label in BOOKS.items():
        count = int(data[book][2]["all"][0].replace(",", ""))
        x, y = survival(book, count)
        ax.step(x, y, where="pre", lw=2.35, color=COLORS[book], label=label)
    ax.set_ylim(top=125)
    ax.set_xlim(left=10)
    ax.set_xlabel("Update latency including timer overhead", labelpad=11, fontsize=11)
    ax.set_ylabel("Share of updates taking at least this long", labelpad=11, fontsize=11)
    ticks = [10**k for k in range(1, 12) if 10**k <= ax.get_xlim()[1] * 1.2]
    labels = ["10 ns", "100 ns", "1 µs", "10 µs", "100 µs", "1 ms", "10 ms",
              "100 ms", "1 s", "10 s", "100 s"]
    ax.set_xticks(ticks, labels[:len(ticks)])
    percents = [100, 10, 1, .1, .01, .001, .0001, .00001, .000001, .0000001]
    ax.yaxis.set_major_locator(FixedLocator(percents))
    ax.yaxis.set_major_formatter(lambda value, _: f"{value:.7f}".rstrip("0").rstrip(".") + "%")
    for axis in (ax.xaxis, ax.yaxis):
        axis.set_minor_locator(NullLocator())
    ax.grid(color="#DCE4E9", linewidth=.7)
    ax.set_axisbelow(True)
    ax.spines[:].set_visible(False)
    ax.tick_params(length=0, pad=7, colors="#354D5F")
    ax.legend(loc="upper right", frameon=False, ncols=2, fontsize=11)
    fig.text(.04, .035, "Read across from 1% to compare the slowest one in a hundred updates.",
             fontsize=10, color="#425769")
    fig.savefig("docs/latency.png", dpi=160)
    plt.close(fig)


def latency_table(data):
    lines = ["", "## Update latency in nanoseconds", "",
             "One warm-up precedes five measured passes of each kind. The latency pass "
             "times decoded callbacks with RDTSCP. Skipped types count only toward throughput. "
             "Empty intervals measure clock overhead, which remains in the update times.", "",
             "Each percentile is the median of five nearest-rank bucket lower bounds. "
             "Maxima use individual readings. Both the median maximum and the worst "
             "single observation include any scheduling pauses.", "",
             "| Type | Book | Samples/run | p50 | p99 | p99.9 | Median max | Worst |",
             "|---|---|---:|---:|---:|---:|---:|---:|"]
    for kind in data["baseline"][2]:
        if data["baseline"][2][kind][0] != data["fast"][2][kind][0]:
            raise ValueError(f"sample counts differ for {kind}")
        for book, label in BOOKS.items():
            lines.append(f"| {kind} | {label} | " + " | ".join(data[book][2][kind]) + " |")
    return lines


def report(data):
    base, fast = data["baseline"], data["fast"]
    if any(base[0][k] != fast[0][k] for k in ("file", "messages", "cpu", "peak_live_orders")):
        raise ValueError("the benchmark inputs or CPU differ")
    rates = [median(data[book][1]) for book in BOOKS]
    ratio = 100 * rates[1] // rates[0]
    info = base[0]
    lines = [
        "# Book update benchmarks", "",
        f"**{ratio // 100}.{ratio % 100:02d}× median throughput** on `{info['file']}` "
        f"({int(info['messages']):,} messages, {int(info['peak_live_orders']):,} peak live orders). "
        f"Both books ran on logical CPU {info['cpu']}. See [machine details](machine.txt).", "",
        f"Median update latency went from {base[2]['all'][1]} ns to {fast[2]['all'][1]} ns. "
        f"The p99 went from {base[2]['all'][2]} ns to {fast[2]['all'][2]} ns, and the "
        f"p99.9 from {base[2]['all'][3]} ns to {fast[2]['all'][3]} ns. "
        "The run ranges below show how much throughput varied on the shared VM.", "",
        "## Throughput", "",
        "Each pass starts with a new book and measures parsing and updates together. "
        "Setup, teardown, per-message clocks and CSV output are excluded.", "",
        "| Book | Run 1 | Run 2 | Run 3 | Run 4 | Run 5 | Median messages/s |",
        "|---|---:|---:|---:|---:|---:|---:|"]
    for book, label in BOOKS.items():
        values = data[book][1]
        cells = " | ".join(f"{n:,}" for n in [*values, median(values)])
        lines.append(f"| {label} | {cells} |")
    lines.extend(latency_table(data))
    lines.extend(["", "![Latency distribution for both books](../docs/latency.png)", "",
                  "The chart pools the five overall histograms per book. "
                  "The table takes medians across runs, so the two summaries can differ.", "",
                  "## Calibration and raw data", ""])
    for book, label in BOOKS.items():
        meta = data[book][0]
        lines.append(f"- [{label}](phase4/{book}.txt) measured {int(meta['calibration_ticks']):,} "
                     f"TSC ticks over {int(meta['calibration_ns']):,} ns. "
                     f"[Per-run quantiles](phase4/{book}.csv) · [Histogram](phase4/{book}_hist.csv)")
    lines.extend(["", "See [Phase 4 in the design notes](../docs/DESIGN.md) for the "
                  "intermediate measurement, profiling limitations and reproduction commands."])
    Path("results/benchmarks.md").write_text("\n".join(lines) + "\n")


if __name__ == "__main__":
    measurements = {book: read_run(book) for book in BOOKS}
    plot(measurements)
    report(measurements)
