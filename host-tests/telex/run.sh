#!/bin/sh
set -e
cd "$(dirname "$0")"
OUT="${TMPDIR:-/tmp}/crossnext-telex"
"${CXX:-c++}" -std=c++17 -Wall -Wextra -Wno-missing-field-initializers -Werror test.cpp -o "$OUT"
"$OUT"
