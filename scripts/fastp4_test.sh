#!/usr/bin/env bash
# fastp4_test.sh - fast level 9 (FASTP4, 2.8.x: the level-8 parse re-solved with distance tiers, src/ax_fast_enc.h enc_p4)
# and decoder A (src/ax_fast_wide.h), judged without a corpus. Output lines: claim_id <TAB> verdict <TAB> measured.
# Usage: bash scripts/fastp4_test.sh [aceapex binary]
#  head_fastp4_roundtrip   the 6 MB generated mix of fast_test.sh through c / d at level 9, 1 and 2 threads, the streaming
#                          decode (d --out -), a region across a block boundary, --profile fast --level 9 == --level 9,
#                          header version 3 / profile 1 / min match 5
#  head_fastp4_fixture     level 9 of the mix == the pinned archive (3 131 410 B, sha256 221d7c9d...): the bytes of the HW
#                          prototype (hw-apex-bench fast2-step10 a55c472, distance-4) on the same input, checked once on
#                          ace-core 09.12.2026 (and silesia: 90 023 179 B, sha256 73c61996..., = HW-FAST2-11)
#  head_fastp4_scalar      levels 4, 8, 9 of the mix decoded with ACEAPEX_FAST_DEC=scalar (axf_dec_block) and by default
#                          (decoder A on an AVX2 CPU): both == the input
#  head_fastp4_wide_fuzz   scripts/fast_wide_fuzz.cpp under ASan/UBSan, 20 s: decoder A and axf_dec_block agree on valid
#                          blocks and on every mutant; negative control (decoder A, output one byte short) is reported
set -uo pipefail
B=${1:-./aceapex}; T=$(mktemp -d); trap 'rm -rf $T' EXIT
PIN=221d7c9d0407322afeb5be340fc7039862aedec660bb713b4d48b363a157fbb9
sed -n '/^python3 - "\$T" <<.PY.$/,/^PY$/p' scripts/fast_test.sh | sed '1d;$d' > $T/gen.py
python3 $T/gen.py "$T"; S=$T/in
X() { env -i PATH="$PATH" "$@"; }
bad=""; n=0
for th in 1 2; do n=$((n+1))
  X $B c --in $S --out $T/f9_$th.aet --threads $th --level 9 >/dev/null 2>&1 || bad="$bad c$th"
  X $B d --in $T/f9_$th.aet --out $T/o9_$th --threads $th >/dev/null 2>&1 && cmp -s $S $T/o9_$th || bad="$bad d$th"
done
n=$((n+1)); cmp -s $T/f9_1.aet $T/f9_2.aet || bad="$bad threads_bytes"
n=$((n+1)); X $B d --in $T/f9_2.aet --out - --threads 2 2>/dev/null | cmp -s - $S || bad="$bad stream"
n=$((n+1)); X $B r --in $T/f9_2.aet --out $T/reg --region 1048000 3000 >/dev/null 2>&1; dd if=$S bs=1000 skip=1048 count=3 2>/dev/null | cmp -s - $T/reg || bad="$bad region"
n=$((n+1)); X $B c --in $S --out $T/p9.aet --threads 2 --profile fast --level 9 >/dev/null 2>&1; cmp -s $T/p9.aet $T/f9_2.aet || bad="$bad profile_flag"
n=$((n+1)); [ "$(python3 -c "import struct,sys; b=open(sys.argv[1],'rb').read(68); print(struct.unpack('<I',b[8:12])[0], struct.unpack('<II',b[36:44]))" $T/f9_2.aet)" = "3 (1, 5)" ] || bad="$bad header"
[ -z "$bad" ] && printf 'head_fastp4_roundtrip\tpass\t%d/%d checks on the 6 MB mix: level 9 c/d at 1 and 2 threads bit-perfect and the same archive, stream, region across the block boundary, --profile fast --level 9 == --level 9, header 3 / profile 1 / min match 5 (%s B)\n' $n $n "$(stat -c%s $T/f9_2.aet 2>/dev/null)" \
  || printf 'head_fastp4_roundtrip\tfail\tfailed:%s\n' "$bad"
h=$(sha256sum $T/f9_2.aet 2>/dev/null | cut -d' ' -f1)
[ "$h" = "$PIN" ] && printf 'head_fastp4_fixture\tpass\tlevel 9 of the 6 MB mix == the pinned prototype bytes (%s B, sha256 %.16s)\n' "$(stat -c%s $T/f9_2.aet)" "$h" \
  || printf 'head_fastp4_fixture\tfail\tlevel 9 of the 6 MB mix: sha256 %.16s, pinned %.16s\n' "${h:-none}" "$PIN"
bad=""; n=0
for L in 4 8 9; do
  [ $L = 9 ] && cp $T/f9_2.aet $T/f$L.aet || X $B c --in $S --out $T/f$L.aet --threads 2 --level $L >/dev/null 2>&1 || bad="$bad c$L"
  n=$((n+1)); X $B d --in $T/f$L.aet --out $T/a$L --threads 2 >/dev/null 2>&1 && cmp -s $S $T/a$L || bad="$bad default$L"
  n=$((n+1)); X ACEAPEX_FAST_DEC=scalar $B d --in $T/f$L.aet --out $T/s$L --threads 2 >/dev/null 2>&1 && cmp -s $S $T/s$L || bad="$bad scalar$L"
done
[ -z "$bad" ] && printf 'head_fastp4_scalar\tpass\t%d/%d: levels 4, 8, 9 of the 6 MB mix decoded by default (decoder A where AVX2) and with ACEAPEX_FAST_DEC=scalar, both == the input\n' $n $n \
  || printf 'head_fastp4_scalar\tfail\tfailed:%s\n' "$bad"
CXXF="-O1 -g -std=c++17 -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc"
if ${CXX:-g++} $CXXF -o $T/wf scripts/fast_wide_fuzz.cpp src/aceapex_api.cpp -lzstd -lpthread 2>$T/w.err \
   && ${CXX:-g++} $CXXF -DAXW_NEGATIVE -o $T/wfn scripts/fast_wide_fuzz.cpp src/aceapex_api.cpp -lzstd -lpthread 2>>$T/w.err; then
  line=$($T/wf $S ${FASTP4_FUZZ_SECONDS:-20} 1 2>/dev/null); rc=$?
  if [ $rc = 3 ]; then echo "$line"
  else
    $T/wfn $S 5 1 >$T/neg.out 2>&1; nrc=$?
    if [ $rc = 0 ] && [ $nrc != 0 ] && grep -q 'AddressSanitizer' $T/neg.out; then printf '%s; negative control (decoder A, output one byte short) reported, rc=%d\n' "$line" $nrc
    else printf 'head_fastp4_wide_fuzz\tfail\tfuzz rc=%d (%s); negative control rc=%d (0 = not caught)\n' $rc "$(echo "$line" | cut -c1-200)" $nrc; fi
  fi
else printf 'head_fastp4_wide_fuzz\tfail\tbuild failed: %s\n' "$(head -c 200 $T/w.err | tr '\n\t' '  ')"; fi
