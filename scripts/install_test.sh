#!/usr/bin/env bash
# claim head_install_sover (2.8.1, SOVER-1): the shared library installs as zstd's and lz4's do - lib/libaceapex.so.X.Y.Z with
# SONAME libaceapex.so.X (X.Y.Z = ACEAPEX_VERSION_* of src/aceapex.h, the one source of the version), links .so.X and .so;
# lib/pkgconfig/aceapex.pc gives that version, and a C99 program built only from `pkg-config --cflags --libs aceapex` round-trips
# 1 MiB against the shared library (NEEDED libaceapex.so.X) and, with --static, against the static library (no aceapex NEEDED);
# find_package(aceapex X.Y CONFIG) finds the shared install. The C99 decoder and the Python package carry the same version.
# Negative control: a tree whose ACEAPEX_VERSION_STRING disagrees with MAJOR.MINOR.PATCH must stop at configure.
# Usage: scripts/install_test.sh [source dir]   Prints one judge line.
set -uo pipefail
S=$(cd "${1:-.}" && pwd); T=$(mktemp -d)
fail() { printf 'head_install_sover\tfail\t%s\n' "$1"; rm -rf "$T"; exit 1; }
for t in cmake pkg-config cc readelf; do command -v $t >/dev/null || { printf 'head_install_sover\tdeclared\t%s not installed on this host\n' $t; rm -rf "$T"; exit 0; }; done
mac() { sed -n "s/^#define ACEAPEX_VERSION_$1 *\([0-9]*\).*/\1/p" "$S/src/aceapex.h"; }
V="$(mac MAJOR).$(mac MINOR).$(mac PATCH)"; M=$(mac MAJOR)
VS=$(sed -n 's/^#define ACEAPEX_VERSION_STRING "\(.*\)"/\1/p' "$S/src/aceapex.h")
[ "$VS" = "$V" ] || fail "src/aceapex.h: string $VS, macros $V"
for f in c/aceapex_decode.h python/csrc/aceapex_decode.h; do
  [ "$(sed -n 's/^#define ACEAPEX_DECODE_VERSION "\([^"]*\)".*/\1/p' "$S/$f")" = "$V" ] || fail "$f: version differs from $V"; done
[ "$(sed -n 's/^__version__ = "\(.*\)"/\1/p' "$S/python/aceapex/__init__.py")" = "$V" ] || fail "python/aceapex/__init__.py: version differs from $V"
[ "$(sed -n 's/^version = "\(.*\)"/\1/p' "$S/python/pyproject.toml")" = "$V" ] || fail "python/pyproject.toml: version differs from $V"
cat >"$T/pc.c" <<'C'
#include <aceapex.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(void) { size_t n = 1u << 20; unsigned char *in = malloc(n), *out = malloc(n), *z = malloc(aceapex_compress_bound(n));
  for (size_t i = 0; i < n; i++) in[i] = (unsigned char)("ACGT\n"[(i * 7 + i / 61) % 5]);
  long long c = aceapex_compress(in, n, z, aceapex_compress_bound(n), 12, 2), d = c > 0 ? aceapex_decompress(z, (size_t)c, out, n) : -1;
  int ok = d == (long long)n && !memcmp(in, out, n); printf("%s %s", ok ? "ok" : "FAIL", ACEAPEX_VERSION_STRING); return ok ? 0 : 1; }
C
# shared
cmake -S "$S" -B "$T/b" -DBUILD_SHARED_LIBS=ON -DACEAPEX_BUILD_CLI=OFF -DCMAKE_INSTALL_PREFIX="$T/i" -DCMAKE_INSTALL_LIBDIR=lib >"$T/log" 2>&1 \
  && cmake --build "$T/b" -j2 >>"$T/log" 2>&1 && cmake --install "$T/b" >>"$T/log" 2>&1 || fail "shared build/install: $(grep -m1 -iE 'error' "$T/log" | head -c 200)"
L="$T/i/lib"; [ -f "$L/libaceapex.so.$V" ] || fail "no lib/libaceapex.so.$V"
[ "$(readlink "$L/libaceapex.so.$M")" = "libaceapex.so.$V" ] && [ "$(readlink "$L/libaceapex.so")" = "libaceapex.so.$M" ] || fail "symlinks .so.$M / .so wrong"
so=$(readelf -d "$L/libaceapex.so.$V" | sed -n 's/.*SONAME.*\[\(.*\)\].*/\1/p'); [ "$so" = "libaceapex.so.$M" ] || fail "SONAME $so, want libaceapex.so.$M"
[ "$(PKG_CONFIG_PATH="$L/pkgconfig" pkg-config --modversion aceapex)" = "$V" ] || fail "pkg-config --modversion differs from $V"
cc -std=c99 "$T/pc.c" $(PKG_CONFIG_PATH="$L/pkgconfig" pkg-config --cflags --libs aceapex) -o "$T/pc_sh" 2>"$T/cc.log" || fail "pkg-config shared consumer build: $(head -c 200 "$T/cc.log")"
readelf -d "$T/pc_sh" | grep -q "NEEDED.*\[libaceapex.so.$M\]" || fail "consumer does not need libaceapex.so.$M"
r1=$(LD_LIBRARY_PATH="$L" "$T/pc_sh") || fail "pkg-config shared consumer run: $r1"
mkdir -p "$T/c"; printf 'cmake_minimum_required(VERSION 3.14)\nproject(c C)\nfind_package(aceapex %s CONFIG REQUIRED)\nadd_executable(c ../pc.c)\ntarget_link_libraries(c PRIVATE aceapex::aceapex)\n' "$(mac MAJOR).$(mac MINOR)" >"$T/c/CMakeLists.txt"
cmake -S "$T/c" -B "$T/cb" -DCMAKE_PREFIX_PATH="$T/i" >"$T/clog" 2>&1 && cmake --build "$T/cb" >>"$T/clog" 2>&1 || fail "find_package consumer (shared): $(grep -m1 -iE 'error' "$T/clog" | head -c 200)"
r2=$(LD_LIBRARY_PATH="$L" "$T/cb/c") || fail "find_package consumer run: $r2"
# static
cmake -S "$S" -B "$T/bs" -DACEAPEX_BUILD_CLI=OFF -DCMAKE_INSTALL_PREFIX="$T/is" -DCMAKE_INSTALL_LIBDIR=lib >"$T/slog" 2>&1 \
  && cmake --build "$T/bs" -j2 >>"$T/slog" 2>&1 && cmake --install "$T/bs" >>"$T/slog" 2>&1 || fail "static build/install: $(grep -m1 -iE 'error' "$T/slog" | head -c 200)"
cc -std=c99 "$T/pc.c" $(PKG_CONFIG_PATH="$T/is/lib/pkgconfig" pkg-config --static --cflags --libs aceapex) -o "$T/pc_st" 2>"$T/cc2.log" || fail "pkg-config --static consumer build: $(head -c 200 "$T/cc2.log")"
readelf -d "$T/pc_st" | grep -q "NEEDED.*aceapex" && fail "static consumer needs a shared libaceapex"
r3=$("$T/pc_st") || fail "pkg-config --static consumer run: $r3"
# negative control: string and macros disagree -> configure stops
mkdir -p "$T/neg"; cp -r "$S/CMakeLists.txt" "$S/cmake" "$S/src" "$S/third_party" "$T/neg/"
sed -i 's/^#define ACEAPEX_VERSION_STRING ".*"/#define ACEAPEX_VERSION_STRING "9.9.9"/' "$T/neg/src/aceapex.h"
cmake -S "$T/neg" -B "$T/nb" >"$T/nlog" 2>&1 && fail "control: configure accepted ACEAPEX_VERSION_STRING 9.9.9 against $V"
tr -s "\n " "  " <"$T/nlog" | grep -q "differs from MAJOR.MINOR.PATCH" || fail "control: configure failed for another reason: $(grep -m1 -i error "$T/nlog" | head -c 150)"
printf 'head_install_sover\tpass\tversion %s from src/aceapex.h (= C99 decoder, Python package); lib/libaceapex.so.%s SONAME libaceapex.so.%s, links .so.%s and .so; pkg-config %s; C99 consumer from pkg-config: shared (%s, NEEDED libaceapex.so.%s), --static (%s, no aceapex NEEDED); find_package(aceapex %s CONFIG) shared: %s; control: string 9.9.9 against the macros stops configure\n' \
  "$V" "$V" "$M" "$M" "$V" "$r1" "$M" "$r3" "$(mac MAJOR).$(mac MINOR)" "$r2"
rm -rf "$T"
