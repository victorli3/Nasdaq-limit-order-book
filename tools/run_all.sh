#!/usr/bin/env bash
set -euo pipefail
export LC_ALL=C
if [[ $# != 1 || ! -f $1 ]]; then
    echo "usage: tools/run_all.sh <day-file[.gz]>" >&2
    exit 1
fi
day=$(realpath "$1")
cd "$(dirname "$0")/.."
out=results/phase5
mkdir -p "$out" data
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure | tee "$out/tests.txt"

tmp=$(mktemp -d data/.run.XXXXXXXX)
trap 'rm -rf -- "$tmp"' EXIT
# A space-constrained rerun can reuse the byte-checked Phase 4 exports.
# Verify the archive, sample, both exports and their C++ sources together.
if [[ "$day" -ef data/12302019.NASDAQ_ITCH50.gz && -f "$out/inputs.sha256" ]] &&
   sha256sum -c --strict --quiet "$out/inputs.sha256"; then
    echo "Verified the Phase 4 exports and benchmark input."
    sample=data/first-ten-million.itch
    python tools/validate.py data/reference data/bbo.csv.zst
else
    raw=$day
    if [[ "$day" == *.gz ]]; then
        raw=$tmp/day
        gzip -dc "$day" > "$raw"
    fi
    build/itch-stats "$raw"
    frames=$(awk '/"total_messages"/ {print int($2)}' results/stats.json)
    sample=$raw
    if (( frames > 10000000 )); then
        sample=$tmp/sample.itch
        build/itch-slice "$raw" "$sample" 10000000
    fi
    build/itch-replay --fast "$raw" --bbo-csv results/bbo.csv
    itch2parquet convert "$day" data/reference --tables bbo --price-type fixed
    python tools/validate.py data/reference
fi

tools/machine_info.sh
build/bench_pipeline "$sample" | tee "$out/pipeline.csv"

# Take the middle trial for each statistic separately, without pooling samples.
median() {
    awk -F, -v q="$1" -v col="$2" '$1 == q {print $col}' "$out/pipeline.csv" |
        sort -n | sed -n '3p'
}
{
    model=$(sed -n 's/^Model name: *//p' results/machine.txt)
    IFS=, read -r _ _ parser book slots frames updates _ < <(sed -n '2p' "$out/pipeline.csv")
    cpus=$(awk '/^CPU\(s\):/ {print $2}' results/machine.txt)
    echo "$model with $cpus logical CPUs visible. Parser on CPU $parser, book on CPU $book. Each queue holds $slots messages."
    echo
    echo "Each trial reads the first $frames messages and times $updates decoded updates."
    echo
    echo '| Queue | p50 (ns) | p99 (ns) | p99.9 (ns) | Max (ns) |'
    echo '|---|---:|---:|---:|---:|'
    for q in SPSC Mutex; do
        echo "| $q | $(median "$q" 8) | $(median "$q" 9) | $(median "$q" 10) | $(median "$q" 11) |"
    done
    echo
    echo '### Validation'
    echo
    sed -n '/session ·/p' results/validation.md
    echo
    awk -F' *[|] *' '
        /^\| Symbol / { rows=1; next }
        /^\| \*\*Overall/ { rows=0; bbo=$6; next }
        rows && /^\| / { symbols++ }
        /^\| ([0-9][0-9]:00|EOF) / { gsub(/,/, "", $4); snapshots+=$4; stocks=$4 }
        END {
            if (!bbo || !symbols || !snapshots) exit 1
            printf "All %s BBO changes across %d symbols matched in file order. ", bbo, symbols
            printf "All %d snapshot rows across %d symbols matched at the hourly cutoffs and at EOF.\n", snapshots, stocks
        }' results/validation.md
# Group large counts and timings in threes, leaving hardware and versions alone.
} | sed -E '/^(Each trial|All |\| )/ {
    :group
    s/([0-9])([0-9]{3})\b/\1,\2/g
    t group
}' > "$out/summary.md"

# Replace only the generated section, after all checks and trials have succeeded.
sed -e "/^<!-- results:start -->$/r $out/summary.md" \
    -e '/^<!-- results:start -->$/,/^<!-- results:end -->$/{ /^<!-- results:/!d; }' \
    README.md > "$tmp/README.md"
cp "$tmp/README.md" README.md
cat "$out/summary.md"
