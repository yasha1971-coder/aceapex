#!/usr/bin/env bash
# build_bench.sh - bt_bench with zstd's own contrib/seekable_format. Usage: build_bench.sh <zstd prefix (static)> <zstd source tree> <out>
set -euo pipefail
Z=$1; S=$2; O=$3; cd "$(dirname "$0")"; F="-O3 -march=x86-64-v3"
for k in compress decompress; do gcc -std=gnu99 $F -DXXH_INLINE_ALL -I"$S/contrib/seekable_format" -I"$S/lib" -I"$S/lib/common" -c "$S/contrib/seekable_format/zstdseek_$k.c" -o "$O.$k.o"; done
gcc -std=gnu99 $F -Wno-misleading-indentation -I../../c -I"$Z/include" -I"$S/contrib/seekable_format" bt_bench.c "$O.compress.o" "$O.decompress.o" "$Z/lib/libzstd.a" -lpthread -lm -o "$O"
