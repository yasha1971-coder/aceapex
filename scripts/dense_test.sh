#!/usr/bin/env bash
# dense_test.sh - judge claims of the DENSE profile (ACEPX2 header version 9, docs/FORMAT_DENSE.md, ACEAPEX-DENSEL-LEVEL-1). One TSV line per claim:
#   head_dense_roundtrip         C API on 64 inputs + empty (verify/repro/dense/dense_test.cpp api)
#   head_dense_reject            one mutant per refusal rule -> ACEAPEX_ERR_DATA from ex VERIFY, mt and region; every truncation and
#                                four changes of every byte of four frames through the frame decoder (dense_test reject)
#   head_dense_reject_control    negative control: -DAX_DENSE_HDR_NO_CHECK lets exactly the mutants of the compiled-out checks through
#   head_dense_memlimit          decode peak <= mem_kib + 16 KiB per thread; over-limit archives and E blocks refused before allocating
#   head_dense_memlimit_control  negative control: with the limit check compiled out the over-limit archive is decoded
#   head_dense_alloc_fail        allocation k refused (every k, once and from k on): a result or an error code, no abort, no leak
#   head_dense_fixtures          verify/fixtures/dense/v9: the CLI decodes each version-9 archive (written on x86-64 Linux) to its input
#                                and re-encodes the input to the same archive bytes - on every host the judge runs on
#   head_dense_spec              a reader written from docs/FORMAT_DENSE.md alone (spec_reader.py: table df1 out of the document) decodes the
#                                fixtures and a 1.6 MB archive of several E blocks; the document's table = TAB in the code
#   head_dense_spec_control      negative control: a document with one table entry changed fails both checks
#   head_dense_c99_reject        the C99 decoder refuses version 9 with ACEAPEX_ERR_DATA (FORMAT_DENSE 5)
#   head_dense_python_reject     the Python package (ctypes over the C99 decoder) raises DecodeError on version 9
# Usage: bash scripts/dense_test.sh [aceapex binary]
set -uo pipefail
B=${1:-./aceapex}; T=$(mktemp -d); trap 'rm -rf $T' EXIT
CXX=${CXX:-g++}; CC=${CC:-gcc}
# libsais and src/bwt (the AX_BWT build the profile lives in), built once (-O2)
OB=""; berr=""
$CC -O2 -c -Ithird_party/libsais/include -o $T/libsais.o third_party/libsais/src/libsais.c 2>>$T/b.err || berr="libsais"
for f in archive_h23 entropy_qf entropy_v3 library_bwt preprocess; do
  $CXX -std=c++17 -O2 -Ithird_party/libsais/include -c -o $T/$f.o src/bwt/$f.cpp 2>>$T/b.err || berr="$berr $f"; OB="$OB $T/$f.o"; done
OB="$OB $T/libsais.o"
F="-std=c++17 -O2 -DACEAPEX_ENV_TUNING -DAX_BWT -Isrc -Ithird_party/libsais/include"
if [ -z "$berr" ] && $CXX $F verify/repro/dense/dense_test.cpp $OB -o $T/dense_test -lzstd -lpthread 2>>$T/b.err && $CXX $F -DAX_DENSE_HDR_NO_CHECK verify/repro/dense/dense_test.cpp $OB -o $T/dense_ctl -lzstd -lpthread 2>>$T/b.err; then
  for m in api reject mem allocfail; do o=$($T/dense_test $m 2>&1); l=$(echo "$o" | grep -m1 '^head_dense_')
    if [ $m = api ]; then n=head_dense_roundtrip; elif [ $m = reject ]; then n=head_dense_reject; elif [ $m = mem ]; then n=head_dense_memlimit; else n=head_dense_alloc_fail; fi   # no case in $(): bash 3.2 (macOS)
    [ -n "$l" ] && echo "$l" || printf '%s\tfail\tno result line: %s\n' "$n" "$(echo "$o" | tail -1 | head -c 150)"; done
  for m in reject mem; do o=$($T/dense_ctl $m 2>&1); l=$(echo "$o" | grep -m1 '^head_dense_'); [ -n "$l" ] && echo "$l" || printf 'head_dense_%s_control\tfail\tno result line\n' "$([ $m = reject ] && echo reject || echo memlimit)"; done
else for c in roundtrip reject reject_control memlimit memlimit_control alloc_fail; do printf 'head_dense_%s\tfail\tbuild failed: %s\n' $c "$(head -c 150 $T/b.err | tr -cd '\11\12\40-\176' | tr '\n\t' '  ')"; done; fi
# version-9 fixtures: decode to the input, re-encode to the same bytes (archive bytes are the same on every host)
mkdir -p $T/in; python3 verify/fixtures/dense/gen.py $T/in
xbad=""; nx=0
while IFS=$'\t' read -r name inp bs isha asha; do case "$name" in \#*|"") continue;; esac; nx=$((nx+1)); f=verify/fixtures/dense/v9/$name
  [ "$(sha256sum < $f | cut -c1-64)" = "$asha" ] || xbad="$xbad $name:archive-sha"
  [ "$(sha256sum < $T/in/$inp | cut -c1-64)" = "$isha" ] || xbad="$xbad $name:gen.py"
  env -i PATH="$PATH" $B d --in $f --out $T/x.out >/dev/null 2>&1; [ "$(sha256sum < $T/x.out 2>/dev/null | cut -c1-64)" = "$isha" ] || xbad="$xbad $name:decode"
  E=""; [ "$bs" != "-" ] && E="ACEAPEX_BS=$bs"
  env -i PATH="$PATH" $E $B c --in $T/in/$inp --out $T/x.aet --profile dense --threads 2 >/dev/null 2>&1; [ "$(sha256sum < $T/x.aet 2>/dev/null | cut -c1-64)" = "$asha" ] || xbad="$xbad $name:encode-bytes"
