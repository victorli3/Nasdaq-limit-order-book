#!/usr/bin/env bash
set -euo pipefail

if (( $# < 1 || $# > 2 )); then
    echo 'usage: tools/diff_books.sh FILE[.gz] [FAST_BBO_CSV]' >&2
    exit 1
fi
replay=$(cd "$(dirname "$0")/.." && pwd)/build/itch-replay
input=$(realpath -- "$1")
csv=${2:-results/bbo.csv}
if [[ ! -f "$input" || ! -x "$replay" || "$input" -ef "$csv" ||
      "$input" -ef results/snapshots.csv || "$csv" -ef results/snapshots.csv ||
      $(realpath -m -- "$csv") == "$(realpath -m results/snapshots.csv)" ]]; then
    echo 'Need a day file, a Release build and a distinct CSV path' >&2
    exit 1
fi
mkdir -p results
tmp=$(mktemp -d "$PWD/results/.diff.XXXXXXXX")
trap 'rm -rf -- "$tmp"' EXIT
mkdir "$tmp/base" "$tmp/fast"
mkfifo "$tmp/base.csv" "$tmp/fast.csv"

# Hold the writer open even during startup so an early replay error gives cmp EOF.
run() {
    local name=$1
    shift
    cd "$tmp/$name"
    if [[ "$input" == *.gz ]]; then
        gzip -dc -- "$input" | "$replay" "$@" - --bbo-csv "$tmp/$name.csv"
    else
        "$replay" "$@" "$input" --bbo-csv "$tmp/$name.csv"
    fi
}
run base 3>"$tmp/base.csv" >"$tmp/base.json" &
baseline=$!
run fast --fast 3>"$tmp/fast.csv" >"$tmp/fast.json" &
fast=$!

# Compare bytes while replaying. Only the Fast CSV needs to be saved.
tee -- "$csv" <"$tmp/fast.csv" | cmp - "$tmp/base.csv"
wait "$baseline"
wait "$fast"
cmp "$tmp/base/results/snapshots.csv" "$tmp/fast/results/snapshots.csv"
cp "$tmp/fast/results/snapshots.csv" results/snapshots.csv
echo 'BBO CSV and snapshots are byte-identical.'
for book in base fast; do
    echo "$book (concurrent replay including CSV and pipe waits)"
    cat "$tmp/$book.json"
done
