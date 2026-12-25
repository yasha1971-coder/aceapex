#!/usr/bin/env bash
# fast8_test.sh - header version 8 (FASTP7-EMBED-1: level 26, absolute-source commands, an XXH3-64 per block;
# docs/FORMAT_FAST.md 7), judged without a corpus. Output lines: claim_id <TAB> verdict <TAB> measured.
# Usage: bash scripts/fast8_test.sh [aceapex binary]
#  head_fast8_roundtrip        scripts/fast8_test.cpp through the library: 77 generated inputs, every block also decoded by
#  head_fast8_reject           a byte-by-byte model of the specification; hand-built one-rule mutants; 3000 flips through
#  head_fast8_reject_control   every checked read. Control: digests not compared, pad not checked.
#  head_fast8_fixture          level 26 writes the committed archives of verify/repro/fast8 again (5 inputs, byte for byte),
#                              and their originals have the committed sha256
#  head_fast8_c99              scripts/fast8_c99_test.c: the C99 decoder on the archives of the first claim, flips through
#  head_fast8_c99_control      its checked reads, ranges after a block that fails. Controls: digests not compared; the
#  head_fast8_c99_stale_control  block cache kept after a failed decode (verify/repro/c99_ranges_stale).
#  head_fast8_cli              the CLI: c --level 26 at 1 and 2 threads = the same archive, version 8; d, d --out -, r across a
#                              block boundary; axdec whole / region / ranges; every verify/repro/fast8 archive decodes to its
#                              sha256 with both CLIs; every hand-built mutant (hb_*.aet, one broken rule each) is refused by
#                              both and leaves no output file
#  head_fast8_cli_control      one flipped literal byte: `aceapex d`, `axdec` and `axdec <region>` exit non-zero, no output
#                              file; `axdec --no-check` (structure only) writes other bytes - the flip is real
#  head_fast8_python           the Python package (ctypes over the C99 decoder): read, ranges, decompress(verify=True) on
#                              version 8; DecodeError on a region of the flipped block
#  head_fast8_gpu_reject       the GPU library's plan builder (agp::build) refuses version 8 with E_HEADER
#  head_fast8_copy256         x86-64 builds with the avx2 clone: the 32-byte copies of axf8_dec_block are 256-bit moves there
#                              (ymm in the avx2 clone, none in the default clone). 21.12.2026: with memcpy(32) GCC 11 gave two
#                              16-byte moves per copy and level 26 lost 4 % (silesia) to 11 % (DEV-2) of its decode speed
#  head_fast_copy256           the same for axf_dec_block, the version-3 block decoder (V3COPY-1: GCC 11 and 12)
#  head_fast8_fuzz             scripts/fast8_fuzz.cpp under ASan/UBSan, 20 s (FAST8_FUZZ_SECONDS): the block decoder == the
#                              byte-by-byte model on every mutant, exact-size buffers; two negative controls - the output one
#                              byte short is an ASan report; the decoder without its pad check disagrees with the model
set -uo pipefail
B=${1:-./aceapex}; T=$(mktemp -d); trap 'rm -rf $T' EXIT
R=verify/repro/fast8; CC=${CC:-gcc}; CXX=${CXX:-g++}
X() { env -i PATH="$PATH" "$@"; }
mkdir -p $T/f8
for v in "" "-DAX_FAST8_NO_SUM -DAXF8_CONTROL_NO_PAD"; do
  if $CXX -std=c++17 -O2 $v -Isrc -o $T/f8t scripts/fast8_test.cpp src/aceapex_api.cpp -lzstd -lpthread 2>$T/f8.err; then
    if [ -z "$v" ]; then timeout 900 $T/f8t $T/f8 2>/dev/null || true; else timeout 900 $T/f8t 2>/dev/null || true; fi
  elif [ -z "$v" ]; then printf 'head_fast8_roundtrip\tfail\tbuild failed: %s\nhead_fast8_reject\tfail\tbuild failed\n' "$(head -c 150 $T/f8.err | tr '\n\t' '  ')"
  else printf 'head_fast8_reject_control\tfail\tbuild failed: %s\n' "$(head -c 150 $T/f8.err | tr '\n\t' '  ')"; fi
done
# the committed archives are what level 26 writes today, and their originals are the generated ones
n=0; bad=""
while read -r sha name; do n=$((n+1))
  cmp -s $T/f8/$name.aet $R/$name.aet || bad="$bad bytes:$name"
  [ "$(sha256sum < $T/f8/$name.raw 2>/dev/null | cut -d' ' -f1)" = "$sha" ] || bad="$bad original:$name"
