#!/usr/bin/env bash
# run_tests.sh - BLOCKTAB-2: round trips and damage of the prototype under ASan + UBSan, the control without digests, and the refusal of 2.14.0.
# Usage: run_tests.sh <zstd prefix> <aceapex CLI writing version 2> <aceapex 2.14.0> <work dir with sil and dna (3 MB each)>
set -uo pipefail
Z=$1; P=$2; OLD=$3; T=$4; cd "$(dirname "$0")" || exit 2; F="-std=gnu99 -Wno-misleading-indentation -I../../c -I$Z/include bt_test.c $Z/lib/libzstd.a -lpthread -lm"
gcc -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all $F -o $T/bt_asan && gcc -O2 $F -o $T/bt_test && gcc -O2 -DBT_NO_DIGEST $F -o $T/bt_ctl || exit 2
head -c 5000 $T/sil > $T/tiny; head -c 301234 $T/sil > $T/s300; head -c 301234 $T/dna > $T/d300; ok=0; bad=0
v2() { ACEAPEX_BS=$2 LIT_CHUNK=65536 FSE_CHUNK=4096 $P c --in $T/$1 --out $T/v2 --level 12 --threads 2 >/dev/null 2>&1; }
for f in sil dna tiny s300 d300; do for g in 4096 6144 16384 65536; do v2 $f $g; for o in "1 16384 65536 19" "0 65536 0 3" "1 16384 0 3" "0 16384 65536 3" "1 4096 16384 19"; do
  if $T/bt_asan write $T/$f $T/v2 $T/a $o > $T/w 2>&1 && $T/bt_asan check $T/$f $T/a > $T/c 2>&1; then ok=$((ok+1)); else bad=$((bad+1)); [ $bad -le 3 ] && { echo "$f $g [$o]"; tail -2 $T/w | cut -c1-200; tail -3 $T/c | cut -c1-200; }; fi; done; done; done; echo "round trips (ASan, UBSan): $ok right, $bad bad"
for f in s300 d300; do for o in "1 16384 16384 19" "0 16384 0 3"; do v2 $f 4096; $T/bt_test write $T/$f $T/v2 $T/a $o | cut -c1-150; $T/bt_asan damage $T/$f $T/a 20000 || bad=$((bad+1)); $T/bt_ctl damage $T/$f $T/a 20000 || bad=$((bad+1)); done; done
for f in sil dna; do v2 $f 4096; $T/bt_test write $T/$f $T/v2 $T/a 1 16384 16384 19 | cut -c1-170; $T/bt_asan damage $T/$f $T/a 8000 || bad=$((bad+1)); $T/bt_ctl damage $T/$f $T/a 8000 || bad=$((bad+1)); done   # with a dictionary
r=0; for c in "d --in $T/a --out $T/o" "r --in $T/a --out $T/o --region 1000 100"; do rm -f $T/o; $OLD $c > $T/e 2>&1 && r=1; [ -s $T/o ] && r=1; done; echo "2.14.0 on the prototype's archive: $([ $r = 0 ] && echo "refuses, no output ($(tail -1 $T/e | cut -c1-80))" || { echo "READS IT"; bad=1; })"
echo "run_tests: $([ $bad = 0 ] && echo pass || echo FAIL)"; exit $((bad != 0))
