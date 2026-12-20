#!/usr/bin/env bash
set -euo pipefail

replay=$1
bench=$2
pipeline=$3
dir=$(mktemp -d "$PWD/test-replay.XXXXXXXX")
trap 'rm -rf -- "$dir"' EXIT
cd "$dir"
hour=3600000000000
four=$((4 * hour))
six=$((6 * hour))
seven=$((7 * hour))
twenty=$((20 * hour))

# Emit a fixed-width big-endian integer, including zero bytes.
be() {
    local shift octal
    for (( shift=8*($1-1); shift>=0; shift-=8 )); do
        printf -v octal '%03o' "$(( ($2 >> shift) & 255 ))"
        printf '%b' "\\$octal"
    done
}

header() {
    be 2 "$1"
    printf '%s' "$2"
    be 2 "$3"
    be 2 0
    be 6 "$4"
}

directory() {
    header 39 R "$1" "$((3 * hour))"
    printf '%-8s' "$2"
    head -c 20 /dev/zero
}

# The two replacements are at the same time. Only the first changes the quote.
{
    directory 1 AA
    directory 3 BB
    directory 4 CC
    header 36 A 1 "$four"; be 8 1; printf B; be 4 10; printf 'AA      '; be 4 100
    header 40 F 1 "$four"; be 8 2; printf S; be 4 5; printf 'AA      '; be 4 100; printf NSDQ
    header 36 A 1 "$((four+1))"; be 8 3; printf B; be 4 7; printf 'AA      '; be 4 99
    header 36 A 1 "$((four+2))"; be 8 4; printf B; be 4 8; printf 'AA      '; be 4 100
    header 31 E 1 "$((four+3))"; be 8 1; be 4 2; be 8 11
    header 36 C 1 "$((four+4))"; be 8 1; be 4 8; be 8 12; printf N; be 4 99
    header 23 X 1 "$((four+5))"; be 8 4; be 4 8
    header 35 U 1 "$six"; be 8 3; be 8 5; be 4 9; be 4 101
    header 35 U 1 "$six"; be 8 5; be 8 6; be 4 9; be 4 101
    header 19 D 1 "$seven"; be 8 2
    header 36 A 3 "$((seven+1))"; be 8 7; printf S; be 4 6; printf 'BB      '; be 4 102
    header 36 A 3 "$((seven+2))"; be 8 8; printf B; be 4 9; printf 'BB      '; be 4 103
    header 36 A 1 "$((seven+3))"; be 8 9; printf S; be 4 7; printf 'AA      '; be 4 101
    header 12 S 0 "$twenty"; printf C
} > day

"$replay" day --bbo-csv changes.csv > stdout
cmp stdout results/replay_baseline.json
grep -Fq '"total_messages": 17,' stdout
grep -Fq '"peak_live_orders": 4,' stdout
grep -Fq '"books_crossed_at_eof": 1,' stdout
grep -Fq '"unresolved_order_references": 0,' stdout
grep -Fq '"quantity_errors": 0,' stdout
grep -Eq '"messages_per_second": [1-9][0-9]*,' stdout
grep -Eq '"peak_memory_kib": [1-9][0-9]*' stdout

cat > expected.csv <<ROWS
itch_ts_ns,locate,symbol,bid_px,bid_sz,ask_px,ask_sz
$four,1,AA,100,10,0,0
$four,1,AA,100,10,100,5
$((four+2)),1,AA,100,18,100,5
$((four+3)),1,AA,100,16,100,5
$((four+4)),1,AA,100,8,100,5
$((four+5)),1,AA,99,7,100,5
$six,1,AA,101,9,100,5
$seven,1,AA,101,9,0,0
$((seven+1)),3,BB,0,0,102,6
$((seven+2)),3,BB,103,9,102,6
$((seven+3)),1,AA,101,9,101,7
ROWS
diff -u expected.csv changes.csv