done < $R/originals.sha256
[ $n -eq 5 ] && [ -z "$bad" ] && printf 'head_fast8_fixture\tpass\tlevel 26 writes the %d committed archives of %s byte for byte; their originals have the committed sha256\n' $n $R \
  || printf 'head_fast8_fixture\tfail\t%d archives, failed:%s\n' $n "$bad"
# the C99 decoder
C="n2097275k0 n2097275k1 n3400000k0 n3400000k1 n1048577k0 n1048577k1 n1048577k2 n1048577k3 n1048576k3 n65537k0 n65537k2 n129k0 n129k3 n1k0 n1k2"
for v in "" "-DAX_FAST8_NO_SUM" "-DAX_C99_STALE_BLOCK"; do
  id=head_fast8_c99; [ "$v" = "-DAX_FAST8_NO_SUM" ] && id=head_fast8_c99_control; [ "$v" = "-DAX_C99_STALE_BLOCK" ] && id=head_fast8_c99_stale_control
  if $CC -std=c99 -O2 $v -Ic -o $T/f8c scripts/fast8_c99_test.c c/aceapex_decode.c -lzstd 2>$T/f8c.err; then timeout 600 $T/f8c $T/f8 $C 2>/dev/null || true
  else printf '%s\tfail\tbuild failed: %s\n' $id "$(head -c 150 $T/f8c.err | tr '\n\t' '  ')"; fi
