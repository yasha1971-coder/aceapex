#!/usr/bin/env bash
# bwt_test.sh - judge claims of the BWT profile (ACEPX2 header version 5, docs/FORMAT_BWT.md, BWT-1). One TSV line per claim:
#   head_bwt_roundtrip         C API on 36 inputs + empty (verify/repro/bwt/bwt_test.cpp api)
#   head_bwt_reject            one mutant per refusal rule -> ACEAPEX_ERR_DATA from ex VERIFY, mt and region (bwt_test reject)
#   head_bwt_reject_control    negative control: -DAX_BWT_HDR_NO_CHECK lets exactly the mutants of the compiled-out checks through
#   head_bwt_memlimit          decode peak <= mem_kib on 1 thread and <= 4 x mem_kib on 4; over-limit archives refused before allocating
#   head_bwt_memlimit_control  negative control: with the checks compiled out the over-limit archive reaches the frame's buffers
#   head_bwt_alloc_fail        allocation k refused (every k, once and from k on): a result or an error code, no abort, no leak
#   head_bwt_frames            src/bwt writes the reference frames of verify/fixtures/bwt (H2.32 tag build) byte for byte with the
#                              SIMD path and with AX_BWT_SCALAR, decodes the stored ones, and the CLI's level-22 block 0 is the
#                              reference "best" frame (or a stored block where that is smaller)
#   head_bwt_fixtures          verify/fixtures/bwt/v5: the CLI decodes each version-5 archive (written on x86-64 Linux) to its
#                              input and re-encodes the input to the same archive bytes - on every host the judge runs on (B1)
#   head_bwt_c99_reject        the C99 decoder refuses version 5 with ACEAPEX_ERR_DATA (FORMAT_BWT 4)
#   head_bwt_python_reject     the Python package (ctypes over the C99 decoder) raises DecodeError on version 5
#   head_bwt_no_libbsc         no bsc_ symbol in the CLI (nm) nor in the link map of its objects, no libbsc header in src or third_party
#   head_bwt_no_libbsc_control negative control: the same objects linked with a stand-in bsc_ object are caught by the same checks
#   head_bwt_embed             src/aceapex_api.cpp built alone as TurboBench builds it (-O3 -DXXH_INLINE_ALL -Isrc, no AX_BWT) has the
#                              codec (src/ax_bwt_cfg.h, AX_BWT_EMBED), links beside another libsais object, and writes the bytes of the
#                              separate-unit build at levels 22 and 10 on the gen.py inputs (TB22MAC-1: 2.9.0 refused 22 in TurboBench)
#   head_bwt_embed_control     negative control: the same unit with -DAX_NO_BWT refuses levels 22 and 10 - the check sees a build without it
# Version 7 (BWT-TAR-1, FORMAT_BWT 6: blocks along the records of a tar):
#   head_bwt7_roundtrip / head_bwt7_tarcut / head_bwt7_reject (+ _control) / head_bwt7_alloc_fail   bwt_test api7 / tarcut / reject7 / allocfail7
#   head_bwt7_memlimit (+ _control)   bwt_test mem7 built with ACEAPEX_BWT7_TOTAL_MEM = 40 MiB: 8 blocks of ~34 MiB need, 8 threads asked,
#                              one decodes at a time (peak <= 1 x mem_kib); mem_kib over ACEAPEX_BWT7_MEM_LIMIT refused before allocating
#   head_bwt7_fixtures         verify/fixtures/bwt/v7: decode to the gen7.py input, re-encode to the same bytes
#   head_bwt7_c99_reject / head_bwt7_python_reject   the C99 decoder and the Python package refuse version 7
# Method 2 of version 7 (CLD2, FORMAT_BWT 6.5): head_bwt7_cld2_roundtrip / _reject (+ _control) / _memlimit (+ _control) / _alloc_fail
#   (bwt_test cld2 / cld2rej / cld2mem); the version-7 fixtures include a method-2 archive (manifest column env: ACEAPEX_BWT7_CLD=force)
#   head_dense_dec / head_dense_dec_control   the DENSE-L frame decoder's fast paths (method 2 uses its filters and Huffman) against the
#                              same header built from plain loops, ASan + UBSan: whole and damaged frames, every filter; control: a changed byte is seen
# Usage: bash scripts/bwt_test.sh [aceapex binary]   (after make: the CLI's objects are used by the libbsc check)
set -uo pipefail
B=${1:-./aceapex}; T=$(mktemp -d); trap 'rm -rf $T' EXIT
CXX=${CXX:-g++}; CC=${CC:-gcc}
# the block codec, built once (-O2): src/bwt and libsais
OB=""; berr=""
$CC -O2 -c -Ithird_party/libsais/include -o $T/libsais.o third_party/libsais/src/libsais.c 2>>$T/b.err || berr="libsais"
for f in archive_h23 entropy_qf entropy_v3 library_bwt preprocess; do
  $CXX -std=c++17 -O2 -Ithird_party/libsais/include -c -o $T/$f.o src/bwt/$f.cpp 2>>$T/b.err || berr="$berr $f"; OB="$OB $T/$f.o"; done
