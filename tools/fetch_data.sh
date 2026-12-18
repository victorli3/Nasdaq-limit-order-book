#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")/.."
mkdir -p data
cd data
day=12302019.NASDAQ_ITCH50
url="https://emi.nasdaq.com/ITCH/Nasdaq%20ITCH/$day.gz"
tmp=$(mktemp -d .fetch.XXXXXXXX)
trap 'rm -rf -- "$tmp"' EXIT

# Nasdaq lists the sidecar but sometimes serves an IIS 404 for .md5sum.
status=$(curl -sSL --retry 3 -o "$tmp/checksum" -w '%{http_code}' "$url.md5sum")
case "$status" in
    200) digest=$(grep -Eow '[[:xdigit:]]{32}' "$tmp/checksum" || true) ;;
    404)
        # Measured on the official HTTPS archive, also checked with gzip -t.
        echo "Nasdaq MD5 unavailable (404). Using the recorded archive MD5." >&2
        digest=23514ef98821448a3f8f4c5b4095f3f5
        ;;
    *) echo "Cannot fetch Nasdaq MD5 (HTTP $status)" >&2; exit 1 ;;
esac
if [[ ! $digest =~ ^[[:xdigit:]]{32}$ ]]; then
    echo "Invalid Nasdaq MD5" >&2
    exit 1
fi

curl -fSL --retry 3 -o "$tmp/$day.gz" "$url"
printf '%s  %s\n' "$digest" "$tmp/$day.gz" | md5sum --check --strict
gzip -dc "$tmp/$day.gz" > "$tmp/$day"
mv "$tmp/$day" "$day"
echo "Wrote data/$day"