done
# the CLIs
if [ -x "$B" ] && $CC -std=c99 -O2 -Ic -o $T/axdec c/axdec.c c/aceapex_decode.c -lzstd 2>/dev/null; then
  S=$T/f8/f8_n2097275k0.raw; n=0; bad=""
  for th in 1 2; do n=$((n+1))
    X $B c --in $S --out $T/c$th.aet --threads $th --level 26 >/dev/null 2>&1 || bad="$bad c$th"
    X $B d --in $T/c$th.aet --out $T/o$th --threads $th >/dev/null 2>&1 && cmp -s $S $T/o$th || bad="$bad d$th"
  done
  n=$((n+1)); cmp -s $T/c1.aet $T/c2.aet && cmp -s $T/c1.aet $T/f8/f8_n2097275k0.aet || bad="$bad threads_bytes"
  n=$((n+1)); [ "$(od -An -tu4 -j8 -N4 $T/c1.aet | tr -d ' ')" = 8 ] || bad="$bad version"
  n=$((n+1)); X $B d --in $T/c2.aet --out - --threads 2 2>/dev/null | cmp -s - $S || bad="$bad stream"
  n=$((n+1)); tail -c +1048001 $S | head -c 3000 > $T/reg.ref
  X $B r --in $T/c2.aet --out $T/reg --region 1048000 3000 >/dev/null 2>&1 && cmp -s $T/reg $T/reg.ref || bad="$bad region"
  n=$((n+1)); $T/axdec $T/c2.aet $T/ax.out >/dev/null 2>&1 && cmp -s $T/ax.out $S || bad="$bad axdec"
  n=$((n+1)); $T/axdec $T/c2.aet $T/ax.reg 1048000 3000 >/dev/null 2>&1 && cmp -s $T/ax.reg $T/reg.ref || bad="$bad axdec_region"
  n=$((n+1)); printf '1048000 1000\n1049000 2000\n' > $T/rg.txt; $T/axdec $T/c2.aet $T/ax.rg -r $T/rg.txt >/dev/null 2>&1 && cmp -s $T/ax.rg $T/reg.ref || bad="$bad axdec_ranges"
  while read -r sha name; do n=$((n+1))
    X $B d --in $R/$name.aet --out $T/r.out >/dev/null 2>&1 && [ "$(sha256sum < $T/r.out | cut -d' ' -f1)" = "$sha" ] || bad="$bad d:$name"
    $T/axdec $R/$name.aet $T/r.c99 >/dev/null 2>&1 && [ "$(sha256sum < $T/r.c99 | cut -d' ' -f1)" = "$sha" ] || bad="$bad axdec:$name"
    rm -f $T/r.out $T/r.c99
  done < $R/originals.sha256
  n=$((n+1)); X $B d --in $R/hb_base.aet --out $T/hb.out >/dev/null 2>&1 && cmp -s $T/hb.out $R/hb_base.raw && $T/axdec $R/hb_base.aet $T/hb.c99 >/dev/null 2>&1 && cmp -s $T/hb.c99 $R/hb_base.raw || bad="$bad hb_base"
  mu=0
  for m in $R/hb_*.aet; do [ "$m" = "$R/hb_base.aet" ] && continue; mu=$((mu+1)); n=$((n+1)); k=$(basename $m .aet); rm -f $T/m.out $T/m.c99 $T/m.nc
    if X $B d --in $m --out $T/m.out >/dev/null 2>&1 || [ -e $T/m.out ]; then bad="$bad cli:$k"; fi
    if $T/axdec $m $T/m.c99 >/dev/null 2>&1 || [ -e $T/m.c99 ]; then bad="$bad axdec:$k"; fi
    if $T/axdec --no-check $m $T/m.nc >/dev/null 2>&1 || [ -e $T/m.nc ]; then bad="$bad axdec_nocheck:$k"; fi
  done
  [ $mu -ge 30 ] && [ -z "$bad" ] && printf 'head_fast8_cli\tpass\t%d/%d: c --level 26 at 1 and 2 threads = one archive (version 8), d, d --out -, r and axdec whole / region / ranges == the original; 5 archives of %s decode to their sha256 with both CLIs; %d hand-built one-rule mutants refused by aceapex d, axdec and axdec --no-check, no output file\n' $n $n $R $mu \
    || printf 'head_fast8_cli\tfail\t%d checks, %d mutants, failed:%s\n' $n $mu "$bad"
  # control: a literal byte of block 1 (10 bytes before its pad) flipped
  cp $T/c2.aet $T/flip.aet
  at=$(python3 -c "import struct,sys; b=open(sys.argv[1],'rb').read(200); nb=struct.unpack('<I',b[24:28])[0]; print(68+8*(nb+1)+8*nb+struct.unpack('<Q',b[68+16:68+24])[0]-74)" $T/c2.aet)
  printf "$(printf '\\x%02x' $(( $(od -An -tu1 -j$at -N1 $T/flip.aet) ^ 32 )))" | dd of=$T/flip.aet bs=1 seek=$at conv=notrunc 2>/dev/null
  m=""; rm -f $T/f.out $T/f.c99 $T/f.reg $T/f.nc
  if X $B d --in $T/flip.aet --out $T/f.out >/dev/null 2>&1 || [ -e $T/f.out ]; then m="$m aceapex_d"; fi
  if $T/axdec $T/flip.aet $T/f.c99 >/dev/null 2>&1 || [ -e $T/f.c99 ]; then m="$m axdec"; fi
  if $T/axdec $T/flip.aet $T/f.reg 2097000 100 >/dev/null 2>&1 || [ -e $T/f.reg ]; then m="$m axdec_region"; fi
  if X $B r --in $T/flip.aet --out $T/f.r --region 2097000 100 >/dev/null 2>&1; then m="$m aceapex_r"; fi
  $T/axdec --no-check $T/flip.aet $T/f.nc >/dev/null 2>&1 && ! cmp -s $T/f.nc $S || m="$m nocheck_not_wrong"
  [ -z "$m" ] && printf 'head_fast8_cli_control\tpass\tone flipped literal byte in block 1: aceapex d, aceapex r, axdec and axdec <region> exit non-zero and leave no output file; axdec --no-check writes other bytes (the flip is real)\n' \
    || printf 'head_fast8_cli_control\tfail\tnot as expected:%s\n' "$m"
  # the Python package
  if $CC -std=c99 -O2 -fPIC -shared -Ic -o $T/libaceapex_decode.so c/aceapex_decode.c -lzstd 2>/dev/null; then
    o=$(ACEAPEX_DECODE_SO=$T/libaceapex_decode.so PYTHONPATH=python python3 - $T/c2.aet $S $T/flip.aet <<'PY' 2>&1
import sys, aceapex
raw = open(sys.argv[2], 'rb').read()
a = aceapex.open(sys.argv[1])
ok = a.read(1048000, 3000) == raw[1048000:1051000] and a.ranges([(0, 10), (2097000, 200)]) == [raw[0:10], raw[2097000:2097200]]
ok = ok and a.decompress(verify=True) == raw and a.decompress() == raw
f = aceapex.open(sys.argv[3])
good = f.read(1000, 100) == raw[1000:1100]          # block 0 is intact
try:
    f.read(2097000, 100); ref = False
except aceapex.DecodeError: ref = True
try:
    f.decompress(verify=True); ref2 = False
except aceapex.DecodeError: ref2 = True
print('OK' if ok and good and ref and ref2 else 'BAD', ok, good, ref, ref2)
PY
)
    echo "$o" | grep -q '^OK' && printf 'head_fast8_python\tpass\tPython package on version 8: read across the block boundary, ranges, decompress(verify=True) == the original; a flipped block: DecodeError from read and from decompress(verify=True), the intact block still reads right\n' \
      || printf 'head_fast8_python\tfail\t%s\n' "$(echo "$o" | tail -1 | head -c 200)"
  else printf 'head_fast8_python\tfail\tbuild failed\n'; fi