OB="$OB $T/libsais.o"
F="-std=c++17 -O2 -DACEAPEX_ENV_TUNING -DAX_BWT -Isrc -Ithird_party/libsais/include"
if [ -z "$berr" ] && $CXX $F verify/repro/bwt/bwt_test.cpp $OB -o $T/bwt_test -lzstd -lpthread 2>>$T/b.err && $CXX $F -DAX_BWT_HDR_NO_CHECK verify/repro/bwt/bwt_test.cpp $OB -o $T/bwt_ctl -lzstd -lpthread 2>>$T/b.err; then
  for m in api reject mem allocfail; do o=$($T/bwt_test $m 2>&1); l=$(echo "$o" | grep -m1 '^head_bwt_')
    if [ $m = api ]; then n=head_bwt_roundtrip; elif [ $m = reject ]; then n=head_bwt_reject; elif [ $m = mem ]; then n=head_bwt_memlimit; else n=head_bwt_alloc_fail; fi   # no case in $(): bash 3.2 (macOS)
    [ -n "$l" ] && echo "$l" || printf '%s\tfail\tno result line: %s\n' "$n" "$(echo "$o" | tail -1 | head -c 150)"; done
  for m in reject mem; do o=$($T/bwt_ctl $m 2>&1); l=$(echo "$o" | grep -m1 '^head_bwt_'); [ -n "$l" ] && echo "$l" || printf 'head_bwt_%s_control\tfail\tno result line\n' "$([ $m = reject ] && echo reject || echo memlimit)"; done
