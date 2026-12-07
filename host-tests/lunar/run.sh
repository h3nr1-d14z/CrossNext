#!/bin/sh
set -e
cd "$(dirname "$0")"
BUILD_DIR="${TMPDIR:-/tmp}/crossnext-lunar-tests"
mkdir -p "$BUILD_DIR"
"${CXX:-c++}" -std=c++20 -Wall -Wextra -Werror -O1 test.cpp -o "$BUILD_DIR/test"
"$BUILD_DIR/test"