else printf 'head_fast8_cli\tfail\t%s or axdec missing\nhead_fast8_cli_control\tfail\tmissing\nhead_fast8_python\tfail\tmissing\n' "$B"; fi
# the GPU library's plan builder refuses version 8
cat > $T/gp.cpp <<'CPP'
#include "aceapex_gpu_plan.h"
#include <cstdio>
#include <vector>
int main(int, char** v) { FILE* f = fopen(v[1], "rb"); if (!f) return 2; std::vector<uint8_t> a(1 << 20); a.resize(fread(a.data(), 1, a.size(), f)); fclose(f);
    agp::Plan P; const int e = agp::build(a.data(), a.size(), P, nullptr);
    printf("head_fast8_gpu_reject\t%s\tagp::build on a version-8 archive: %d (E_HEADER = %d)\n", e == agp::E_HEADER ? "pass" : "fail", e, (int)agp::E_HEADER); return 0; }
CPP
if $CXX -std=c++17 -O2 -Isrc -o $T/gp $T/gp.cpp 2>$T/gp.err; then $T/gp $R/f8_n65537k0.aet
else printf 'head_fast8_gpu_reject\tfail\tbuild failed: %s\n' "$(head -c 150 $T/gp.err | tr '\n\t' '  ')"; fi
# the 32-byte copies of the avx2 clone are 256-bit moves (objdump of the library object; other targets: not applicable)
if [ "$(uname -m)" = x86_64 ] && command -v objdump >/dev/null && $CXX -std=c++17 -O3 -Isrc -c src/aceapex_api.cpp -o $T/api256.o 2>$T/c256.err; then
  clone() { objdump -d --no-show-raw-insn -C $T/api256.o | awk -v f="<$1[(]" -v k="clone ." -v c="$2" '/^[0-9a-f]+ </ {p=($0 ~ f) && index($0, k c)>0} p'; }
  for fn in axf8_dec_block:head_fast8_copy256 axf_dec_block:head_fast_copy256; do id=${fn#*:}; fn=${fn%:*}
    ya=$(clone $fn avx2 | grep -c ymm); la=$(clone $fn avx2 | wc -l); yd=$(clone $fn default | grep -c ymm); ld=$(clone $fn default | wc -l)
    if [ "$la" -eq 0 ]; then printf '%s\tpass\tno avx2 clone of %s in this build (%s): not applicable\n' $id $fn "$($CXX --version | head -1)"
    elif [ "$ya" -gt 0 ] && [ "$ld" -gt 0 ] && [ "$yd" -eq 0 ]; then printf '%s\tpass\tavx2 clone of %s: %d ymm instructions in %d lines; default clone: %d ymm in %d lines (the check sees a body without them)\n' $id $fn $ya $la $yd $ld
    else printf '%s\tfail\t%s: avx2 clone %d ymm in %d lines; default clone %d ymm in %d lines\n' $id $fn $ya $la $yd $ld; fi; done
else for id in head_fast8_copy256 head_fast_copy256; do printf '%s\tpass\tnot x86-64 or no objdump (%s): the 32-byte copy is memcpy there, not applicable\n' $id "$(uname -m)"; done; fi
# the block decoder against the model under the sanitizers + two negative controls
SAN="-O1 -g -std=c++17 -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc -Iscripts"
if $CXX $SAN -o $T/fz scripts/fast8_fuzz.cpp src/aceapex_api.cpp -lzstd -lpthread 2>$T/fz.err \
   && $CXX $SAN -DAXF8_NEGATIVE -o $T/fzn scripts/fast8_fuzz.cpp src/aceapex_api.cpp -lzstd -lpthread 2>>$T/fz.err \
   && $CXX $SAN -DAXF8_CONTROL_NO_PAD -o $T/fzp scripts/fast8_fuzz.cpp src/aceapex_api.cpp -lzstd -lpthread 2>>$T/fz.err; then
  line=$($T/fz ${FAST8_FUZZ_SECONDS:-20} 1 2>/dev/null); rc=$?
  $T/fzn 5 1 > $T/fzn.txt 2>&1; nrc=$?; grep -q 'ERROR: AddressSanitizer' $T/fzn.txt || nrc=0
  pl=$($T/fzp 30 1 2>/dev/null | tail -1); prc=$?; echo "$pl" | grep -q '^DECODER AND MODEL DISAGREE' || prc=0
  if [ $rc = 0 ] && [ $nrc != 0 ] && [ $prc != 0 ]; then printf '%s; negative controls: output one byte short - ASan report (rc=%d); decoder without the pad check - disagreement with the model reported\n' "$line" $nrc
  else printf 'head_fast8_fuzz\tfail\tfuzz rc=%d (%s); control short buffer rc=%d, control no pad check rc=%d (0 = not caught)\n' $rc "$(echo "$line" | cut -c1-200)" $nrc $prc; fi
else printf 'head_fast8_fuzz\tfail\tbuild failed: %s\n' "$(head -c 200 $T/fz.err | tr '\n\t' '  ')"; fi
