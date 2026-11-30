#!/usr/bin/env bash
# Local build + test of the portable core and the shared config parser.
set -euo pipefail
cd "$(dirname "$0")/.."

OUT=build
mkdir -p "$OUT"

CXX=${CXX:-g++}
FLAGS=(-std=c++17 -O2 -g -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Iinclude)

echo "== compiling core + tests ($CXX)"
"$CXX" "${FLAGS[@]}" src/core/*.cpp tests/main.cpp -o "$OUT/guard_tests"

echo "== compiling settings tests"
"$CXX" "${FLAGS[@]}" tests/settings_test.cpp -o "$OUT/settings_test"

echo "== running tests"
"$OUT/guard_tests"
"$OUT/settings_test"
