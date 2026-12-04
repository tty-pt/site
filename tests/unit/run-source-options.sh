#!/bin/sh
set -eu

repo=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
tmpdir=$(mktemp -d)
trap 'rm -rf "$tmpdir"' EXIT HUP INT TERM
bin=$tmpdir/source_options_test

${CC:-clang} -Wall -Wextra -Werror \
	-I"$repo/external/libhyle/include" \
	-I"$repo/external/libhyle-source/include" \
	-I"$repo/external/libcorm/include" \
	-I"$repo/external/liblemma/include" \
	-I"$repo/external/libstele/include" \
	-L"$repo/external/liblemma/lib" \
	-L"$repo/external/libhyle/lib" \
	-L"$repo/external/libhyle-source/lib" \
	-L"$repo/external/libstele/lib" \
	-Wl,-rpath,"$repo/external/liblemma/lib" \
	-Wl,-rpath,"$repo/external/libhyle/lib" \
	-Wl,-rpath,"$repo/external/libhyle-source/lib" \
	-Wl,-rpath,"$repo/external/libstele/lib" \
	-o "$bin" \
	"$repo/tests/unit/source_options_test.c" \
	-lhyle-source \
	-lhyle \
	-lcorm \
	-llemma \
	-lstele \

"$bin"
