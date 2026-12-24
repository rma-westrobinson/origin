#!/bin/bash
# tests/search/run.sh : builds and runs the search order test; SB_ASAN=1 for a sanitizer build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  "$ROOT/tests/search/search_test.c" "$ROOT/src/core/searchrank.c" -o "$ROOT/build/search_test"
"$ROOT/build/search_test"
