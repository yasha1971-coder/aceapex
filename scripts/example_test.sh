#!/usr/bin/env bash
# claim head_install_example (2.9.2, DOOR-2A): `cmake --install` puts examples/region_read (region_read.c + CMakeLists.txt) in
# share/aceapex/examples/region_read; the installed copy builds against the installed shared library both from
# `pkg-config --cflags --libs aceapex` (C99, -Wall -Wextra -Werror) and with its own CMakeLists (find_package); both binaries
# print exactly the original bytes of five regions of an archive written by the installed library.
# Negative controls: a region past the end gives status 1 and no output (both builds); the comparison catches a one-byte shift.
# Programs built here find the installed library through -rpath (macOS: the dylib's install name is @rpath/..., and
# LD_LIBRARY_PATH does not apply there); find_package builds get it from CMake's build RPATH.
# Usage: scripts/example_test.sh [source dir]   Prints one judge line.
set -uo pipefail
C=head_install_example; S=$(cd "${1:-.}" && pwd); T=$(mktemp -d)
fail() { printf '%s\tfail\t%s\n' $C "$1"; rm -rf "$T"; exit 1; }
for t in cmake pkg-config cc cmp; do command -v $t >/dev/null || { printf '%s\tdeclared\t%s not installed on this host\n' $C $t; rm -rf "$T"; exit 0; }; done
cmake -S "$S" -B "$T/b" -DBUILD_SHARED_LIBS=ON -DACEAPEX_BUILD_CLI=OFF -DACEAPEX_BWT=OFF -DCMAKE_INSTALL_PREFIX="$T/i" -DCMAKE_INSTALL_LIBDIR=lib \
  -DCMAKE_INSTALL_DATADIR=share >"$T/log" 2>&1 && cmake --build "$T/b" -j2 >>"$T/log" 2>&1 && cmake --install "$T/b" >>"$T/log" 2>&1 \
  || fail "shared build/install: $(grep -m1 -iE 'error' "$T/log" | head -c 200)"
E="$T/i/share/aceapex/examples/region_read"; L="$T/i/lib"
[ -f "$E/region_read.c" ] && [ -f "$E/CMakeLists.txt" ] || fail "not installed: share/aceapex/examples/region_read/{region_read.c,CMakeLists.txt}"
cmp -s "$E/region_read.c" "$S/examples/region_read/region_read.c" || fail "installed region_read.c differs from examples/region_read"
# archive written by the installed library: 300 000 bytes, level 12, 2 threads
cat >"$T/w.c" <<'W'
#include <aceapex.h>
#include <stdio.h>
#include <stdlib.h>
int main(int c, char** v) { (void)c; size_t n = 300000; unsigned char *in = malloc(n), *z = malloc(aceapex_compress_bound(n));
  for (size_t i = 0; i < n; i++) in[i] = (unsigned char)("ACGT\n"[(i * 7 + i / 61) % 5] ^ (i % 977 == 0));
  long long k = aceapex_compress(in, n, z, aceapex_compress_bound(n), 12, 2); if (k <= 0) return 1;
  FILE* f = fopen(v[1], "wb"); fwrite(in, 1, n, f); fclose(f); f = fopen(v[2], "wb"); fwrite(z, 1, (size_t)k, f); fclose(f); return 0; }
W
cc -std=c99 "$T/w.c" $(PKG_CONFIG_PATH="$L/pkgconfig" pkg-config --cflags --libs aceapex) -Wl,-rpath,"$L" -o "$T/w" 2>"$T/cc.log" || fail "writer build: $(head -c 200 "$T/cc.log")"
LD_LIBRARY_PATH="$L" "$T/w" "$T/raw" "$T/a.aet" || fail "writer run"
cc -std=c99 -Wall -Wextra -Werror "$E/region_read.c" $(PKG_CONFIG_PATH="$L/pkgconfig" pkg-config --cflags --libs aceapex) -Wl,-rpath,"$L" -o "$T/rr_pc" 2>"$T/cc2.log" \
  || fail "installed example, pkg-config build: $(head -c 200 "$T/cc2.log")"
cmake -S "$E" -B "$T/eb" -DCMAKE_PREFIX_PATH="$T/i" >"$T/elog" 2>&1 && cmake --build "$T/eb" >>"$T/elog" 2>&1 \
  || fail "installed example, find_package build: $(grep -m1 -iE 'error' "$T/elog" | head -c 200)"
n=0
for bin in "$T/rr_pc" "$T/eb/region_read"; do
  for r in "0 1" "4096 128" "251 23" "299999 1" "65500 100"; do set -- $r
    LD_LIBRARY_PATH="$L" "$bin" "$T/a.aet" $1 $2 >"$T/out" 2>"$T/err" || fail "$(basename "$bin") $1 $2: status $? $(head -c 120 "$T/err")"
    tail -c +$(($1 + 1)) "$T/raw" | head -c $2 >"$T/want"
    cmp -s "$T/out" "$T/want" || fail "$(basename "$bin") $1 $2: bytes differ from the original"; n=$((n + 1))
  done
  # control 1: past the end -> status 1, nothing on stdout
  LD_LIBRARY_PATH="$L" "$bin" "$T/a.aet" 299990 20 >"$T/out" 2>/dev/null && fail "control: $(basename "$bin") accepted a region past the end"
  [ -s "$T/out" ] && fail "control: $(basename "$bin") wrote bytes for a region past the end"
done
# control 2: the comparison catches a one-byte shift
LD_LIBRARY_PATH="$L" "$T/rr_pc" "$T/a.aet" 4096 128 >"$T/out"; tail -c +4098 "$T/raw" | head -c 128 >"$T/want"
cmp -s "$T/out" "$T/want" && fail "control: comparison did not catch a one-byte shift"
printf '%s\tpass\tshare/aceapex/examples/region_read installed (= examples/region_read); built from pkg-config (C99, -Wall -Wextra -Werror) and find_package; %d regions of a 300 000 B archive byte-exact; controls: region past the end -> status 1 and no output (both builds), one-byte shift caught\n' $C $n
rm -rf "$T"
