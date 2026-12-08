#!/bin/sh
set -e
cd "$(dirname "$0")"
OUT="${TMPDIR:-/tmp}/crossnext-google-tasks"
"${CXX:-c++}" -std=c++17 -Wall -Wextra -Wno-missing-field-initializers -Werror test.cpp ../../src/apps_local/notes/NotesCore.cpp -o "$OUT"
"$OUT"
