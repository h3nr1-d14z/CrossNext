#!/bin/sh
set -e
cd "$(dirname "$0")"
OUT="${TMPDIR:-/tmp}/crossnext-qrcodes"
"${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror test.cpp -o "$OUT"
"$OUT" "$@"
