#!/bin/bash
# san_multiblock.sh - claims head_san_multiblock and head_san_multiblock_control (TRINITY-SANCLAIM-1): every encoder on an input past
# one block or chunk of its format, under ASan+UBSan, buffers of the exact size, threads 1 and 4, the C++ library as TurboBench builds
# it (src/aceapex_api.cpp alone; ACEAPEX_ENV_TUNING for the small CM / BWT blocks) and the C99 decoder (verify/repro/san_multiblock/).
# Origin: DENSE-OOB-1 (#156) - a read past a vector at the end of a 2^20 chunk that the fuzzers never reached (inputs shorter than a
# chunk) and only TurboBench on a Mac turned into a fault. Control: the CLD2 encoder with that read put back (AX_DENSE_NO_EDGE_GUARD,
# verify/repro/dense_oob/chunk_edge_test.cpp) must be stopped by ASan - the sanitizer of this build sees such a read.
# Usage: bash scripts/san_multiblock.sh   (from the repository root; CC / CXX as the judge's; about 2 min on one core)
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
S0=$(date +%s)   # the claim line reports the whole script's seconds (SANCLAIM-1: at most 3 min per CI job)
CC=${CC:-gcc}; CXX=${CXX:-g++}; SAN="-O1 -g1 -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=all"
export ASAN_OPTIONS=detect_leaks=0
if $CXX $SAN -std=c++17 -DXXH_INLINE_ALL -DACEAPEX_ENV_TUNING -Isrc -c src/aceapex_api.cpp -o $T/api.o 2>$T/b.err \
   && $CXX $SAN -std=c++17 -Isrc verify/repro/san_multiblock/san_multiblock_test.cpp $T/api.o -o $T/smt -lzstd -lpthread 2>>$T/b.err \
   && $CC $SAN -std=c99 -Ic verify/repro/san_multiblock/san_multiblock_c99.c c/aceapex_decode.c -o $T/smc -lzstd 2>>$T/b.err; then
  mkdir -p $T/d; o=$($T/smt $T/d 2>&1); rc=$?; l=$(echo "$o" | grep -m1 '^head_san_multiblock_cpp')
  o2=$($T/smc $T/d l1 l9 l10 l26 l12 l13 l14 ra12 ragpu12 l27 l27bs l21 l23 l22 l22tar fastq 2>&1); rc2=$?; l2=$(echo "$o2" | grep -m1 '^head_san_multiblock_c99')
  if [ $rc -eq 0 ] && [ $rc2 -eq 0 ] && echo "$l" | grep -q '	pass	' && echo "$l2" | grep -q '	pass	'; then
    printf 'head_san_multiblock\tpass\tC++: %s; C99: %s; build and run %s s\n' "$(echo "$l" | cut -f3)" "$(echo "$l2" | cut -f3)" $(( $(date +%s) - S0 ))
  else printf 'head_san_multiblock\tfail\tC++ exit %s, C99 exit %s: %s\n' $rc $rc2 "$( (echo "$o" | grep -m3 'FAIL\|ERROR\|SUMMARY\|runtime error'; echo "$o2" | grep -m2 'FAIL\|ERROR\|SUMMARY\|runtime error') | tr '\n\t' '  ' | head -c 400)"; fi
else printf 'head_san_multiblock\tfail\tASan build failed: %s\n' "$(tail -c 200 $T/b.err | tr -cd '\11\12\40-\176' | tr '\n\t' '  ')"; fi
if $CC $SAN -c -Ithird_party/libsais/include third_party/libsais/src/libsais.c -o $T/ls.o 2>$T/c.err \
   && $CXX $SAN -std=c++17 -DXXH_INLINE_ALL -DAX_DENSE_NO_EDGE_GUARD -Isrc -Ithird_party/libsais/include verify/repro/dense_oob/chunk_edge_test.cpp $T/ls.o -o $T/ctl 2>>$T/c.err; then
  o=$($T/ctl 2>&1); rc=$?
  [ $rc -ne 0 ] && echo "$o" | grep -q 'heap-buffer-overflow' && printf 'head_san_multiblock_control\tpass\tthe read of DENSE-OOB-1 put back (AX_DENSE_NO_EDGE_GUARD): stopped by ASan, heap-buffer-overflow, exit %s\n' $rc \
    || printf 'head_san_multiblock_control\tfail\tthe unguarded build was not stopped by ASan (exit %s)\n' $rc
else printf 'head_san_multiblock_control\tfail\tASan build failed: %s\n' "$(tail -c 200 $T/c.err | tr -cd '\11\12\40-\176' | tr '\n\t' '  ')"; fi
