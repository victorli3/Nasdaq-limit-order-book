#!/usr/bin/env bash
set -euo pipefail

stats=$1
slice=$2
bench=$3
dir=$(mktemp -d "$PWD/test-cli.XXXXXXXX")
trap 'rm -rf -- "$dir"' EXIT
cd "$dir"

expect_failure() {
    if "$@" > stdout 2> stderr; then
        echo "Unexpected success: $*" >&2
        exit 1
    fi
}

directory() {
    printf '\x00\x27R\x00%s' "$1"
    head -c 8 /dev/zero
    printf '%-8s' "$2"
    head -c 20 /dev/zero
}

trading_action() {
    printf '\x00\x19H\x00%s' "$1"
    head -c 22 /dev/zero
}

# One symbol, a skipped trading action and a replacement with a 64-bit reference.
{
    directory A TEST
    trading_action A
    printf '\x00\x23U\x00A'
    head -c 8 /dev/zero
    printf '\x00\x00\x00\x00\x00\x00\x00\x07'
    printf '\x00\x00\x00\x01\x00\x00\x00\x01'
    head -c 8 /dev/zero
} > valid
cp valid broken
printf '\x00\x02H!' >> broken

"$slice" broken prefix 3
cmp valid prefix
"$stats" prefix > stdout
cmp stdout results/stats.json
grep -Fq '"symbol_count": 1' stdout
grep -Fq '"max_order_reference": 4294967297' stdout
grep -Fq '{"symbol": "TEST", "messages": 3}' stdout
"$bench" prefix > timing
grep -Eq '^median: [0-9]+ messages/s$' timing

expect_failure "$stats" broken
grep -Fq 'length mismatch at byte 105' stderr
expect_failure "$slice" broken prefix 4
cmp valid prefix
expect_failure "$slice" valid valid 1
expect_failure "$slice" valid prefix -1
expect_failure "$slice" valid prefix 4
"$slice" valid empty 0
test ! -s empty
"$stats" empty > stdout
grep -Fq '"total_messages": 0' stdout

# U leads. The alphabetical tie-break leaves T just outside the top twenty.
{
    for name in {U..A}; do
        directory "$name" "$name"
    done
    trading_action U
} > ranked
"$stats" ranked > stdout
grep -Fq '"symbol_count": 21' stdout
sed -n 's/.*"symbol": "\([A-Z]\)".*/\1/p' stdout > actual
printf '%s\n' U {A..S} > expected
cmp expected actual