# CC never has an order. AA ends locked, BB crossed. The final system event
# advances the clock across many inactive hours and ends exactly at 20:00.
{
    echo 'snapshot,itch_ts_ns,locate,symbol,bid_px,bid_sz,ask_px,ask_sz'
    for h in {4..20} EOF; do
        if [[ $h == EOF ]]; then
            stamp="EOF,$twenty"
        else
            printf -v stamp '%02d:00,%d' "$h" "$((h * hour))"
        fi
        bb=0,0,0,0
        case $h in
            4) aa=100,10,100,5 ;;
            5) aa=99,7,100,5 ;;
            6) aa=101,9,100,5 ;;
            7) aa=101,9,0,0 ;;
            *) aa=101,9,101,7; bb=103,9,102,6 ;;
        esac
        echo "$stamp,1,AA,$aa"
        echo "$stamp,3,BB,$bb"
        echo "$stamp,4,CC,0,0,0,0"
    done
} > snapshots.csv
diff -u snapshots.csv results/snapshots.csv
"$replay" day > stdout
diff -u snapshots.csv results/snapshots.csv

# Both replay inputs and the fast book must preserve file order and hour boundaries.
"$replay" --fast day --bbo-csv fast.csv > stdout
cmp stdout results/replay_fast.json
cmp changes.csv fast.csv
cmp snapshots.csv results/snapshots.csv
"$replay" --fast - --bbo-csv fast.csv < day > stdout
cmp changes.csv fast.csv
cmp snapshots.csv results/snapshots.csv
if head -c -1 day | "$replay" - > stdout 2> stderr; then exit 1; fi
grep -Fq 'truncated' stderr

# Count R through U, excluding the system event from the latency histogram.
for book in baseline fast; do
    "$bench" day "$book" > timing
    grep -Fxq 'messages 17' timing
    grep -Eq '^median,all,16,' timing
    grep -Eq '^median,empty,100000,' timing
    awk -F, '$2=="all" && $1!="median" { n++ } END { exit n!=5 }' "results/phase4/$book.csv"
    awk -F, 'NR>1 { n[$1]+=$3 } END { for (i=1;i<=5;i++) if (n[i]!=16) exit 1 }' \
        "results/phase4/${book}_hist.csv"
done

# Both transports must replay the same decoded updates on separate cores.
"$pipeline" day > pipeline.csv
awk -F, '
    NR == 1 { next }
    $3 == $4 || $5 != 1024 || $6 != 17 || $7 != 16 { exit 1 }
    $8 > $9 || $9 > $10 || $10 > $11 { exit 1 }
    { if ($2 != ++runs[$1]) exit 1 }
    END { if (NR != 11 || runs["SPSC"] != 5 || runs["Mutex"] != 5) exit 1 }
' pipeline.csv

# An update after 20:00 belongs only in the final snapshot.
cp day late
{ header 19 D 3 "$((twenty+1))"; be 8 8; } >> late
"$replay" late > stdout
grep -Fxq "20:00,$twenty,3,BB,103,9,102,6" results/snapshots.csv
grep -Fxq "EOF,$((twenty+1)),3,BB,0,0,102,6" results/snapshots.csv
grep -Fq '"books_crossed_at_eof": 0,' stdout

# A rejected update must leave the previous quote intact and fail the run.
{
    header 19 D 1 "$((twenty+1))"; be 8 5
    header 23 X 3 "$((twenty+2))"; be 8 8; be 4 10
} >> day
if "$replay" day --bbo-csv errors.csv > stdout 2> stderr; then exit 1; fi
cmp changes.csv errors.csv
cmp stdout results/replay_baseline.json
grep -Fq '"unresolved_order_references": 1,' stdout
grep -Fq '"quantity_errors": 1,' stdout
if "$pipeline" day > stdout 2> stderr; then exit 1; fi
grep -Fq "invalid input orders" stderr
cp day backup
if "$replay" day --bbo-csv day > stdout 2> stderr; then exit 1; fi
if "$replay" day --bbo-csv results/snapshots.csv > stdout 2> stderr; then exit 1; fi
cmp day backup

# A short fixture has no snapshots after the last observed timestamp.
{ directory 1 AA; } > short
"$replay" short > stdout
test "$(wc -l < results/snapshots.csv)" = 2
grep -Fxq "EOF,$((3 * hour)),1,AA,0,0,0,0" results/snapshots.csv