done < verify/fixtures/dense/v9/manifest.tsv
[ -z "$xbad" ] && [ $nx -gt 0 ] && printf 'head_dense_fixtures\tpass\t%d version-9 archives (written on x86-64 Linux) decode to their inputs and the encoder writes the same bytes again (%s)\n' $nx "$(uname -sm)" \
  || printf 'head_dense_fixtures\tfail\t%s\n' "${xbad:- no fixtures}"
# the document against the code: a reader that knows only docs/FORMAT_DENSE.md
D=docs/FORMAT_DENSE.md; R=verify/repro/dense/spec_reader.py; sbad=""; ns=0
printf '#define XXH_INLINE_ALL\n#include "xxhash.h"\nunsigned long long h(const void* p, size_t n) { return XXH3_64bits(p, n); }\n' > $T/h.c
tabcmp() { python3 - "$1" <<'E'
import re, sys
sys.path.insert(0, 'verify/repro/dense'); sys.dont_write_bytecode = True
from spec_reader import table
h = open('src/dense/dense_codec.h', encoding='utf-8').read(); i = h.index('TAB[256] = {') + 12
sys.exit(table(sys.argv[1]) != [(k, int(a), int(b)) for k, a, b in re.findall(r'\{K(\w),(\d+),(\d+)\}', h[i:h.index('};', i)])])
E
}
if $CC -O2 -shared -fPIC -Isrc -o $T/h.so $T/h.c 2>>$T/b.err; then
  for i in 1 2; do cat $T/in/dense_text_64k $T/in/dense_x86_100k $T/in/dense_dna_100k $T/in/dense_walk_100k $T/in/dense_crlf_40k $T/in/dense_rand_70k $T/in/dense_text_64k $T/in/dense_allbytes_256k; done > $T/multi
  env -i PATH="$PATH" $B c --in $T/multi --out $T/multi.aet --profile dense >/dev/null 2>&1 || sbad="$sbad multi:compress"
  while IFS=$'\t' read -r f inp; do ns=$((ns+1)); rm -f $T/s.out
    o=$(python3 $R $D $T/h.so $f $T/s.out 2>&1 | tail -1); cmp -s $T/s.out $inp || sbad="$sbad $(basename $f):${o:0:60}"
  done < <(grep -v '^#' verify/fixtures/dense/v9/manifest.tsv | awk -F'\t' -v t=$T '{print "verify/fixtures/dense/v9/" $1 "\t" t "/in/" $2}'; printf '%s\t%s\n' $T/multi.aet $T/multi)
  tabcmp $D || sbad="$sbad table"
  # control: entry 0D (N 0,4) becomes N 0,5 in a copy of the document
  sed 's/^\(| 0x |.*| \)N 0,4\( | N 0,5 | N 0,6 |\)/\1N 0,5\2/' $D > $T/bad.md; cbad=""
  cmp -s $D $T/bad.md && cbad="$cbad document-unchanged"; tabcmp $T/bad.md && cbad="$cbad table-accepted"
  python3 $R $T/bad.md $T/h.so $T/multi.aet $T/s.out >/dev/null 2>&1 && cbad="$cbad archive-accepted"
else sbad=" build failed"; cbad=" build failed"; fi
[ -z "$sbad" ] && [ $ns -eq 11 ] && printf 'head_dense_spec\tpass\ta reader written from docs/FORMAT_DENSE.md decodes %d version-9 archives (one of %d bytes, several E blocks), digests checked; table df1 of the document = the code\n' $ns $(wc -c < $T/multi) \
  || printf 'head_dense_spec\tfail\t%s\n' "${sbad:- $ns archives}"
[ -z "$cbad" ] && printf 'head_dense_spec_control\tpass\tone table entry changed in a copy of the document: the comparison and the archive both fail\n' || printf 'head_dense_spec_control\tfail\t%s\n' "$cbad"
# C99 and Python refuse version 9
f9=verify/fixtures/dense/v9/dense_text_64k.aet
if $CC -std=c99 -O2 -Ic -o $T/axdec c/axdec.c c/aceapex_decode.c -lzstd 2>/dev/null; then
  o=$($T/axdec $f9 $T/c99.out 2>&1); rc=$?
  [ $rc -ne 0 ] && echo "$o" | grep -q '(-2)' && printf 'head_dense_c99_reject\tpass\tC99 decoder: version 9 refused with ACEAPEX_ERR_DATA (%s, exit %s)\n' "$o" $rc \
    || printf 'head_dense_c99_reject\tfail\texit %s: %s\n' $rc "$o"
else printf 'head_dense_c99_reject\tfail\tbuild failed\n'; fi
if $CC -std=c99 -O2 -fPIC -shared -Ic -o $T/libaceapex_decode.so c/aceapex_decode.c -lzstd 2>/dev/null; then
  o=$(ACEAPEX_DECODE_SO=$T/libaceapex_decode.so PYTHONPATH=python python3 -c "
import aceapex
try:
    a = aceapex.open('$f9'); a.read(0, 10); print('ACCEPTED')
except aceapex.DecodeError as e: print('DecodeError', e)
" 2>&1)
  echo "$o" | grep -q '^DecodeError' && printf 'head_dense_python_reject\tpass\tPython package: %s\n' "$(echo "$o" | head -1 | head -c 100)" \
    || printf 'head_dense_python_reject\tfail\t%s\n' "$(echo "$o" | tail -1 | head -c 150)"
else printf 'head_dense_python_reject\tfail\tbuild failed\n'; fi
