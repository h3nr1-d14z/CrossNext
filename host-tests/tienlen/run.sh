#!/bin/sh
# Rules and opponents of Tiến lên: host-tests/tienlen/run.sh
set -e
cd "$(dirname "$0")"
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT
"${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -O2 -fsanitize=undefined ../../src/apps_local/tienlen/TienLenCore.cpp test.cpp -o "$OUT/test"
"$OUT/test"
