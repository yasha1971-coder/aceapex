#!/usr/bin/env bash
# clang_gcc_bytes.sh - CLANG-CI-1 (word of Yakiv 29.11): the archive bytes do not depend on the compiler. The CLI built from
# this tree with gcc and with clang (same flags as the Makefile, same libzstd) compresses every conformance input
# (scripts/make_fixtures.py --regen) at all 12 levels (default 11-14, fast 1-8) and, when present, chr1 with 2 threads: the
# whole chr1 at levels 11-14 and 1-4, its first 16 MiB at levels 5-8 (CLANG-SLICE-1, word of Yakiv 19.12: levels 5-8 take
# about 206 s each on the whole chr1 at 2 threads, so the CI step ran 35-66 min). The two archives of each case must be byte
# for byte equal, and each build must decode the other's archive to the input.
# Prints one line per difference and a summary; exit 1 on any difference or failure. Usage: clang_gcc_bytes.sh [chr1]
# CONTROL=1: the negative control - the clang CLI is built with ACEAPEX_ENV_TUNING and encodes with LIT_CHUNK=131072
# (another literal chunk size), so the archives of the inputs above 64 KiB must differ: the script must exit 1.
set -uo pipefail
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
F="-std=c++17 -O3 -march=${MARCH:-native} -funroll-loops -DACEAPEX_CLI"   # MARCH: as the Makefile (the clang CI job: x86-64-v3)
g++ $F -Isrc -o $T/cli_gcc src/aceapex_api.cpp -lzstd -lpthread || { echo "gcc build failed"; exit 1; }
CF=""; CE=""; [ "${CONTROL:-0}" = 1 ] && { CF="-DACEAPEX_ENV_TUNING"; CE="LIT_CHUNK=131072"; echo "CONTROL: clang encodes with $CE"; }
clang++ $F $CF -Isrc -o $T/cli_clang src/aceapex_api.cpp -lzstd -lpthread || { echo "clang build failed"; exit 1; }
echo "gcc: $(g++ --version | head -1) | clang: $(clang++ --version | head -1)"
python3 scripts/make_fixtures.py --regen >/dev/null || { echo "input regeneration failed"; exit 1; }
inputs=$(ls /tmp/conf_inputs/*); big=""
if [ -n "${1:-}" ] && [ -s "$1" ]; then big="$1"; head -c 16777216 "$1" > $T/chr1_16MiB || { echo "slice failed"; exit 1; }; fi
cases=""; for f in $inputs; do for lv in 11 12 13 14 1 2 3 4 5 6 7 8; do cases="$cases $f:$lv"; done; done   # 2.8.0 numbers: default 11-14, fast 1-8
[ -n "$big" ] && { for lv in 11 12 13 14 1 2 3 4; do cases="$cases $big:$lv"; done; for lv in 5 6 7 8; do cases="$cases $T/chr1_16MiB:$lv"; done; }
n=0; bad=0
for c in $cases; do f=${c%:*}; lv=${c##*:}
    $T/cli_gcc c --in "$f" --out $T/g.aet --level $lv --threads 2 >/dev/null 2>&1 || { echo "DIFF $(basename $f) L$lv: gcc encode failed"; bad=$((bad+1)); continue; }
    env $CE $T/cli_clang c --in "$f" --out $T/c.aet --level $lv --threads 2 >/dev/null 2>&1 || { echo "DIFF $(basename $f) L$lv: clang encode failed"; bad=$((bad+1)); continue; }
    n=$((n+1))
    if ! cmp -s $T/g.aet $T/c.aet; then echo "DIFF $(basename $f) L$lv: archives differ ($(stat -c%s $T/g.aet) / $(stat -c%s $T/c.aet) B)"; bad=$((bad+1)); continue; fi
    $T/cli_gcc d --in $T/c.aet --out $T/x1 >/dev/null 2>&1 && cmp -s $T/x1 "$f" || { echo "DIFF $(basename $f) L$lv: gcc does not decode the clang archive"; bad=$((bad+1)); }
    $T/cli_clang d --in $T/g.aet --out $T/x2 >/dev/null 2>&1 && cmp -s $T/x2 "$f" || { echo "DIFF $(basename $f) L$lv: clang does not decode the gcc archive"; bad=$((bad+1)); }
done
echo "clang_gcc_bytes: $n cases ($(echo $inputs | wc -w) conformance inputs x 12 levels${big:+, chr1 levels 11-14 and 1-4, its first 16 MiB levels 5-8}), differences $bad"
[ "$bad" = 0 ]
