#!/bin/sh
set -e

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
mkdir -p "$ROOT/build/test"

clang -Wall -Wextra \
      -I"$ROOT/external/axil-tty/include" \
      -I"$ROOT/external/axil/include" \
      -I"$ROOT/external/libstele/include" \
      -I"$ROOT/external/libcorm/include" \
      -I"$ROOT/external/libxylem/include" \
      -L"$ROOT/external/axil-tty/lib" \
      -L"$ROOT/external/axil/lib" \
      -L"$ROOT/external/libcorm/lib" \
      -L"$ROOT/external/libxylem/lib" \
      -L"$ROOT/external/libstele/lib" \
      -laxil-tty -laxil -lcorm -lxylem -lstele \
      "$ROOT/tests/unit/axil_tty_privsep_test.c" \
      -o "$ROOT/build/test/axil_tty_privsep_test"

LD_LIBRARY_PATH="$ROOT/external/axil-tty/lib:$ROOT/external/axil/lib:$ROOT/external/libcorm/lib:$ROOT/external/libxylem/lib:$ROOT/external/libstele/lib:${LD_LIBRARY_PATH:-/usr/lib}" "$ROOT/build/test/axil_tty_privsep_test"
