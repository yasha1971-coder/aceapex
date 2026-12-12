#!/usr/bin/env bash
# cm_test.sh - judge claims of the CM profile (ACEPX2 header version 4, docs/CM-1.md, gate G4). One TSV line per claim:
#   head_cm_model_verbatim    the snapshot part of src/ax_cm_model.h is byte for byte the file named in verify/cm/model.sha256
#   head_cm2_model_verbatim   the same for model 2: src/ax_cm_model_v2.h against verify/cm/model_v2.sha256 (2.8.0)
#   head_cm3_model_verbatim   the same for model 3: src/ax_cm_model_v3.h against verify/cm/model_v3.sha256 (2.9.0)
#   head_cm4_model_verbatim   the same for model 4 (level 23): src/ax_cm_model_v4.h against verify/cm/model_v4.sha256 (2.9.0)
#   head_cm_roundtrip         C API on 28 inputs (verify/repro/cm/cm_test.cpp api)
#   head_cm_reject            one mutant per refusal rule -> ACEAPEX_ERR_DATA (cm_test reject)
#   head_cm_reject_control    negative control: -DAX_CM_HDR_NO_CHECK lets the memory rules' mutants through
#   head_cm_memlimit          1-thread decode peak <= model_kib + block_kib + 2 MiB; over-limit archive refused before allocating
#   head_cm_memlimit_control  negative control: the over-limit archive allocates the model with the checks compiled out
#   head_cm_fixtures          verify/fixtures/cm: the CLI decodes each archive to its input (model 1: archives of 2.7.x; model 2:
#                             2.8.0) and re-encodes the model-2 inputs to the same archive bytes (the inputs come from gen.py)
#   head_cm_c99_reject        the C99 decoder refuses version 4 with ACEAPEX_ERR_DATA (2.7.0: no CM in C99, docs/CM-1.md 5)
#   head_cm_python_reject     the Python package (ctypes over the C99 decoder) raises DecodeError on version 4
#   head_cm_model_owner_asan  regression (api_fuzz 01.12): blocks that need a ModelX decode and encode under ASan+UBSan+LSan
#   head_cm_model_slot        unknown model versions (0, 5, 6, 255) refused on six entry points before allocating; writer = v3 (2.9.0)
#   head_cm_model_slot_dispatch  a stand-in model 5 in the table: the archive under version 5 decodes through it, version 6 refused
# Usage: bash scripts/cm_test.sh [aceapex binary]
set -uo pipefail
B=${1:-./aceapex}; T=$(mktemp -d); trap 'rm -rf $T' EXIT
CXX=${CXX:-g++}; CC=${CC:-gcc}
# the snapshot between the BEGIN / END lines of the model file against the recorded sha256
want=$(head -1 verify/cm/model.sha256 2>/dev/null | cut -c1-64)
got=$(python3 -c "
s=open('src/ax_cm_model.h','rb').read(); a=s.index(b'(verbatim) ====\n')+len(b'(verbatim) ====\n'); b=s.index(b'\n// ==== END')
import hashlib; print(hashlib.sha256(s[a:b]).hexdigest())" 2>/dev/null)
[ -n "$want" ] && [ "$got" = "$want" ] && printf 'head_cm_model_verbatim\tpass\tsnapshot part of src/ax_cm_model.h = %s… (%s)\n' "${got:0:16}" "$(sed -n 2p verify/cm/model.sha256)" \
  || printf 'head_cm_model_verbatim\tfail\tsnapshot sha256 %s, recorded %s\n' "${got:0:16}" "${want:0:16}"
# model 2 (2.8.0): the snapshot part of src/ax_cm_model_v2.h - the file at model-v2-r53 ends with a newline, which the END
# line's own newline takes: the region plus that newline is the file byte for byte
want2=$(head -1 verify/cm/model_v2.sha256 2>/dev/null | cut -c1-64)
got2=$(python3 -c "
s=open('src/ax_cm_model_v2.h','rb').read(); a=s.index(b'(verbatim) ====\n')+len(b'(verbatim) ====\n'); b=s.index(b'\n// ==== END')
import hashlib; print(hashlib.sha256(s[a:b]+b'\n').hexdigest())" 2>/dev/null)
[ -n "$want2" ] && [ "$got2" = "$want2" ] && printf 'head_cm2_model_verbatim\tpass\tsnapshot part of src/ax_cm_model_v2.h = %s… (%s)\n' "${got2:0:16}" "$(sed -n 2p verify/cm/model_v2.sha256)" \
  || printf 'head_cm2_model_verbatim\tfail\tsnapshot sha256 %s, recorded %s\n' "${got2:0:16}" "${want2:0:16}"
# model 3 (2.9.0): the snapshot part of src/ax_cm_model_v3.h, as model 2 (the file at model-v3-r66 ends with a newline)
want3=$(head -1 verify/cm/model_v3.sha256 2>/dev/null | cut -c1-64)
got3=$(python3 -c "
s=open('src/ax_cm_model_v3.h','rb').read(); a=s.index(b'(verbatim) ====\n')+len(b'(verbatim) ====\n'); b=s.index(b'\n// ==== END')
import hashlib; print(hashlib.sha256(s[a:b]+b'\n').hexdigest())" 2>/dev/null)
[ -n "$want3" ] && [ "$got3" = "$want3" ] && printf 'head_cm3_model_verbatim\tpass\tsnapshot part of src/ax_cm_model_v3.h = %s… (%s)\n' "${got3:0:16}" "$(sed -n 2p verify/cm/model_v3.sha256)" \
  || printf 'head_cm3_model_verbatim\tfail\tsnapshot sha256 %s, recorded %s\n' "${got3:0:16}" "${want3:0:16}"
# model 4 (2.9.0, level 23): the snapshot part of src/ax_cm_model_v4.h (xqbpb cmlite2 014f0db; the file ends with a newline)
want4=$(head -1 verify/cm/model_v4.sha256 2>/dev/null | cut -c1-64)
got4=$(python3 -c "
s=open('src/ax_cm_model_v4.h','rb').read(); a=s.index(b'(verbatim) ====\n')+len(b'(verbatim) ====\n'); b=s.index(b'\n// ==== END')
import hashlib; print(hashlib.sha256(s[a:b]+b'\n').hexdigest())" 2>/dev/null)
[ -n "$want4" ] && [ "$got4" = "$want4" ] && printf 'head_cm4_model_verbatim\tpass\tsnapshot part of src/ax_cm_model_v4.h = %s… (%s)\n' "${got4:0:16}" "$(sed -n 2p verify/cm/model_v4.sha256)" \
  || printf 'head_cm4_model_verbatim\tfail\tsnapshot sha256 %s, recorded %s\n' "${got4:0:16}" "${want4:0:16}"
F="-std=c++17 -O2 -DACEAPEX_ENV_TUNING -DACEAPEX_CM_MEM_LIMIT=(176ull<<20) -Isrc"   # 2.9.0: model 3 needs 150.4 MiB + its block buffers (default limit 176 MiB)
if $CXX $F verify/repro/cm/cm_test.cpp -o $T/cm_test -lzstd -lpthread 2>$T/b.err && $CXX $F -DAX_CM_HDR_NO_CHECK verify/repro/cm/cm_test.cpp -o $T/cm_ctl -lzstd -lpthread 2>>$T/b.err; then
  for m in api reject mem; do o=$($T/cm_test $m 2>&1); l=$(echo "$o" | grep -m1 '^head_cm_'); n=$([ $m = api ] && echo head_cm_roundtrip || ([ $m = reject ] && echo head_cm_reject || echo head_cm_memlimit))
    [ -n "$l" ] && echo "$l" || printf '%s\tfail\tno result line: %s\n' "$n" "$(echo "$o" | tail -1 | head -c 150)"; done
  for m in reject mem; do o=$($T/cm_ctl $m 2>&1); l=$(echo "$o" | grep -m1 '^head_cm_'); [ -n "$l" ] && echo "$l" || printf 'head_cm_%s_control\tfail\tno result line\n' "$([ $m = reject ] && echo reject || echo memlimit)"; done
else for c in roundtrip reject reject_control memlimit memlimit_control; do printf 'head_cm_%s\tfail\tbuild failed: %s\n' $c "$( (grep -m1 -iE 'error|undefined' $T/b.err || head -c 150 $T/b.err) | head -c 300 | tr '\n\t' '  ')"; done; fi
# regression of the 01.12 api_fuzz finding: a ModelX deleted through Model* (verify/repro/cm/model_owner_test.cpp, ASan)
if $CXX -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc verify/repro/cm/model_owner_test.cpp -o $T/mo 2>$T/mo.err; then
  o=$($T/mo 2>&1); l=$(echo "$o" | grep -m1 '^head_cm_model_owner_asan'); [ -n "$l" ] && echo "$l" || printf 'head_cm_model_owner_asan\tfail\t%s\n' "$(echo "$o" | grep -m1 -E 'ERROR|runtime error' | head -c 150)"
else printf 'head_cm_model_owner_asan\tfail\tbuild failed: %s\n' "$(head -c 150 $T/mo.err | tr '\n\t' '  ')"; fi
# the model slot (docs/CM-1.md 2): unknown model versions refused before allocating; a stand-in model 3 proves the dispatch
M2='-DAX_CM_TEST_MODEL2={5, (uint8_t)axcm_v3::AXCM_HB, axcm_v3::AXCM_MODEL_BYTES, "stand-in model 5", axcm_v3::axcm_m_bound, axcm_v3::axcm_decode_block, axcm_v3::axcm_encode_block}'
for v in slot dispatch; do E=""; [ $v = dispatch ] && E="$M2"; n=head_cm_model_slot; [ $v = dispatch ] && n=head_cm_model_slot_dispatch
  if $CXX -std=c++17 -O2 -DACEAPEX_ENV_TUNING ${E:+"$E"} -Isrc verify/repro/cm/model_slot_test.cpp -o $T/ms_$v -lzstd -lpthread 2>$T/ms.err; then
    o=$($T/ms_$v 2>&1); l=$(echo "$o" | grep -m1 "^$n"); [ -n "$l" ] && echo "$l" || printf '%s\tfail\tno result line: %s\n' $n "$(echo "$o" | tail -1 | head -c 150)"
  else printf '%s\tfail\tbuild failed: %s\n' $n "$(head -c 150 $T/ms.err | tr '\n\t' '  ')"; fi; done
# fixtures: decode to the input, re-encode to the same bytes
python3 verify/fixtures/cm/gen.py $T; bad=""; n=0
n1=0; n2=0
while IFS=$'\t' read -r name inp osha asha bs model; do case "$name" in \#*|"") continue;; esac; n=$((n+1)); f=verify/fixtures/cm/$name.aet
  [ "$(sha256sum < $f | cut -c1-64)" = "$asha" ] || bad="$bad $name:archive-sha"
  env -i PATH="$PATH" $B d --in $f --out $T/$name.out >/dev/null 2>&1; [ "$(sha256sum < $T/$name.out 2>/dev/null | cut -c1-64)" = "$osha" ] || bad="$bad $name:decode"
  [ "$(sha256sum < $T/$inp | cut -c1-64)" = "$osha" ] || bad="$bad $name:gen.py"
  if [ "$model" = 3 ] || [ "$model" = 4 ]; then n2=$((n2+1)); E=""; [ "$bs" != "-" ] && E="ACEAPEX_BS=$bs"   # models 1, 2: written by 2.7.x / 2.8.0, read only since 2.9.0
    cl=1; [ "$model" = 4 ] && cl=2   # --profile cm --level 1 = library 21 (model 3), 2 = library 23 (model 4)
    env -i PATH="$PATH" $E $B c --in $T/$inp --out $T/$name.aet --profile cm --level $cl --threads 2 >/dev/null 2>&1; [ "$(sha256sum < $T/$name.aet 2>/dev/null | cut -c1-64)" = "$asha" ] || bad="$bad $name:encode-bytes"
  else n1=$((n1+1)); fi
done < verify/fixtures/cm/manifest.tsv
[ -z "$bad" ] && [ $n -gt 0 ] && printf 'head_cm_fixtures\tpass\t%d version-4 archives decode to their inputs (%d of models 1 and 2, written by 2.7.x and 2.8.0; %d of models 3 and 4) and the encoder writes the model-3 (level 21) and model-4 (level 23) bytes again (%s)\n' $n $n1 $n2 "$(uname -sm)" \
  || printf 'head_cm_fixtures\tfail\t%s\n' "${bad:- no fixtures}"
# C99 and Python refuse version 4
if $CC -std=c99 -O2 -Ic -o $T/axdec c/axdec.c c/aceapex_decode.c -lzstd 2>/dev/null; then
  o=$($T/axdec verify/fixtures/cm/cm_text_64k.aet $T/c99.out 2>&1); rc=$?
  [ $rc -ne 0 ] && echo "$o" | grep -q '(-2)' && printf 'head_cm_c99_reject\tpass\tC99 decoder: version 4 refused with ACEAPEX_ERR_DATA (%s, exit %s)\n' "$o" $rc \
    || printf 'head_cm_c99_reject\tfail\texit %s: %s\n' $rc "$o"
else printf 'head_cm_c99_reject\tfail\tbuild failed\n'; fi
if $CC -std=c99 -O2 -fPIC -shared -Ic -o $T/libaceapex_decode.so c/aceapex_decode.c -lzstd 2>/dev/null; then
  o=$(ACEAPEX_DECODE_SO=$T/libaceapex_decode.so PYTHONPATH=python python3 -c "
import aceapex
try:
    a = aceapex.open('verify/fixtures/cm/cm_text_64k.aet'); a.read(0, 10); print('ACCEPTED')
except aceapex.DecodeError as e: print('DecodeError', e)
" 2>&1)
  echo "$o" | grep -q '^DecodeError' && printf 'head_cm_python_reject\tpass\tPython package: %s\n' "$(echo "$o" | head -1 | head -c 100)" \
    || printf 'head_cm_python_reject\tfail\t%s\n' "$(echo "$o" | tail -1 | head -c 150)"
else printf 'head_cm_python_reject\tfail\tbuild failed\n'; fi
