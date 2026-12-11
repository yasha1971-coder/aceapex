#!/usr/bin/env bash
# bwt_objs.sh - the BWT profile's objects (src/bwt + libsais) as one relocatable object, for builds that compile
# src/aceapex_api.cpp themselves (CI fuzz jobs): add -DAX_BWT -Ithird_party/libsais/include to that compile and link OUT.
# Usage: CC=.. CXX=.. FLAGS="<sanitizer / optimisation flags, no -std>" bash scripts/bwt_objs.sh OUT.o
set -euo pipefail
OUT=$1; CC=${CC:-gcc}; CXX=${CXX:-g++}; FLAGS=${FLAGS:--O2}; T=$(mktemp -d); trap 'rm -rf $T' EXIT
$CC $FLAGS -Ithird_party/libsais/include -c third_party/libsais/src/libsais.c -o $T/libsais.o
for f in archive_h23 entropy_qf entropy_v3 library_bwt preprocess; do
  $CXX $FLAGS -std=c++17 -Ithird_party/libsais/include -c src/bwt/$f.cpp -o $T/bwt_$f.o; done
ld -r -o "$OUT" $T/bwt_*.o $T/libsais.o
