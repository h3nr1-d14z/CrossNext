#!/bin/sh
set -e
cd "$(dirname "$0")"
JSON=$(ls -d ../../.pio/libdeps/*/ArduinoJson/src | head -1)
OUT="${TMPDIR:-/tmp}/crossnext-discord"
"${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -isystem "$JSON" test.cpp -o "$OUT"
"$OUT" "$@"