else for c in roundtrip reject reject_control memlimit memlimit_control alloc_fail; do printf 'head_bwt_%s\tfail\tbuild failed: %s\n' $c "$(head -c 150 $T/b.err | tr -cd '\11\12\40-\176' | tr '\n\t' '  ')"; done; fi
# version 7 (BWT-TAR-1): the same two builds, and one whose total limit (40 MiB) lets one block of ~34 MiB decode at a time
if [ -z "$berr" ] && [ -x $T/bwt_test ] && $CXX $F "-DACEAPEX_BWT7_TOTAL_MEM=(40ull<<20)" verify/repro/bwt/bwt_test.cpp $OB -o $T/bwt_cap -lzstd -lpthread 2>>$T/b.err; then
  for m in api7:roundtrip tarcut:tarcut reject7:reject allocfail7:alloc_fail; do o=$($T/bwt_test ${m%%:*} 2>&1); l=$(echo "$o" | grep -m1 '^head_bwt7_'); [ -n "$l" ] && echo "$l" || printf 'head_bwt7_%s\tfail\tno result line: %s\n' ${m#*:} "$(echo "$o" | tail -1 | head -c 150)"; done
  o=$($T/bwt_cap mem7 2>&1); l=$(echo "$o" | grep -m1 '^head_bwt7_'); [ -n "$l" ] && echo "$l" || printf 'head_bwt7_memlimit\tfail\tno result line: %s\n' "$(echo "$o" | tail -1 | head -c 150)"
  for m in reject7:reject_control mem7:memlimit_control; do o=$($T/bwt_ctl ${m%%:*} 2>&1); l=$(echo "$o" | grep -m1 '^head_bwt7_'); [ -n "$l" ] && echo "$l" || printf 'head_bwt7_%s\tfail\tno result line\n' ${m#*:}; done
  # method 2 (CLD2)
  for m in cld2:roundtrip cld2rej:reject; do o=$($T/bwt_test ${m%%:*} 2>&1); l=$(echo "$o" | grep -m1 '^head_bwt7_cld2_'); [ -n "$l" ] && echo "$l" || printf 'head_bwt7_cld2_%s\tfail\tno result line: %s\n' ${m#*:} "$(echo "$o" | tail -1 | head -c 150)"; done
  o=$($T/bwt_test cld2mem 2>&1); for c in memlimit alloc_fail; do l=$(echo "$o" | grep -m1 "^head_bwt7_cld2_$c"); [ -n "$l" ] && echo "$l" || printf 'head_bwt7_cld2_%s\tfail\tno result line: %s\n' $c "$(echo "$o" | tail -1 | head -c 150)"; done
  for m in cld2rej:reject_control cld2mem:memlimit_control; do o=$($T/bwt_ctl ${m%%:*} 2>&1); l=$(echo "$o" | grep -m1 '^head_bwt7_cld2_'); [ -n "$l" ] && echo "$l" || printf 'head_bwt7_cld2_%s\tfail\tno result line\n' ${m#*:}; done
else for c in roundtrip tarcut reject reject_control memlimit memlimit_control alloc_fail cld2_roundtrip cld2_reject cld2_reject_control cld2_memlimit cld2_memlimit_control cld2_alloc_fail; do printf 'head_bwt7_%s\tfail\tbuild failed\n' $c; done; fi
# DENSE-OOB-1 (22.12): the CLD2 / DENSE-L parse read one entry past the match finder's vectors at the end of every chunk that is not a
# frame's last (Bus error on macOS); ASan build of verify/repro/dense_oob/chunk_edge_test.cpp must be silent, the unguarded control stopped
SAN="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all"
if $CC $SAN -c -Ithird_party/libsais/include -o $T/ls_san.o third_party/libsais/src/libsais.c 2>>$T/b.err \
   && $CXX $SAN -std=c++17 -DXXH_INLINE_ALL -Isrc -Ithird_party/libsais/include verify/repro/dense_oob/chunk_edge_test.cpp $T/ls_san.o -o $T/ce 2>>$T/b.err \
   && $CXX $SAN -std=c++17 -DXXH_INLINE_ALL -DAX_DENSE_NO_EDGE_GUARD -Isrc -Ithird_party/libsais/include verify/repro/dense_oob/chunk_edge_test.cpp $T/ls_san.o -o $T/ce_ctl 2>>$T/b.err; then
  o=$(ASAN_OPTIONS=detect_leaks=0 $T/ce 2>&1); rc=$?; l=$(echo "$o" | grep -m1 '^head_cld2_chunk_edge')
  [ $rc -eq 0 ] && [ -n "$l" ] && echo "$l" || printf 'head_cld2_chunk_edge\tfail\texit %s: %s\n' $rc "$(echo "$o" | grep -m1 'ERROR\|head_' | head -c 200)"
  o=$(ASAN_OPTIONS=detect_leaks=0 $T/ce_ctl 2>&1); rc=$?
  [ $rc -ne 0 ] && echo "$o" | grep -q 'heap-buffer-overflow' && printf 'head_cld2_chunk_edge_control\tpass\tthe unguarded read (AX_DENSE_NO_EDGE_GUARD) stopped by ASan: heap-buffer-overflow, exit %s\n' $rc \
    || printf 'head_cld2_chunk_edge_control\tfail\tthe unguarded build was not stopped by ASan (exit %s)\n' $rc
else for c in chunk_edge chunk_edge_control; do printf 'head_cld2_%s\tfail\tASan build failed: %s\n' $c "$(tail -c 150 $T/b.err | tr -cd '\11\12\40-\176' | tr '\n\t' '  ')"; done; fi
# reference frames: two builds of the codec (x86-64: SSE4.2 / SSSE3 path; elsewhere the compiler's default) and AX_BWT_SCALAR
mkdir -p $T/in; python3 verify/fixtures/bwt/gen.py $T/in
if [ "$(uname -m)" = x86_64 ]; then MODES="simd:-march=x86-64-v2 scalar:-DAX_BWT_SCALAR"; else MODES="simd: scalar:-DAX_BWT_SCALAR"; fi
fbad=""; fsum=""
for md in $MODES; do mode=${md%%:*}; X=${md#*:}
  if ! $CXX -std=c++17 -O2 $X -Isrc/bwt -Ithird_party/libsais/include -o $T/ft_$mode verify/bwt/frame_tool.cpp src/bwt/archive_h23.cpp src/bwt/library_bwt.cpp src/bwt/entropy_qf.cpp src/bwt/entropy_v3.cpp src/bwt/preprocess.cpp $T/libsais.o 2>$T/ft.err; then
    fbad="$fbad $mode:build"; continue; fi
  enc=0; dec=0; ne=0; nd=0
  while IFS=$'\t' read -r name n m fb ent flt sha file; do case "$name" in \#*|"") continue;; esac; ne=$((ne+1))
    $T/ft_$mode encode $T/in/$name $T/o.c2bwt $m >/dev/null 2>&1 && [ "$(sha256sum < $T/o.c2bwt | cut -c1-64)" = "$sha" ] && enc=$((enc+1)) || fbad="$fbad $mode:$name:$m"
    if [ "$file" != "-" ]; then nd=$((nd+1)); $T/ft_$mode decode verify/fixtures/bwt/$file $n $T/o.out >/dev/null 2>&1 && cmp -s $T/o.out $T/in/$name && dec=$((dec+1)) || fbad="$fbad $mode:decode:$file"; fi
  done < verify/fixtures/bwt/manifest.tsv
  fsum="$fsum $mode: encode $enc/$ne, decode $dec/$nd;"; done
# the product: the CLI's level-22 archive of each one-block input carries the reference best frame as block 0 (or stored)
cat > $T/blk0.py <<'PY'
import sys, hashlib, struct
a = open(sys.argv[1], 'rb').read(); src = open(sys.argv[2], 'rb').read()
ver, = struct.unpack_from('<I', a, 8); nb, = struct.unpack_from('<I', a, 24)
if ver != 5 or nb != 1: print('layout'); sys.exit()
o0, o1 = struct.unpack_from('<QQ', a, 68); blk = a[68 + 16 + o0:68 + 16 + o1]
if blk[0] == 1: print('ok' if hashlib.sha256(blk[1:]).hexdigest() == sys.argv[3] else 'frame')
elif blk[0] == 0: print('ok' if blk[5:] == src and len(blk) == 5 + len(src) else 'stored')
else: print('kind')
PY
np=0
while IFS=$'\t' read -r name n m fb ent flt sha file; do case "$name" in \#*|"") continue;; esac; [ "$m" = best ] && [ "$n" -gt 0 ] || continue; np=$((np+1))
  env -i PATH="$PATH" $B c --in $T/in/$name --out $T/p.aet --profile bwt --threads 2 >/dev/null 2>&1 || { fbad="$fbad cli:$name"; continue; }
  v=$(python3 $T/blk0.py $T/p.aet $T/in/$name $sha)
  [ "$v" = ok ] || fbad="$fbad cli:$name:$v"
done < verify/fixtures/bwt/manifest.tsv
[ -z "$fbad" ] && [ -n "$fsum" ] && printf 'head_bwt_frames\tpass\treference frames of the H2.32 tag build (verify/fixtures/bwt):%s the CLI level-22 block of %d one-block inputs = the reference best frame or stored (%s)\n' "$fsum" $np "$(uname -sm)" \
  || printf 'head_bwt_frames\tfail\t%s\n' "$(echo "${fbad:- no modes}" | head -c 300)"
# version-5 fixtures: decode to the input, re-encode to the same bytes (archive bytes are the same on every host)
xbad=""; nx=0
while IFS=$'\t' read -r name inp bs isha asha; do case "$name" in \#*|"") continue;; esac; nx=$((nx+1)); f=verify/fixtures/bwt/v5/$name
  [ "$(sha256sum < $f | cut -c1-64)" = "$asha" ] || xbad="$xbad $name:archive-sha"
  [ "$(sha256sum < $T/in/$inp | cut -c1-64)" = "$isha" ] || xbad="$xbad $name:gen.py"
  env -i PATH="$PATH" $B d --in $f --out $T/x.out >/dev/null 2>&1; [ "$(sha256sum < $T/x.out 2>/dev/null | cut -c1-64)" = "$isha" ] || xbad="$xbad $name:decode"
  E=""; [ "$bs" != "-" ] && E="ACEAPEX_BS=$bs"
  env -i PATH="$PATH" $E $B c --in $T/in/$inp --out $T/x.aet --profile bwt --threads 2 >/dev/null 2>&1; [ "$(sha256sum < $T/x.aet 2>/dev/null | cut -c1-64)" = "$asha" ] || xbad="$xbad $name:encode-bytes"
done < verify/fixtures/bwt/v5/manifest.tsv
[ -z "$xbad" ] && [ $nx -gt 0 ] && printf 'head_bwt_fixtures\tpass\t%d version-5 archives (written on x86-64 Linux) decode to their inputs and the encoder writes the same bytes again (%s)\n' $nx "$(uname -sm)" \
  || printf 'head_bwt_fixtures\tfail\t%s\n' "${xbad:- no fixtures}"
# version-7 fixtures (BWT-TAR-1): decode to the gen7.py input, re-encode to the same bytes
ybad=""; ny=0; python3 verify/fixtures/bwt/v7/gen7.py $T/in/tar7
while IFS=$'\t' read -r name isha asha envv; do case "$name" in \#*|"") continue;; esac; ny=$((ny+1)); f=verify/fixtures/bwt/v7/$name; E=""; [ -n "${envv:-}" ] && [ "$envv" != "-" ] && E="$envv"   # one or more NAME=value
  [ "$(sha256sum < $f | cut -c1-64)" = "$asha" ] || ybad="$ybad $name:archive-sha"
  [ "$(sha256sum < $T/in/tar7 | cut -c1-64)" = "$isha" ] || ybad="$ybad $name:gen7.py"
  env -i PATH="$PATH" $B d --in $f --out $T/y.out >/dev/null 2>&1; [ "$(sha256sum < $T/y.out 2>/dev/null | cut -c1-64)" = "$isha" ] || ybad="$ybad $name:decode"
  env -i PATH="$PATH" $E $B c --in $T/in/tar7 --out $T/y.aet --profile bwt --threads 2 >/dev/null 2>&1; [ "$(sha256sum < $T/y.aet 2>/dev/null | cut -c1-64)" = "$asha" ] || ybad="$ybad $name:encode-bytes"
done < verify/fixtures/bwt/v7/manifest.tsv
[ -z "$ybad" ] && [ $ny -gt 0 ] && printf 'head_bwt7_fixtures\tpass\t%d version-7 archives (3 blocks cut at tar record ends; methods 1 and 2; written on x86-64 Linux) decode to their input and the encoder writes the same bytes again (%s)\n' $ny "$(uname -sm)" \
  || printf 'head_bwt7_fixtures\tfail\t%s\n' "${ybad:- no fixtures}"
# C99 and Python refuse version 5
env -i PATH="$PATH" $B c --in $T/in/bwt_text_64k --out $T/v5.aet --profile bwt --threads 1 >/dev/null 2>&1
if [ "$(od -An -tu4 -j8 -N4 $T/v5.aet 2>/dev/null | tr -d ' ')" != 5 ]; then
  printf 'head_bwt_c99_reject\tfail\tthe CLI wrote no version-5 archive\n'; printf 'head_bwt_python_reject\tfail\tthe CLI wrote no version-5 archive\n'
else
  if $CC -std=c99 -O2 -Ic -o $T/axdec c/axdec.c c/aceapex_decode.c -lzstd 2>/dev/null; then
    o=$($T/axdec $T/v5.aet $T/c99.out 2>&1); rc=$?
    [ $rc -ne 0 ] && echo "$o" | grep -q '(-2)' && printf 'head_bwt_c99_reject\tpass\tC99 decoder: version 5 refused with ACEAPEX_ERR_DATA (%s, exit %s)\n' "$o" $rc \
      || printf 'head_bwt_c99_reject\tfail\texit %s: %s\n' $rc "$o"
  else printf 'head_bwt_c99_reject\tfail\tbuild failed\n'; fi
  if $CC -std=c99 -O2 -fPIC -shared -Ic -o $T/libaceapex_decode.so c/aceapex_decode.c -lzstd 2>/dev/null; then
    o=$(ACEAPEX_DECODE_SO=$T/libaceapex_decode.so PYTHONPATH=python python3 -c "
import aceapex
try:
    a = aceapex.open('$T/v5.aet'); a.read(0, 10); print('ACCEPTED')
except aceapex.DecodeError as e: print('DecodeError', e)
" 2>&1)
    echo "$o" | grep -q '^DecodeError' && printf 'head_bwt_python_reject\tpass\tPython package: %s\n' "$(echo "$o" | head -1 | head -c 100)" \
      || printf 'head_bwt_python_reject\tfail\t%s\n' "$(echo "$o" | tail -1 | head -c 150)"
  else printf 'head_bwt_python_reject\tfail\tbuild failed\n'; fi
fi
# C99 and Python refuse version 7 (BWT-TAR-1): the fixture archive
V7=verify/fixtures/bwt/v7/bwt_tar3.aet
if [ -x $T/axdec ]; then o=$($T/axdec $V7 $T/c99v7.out 2>&1); rc=$?
  [ $rc -ne 0 ] && echo "$o" | grep -q '(-2)' && printf 'head_bwt7_c99_reject\tpass\tC99 decoder: version 7 refused with ACEAPEX_ERR_DATA (%s, exit %s)\n' "$o" $rc \
    || printf 'head_bwt7_c99_reject\tfail\texit %s: %s\n' $rc "$o"
else printf 'head_bwt7_c99_reject\tfail\tno C99 decoder build\n'; fi
if [ -f $T/libaceapex_decode.so ]; then
  o=$(ACEAPEX_DECODE_SO=$T/libaceapex_decode.so PYTHONPATH=python python3 -c "
import aceapex
try:
    a = aceapex.open('$V7'); a.read(0, 10); print('ACCEPTED')
except aceapex.DecodeError as e: print('DecodeError', e)
" 2>&1)
  echo "$o" | grep -q '^DecodeError' && printf 'head_bwt7_python_reject\tpass\tPython package: %s\n' "$(echo "$o" | head -1 | head -c 100)" \
    || printf 'head_bwt7_python_reject\tfail\t%s\n' "$(echo "$o" | tail -1 | head -c 150)"
else printf 'head_bwt7_python_reject\tfail\tno C99 shared library build\n'; fi
# the library's unit built alone (TurboBench): the codec embedded, the bytes of the separate build; control: -DAX_NO_BWT refuses
EF="-std=c++17 -O3 -DXXH_INLINE_ALL -Isrc"; ebad=""; ne=0
if [ -z "$berr" ] && $CXX $EF -c -o $T/api_embed.o src/aceapex_api.cpp 2>$T/e.err && $CXX $EF -DAX_NO_BWT -c -o $T/api_nobwt.o src/aceapex_api.cpp 2>>$T/e.err \
   && $CXX -std=c++17 -O2 -DAX_BWT -Isrc -Ithird_party/libsais/include -c -o $T/api_sep.o src/aceapex_api.cpp 2>>$T/e.err \
   && $CXX -std=c++17 -O2 -Isrc -o $T/et_embed verify/repro/bwt/embed_tool.cpp $T/api_embed.o $T/libsais.o -lzstd -lpthread 2>>$T/e.err \
   && $CXX -std=c++17 -O2 -Isrc -o $T/et_sep verify/repro/bwt/embed_tool.cpp $T/api_sep.o $OB -lzstd -lpthread 2>>$T/e.err \
   && $CXX -std=c++17 -O2 -Isrc -o $T/et_no verify/repro/bwt/embed_tool.cpp $T/api_nobwt.o -lzstd -lpthread 2>>$T/e.err; then
  esym=$(nm -g $T/api_embed.o 2>/dev/null | grep -c -E ' T _?libsais'); nref=0
  for f in $T/in/*; do [ -s "$f" ] || continue
    for L in 22 10; do ne=$((ne+1))
      $T/et_embed $f $T/e1.aet $L 2 >/dev/null 2>&1 && $T/et_sep $f $T/e2.aet $L 2 >/dev/null 2>&1 && cmp -s $T/e1.aet $T/e2.aet || ebad="$ebad $(basename $f):$L"
      $T/et_no $f $T/e3.aet $L 1 >/dev/null 2>&1 && ebad_c="${ebad_c:-} $(basename $f):$L" || nref=$((nref+1)); done; done
  [ -z "$ebad" ] && [ $ne -gt 0 ] && [ "$esym" = 0 ] \
    && printf 'head_bwt_embed\tpass\tsrc/aceapex_api.cpp alone (-O3 -DXXH_INLINE_ALL -Isrc, linked beside another libsais.o, 0 unprefixed libsais symbols): %d level-22/10 archives = the separate build byte for byte (%s)\n' $ne "$(uname -sm)" \
    || printf 'head_bwt_embed\tfail\tdiffer or failed:%s; unprefixed libsais symbols %s\n' "$(echo "$ebad" | head -c 200)" "$esym"
  [ -z "${ebad_c:-}" ] && [ $nref = $ne ] && printf 'head_bwt_embed_control\tpass\t-DAX_NO_BWT: %d of %d level-22/10 calls refused - the claim tells a build without the codec\n' $nref $ne \
    || printf 'head_bwt_embed_control\tfail\tnot refused:%s\n' "$(echo "${ebad_c:-}" | head -c 200)"
else printf 'head_bwt_embed\tfail\tbuild failed: %s\n' "$(head -c 150 $T/e.err | tr -cd '\11\12\40-\176' | tr '\n\t' '  ')"; printf 'head_bwt_embed_control\tfail\tbuild failed\n'; fi
# no libbsc: symbols of the CLI, the link map of its objects relinked here, headers; control: a stand-in bsc_ object linked in
PO="src/aceapex_api.o src/bwt/archive_h23.o src/bwt/entropy_qf.o src/bwt/entropy_v3.o src/bwt/library_bwt.o src/bwt/preprocess.o third_party/libsais/src/libsais.o"
if [ "$(uname -s)" = Darwin ]; then MAP() { echo "-Wl,-map,$1"; }; else MAP() { echo "-Wl,-Map=$1"; }; fi
ZL=$(pkg-config --libs libzstd 2>/dev/null || echo -lzstd)
bsc_check() {   # <binary> <map>: number of hits (bsc_ symbols in nm, libbsc / bsc_ in the map)
  local s m; s=$(nm "$1" 2>/dev/null | grep -c 'bsc_'); m=$(grep -c -E 'libbsc|bsc_' "$2" 2>/dev/null); echo $((s + m)); }
miss=""; for o in $PO; do [ -f "$o" ] || miss="$miss $o"; done
if [ -n "$miss" ] || [ ! -x "$B" ]; then
  printf 'head_bwt_no_libbsc\tfail\tobjects or CLI missing (run make):%s\n' "$miss"; printf 'head_bwt_no_libbsc_control\tfail\tobjects missing\n'
else
  hdr=$(grep -rlE '#[[:space:]]*include[[:space:]]*[<"]([^">]*/)?(libbsc|bsc)[./]' src third_party 2>/dev/null | wc -l)
  nsym=$(nm "$B" 2>/dev/null | wc -l)
  printf 'extern "C" int bsc_compress(const unsigned char* a, unsigned char* b, int n) { return a && b ? n : 0; }\n' > $T/stub.cpp
  if $CXX -O2 -o $T/relink $PO $(MAP $T/relink.map) -lpthread $ZL 2>$T/l.err && $CXX -O2 -c -o $T/stub.o $T/stub.cpp && $CXX -O2 -o $T/ctl $PO $T/stub.o $(MAP $T/ctl.map) -lpthread $ZL 2>>$T/l.err; then
    hb=$(bsc_check "$B" /dev/null); hr=$(bsc_check $T/relink $T/relink.map); hc=$(bsc_check $T/ctl $T/ctl.map)
    [ "$hb" = 0 ] && [ "$hr" = 0 ] && [ "$hdr" = 0 ] && [ "$nsym" -gt 100 ] && [ -s $T/relink.map ] \
      && printf 'head_bwt_no_libbsc\tpass\tCLI %s: 0 bsc_ symbols of %s (nm); relinked objects: 0 hits in nm and the link map (%s B); 0 libbsc headers in src, third_party\n' "$B" $nsym "$(wc -c < $T/relink.map | tr -d ' ')" \
      || printf 'head_bwt_no_libbsc\tfail\tCLI %s hits (of %s symbols), relink %s hits, %s libbsc headers\n' $hb $nsym $hr $hdr
    [ "$hc" -ge 1 ] && printf 'head_bwt_no_libbsc_control\tpass\tthe same objects linked with a stand-in bsc_compress object: %s hits (nm + link map) - the check catches libbsc code\n' $hc \
      || printf 'head_bwt_no_libbsc_control\tfail\tthe stand-in bsc_ object was not caught (%s hits)\n' $hc
  else printf 'head_bwt_no_libbsc\tfail\tlink failed: %s\n' "$(head -c 150 $T/l.err | tr -cd '\11\12\40-\176' | tr '\n\t' '  ')"; printf 'head_bwt_no_libbsc_control\tfail\tlink failed\n'; fi
fi
# RV27-5: which copy a RISC-V process takes (src/ax_rv_copy.h), with accesses or calls made slow
if $CXX -std=c++17 -O2 -Isrc -o $T/rvp verify/repro/rv_copy/rv_probe_test.cpp 2>>$T/b.err; then $T/rvp || true; else printf 'head_rv_probe\tfail\tbuild failed\n'; fi
# DENSEL-PATH-1 (23.12): verify/repro/dense_dec - compiled twice, once as the reference (AX_DENSE_REF: plain loops, another namespace)
DM=""; [ "$(uname -m)" = x86_64 ] && DM="-march=x86-64-v2"   # SSSE3: without it the filters are the plain loops and the test compares nothing
if [ -f $T/ls_san.o ] && $CXX -std=c++17 $SAN -Isrc -Ithird_party/libsais/include -DAX_DENSE_REF -Daxdl=axdl_ref -c -o $T/dd_ref.o verify/repro/dense_dec/dense_dec_test.cpp 2>>$T/b.err \
   && $CXX -std=c++17 $SAN -Isrc -Ithird_party/libsais/include $DM -o $T/dd verify/repro/dense_dec/dense_dec_test.cpp $T/dd_ref.o $T/ls_san.o 2>>$T/b.err; then
  for m in "" control table table_control; do case "$m" in table*) n=head_huff_$m;; *) n=head_dense_dec${m:+_$m};; esac; o=$(ASAN_OPTIONS=detect_leaks=0 $T/dd $m 2>&1); rc=$?; l=$(echo "$o" | grep -m1 "^$n	")
    [ $rc -eq 0 ] && [ -n "$l" ] && echo "$l" || printf '%s\tfail\texit %s: %s\n' $n $rc "$(echo "$o" | grep -m1 'ERROR\|runtime error\|head_' | head -c 200)"; done
  # head_dense_dec_rv: the RISC-V forms of the Huffman refill and of the command loop (RV27-5, ax_rv_copy.h) on this host, against the same reference
  if $CXX -std=c++17 $SAN -Isrc -Ithird_party/libsais/include $DM -DAX_RV_COPY_TEST -DAX_RV_COPY_FORCE=1 -o $T/dd_rv verify/repro/dense_dec/dense_dec_test.cpp $T/dd_ref.o $T/ls_san.o 2>>$T/b.err; then
    o=$(ASAN_OPTIONS=detect_leaks=0 $T/dd_rv 2>&1); rc=$?; l=$(echo "$o" | grep -m1 "^head_dense_dec	"); [ $rc -eq 0 ] && [ -n "$l" ] && printf '%s, the RISC-V code (ld / sd as memcpy)\n' "${l/head_dense_dec/head_dense_dec_rv}" || printf 'head_dense_dec_rv\tfail\texit %s: %s\n' $rc "$(echo "$o" | grep -m1 'ERROR\|runtime error\|head_' | head -c 200)"
  else printf 'head_dense_dec_rv\tfail\tASan build failed\n'; fi
else for c in head_dense_dec head_dense_dec_control head_dense_dec_rv head_huff_table head_huff_table_control; do printf '%s\tfail\tASan build failed: %s\n' $c "$(tail -c 150 $T/b.err | tr -cd '\11\12\40-\176' | tr '\n\t' '  ')"; done; fi
