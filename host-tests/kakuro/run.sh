#!/bin/sh
set -e
cd "$(dirname "$0")"
OUT="${TMPDIR:-/tmp}/crossnext-kakuro"
"${CXX:-c++}" -std=c++17 -O2 -Wall -Wextra -Werror test.cpp ../../src/apps_local/kakuro/KakuroCore.cpp -o "$OUT"
"$OUT" "$@"
