#!/usr/bin/env bash
# The standalone C decoder (c/aceapex_decode.c) against the fixtures: whole-archive decode
# by sha256 on every fixture, then 200 random ranges through the batch API compared with
# slices of the decoded bytes. No corpus needed. Output: claim_id <TAB> verdict <TAB> measured
set -uo pipefail; shopt -s nullglob
F=verify/fixtures; EXP=$(cat $F/chr1_4MiB.sha256); T=$(mktemp -d)
if ! ${CC:-gcc} -std=c99 -O2 -DACEAPEX_ENV_TUNING -o $T/axdec c/axdec.c c/aceapex_decode.c -lzstd 2>$T/build.err; then
  printf 'head_cdecoder_fixtures\tfail\tbuild failed: %s\n' "$(head -c 200 $T/build.err | tr '\n\t' '  ')"
  rm -rf $T; exit 0
fi
ok=0; n=0; msg=""
for a in $F/chr1_4MiB.zstd-*.aet; do
  n=$((n+1)); v=${a##*zstd-}; v=${v%.aet}
  env -i PATH="$PATH" $T/axdec $a $T/o_$v >/dev/null 2>&1
  got=$(sha256sum $T/o_$v 2>/dev/null | cut -c1-64)
  if [ "$got" = "$EXP" ]; then ok=$((ok+1)); else msg="$msg $v:${got:0:12}"; fi
done
[ $n -gt 0 ] && [ $ok = $n ] && r=pass || r=fail
printf 'head_cdecoder_fixtures\t%s\t%d/%d fixtures decode to sha256 %s..%s\n' "$r" $ok $n "${EXP:0:12}" "$msg"
A=$(ls $F/chr1_4MiB.zstd-*.aet | head -n 1); O=$T/o_${A##*zstd-}; O=${O%.aet}
python3 - "$A" "$O" "$T" <<'PY'
import random, subprocess, sys
a,o,t=sys.argv[1:4]; ref=open(o,'rb').read(); N=len(ref); random.seed(2026)
rg=[]
for _ in range(200):
    l=random.choice([1,17,4096,16384,70000,300000]); rg.append((random.randrange(0,N-l+1),l))
open(t+'/r.txt','w').write(''.join(f'{o} {l}\n' for o,l in rg))
r=subprocess.run([t+'/axdec',a,t+'/r.out','-r',t+'/r.txt'],capture_output=True)
got=open(t+'/r.out','rb').read() if r.returncode==0 else b''
exp=b''.join(ref[o:o+l] for o,l in rg)
v='pass' if got==exp else 'fail'
print(f"head_cdecoder_ranges_200\t{v}\t200 random ranges via aceapex_decompress_ranges, {len(exp)} bytes, rc={r.returncode}")
PY
if [ -f $F/empty.aet ]; then
  $T/axdec $F/empty.aet $T/ce.out >/dev/null 2>&1; rc=$?
  [ $rc = 0 ] && [ "$(stat -c%s $T/ce.out 2>/dev/null)" = 0 ] && r=pass || r=fail
  printf 'head_cdecoder_empty\t%s\tC decoder on empty.aet: rc=%s, %s bytes\n' "$r" "$rc" "$(stat -c%s $T/ce.out 2>/dev/null)"
fi
if [ -f $F/conf/manifest.tsv ]; then
  ok=0; n=0; bad=""
  while IFS=$'\t' read -r name sz sha denv; do
    n=$((n+1)); E=""; [ "$denv" != "-" ] && E="$denv"
    env -i PATH="$PATH" $E $T/axdec $F/conf/$name.aet $T/cc_$name >/dev/null 2>&1
    got=$(sha256sum $T/cc_$name 2>/dev/null | cut -c1-64)
    if [ "$got" = "$sha" ]; then ok=$((ok+1)); else bad="$bad $name"; fi
  done < $F/conf/manifest.tsv
  [ $n -gt 0 ] && [ $ok = $n ] && r=pass || r=fail
  printf 'head_conformance_cdecoder\t%s\t%d/%d fixtures decode to manifest sha256%s\n' "$r" $ok $n "${bad:+; failed:$bad}"
fi
# the pip package compiles its own copy of the decoder: it must be byte-identical to c/
if cmp -s c/aceapex_decode.c python/csrc/aceapex_decode.c && cmp -s c/aceapex_decode.h python/csrc/aceapex_decode.h \
   && cmp -s src/ax_rans.h c/ax_rans.h && cmp -s src/ax_rans.h python/csrc/ax_rans.h \
   && cmp -s src/ax_lit_open.h c/ax_lit_open.h && cmp -s src/ax_lit_open.h python/csrc/ax_lit_open.h \
   && cmp -s src/ax_fast.h c/ax_fast.h && cmp -s src/ax_fast.h python/csrc/ax_fast.h \
   && cmp -s src/ax_zframe.h c/ax_zframe.h && cmp -s src/ax_zframe.h python/csrc/ax_zframe.h \
   && cmp -s src/xxhash.h c/xxhash.h && cmp -s src/xxhash.h python/csrc/xxhash.h \
   && cmp -s src/ax_bsum.h c/ax_bsum.h && cmp -s src/ax_bsum.h python/csrc/ax_bsum.h \
   && cmp -s src/ax_xxh_dispatch.h c/ax_xxh_dispatch.h && cmp -s src/ax_xxh_dispatch.h python/csrc/ax_xxh_dispatch.h; then r=pass; else r=fail; fi
printf 'head_python_csrc_in_sync\t%s\tpython/csrc == c/ (aceapex_decode.c, .h); ax_rans.h, ax_lit_open.h, ax_fast.h, ax_zframe.h, xxhash.h, ax_bsum.h and ax_xxh_dispatch.h identical in src/, c/, python/csrc/\n' "$r"
# the GPU rANS chunk decoder (k_rans, per-lane steps in src/ax_rans_warp.h) run on the CPU
# lane by lane against axr_decode: round-trips, the conformance rANS chunks, mutations
if ${CXX:-g++} -std=c++17 -O2 -Isrc -o $T/rans_emu scripts/rans_warp_emu.cpp 2>$T/emu.err; then
  $T/rans_emu $F/conf/*.aet 2>/dev/null || true
else printf 'head_rans_warp_emu\tfail\tbuild failed: %s\n' "$(head -c 150 $T/emu.err | tr '\n\t' '  ')"; fi
# the GPU open-pack decoder (k_open_cse / k_open_exc steps in src/ax_open_warp.h, host framing
# axo_parse) run on the CPU against axo_dna_decode (ADR-019)
if ${CXX:-g++} -std=c++17 -O2 -Isrc -o $T/open_emu scripts/open_warp_emu.cpp 2>$T/oemu.err; then
  $T/open_emu $F/conf/*.aet 2>/dev/null || true
else printf 'head_open_warp_emu\tfail\tbuild failed: %s\n' "$(head -c 150 $T/oemu.err | tr '\n\t' '  ')"; fi
# library round-trip through the C++ API (the CLI never exercises aceapex_compress):
# sizes across the adaptive block-size boundaries, both levels, several thread counts
if ${CXX:-g++} -std=c++17 -O2 -Isrc -o $T/api_rt scripts/api_roundtrip.cpp src/aceapex_api.cpp -lzstd -lpthread 2>$T/api.err; then
  $T/api_rt 2>/dev/null || true
else printf 'head_api_roundtrip\tfail\tbuild failed: %s\n' "$(head -c 150 $T/api.err | tr '\n\t' '  ')"; fi
# library calls from several threads at once (per-call state is thread-local since 2.2.0)
if ${CXX:-g++} -std=c++17 -O2 -Isrc -o $T/api_cc scripts/api_concurrent.cpp src/aceapex_api.cpp -lzstd -lpthread 2>$T/apic.err; then
  $T/api_cc 2>/dev/null || true
else printf 'head_api_concurrent\tfail\tbuild failed: %s\n' "$(head -c 150 $T/apic.err | tr '\n\t' '  ')"; fi
# thread budget: with threads=1 compress, decompress and region start no thread (2.2.1)
if ${CXX:-g++} -std=c++17 -O2 -DACEAPEX_ENV_TUNING -Isrc -o $T/api_th scripts/api_threads.cpp -lzstd -lpthread 2>$T/apit.err; then
  $T/api_th 2>/dev/null || true
else printf 'head_enc_threads\tfail\tbuild failed: %s\n' "$(head -c 150 $T/apit.err | tr '\n\t' '  ')"; fi
# the GPU library's XXH3 split (src/ax_xxh3.h: parallel block terms + scramble chain) against XXH3_64bits
if ${CXX:-g++} -std=c++17 -O2 -Isrc -o $T/xxh3_split_emu scripts/xxh3_split_emu.cpp 2>$T/xse.err; then
  $T/xxh3_split_emu 2>/dev/null || true
else printf 'head_gpu_xxh3_emu\tfail\tbuild failed: %s\n' "$(head -c 150 $T/xse.err | tr '\n\t' '  ')"; fi
# the GPU library's plan (src/aceapex_gpu_plan.h) executed job by job on the CPU: full, ranges, mutations
if ${CXX:-g++} -std=c++17 -O2 -DACEAPEX_ENV_TUNING -Isrc -o $T/gpu_plan_emu scripts/gpu_plan_emu.cpp src/aceapex_api.cpp -lzstd -lpthread 2>$T/gpe.err; then
  $T/gpu_plan_emu 2>/dev/null || true
else printf 'head_gpu_plan_emu\tfail\tbuild failed: %s\n' "$(head -c 150 $T/gpe.err | tr '\n\t' '  ')"; printf 'head_gpu_flip_emu\tfail\tbuild failed\n'; printf 'head_gpu_zstd_validate\tfail\tbuild failed\n'; fi
# the GPU C ABI's host part (src/aceapex_gpu_abi.cpp): flags, last error, version - no CUDA needed
# head_gpu_plan_empty (+ control): the empty archive and its mutants - CPU library and GPU plan accept / refuse alike (rule 16, 2.9.2)
for v in "" "-DAX_GPU_EMPTY_NO_ACCEPT"; do n=head_gpu_plan_empty; [ -n "$v" ] && n=head_gpu_plan_empty_control
  if ${CXX:-g++} -std=c++17 -O2 $v -Isrc -o $T/gpu_plan_empty scripts/gpu_plan_empty.cpp src/aceapex_api.cpp -lzstd -lpthread 2>$T/gpm.err; then
    $T/gpu_plan_empty 2>/dev/null || printf '%s\tfail\trun failed\n' $n
  else printf '%s\tfail\tbuild failed: %s\n' $n "$(head -c 150 $T/gpm.err | tr '\n\t' '  ')"; fi; done
# head_xxh_dispatch (+ control): XXH3 with the AVX2 kernel chosen at run time gives xxHash's default values (2.9.3, XXHD-293)
for v in "" "-DAX_XXH_BAD_AVX2"; do n=head_xxh_dispatch; [ -n "$v" ] && n=head_xxh_dispatch_control
  if ${CC:-gcc} -std=c99 -O2 $v -Isrc -o $T/xxh_dispatch scripts/xxh_dispatch_test.c 2>$T/xxd.err; then $T/xxh_dispatch || true
  else printf '%s\tfail\tbuild failed: %s\n' $n "$(head -c 150 $T/xxd.err | tr '\n\t' '  ')"; fi; done
if ${CC:-gcc} -std=c99 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -DAX_XXH_RV_TEST -Isrc -o $T/xxh_rv scripts/xxh_dispatch_test.c 2>$T/xxd.err; then o=$($T/xxh_rv 2>&1) && echo "$o" || printf 'head_xxh_rv\tfail\t%s\n' "$(echo "$o" | grep -m1 'ERROR\|runtime error\|head_' | head -c 200 | tr '\t' ' ')"
else printf 'head_xxh_rv\tfail\tbuild failed: %s\n' "$(head -c 150 $T/xxd.err | tr '\n\t' '  ')"; fi
# head_c99_xxh (+ control): axdec checks the archive's XXH3 by default - no silent wrong output, same result as the C++ verified decode (2.9.2)
bash scripts/c99_xxh_test.sh . 2>/dev/null || true
# head_fastq_roundtrip, head_fastq_reject (+ control): the FASTQ record-block profile, header version 6 (FQPROF-1)
for v in "" "-DAX_FASTQ_NO_CHECKSUM"; do n=head_fastq_roundtrip; [ -n "$v" ] && n=head_fastq_reject_control
  if ${CXX:-g++} -std=c++17 -O2 $v -Isrc -o $T/fq_test scripts/fastq_profile_test.cpp src/aceapex_api.cpp -lzstd -lpthread 2>$T/fq.err; then
    mkdir -p $T/fq; if [ -z "$v" ]; then timeout 600 $T/fq_test $T/fq 2>/dev/null || true; else timeout 600 $T/fq_test 2>/dev/null || true; fi
  else printf '%s\tfail\tbuild failed: %s\n' $n "$(head -c 150 $T/fq.err | tr '\n\t' '  ')"; fi; done
# head_fastq_c99: the C99 decoder reads the FASTQ profile (FQPROF-1 gate 5) - the archives the C++ claim wrote
if ${CC:-gcc} -std=c99 -O2 -Ic -o $T/fq_c99 scripts/fastq_c99_test.c c/aceapex_decode.c -lzstd 2>$T/fqc.err; then
  timeout 600 $T/fq_c99 $T/fq reads2M one longread crlf plusname noplus nofinallf emptyseq text onebyte 2>/dev/null || true
else printf 'head_fastq_c99\tfail\tbuild failed: %s\n' "$(head -c 150 $T/fqc.err | tr '\n\t' '  ')"; fi
# head_fastq_cli (+ control): the CLI built by make reads its own FASTQ archives (2.11 candidate gate, REL211-1: until then
# `aceapex d --in <v6> --out <file>` refused them, "Unsupported format version 6"). verify/repro/fastq_cli/reads.aet (2 blocks)
# and every archive head_fastq_roundtrip wrote: d to a file == the original; reads.fq through c --profile fastq and d == reads.fq;
# d --out - (stream) and r (a region across the block boundary) == the original. Control: one flipped byte in the last frame
# of reads.aet - d must exit non-zero and leave no output file.
if [ -x ./aceapex ]; then R=verify/repro/fastq_cli; fqn=0; fqbad=""
  fqn=$((fqn+1)); env -i PATH="$PATH" ./aceapex d --in $R/reads.aet --out $T/fqcli_r.out >/dev/null 2>&1 && cmp -s $T/fqcli_r.out $R/reads.fq || fqbad="$fqbad d:reads"
  # c then d (not the bytes of reads.aet: zstd frames differ between libzstd versions, CLAUDE.md 1; reads.aet is libzstd 1.4.8)
  fqn=$((fqn+1)); env -i PATH="$PATH" ./aceapex c --in $R/reads.fq --out $T/fqcli_c.aet --profile fastq --threads 2 >/dev/null 2>&1 && [ "$(od -An -tu4 -j8 -N4 $T/fqcli_c.aet | tr -d ' ')" = 6 ] \
    && env -i PATH="$PATH" ./aceapex d --in $T/fqcli_c.aet --out $T/fqcli_cd.out >/dev/null 2>&1 && cmp -s $T/fqcli_cd.out $R/reads.fq || fqbad="$fqbad c:reads"
  fqn=$((fqn+1)); env -i PATH="$PATH" ./aceapex d --in $R/reads.aet --out - 2>/dev/null | cmp -s - $R/reads.fq || fqbad="$fqbad stream:reads"
  fqn=$((fqn+1)); tail -c +30001 $R/reads.fq | head -c 8000 > $T/fqcli_g.ref
  env -i PATH="$PATH" ./aceapex r --in $R/reads.aet --out $T/fqcli_g.out --region 30000 8000 >/dev/null 2>&1 && cmp -s $T/fqcli_g.out $T/fqcli_g.ref || fqbad="$fqbad region:reads"
  for a in $T/fq/fq_*.aet; do fqn=$((fqn+1)); b=${a%.aet}
    env -i PATH="$PATH" ./aceapex d --in $a --out $T/fqcli_x.out >/dev/null 2>&1 && cmp -s $T/fqcli_x.out $b.raw || fqbad="$fqbad d:$(basename $b)"; done
  [ $fqn -ge 14 ] && [ -z "$fqbad" ] && printf 'head_fastq_cli\tpass\t%d/%d: d to a file on verify/repro/fastq_cli/reads.aet and the %d archives of head_fastq_roundtrip == originals; c --profile fastq then d == reads.fq (version 6); d --out - and a region across the block boundary == the original\n' $fqn $fqn $((fqn-4)) \
    || printf 'head_fastq_cli\tfail\t%d checks, failed:%s\n' $fqn "$fqbad"
  cp $R/reads.aet $T/fqcli_flip.aet; z=$(stat -c%s $T/fqcli_flip.aet); printf '\x5a' | dd of=$T/fqcli_flip.aet bs=1 seek=$((z-10)) conv=notrunc 2>/dev/null
  if env -i PATH="$PATH" ./aceapex d --in $T/fqcli_flip.aet --out $T/fqcli_f.out >/dev/null 2>&1; then fr=fail; m="exit 0 on a flipped archive"
  elif [ -e $T/fqcli_f.out ]; then fr=fail; m="refused but left an output file"; else fr=pass; m="refused (exit non-zero), no output file"; fi
  printf 'head_fastq_cli_control\t%s\tone flipped byte in the last frame of reads.aet: %s\n' $fr "$m"
else printf 'head_fastq_cli\tfail\t./aceapex missing (built by make in the judge)\nhead_fastq_cli_control\tfail\t./aceapex missing\n'; fi
# head_ra_profile (+ control): aceapex_compress_ra - the default profile with 64 KiB blocks, same format, default bytes untouched
# (2.10, ARCH-GPU-1C); head_ra_c99: the C99 decoder (axdec above) reads those archives byte for byte
for v in "" "-DAX_RA_LEAK" "-DAX_BSUM_NO_RULE"; do case "$v" in "") n=head_ra_profile;; *LEAK) n=head_ra_profile_control;; *) n=head_bsum_small_blocks_control;; esac
  if ${CXX:-g++} -std=c++17 -O2 -DACEAPEX_ENV_TUNING $v -Isrc -o $T/ra_test scripts/ra_profile_test.cpp src/aceapex_api.cpp -lzstd -lpthread 2>$T/ra.err; then
    mkdir -p $T/ra; $T/ra_test $T/ra 2>/dev/null || true
  else printf '%s\tfail\tbuild failed: %s\n' $n "$(head -c 150 $T/ra.err | tr '\n\t' '  ')"; fi; done
ok=0; for k in dna txt dna-gpu txt-gpu; do env -i PATH="$PATH" $T/axdec $T/ra/ra_$k.aet $T/ra/ra_$k.out >/dev/null 2>&1 && cmp -s $T/ra/ra_$k.out $T/ra/ra_$k.raw && ok=$((ok+1)); done
[ $ok = 4 ] && r=pass || r=fail; printf 'head_ra_c99\t%s\tC99 axdec (XXH3 checked) restores %d/4 aceapex_compress_ra and _ra_gpu archives (DNA, text, 64 KiB blocks) byte for byte\n' "$r" $ok
# head_bsum_roundtrip, head_bsum_reject (+ 2 controls), the same for C99: the block digest trailer of --ra / --ra-gpu archives (BLOCKSUM-1,
# FORMAT_ACEPX2 5.1; verify/repro/bsum/bsum_test.cpp). The C99 run reads the archives the C++ run wrote
mkdir -p $T/bsum
for v in "" "-DAXBS_NO_DIGEST" "-DAXBS_SEAL_IN_REGION" "-DAXBS_MAGIC_ONLY" "-DAX_REGION_FRAME_SUMS"; do case "$v" in "") n="head_region_frame_sum head_bsum_roundtrip head_bsum_reject head_bsum_local head_bsum_magic";; *MAGIC_ONLY) n=head_bsum_magic_control;; *SUMS) n=head_region_frame_sum_control;; *DIGEST) n=head_bsum_reject_control;; *) n=head_bsum_local_control;; esac
  if ${CXX:-g++} -std=c++17 -O2 $v -Isrc -o $T/bs_t verify/repro/bsum/bsum_test.cpp src/aceapex_api.cpp -lzstd -lpthread 2>$T/bs.err; then timeout 600 $T/bs_t $T/bsum 2>/dev/null || true
  else for k in $n; do printf '%s\tfail\tbuild failed: %s\n' $k "$(head -c 150 $T/bs.err | tr '\n\t' '  ')"; done; fi; done
for v in "" "-DAXBS_NO_DIGEST" "-DAXBS_SEAL_IN_REGION" "-DAXBS_MAGIC_ONLY" "-DAX_REGION_FRAME_SUMS"; do case "$v" in "") n="head_region_frame_sum_c99 head_bsum_roundtrip_c99 head_bsum_reject_c99 head_bsum_local_c99 head_bsum_magic_c99";; *MAGIC_ONLY) n=head_bsum_magic_c99_control;; *SUMS) n=head_region_frame_sum_c99_control;; *DIGEST) n=head_bsum_reject_c99_control;; *) n=head_bsum_local_c99_control;; esac
  if ${CC:-gcc} -std=c99 -O2 $v -Ic -c c/aceapex_decode.c -o $T/bs_d.o 2>$T/bs.err && ${CXX:-g++} -std=c++17 -O2 $v -DBS_C99 -Ic -o $T/bs_c verify/repro/bsum/bsum_test.cpp $T/bs_d.o -lzstd 2>>$T/bs.err; then timeout 600 $T/bs_c $T/bsum 2>/dev/null || true
  else for k in $n; do printf '%s\tfail\tbuild failed: %s\n' $k "$(head -c 150 $T/bs.err | tr '\n\t' '  ')"; done; fi; done
# head_bsum_magic_python (+ control): the stored input (one bit of the data and one of the trailer's magic changed) through the Python reader; the control reads
# it with a C99 library that knows a trailer by its magic alone and must get bytes
bm=""; for v in "" "-DAXBS_MAGIC_ONLY"; do ${CC:-gcc} -std=c99 -O2 -fPIC -shared $v -Ic -o $T/bs_m.so c/aceapex_decode.c -lzstd 2>/dev/null
  bm="$bm $(ACEAPEX_DECODE_SO=$T/bs_m.so PYTHONPATH=python python3 -c "
import aceapex
try: print('bytes' if len(aceapex.open(open('verify/repro/bsum/magic_flip.aet','rb').read()).read(0,20000))==20000 else 'short')
except Exception: print('refused')" 2>/dev/null || echo error)"; done
[ "$bm" = " refused bytes" ] && r=pass || r=fail
printf 'head_bsum_magic_python\t%s\tmagic_flip.aet through the Python reader, the rule of FORMAT_ACEPX2 5.1 and the magic alone (control):%s\n' "$r" "$bm"
# head_bsum_gpu_plan: the trailer in the GPU library's plan and the lane functions of its kernels, on the CPU
if ${CXX:-g++} -std=c++17 -O2 -Isrc -o $T/bs_p verify/repro/bsum/bsum_plan_test.cpp -lzstd 2>$T/bs.err; then $T/bs_p $T/bsum 2>/dev/null || true
else printf 'head_bsum_gpu_plan\tfail\tbuild failed: %s\n' "$(head -c 150 $T/bs.err | tr '\n\t' '  ')"; fi
# head_zstd_checksum (+ control): the writer's zstd frames carry their content checksum - a damaged literal/offset frame is refused
# by aceapex_decompress without XXH3, levels 11-14, text and DNA (2.10, ZCHKD-210); control = the 2.9 frames, silent damage
for v in "" "-DAX_ZSTD_NO_CHECKSUM"; do n=head_zstd_checksum; [ -n "$v" ] && n=head_zstd_checksum_control
  if ${CXX:-g++} -std=c++17 -O2 $v -Isrc -o $T/zstd_checksum scripts/zstd_checksum_test.cpp src/aceapex_api.cpp -lzstd -lpthread 2>$T/zck.err; then
    $T/zstd_checksum 2>/dev/null || true
  else printf '%s\tfail\tbuild failed: %s\n' $n "$(head -c 150 $T/zck.err | tr '\n\t' '  ')"; fi; done
# head_perfguard_speed (+ control): a declared decode slowdown passes the performance guard only up to its declared percent (ZCHKD-SPEED-1)
python3 scripts/perfguard_speed_claim.py 2>/dev/null || printf 'head_perfguard_speed\tfail\trun failed\n'
# head_gpu_isolate (+ 2 controls): aceapex_gpu_decompress_isolated with a stand-in worker on the CPU - a hung, crashed or
# lying worker never makes the call wait past its deadline nor gives wrong bytes (GPUSAFE-2, 2.10)
if ${CXX:-g++} -std=c++17 -O2 -Isrc -c src/aceapex_api.cpp -o $T/api_iso.o 2>$T/iso.err \
   && ${CXX:-g++} -std=c++17 -O2 -Isrc -o $T/gpu_mock scripts/gpu_worker_mock.cpp $T/api_iso.o -lzstd -lpthread 2>>$T/iso.err; then
  for v in "" "-DAX_ISO_TRUST" "-DAX_ISO_NO_TIMEOUT"; do n=head_gpu_isolate; [ "$v" = -DAX_ISO_TRUST ] && n=head_gpu_isolate_control_trust
    [ "$v" = -DAX_ISO_NO_TIMEOUT ] && n=head_gpu_isolate_control_timeout
    if ${CXX:-g++} -std=c++17 -O2 $v -Isrc -o $T/gpu_iso scripts/gpu_isolate_test.cpp src/aceapex_gpu_isolate.cpp $T/api_iso.o -lzstd -lpthread 2>$T/iso2.err; then
      mkdir -p $T/iso_s; timeout 120 $T/gpu_iso $T/gpu_mock $T/iso_s 2>/dev/null || [ $? != 124 ] || printf '%s\tfail\tthe claim itself hung (120 s)\n' $n
    else printf '%s\tfail\tbuild failed: %s\n' $n "$(head -c 150 $T/iso2.err | tr '\n\t' '  ')"; fi; done
else for n in head_gpu_isolate head_gpu_isolate_control_trust head_gpu_isolate_control_timeout; do
  printf '%s\tfail\tbuild failed: %s\n' $n "$(head -c 150 $T/iso.err | tr '\n\t' '  ')"; done; fi
if ${CXX:-g++} -std=c++17 -O2 -Isrc -o $T/gpu_abi_test scripts/gpu_abi_test.cpp src/aceapex_gpu_abi.cpp 2>$T/gab.err; then
  $T/gpu_abi_test 2>/dev/null || true
else printf 'head_gpu_abi\tfail\tbuild failed: %s\n' "$(head -c 150 $T/gab.err | tr '\n\t' '  ')"; fi
# lzbench #357 (2.6.1): a corrupt DNA literal chunk comes back as ACEAPEX_ERR_DATA, not as orig_size with wrong bytes
if ${CXX:-g++} -std=c++17 -O2 -Isrc -o $T/dna_err_test scripts/dna_err_test.cpp src/aceapex_api.cpp -lzstd -lpthread 2>$T/dna.err; then
  $T/dna_err_test 2>/dev/null || true
else printf 'head_dna_err\tfail\tbuild failed: %s\n' "$(head -c 150 $T/dna.err | tr '\n\t' '  ')"; fi
# lzbench #357 (2.6.1): the decoder keeps to its thread budget (peak threads alive <= threads, pthread_create wrapped)
if ${CXX:-g++} -std=c++17 -O2 -Isrc -o $T/dec_budget_test scripts/dec_budget_test.cpp src/aceapex_api.cpp -Wl,--wrap=pthread_create -lzstd -lpthread 2>$T/dbt.err; then
  $T/dec_budget_test 2>/dev/null || true
else printf 'head_dec_budget\tfail\tbuild failed: %s\n' "$(head -c 150 $T/dbt.err | tr '\n\t' '  ')"; fi
# 2.6.2: the level that picks the literal layout is per call - levels 2 and 4 compressed at once in two threads give each
# level's own bytes (a global level variable fails it: 12 of 28 archives wrong)
if ${CXX:-g++} -std=c++17 -O2 -Isrc -o $T/level_tls_test scripts/level_tls_test.cpp src/aceapex_api.cpp -lzstd -lpthread 2>$T/ltt.err; then
  $T/level_tls_test 2>/dev/null || true
else printf 'head_level_tls\tfail\tbuild failed: %s\n' "$(head -c 150 $T/ltt.err | tr '\n\t' '  ')"; fi
# 2.6.2: the fast streaming decoder does not size buffers from a corrupt header (nb = UINT32_MAX) or block table (2^59 B);
# inputs in verify/repro/fast_stream_alloc/, built byte for byte by the test; v2.6.1 and c3154b2 fail it (32 GiB, 2^59 B)
if ${CXX:-g++} -std=c++17 -O2 -Isrc -o $T/fsa_test scripts/fast_stream_alloc_test.cpp src/aceapex_api.cpp -lzstd -lpthread 2>$T/fsa.err; then
  $T/fsa_test 2>/dev/null || true
else printf 'head_fast_stream_alloc\tfail\tbuild failed: %s\n' "$(head -c 150 $T/fsa.err | tr '\n\t' '  ')"; fi
# 2.6.2: aceapex_decompress_mt's header check sums the four u64 stream sizes without the total wrapping past src_size;
# built under ASan+UBSan - the fix returns ACEAPEX_ERR_DATA, <= 2.6.1 reads out of bounds in fse_stream_size
HSO_SAN="-O1 -g -std=c++17 -fsanitize=address,undefined -fno-sanitize-recover=all"
if ${CXX:-g++} $HSO_SAN -Isrc -o $T/hso_test scripts/hdr_sum_overflow_test.cpp src/aceapex_api.cpp -lzstd -lpthread 2>$T/hso.err; then
  ASAN_OPTIONS=allocator_may_return_null=1 $T/hso_test 2>/dev/null || printf 'head_hdr_sum_overflow\tfail\taborted or non-zero (see ASan)\n'
else printf 'head_hdr_sum_overflow\tfail\tbuild failed: %s\n' "$(head -c 150 $T/hso.err | tr '\n\t' '  ')"; fi
# 2.6.2: the streaming decoder of the default profile does not size worker buffers from block_size (0x80040000 in a
# one-block text and DNA archive); v2.6.1 (DNA) and 47f2386 fail it (2 147 745 856 B requested)
if ${CXX:-g++} -std=c++17 -O2 -Isrc -o $T/sat_test scripts/stream_alloc_test.cpp src/aceapex_api.cpp -lzstd -lpthread 2>$T/sat.err; then
  $T/sat_test 2>/dev/null || true
else printf 'head_stream_alloc\tfail\tbuild failed: %s\n' "$(head -c 150 $T/sat.err | tr '\n\t' '  ')"; fi
# 2.6.3: an allocation refused inside any public function (malloc / operator new, on the caller's or a worker thread,
# one refusal at k or all from k) gives ACEAPEX_ERR_MEMORY, no abort, no leak; v2.6.2 aborts (std::terminate) or leaks
# (verify/repro/alloc_fail/; the 32-bit lzbench abort of 20.11). glibc only: the test replaces malloc over __libc_malloc
if ${CXX:-g++} -std=c++17 -O2 -Isrc -o $T/af_test verify/repro/alloc_fail/alloc_fail_test.cpp src/aceapex_api.cpp -lzstd -lpthread 2>$T/af.err; then
  $T/af_test 2>/dev/null; rc=$?; [ $rc -gt 1 ] && printf 'head_alloc_fail\tfail\taborted (exit %s)\n' "$rc"
else printf 'head_alloc_fail\tfail\tbuild failed: %s\n' "$(head -c 150 $T/af.err | tr '\n\t' '  ')"; fi
# head_region_alloc, head_region_alloc_bound (+ a control each): the buffers of a C++ region read stay with the thread, up to a limit (REGION-ALLOC-1)
for v in "" "-DAX_KEEP_NONE" "-DAX_KEEP_ALL"; do case "$v" in "") n="head_region_alloc head_region_alloc_bound";; *NONE) n=head_region_alloc_control;; *) n=head_region_alloc_bound_control;; esac
  if ${CXX:-g++} -std=c++17 -O2 -DACEAPEX_ENV_TUNING $v -Isrc -o $T/ra_t verify/repro/region_alloc/region_alloc_test.cpp -lzstd -lpthread 2>$T/ra.err; then timeout 600 $T/ra_t 2>/dev/null || true
  else for k in $n; do printf '%s\tfail\tbuild failed: %s\n' $k "$(head -c 150 $T/ra.err | tr '\n\t' '  ')"; done; fi; done
# head_ranges_local (+ control), head_ranges_local_c99: a damaged block refuses the ranges of a batch that need it and no other (RANGES-1); the C99 run reads
# the archives the C++ run wrote
mkdir -p $T/rl
for v in "" "-DAX_RANGES_GROUP"; do n=head_ranges_local; [ -n "$v" ] && n=head_ranges_local_control
  if ${CXX:-g++} -std=c++17 -O2 -DACEAPEX_ENV_TUNING $v -Isrc -o $T/rl_t verify/repro/ranges_local/ranges_local_test.cpp src/aceapex_api.cpp -lzstd -lpthread 2>$T/rl.err; then timeout 900 $T/rl_t $T/rl 2>/dev/null || true
  else printf '%s\tfail\tbuild failed: %s\n' $n "$(head -c 150 $T/rl.err | tr '\n\t' '  ')"; fi; done
if ${CC:-gcc} -std=c99 -O2 -Ic -c c/aceapex_decode.c -o $T/rl_d.o 2>$T/rl.err && ${CXX:-g++} -std=c++17 -O2 -DRL_C99 -Ic -o $T/rl_c verify/repro/ranges_local/ranges_local_test.cpp $T/rl_d.o -lzstd 2>>$T/rl.err; then timeout 900 $T/rl_c $T/rl 2>/dev/null || true
else printf 'head_ranges_local_c99\tfail\tbuild failed: %s\n' "$(head -c 150 $T/rl.err | tr '\n\t' '  ')"; fi
# 2.6.4: the C99 decoder (c/ = python/csrc) on the six archives of verify/repro/c99_alloc (AUDIT_ALLOC_262 #1, #3, #4,
# #5 and the slice wrap found by fuzz_c99): every entry point refuses, no allocation above 64 MiB (malloc / calloc /
# realloc wrapped), no read past the archive (ASan+UBSan). v2.6.3: 64 MiB .. 32 GiB requested, heap-buffer-overflow
C99_SAN="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all"
if ${CC:-gcc} -std=c99 $C99_SAN -Ic -o $T/c99a_test verify/repro/c99_alloc/c99_alloc_test.c c/aceapex_decode.c \
     -Wl,--wrap=malloc -Wl,--wrap=calloc -Wl,--wrap=realloc -lzstd -lm 2>$T/c99a.err; then
  ao=$(ASAN_OPTIONS=allocator_may_return_null=1 $T/c99a_test verify/repro/c99_alloc 2>$T/c99a.log); rc=$?
  echo "$ao" | grep '^head_c99_alloc' || printf 'head_c99_alloc\tfail\taborted (exit %s): %s\n' "$rc" "$(grep -m1 -E 'ERROR|runtime error' $T/c99a.log | head -c 200)"
else printf 'head_c99_alloc\tfail\tbuild failed: %s\n' "$(head -c 150 $T/c99a.err | tr '\n\t' '  ')"; fi
# head_c99_ranges_stale (+ control): the C99 one-shot ranges after a block that fails to decode - a later range of the block
# cached before it is decoded again (until 2.11.0: success with other bytes; verify/repro/c99_ranges_stale). The C++ library too
RS=verify/repro/c99_ranges_stale
if ${CC:-gcc} -std=c99 $C99_SAN -Ic -o $T/rs_c $RS/c99_ranges_stale_test.c c/aceapex_decode.c -lzstd -lm 2>$T/rs.err \
   && ${CC:-gcc} -std=c99 -O2 -DAX_C99_STALE_BLOCK -Ic -o $T/rs_old $RS/c99_ranges_stale_test.c c/aceapex_decode.c -lzstd -lm 2>>$T/rs.err \
   && cp $RS/c99_ranges_stale_test.c $T/rs_test.cpp && ${CXX:-g++} -std=c++17 -O2 -DRS_CPP -Isrc -o $T/rs_cpp $T/rs_test.cpp src/aceapex_api.cpp -lzstd -lpthread 2>>$T/rs.err; then
  rc1=0; o1=$($T/rs_c $RS 2>$T/rs.log) || rc1=$?; rc2=0; o2=$($T/rs_cpp $RS 2>>$T/rs.log) || rc2=$?
  if [ $rc1 = 0 ] && [ $rc2 = 0 ]; then printf 'head_c99_ranges_stale\tpass\tthree archives (versions 2, 3, 6), one damaged byte in block 1, ranges A (block 0), B (into block 1), C (block 0): C99 one-shot and handle - A right, B refused, C right; C++ library - B refused, no success with other bytes (%s; %s)\n' "$o1" "$o2"
  else printf 'head_c99_ranges_stale\tfail\tC99 rc %d (%s), C++ rc %d (%s) %s\n' $rc1 "$o1" $rc2 "$o2" "$(grep -m1 -E 'ERROR|runtime error' $T/rs.log | head -c 150)"; fi
  $T/rs_old $RS 2>/dev/null || true
else printf 'head_c99_ranges_stale\tfail\tbuild failed: %s\nhead_c99_ranges_stale_control\tfail\tbuild failed\n' "$(head -c 150 $T/rs.err | tr '\n\t' '  ')"; fi
# 2.6.4: fuzz/fuzz_c99.c (every C99 entry point) without libFuzzer: 20 s of mutants of the conformance fixtures up to
# 120 KB and the repro archives under ASan+UBSan, allocations above 128 MiB abort; v2.6.3 aborts on the seeds alone
FZ_SEEDS=$(find verify/fixtures/conf -name '*.aet' -size -120k | sort; ls verify/repro/c99_alloc/*.aet verify/repro/zstd_legacy/*.aet verify/repro/tiny_alloc/*.aet)
if ${CC:-gcc} -std=c99 $C99_SAN -Ic -c -o $T/fz_dec.o c/aceapex_decode.c 2>$T/fz.err \
   && ${CC:-gcc} -std=c99 $C99_SAN -Ic -c -o $T/fz_c99.o fuzz/fuzz_c99.c 2>>$T/fz.err \
   && ${CXX:-g++} -std=c++17 $C99_SAN -o $T/fz_c99 fuzz/standalone.cpp $T/fz_c99.o $T/fz_dec.o -lzstd -lm 2>>$T/fz.err; then
  fo=$(ASAN_OPTIONS=max_allocation_size_mb=128:allocator_may_return_null=0 $T/fz_c99 20 $FZ_SEEDS 2>$T/fz.log); rc=$?
  if [ $rc -eq 0 ] && echo "$fo" | grep -q 'no abort'; then printf 'head_c99_fuzz\tpass\tfuzz_c99 (all C99 entry points, ASan+UBSan, 128 MiB allocation cap): %s\n' "${fo#standalone: }"
  else printf 'head_c99_fuzz\tfail\texit %s: %s\n' "$rc" "$(grep -m1 -E 'ERROR|runtime error' $T/fz.log | head -c 200)"; fi
else printf 'head_c99_fuzz\tfail\tbuild failed: %s\n' "$(head -c 150 $T/fz.err | tr '\n\t' '  ')"; fi
# 2.6.4: python/tests/fuzz_python.py - the Python package over a fresh .so, 20 s of mutants of the same seeds, address
# space 2 GiB: only DecodeError other than "out of memory" may come out; v2.6.3 dies with SIGSEGV on the repro archives
if ${CC:-gcc} -std=c99 -O2 -fPIC -shared -Ic -o $T/libfz_decode.so c/aceapex_decode.c -lzstd 2>$T/pyfz.err; then
  po=$(FUZZ_LAST=$T/pyfz_last.aet ACEAPEX_DECODE_SO=$T/libfz_decode.so PYTHONPATH=python python3 python/tests/fuzz_python.py 20 $FZ_SEEDS 2>/dev/null); rc=$?
  if [ $rc -eq 0 ] || [ $rc -eq 1 ]; then echo "$po" | grep '^head_python_fuzz' || printf 'head_python_fuzz\tfail\tno result line (exit %s)\n' "$rc"
  else printf 'head_python_fuzz\tfail\tinterpreter died (exit %s), input kept while running: %s B\n' "$rc" "$(stat -c%s $T/pyfz_last.aet 2>/dev/null)"; fi
else printf 'head_python_fuzz\tfail\tbuild failed: %s\n' "$(head -c 150 $T/pyfz.err | tr '\n\t' '  ')"; fi
# 2.6.4 step 2: the C++ library and CLI on the 11 archives of verify/repro/c99_alloc + cpp_alloc (AUDIT_ALLOC_262 #1-#10,
# #13, the legacy literal table, the 4-part layout of 0 bytes, slices past a window): every call in a child process, no
# signal, no allocation above 64 MiB (malloc and kin replaced over glibc), and again under ASan+UBSan. v2.6.3: 36 / 33
# of 90 calls fail (requests of 1 GiB .. 64 GiB, SIGSEGV, SIGFPE, std::terminate, heap-buffer-overflow)
if ${CXX:-g++} -std=c++17 -O1 -g -Isrc -o $T/cpa_test verify/repro/cpp_alloc/cpp_alloc_test.cpp -lzstd -lpthread 2>$T/cpa.err; then
  mkdir -p $T/cpa; co=$($T/cpa_test verify/repro verify/fixtures/conf $T/cpa 2>/dev/null)
  echo "$co" | grep '^head_cpp_alloc' || printf 'head_cpp_alloc\tfail\tno result line\n'
else printf 'head_cpp_alloc\tfail\tbuild failed: %s\n' "$(head -c 150 $T/cpa.err | tr '\n\t' '  ')"; fi
if ${CXX:-g++} -std=c++17 $C99_SAN -DCA_SAN -Isrc -o $T/cpas_test verify/repro/cpp_alloc/cpp_alloc_test.cpp -lzstd -lpthread 2>$T/cpas.err; then
  mkdir -p $T/cpas; co=$(ASAN_OPTIONS=allocator_may_return_null=1:max_allocation_size_mb=64 $T/cpas_test verify/repro verify/fixtures/conf $T/cpas 2>/dev/null)
  echo "$co" | grep '^head_cpp_alloc_san' || printf 'head_cpp_alloc_san\tfail\tno result line\n'
else printf 'head_cpp_alloc_san\tfail\tbuild failed: %s\n' "$(head -c 150 $T/cpas.err | tr '\n\t' '  ')"; fi
# 2.7.1 LZ-TINY-1: verify/repro/tiny_alloc - 284 B - 6.5 KB archives whose orig grows through 100 blocks of 64 MiB
# (v2.7.0: 268 MiB - 6.7 GB asked for before a byte was decoded, Python decompress() took 6.5 GB of RSS, CLI d wrote 6.7 GB).
# head_lz_tiny_alloc: the C99 decoder (malloc wrapped) and the C++ library + CLI (every call in a child, malloc replaced):
# no request above 65 MiB on 5 archives (check), and the opt-in ACEAPEX_LZ_MEM_LIMIT refuses t_claim at 16M and the
# open-mode chunk of t_litrans (no bound by bytes exists) at 65M. Negative controls, each must FAIL or the gate is
# blind: both decoders built with -DAX_TINY_NO_CHECK (no bound by bytes), and t_litrans at 65M without the variable.
# head_lz_tiny_python: the package on the same archives, fresh interpreters, peak RSS < 256 MiB (control: the 2.7.0
# zero-fill of the claim must exceed 1 GiB), decompress(max_size=) refuses first.
TA=verify/repro/tiny_alloc; ta=""; taf=0
for m in check control; do D=; [ $m = control ] && D=-DAX_TINY_NO_CHECK
  if ${CC:-gcc} -std=c99 -O1 $D -Ic -o $T/ta_c99_$m $TA/tiny_alloc_c99.c c/aceapex_decode.c -Wl,--wrap=malloc -Wl,--wrap=calloc -Wl,--wrap=realloc -lzstd -lm 2>$T/ta.err \
     && ${CXX:-g++} -std=c++17 -O1 $D -Isrc -o $T/ta_cpp_$m $TA/tiny_alloc_cpp.cpp -lzstd -lpthread 2>>$T/ta.err; then
    mkdir -p $T/ta_$m
    a=$($T/ta_c99_$m check $TA c99 2>/dev/null | cut -f2); b=$($T/ta_cpp_$m check verify/repro $T/ta_$m cpp 2>/dev/null | cut -f2)
    if [ $m = check ]; then
      c=$(ACEAPEX_LZ_MEM_LIMIT=16M $T/ta_c99_$m limit16 $TA c 2>/dev/null | cut -f2); d=$(ACEAPEX_LZ_MEM_LIMIT=65M $T/ta_c99_$m limit65 $TA c 2>/dev/null | cut -f2)
      e=$(ACEAPEX_LZ_MEM_LIMIT=16M $T/ta_cpp_$m limit16 verify/repro $T/ta_$m c 2>/dev/null | cut -f2); f=$(ACEAPEX_LZ_MEM_LIMIT=65M $T/ta_cpp_$m limit65 verify/repro $T/ta_$m c 2>/dev/null | cut -f2)
      g=$(env -u ACEAPEX_LZ_MEM_LIMIT $T/ta_c99_$m limit65 $TA c 2>/dev/null | cut -f2); h=$(env -u ACEAPEX_LZ_MEM_LIMIT $T/ta_cpp_$m limit65 verify/repro $T/ta_$m c 2>/dev/null | cut -f2)
      ta="$ta check: C99 $a, C++ $b; limit 16M: C99 $c, C++ $e; limit 65M: C99 $d, C++ $f; control t_litrans without the limit (must fail): C99 $g, C++ $h"
      [ "$a$b$c$d$e$f" = passpasspasspasspasspass ] && [ "$g" = fail ] && [ "$h" = fail ] || taf=1
    else ta="$ta | control -DAX_TINY_NO_CHECK (must fail): C99 $a, C++ $b"; [ "$a" = fail ] && [ "$b" = fail ] || taf=1; fi
  else ta="$ta | $m build failed: $(tr -cd '\11\12\40-\176' < $T/ta.err | head -c 150 | tr '\n\t' '  ')"; taf=1; fi
done
printf 'head_lz_tiny_alloc\t%s\t%s\n' "$([ $taf = 0 ] && echo pass || echo fail)" "${ta# }"
if ${CC:-gcc} -std=c99 -O2 -DACEAPEX_ENV_TUNING -fPIC -shared -Ic -o $T/libta_decode.so c/aceapex_decode.c -lzstd 2>$T/tapy.err; then
  po=$(env -u ACEAPEX_LZ_MEM_LIMIT ACEAPEX_DECODE_SO=$T/libta_decode.so PYTHONPATH=python python3 $TA/tiny_alloc_py.py $TA 2>/dev/null)
  echo "$po" | grep '^head_lz_tiny_python' || printf 'head_lz_tiny_python\tfail\tno result line\n'
else printf 'head_lz_tiny_python\tfail\tbuild failed: %s\n' "$(tr -cd '\11\12\40-\176' < $T/tapy.err | head -c 150 | tr '\n\t' '  ')"; fi
# 2.6.5 SEC-ZSTD-1: only zstd v1 frames reach libzstd (src/ax_zframe.h, copies in c/ and python/csrc/). The four
# archives of verify/repro/zstd_legacy (a v0.7 frame, a v1 frame + a v0.7 frame, a skippable + a v1 frame, one v1 frame)
# through every C++ entry point and the CLI, every C99 entry point and the Python package: with the check only zl_v1
# decodes. Negative control, the same sources with -DAX_ZFRAME_NO_CHECK on this machine's libzstd: the skippable one
# decodes, and when libzstd decodes legacy frames (Debian / Ubuntu libzstd: v0.5-v0.7) the v0.7 ones decode through the
# legacy decoder - each control must decode, or the archives do not test what they claim.
zl=""; zlf=0; ZD=verify/repro/zstd_legacy
for m in check control; do D=; [ $m = control ] && D=-DAX_ZFRAME_NO_CHECK
  if ${CXX:-g++} -std=c++17 -O1 $D -Isrc -o $T/zl_cpp_$m $ZD/zstd_legacy_test.cpp -lzstd -lpthread 2>$T/zl.err; then
    mkdir -p $T/zl_$m; r=$($T/zl_cpp_$m $ZD $T/zl_$m 2>/dev/null); zl="$zl | $(echo "$r" | cut -f1,2,3,4 | tr '\t' ' ')"; echo "$r" | grep -q "	pass	" || zlf=1
  else zl="$zl | cpp $m build failed"; zlf=1; fi
  if ${CC:-gcc} -std=c99 -O1 $D -Ic -o $T/zl_c99_$m $ZD/zstd_legacy_c99.c c/aceapex_decode.c -lzstd 2>$T/zl.err; then
    r=$($T/zl_c99_$m $ZD 2>/dev/null); zl="$zl | $(echo "$r" | cut -f1,2,3,4 | tr '\t' ' ')"; echo "$r" | grep -q "	pass	" || zlf=1
    [ $m = control ] && { echo "$r" | grep -q "decodes legacy" && LG=1 || LG=0; }
  else zl="$zl | c99 $m build failed"; zlf=1; fi
done
for m in check control; do D=; [ $m = control ] && D=-DAX_ZFRAME_NO_CHECK
  if ${CC:-gcc} -std=c99 -O2 -fPIC -shared $D -Ic -o $T/libzl_$m.so c/aceapex_decode.c -lzstd 2>$T/zl.err; then
    r=$(ACEAPEX_DECODE_SO=$T/libzl_$m.so PYTHONPATH=python python3 $ZD/zstd_legacy_py.py $ZD $m ${LG:-0} 2>/dev/null); zl="$zl | $(echo "$r" | cut -f1,2,3,4 | tr '\t' ' ')"; echo "$r" | grep -q "	pass	" || zlf=1
  else zl="$zl | py $m build failed"; zlf=1; fi
done
printf 'head_zstd_legacy_reject\t%s\t%s (control on libzstd with legacy frames: %s)\n' "$([ $zlf = 0 ] && echo pass || echo fail)" "${zl# | }" "$([ "${LG:-0}" = 1 ] && echo yes || echo no)"
# SEC-DEC-2 (27.11): a block whose tokens end before its size is an error on every C++ entry point (decompress, mt 1/2,
# region, ranges, stream) - the four archives of verify/repro/short_block, every call in a child process. Negative control
# -DAX_SHORT_BLOCK_NO_CHECK (the decoder before the fix): every call must return the full size, or the archives do not test it
sb=""; sbf=0; SBD=verify/repro/short_block
for m in check control; do D=; [ $m = control ] && D=-DAX_SHORT_BLOCK_NO_CHECK
  if ${CXX:-g++} -std=c++17 -O1 $D -Isrc -o $T/sb_$m $SBD/short_block_test.cpp -lzstd -lpthread 2>$T/sb.err; then
    r=$($T/sb_$m $SBD 2>/dev/null); sb="$sb | $(echo "$r" | cut -f2,3,4 | tr '\t' ' ')"; echo "$r" | grep -q "	pass	" || sbf=1
  else sb="$sb | $m build failed"; sbf=1; fi
done
printf 'head_short_block_reject\t%s\t%s\n' "$([ $sbf = 0 ] && echo pass || echo fail)" "${sb# | }"
# 2.6.6 (J3 of the 2.6.6 gates): a header version other than 2 (3 = the fast profile) is refused by every C++ entry point -
# verify/repro/hdr_version (gen.py: two fixtures with versions 0, 1, 4, 0xCE02), each call in a child process; the fixtures
# themselves decode. Negative control -DAX_HDR_VERSION_NO_CHECK (the library before 2.6.6): the eight decode to the fixtures' bytes
hv=""; hvf=0; HVD=verify/repro/hdr_version
for m in check control; do D=; [ $m = control ] && D=-DAX_HDR_VERSION_NO_CHECK
  if ${CXX:-g++} -std=c++17 -O1 $D -Isrc -o $T/hv_$m $HVD/hdr_version_test.cpp -lzstd -lpthread 2>$T/hv.err; then
    r=$($T/hv_$m $HVD verify/fixtures/conf 2>/dev/null); hv="$hv | $(echo "$r" | cut -f2,3,4 | tr '\t' ' ')"; echo "$r" | grep -q "	pass	" || hvf=1
  else hv="$hv | $m build failed"; hvf=1; fi
done
printf 'head_hdr_version_reject\t%s\t%s\n' "$([ $hvf = 0 ] && echo pass || echo fail)" "${hv# | }"
# head_unknown_version (+ control): an unknown header version through every entry point, on an archive of each version (VERCHECK-1)
UVD=verify/repro/unknown_version; uvb=""; UVI="-DAX_BWT -Ithird_party/libsais/include"; UVO="src/bwt/archive_h23.o src/bwt/entropy_qf.o src/bwt/entropy_v3.o src/bwt/library_bwt.o src/bwt/preprocess.o third_party/libsais/src/libsais.o"
if [ -x ./aceapex ] && ls $UVO >/dev/null 2>&1; then
  cat README.md CHANGELOG.md > $T/uv.raw; for x in "2 --level 12" "3 --level 4" "4 --level 21" "5 --level 22" "6 --profile fastq" "8 --level 26" "9 --level 27"; do set -- $x; v=$1; shift
    ./aceapex c --in $T/uv.raw --out $T/uv$v.aet "$@" >/dev/null 2>&1 && [ "$(od -An -tu4 -j8 -N4 $T/uv$v.aet | tr -d ' ')" = $v ] || uvb="$uvb make:v$v"; done
  cp verify/fixtures/bwt/v7/bwt_tar3_default.aet $T/uv7.aet; ./aceapex d --in $T/uv7.aet --out $T/uv7.raw >/dev/null 2>&1 || uvb="$uvb make:v7"
  UVA="$T/uv7.aet=$T/uv7.raw"; for v in 2 3 4 5 6 8 9; do UVA="$UVA $T/uv$v.aet=$T/uv.raw"; done
  ${CC:-gcc} -std=c99 -O2 -Ic -c c/aceapex_decode.c -o $T/uvdec.o 2>$T/uv.err \
    && ${CXX:-g++} -std=c++17 -O1 $UVI -Isrc -o $T/uv_cpp $UVD/unknown_version_test.cpp src/aceapex_api.cpp $UVO -lzstd -lpthread 2>>$T/uv.err \
    && ${CXX:-g++} -std=c++17 -O1 $UVI -DAX_HDR_VERSION_NO_CHECK -Isrc -o $T/uv_ctl $UVD/unknown_version_test.cpp src/aceapex_api.cpp $UVO -lzstd -lpthread 2>>$T/uv.err \
    && ${CXX:-g++} -std=c++17 -O1 -DUV_C99 -Ic -o $T/uv_c99 $UVD/unknown_version_test.cpp $T/uvdec.o -lzstd 2>>$T/uv.err \
    && ${CC:-gcc} -std=c99 -O2 -Ic -o $T/uv_axdec c/axdec.c c/aceapex_decode.c -lzstd 2>>$T/uv.err && ${CC:-gcc} -std=c99 -O2 -fPIC -shared -Ic -o $T/uv_dec.so c/aceapex_decode.c -lzstd 2>>$T/uv.err || uvb="$uvb build:$(head -c 120 $T/uv.err | tr '\n\t' '  ')"
  if [ -z "$uvb" ]; then
    u1=$($T/uv_cpp verify/fixtures/empty.aet $UVA 2>/dev/null) || uvb="$uvb cpp"; u2=$($T/uv_c99 verify/fixtures/empty.aet $UVA 2>/dev/null) || uvb="$uvb c99"
    u3=$(python3 $UVD/cli_test.py ./aceapex $T/uv_axdec $T/uv_dec.so $T verify/fixtures/empty.aet $T/uv[2-9].aet 2>/dev/null) || uvb="$uvb cli"
    u4=$($T/uv_ctl verify/fixtures/empty.aet $UVA 2>/dev/null) && uvb="$uvb control_not_caught"; fi
  [ -z "$uvb" ] && printf 'head_unknown_version\tpass\tC++ and GPU plan: %s | C99: %s | CLI, axdec, Python: %s refused | control (2.6.5 rule): %s\n' "$u1" "$u2" "$u3" "$(echo "$u4" | cut -c1-40)" \
    || printf 'head_unknown_version\tfail\tfailed:%s | %s | %s | %s\n' "$uvb" "$(echo "${u1:-}" | cut -c1-200)" "$(echo "${u2:-}" | cut -c1-200)" "$(echo "${u3:-}" | cut -c1-200)"
else printf 'head_unknown_version\tfail\t./aceapex or the BWT objects missing (built by make in the judge)\n'; fi
# 2.6.6 (J3-K of the 2.6.6 gates): a DNA pack (literal chunk mode 1) with exceptions but no gap or val frame is refused -
# C++ on six entry points (dna_exc_test.cpp), C99 = the Python decoder on three (dna_exc_c99.c); before, C++ read the
# exceptions from unwritten heap and C99 put zeros. Negative control -DAX_DNA_EXC_NO_CHECK: the damaged archive returns the full size
de=""; def=0; DED=verify/repro/dna_exc
for m in check control; do D=; [ $m = control ] && D=-DAX_DNA_EXC_NO_CHECK
  if ${CXX:-g++} -std=c++17 -O1 $D -Isrc -o $T/de_$m $DED/dna_exc_test.cpp -lzstd -lpthread 2>$T/de.err; then
    r=$($T/de_$m $DED 2>/dev/null); de="$de | $(echo "$r" | cut -f1,2,3,4 | tr '\t' ' ')"; echo "$r" | grep -q "	pass	" || def=1
  else de="$de | cpp $m build failed"; def=1; fi
  if ${CC:-gcc} -std=c99 -O2 $D -Ic -o $T/dec_$m $DED/dna_exc_c99.c c/aceapex_decode.c -lzstd 2>$T/de.err; then
    r=$($T/dec_$m $DED 2>/dev/null); de="$de | $(echo "$r" | cut -f1,2,3,4 | tr '\t' ' ')"; echo "$r" | grep -q "	pass	" || def=1
  else de="$de | c99 $m build failed"; def=1; fi
done
printf 'head_dna_exc_reject\t%s\t%s\n' "$([ $def = 0 ] && echo pass || echo fail)" "${de# | }"
# 2.6.6 (J3-K): stream-header rules (token word bit 63, literal stored sizes with bit 63, tagged without chunked) - the
# C99 decoder refuses the four archives of verify/repro/stream_hdr as the C++ decoder does. Negative control
# -DAX_STREAM_HDR_NO_CHECK (the 2.6.5 C99 decoder): all four decode to the full size; the C++ part checks the two agree
sh=""; shf=0; SHD=verify/repro/stream_hdr
for m in check control; do D=; [ $m = control ] && D=-DAX_STREAM_HDR_NO_CHECK
  if ${CC:-gcc} -std=c99 -O2 $D -Ic -o $T/sh_$m $SHD/stream_hdr_c99.c c/aceapex_decode.c -lzstd 2>$T/sh.err; then
    r=$($T/sh_$m $SHD verify/fixtures/conf 2>/dev/null); sh="$sh | $(echo "$r" | cut -f1,2,3,4 | tr '\t' ' ')"; echo "$r" | grep -q "	pass	" || shf=1
  else sh="$sh | c99 $m build failed"; shf=1; fi
done
if ${CXX:-g++} -std=c++17 -O1 -Isrc -o $T/shx $SHD/stream_hdr_test.cpp -lzstd -lpthread 2>$T/sh.err; then
  r=$($T/shx $SHD verify/fixtures/conf 2>/dev/null); sh="$sh | $(echo "$r" | cut -f1,2,3,4 | tr '\t' ' ')"; echo "$r" | grep -q "	pass	" || shf=1
else sh="$sh | cpp build failed"; shf=1; fi
printf 'head_stream_hdr_reject\t%s\t%s\n' "$([ $shf = 0 ] && echo pass || echo fail)" "${sh# | }"
# 2.6.6 (J3-K): block b's slices start where block b-1's end (block 0's at 0) - the three archives of verify/repro/boffs_contig
# are refused by C++ (decompress, mt 1/2, region, ranges, stream; region and ranges over the damaged block alone) and C99
# (decompress, region, dec_open). Negative control -DAX_BOFFS_CONTIG_NO_CHECK (2.6.5): success with wrong bytes
bc=""; bcf=0; BCD=verify/repro/boffs_contig
for m in check control; do D=; [ $m = control ] && D=-DAX_BOFFS_CONTIG_NO_CHECK
  if ${CXX:-g++} -std=c++17 -O1 $D -Isrc -o $T/bc_$m $BCD/boffs_contig_test.cpp -lzstd -lpthread 2>$T/bc.err; then
    r=$($T/bc_$m $BCD verify/fixtures/conf 2>/dev/null); bc="$bc | $(echo "$r" | cut -f1,2,3,4 | tr '\t' ' ')"; echo "$r" | grep -q "	pass	" || bcf=1
  else bc="$bc | cpp $m build failed"; bcf=1; fi
  if ${CC:-gcc} -std=c99 -O2 $D -Ic -o $T/bcc_$m $BCD/boffs_contig_c99.c c/aceapex_decode.c -lzstd 2>$T/bc.err; then
    r=$($T/bcc_$m $BCD verify/fixtures/conf 2>/dev/null); bc="$bc | $(echo "$r" | cut -f1,2,3,4 | tr '\t' ' ')"; echo "$r" | grep -q "	pass	" || bcf=1
  else bc="$bc | c99 $m build failed"; bcf=1; fi
done
printf 'head_boffs_contig_reject\t%s\t%s\n' "$([ $bcf = 0 ] && echo pass || echo fail)" "${bc# | }"
# 2.6.7 (PORT-266): the GPU library's host plan refuses the 2.6.6 regression archives as the CPU decoders do (block slices
# in order, token bit 63, tagged literal stream only chunked - new; header version, literal sizes, DNA pack - before);
# host only. Negative control -DAX_BOFFS_CONTIG_NO_CHECK -DAX_STREAM_HDR_NO_CHECK (the plan of 2.6.6): the 5 new ones plan
gp=""; gpf=0
for m in check control; do D=; [ $m = control ] && D="-DAX_BOFFS_CONTIG_NO_CHECK -DAX_STREAM_HDR_NO_CHECK"
  if ${CXX:-g++} -std=c++17 -O1 $D -Isrc -o $T/gp_$m verify/repro/gpu_plan_266/gpu_plan_266_test.cpp 2>$T/gp.err; then
    r=$($T/gp_$m verify/repro verify/fixtures/conf 2>/dev/null); gp="$gp | $(echo "$r" | head -1 | cut -f2,3,4 | tr '\t' ' ')"; echo "$r" | head -1 | grep -q "	pass	" || gpf=1
  else gp="$gp | $m build failed"; gpf=1; fi
done
printf 'head_gpu_plan_266\t%s\t%s\n' "$([ $gpf = 0 ] && echo pass || echo fail)" "${gp# | }"
# 2.6.7 (API-CHK-1): aceapex_decompress_ex with ACEAPEX_VERIFY_XXH3 - C++, C99 and Python - refuses the three archives of
# verify/repro/api_verify (one flipped bit: the unchecked calls return success with wrong bytes) and verifies every
# conformance fixture. Negative control -DAX_VERIFY_NO_CHECK: the flag ignored, the wrong bytes come back with success
av=""; avf=0; AVD=verify/repro/api_verify
for m in check control; do D=; [ $m = control ] && D=-DAX_VERIFY_NO_CHECK
  if ${CXX:-g++} -std=c++17 -O1 $D -Isrc -o $T/av_$m $AVD/api_verify_test.cpp src/aceapex_api.cpp -lzstd -lpthread 2>$T/av.err; then
    r=$($T/av_$m $AVD verify/fixtures/conf 2>/dev/null); av="$av | $(echo "$r" | tail -1 | cut -f1,2,3,4 | tr '\t' ' ')"; echo "$r" | tail -1 | grep -q "	pass	" || avf=1
  else av="$av | cpp $m build failed"; avf=1; fi
  if ${CC:-gcc} -std=c99 -O2 $D -Ic -o $T/avc_$m $AVD/api_verify_c99.c c/aceapex_decode.c -lzstd 2>$T/av.err; then
    r=$($T/avc_$m $AVD verify/fixtures/conf 2>/dev/null); av="$av | $(echo "$r" | tail -1 | cut -f1,2,3,4 | tr '\t' ' ')"; echo "$r" | tail -1 | grep -q "	pass	" || avf=1
  else av="$av | c99 $m build failed"; avf=1; fi
  if ${CC:-gcc} -std=c99 -O2 -fPIC -shared $D -Ic -o $T/libav_$m.so c/aceapex_decode.c -lzstd 2>$T/av.err; then
    r=$(ACEAPEX_DECODE_SO=$T/libav_$m.so PYTHONPATH=python python3 $AVD/api_verify_py.py $AVD verify/fixtures/conf $m 2>/dev/null); av="$av | $(echo "$r" | cut -f1,2,3,4 | tr '\t' ' ')"; echo "$r" | grep -q "	pass	" || avf=1
  else av="$av | py $m build failed"; avf=1; fi
done
printf 'head_api_verify\t%s\t%s\n' "$([ $avf = 0 ] && echo pass || echo fail)" "${av# | }"
# 2.6.7 (SPEC-VAL-1, FORMAT_ACEPX2 8): the reader rules made one rule - verify/repro/spec_val, one archive per rule, refused by
# every C++ entry point and the C99 decoder; negative controls (the readers of 2.6.6) decode them with the original bytes
sv=""; svf=0; SVD=verify/repro/spec_val
for m in check control; do D=; E=; [ $m = control ] && { D="-DAX_EMPTY_HDR_NO_CHECK -DAX_LITCH_NO_CHECK -DAX_ZFRAME_MULTI_NO_CHECK -DAX_VARINT_NO_CHECK -DAX_DNA_NOEXC_NO_CHECK"; E="-DAX_LITCH_NO_CHECK -DAX_ZFRAME_MULTI_NO_CHECK -DAX_VARINT_NO_CHECK -DAX_DNA_NOEXC_NO_CHECK -DAX_REGION0_NO_CHECK"; }
  if ${CXX:-g++} -std=c++17 -O1 $D -Isrc -o $T/svx_$m $SVD/spec_val_test.cpp -lzstd -lpthread 2>$T/sv.err; then
    r=$($T/svx_$m $SVD verify/fixtures/conf 2>/dev/null); sv="$sv | $(echo "$r" | cut -f1,2,3,4 | tr '\t' ' ')"; echo "$r" | grep -q "	pass	" || svf=1
  else sv="$sv | cpp $m build failed"; svf=1; fi
  if ${CC:-gcc} -std=c99 -O2 $E -Ic -o $T/svc_$m $SVD/spec_val_c99.c c/aceapex_decode.c -lzstd 2>$T/sv.err; then
    r=$($T/svc_$m $SVD verify/fixtures/conf 2>/dev/null); sv="$sv | $(echo "$r" | cut -f1,2,3,4 | tr '\t' ' ')"; echo "$r" | grep -q "	pass	" || svf=1
  else sv="$sv | c99 $m build failed"; svf=1; fi
done
printf 'head_spec_val\t%s\t%s\n' "$([ $svf = 0 ] && echo pass || echo fail)" "${sv# | }"
# 2.6.7 (SPEC-VAL-1): the GPU host plan - the CPU bounds (D3), chunked literal CH (D6, D7), DNA pack frames for no exceptions (D18)
g7=""; g7f=0
for m in check control; do D=; [ $m = control ] && D="-DAX_GPU_BOUNDS_NO_CHECK -DAX_LITCH_NO_CHECK -DAX_DNA_NOEXC_NO_CHECK"
  if ${CXX:-g++} -std=c++17 -O1 $D -Isrc -o $T/g7_$m $SVD/gpu_plan_267_test.cpp 2>$T/g7.err; then
    r=$($T/g7_$m $SVD verify/fixtures/conf 2>/dev/null); g7="$g7 | $(echo "$r" | cut -f2,3,4 | tr '\t' ' ')"; echo "$r" | grep -q "	pass	" || g7f=1
  else g7="$g7 | $m build failed"; g7f=1; fi
done
printf 'head_gpu_plan_267\t%s\t%s\n' "$([ $g7f = 0 ] && echo pass || echo fail)" "${g7# | }"
# 2.6.4 step 2: fuzz/fuzz_region.cpp (region, ranges, decode_streams) without libFuzzer, 20 s of mutants of the same seeds
# + cpp_alloc under ASan+UBSan, allocations above 128 MiB abort; v2.6.3 aborts on the conformance fixtures alone
FZR_SEEDS="$FZ_SEEDS $(ls verify/repro/cpp_alloc/*.aet)"
if ${CXX:-g++} -std=c++17 $C99_SAN -Isrc -c -o $T/fzr_api.o src/aceapex_api.cpp 2>$T/fzr.err \
   && ${CXX:-g++} -std=c++17 $C99_SAN -Isrc -o $T/fz_region fuzz/fuzz_region.cpp fuzz/standalone.cpp $T/fzr_api.o -lzstd -lpthread 2>>$T/fzr.err; then
  fo=$(ASAN_OPTIONS=max_allocation_size_mb=128:allocator_may_return_null=0 $T/fz_region 20 $FZR_SEEDS 2>$T/fzr.log); rc=$?
  if [ $rc -eq 0 ] && echo "$fo" | grep -q 'no abort'; then printf 'head_region_fuzz\tpass\tfuzz_region (region, ranges 1/2 threads, decode_streams; ASan+UBSan, 128 MiB allocation cap): %s\n' "${fo#standalone: }"
  else printf 'head_region_fuzz\tfail\texit %s: %s\n' "$rc" "$(grep -m1 -E 'ERROR|runtime error' $T/fzr.log | head -c 200)"; fi
else printf 'head_region_fuzz\tfail\tbuild failed: %s\n' "$(head -c 150 $T/fzr.err | tr '\n\t' '  ')"; fi
# 2.6.4 step 2: ACEAPEX_BS (tuning builds) never writes block_size above 64 MiB; v2.6.3 wrote 2^27 and hung on 2^32 + 4096
if ${CXX:-g++} -std=c++17 -O2 -DACEAPEX_ENV_TUNING -Isrc -o $T/ebs_test verify/repro/cpp_alloc/enc_bs_test.cpp src/aceapex_api.cpp -lzstd -lpthread 2>$T/ebs.err; then
  timeout 120 $T/ebs_test 2>/dev/null | grep '^head_enc_bs_bound' || printf 'head_enc_bs_bound\tfail\tno result line in 120 s\n'
else printf 'head_enc_bs_bound\tfail\tbuild failed: %s\n' "$(head -c 150 $T/ebs.err | tr '\n\t' '  ')"; fi
# 2.6.4: CMake builds, installs and exports the library (aceapex::aceapex) and the CLI; v2.6.3's CMakeLists.txt did not link
bash scripts/cmake_test.sh . 2>/dev/null || true
bash scripts/install_test.sh . 2>/dev/null || true
bash scripts/example_test.sh . 2>/dev/null || true   # 2.9.2 (DOOR-2A): installed region_read example
# 2.6.4 step 3 (MEM): the encoder holds the blocks at their real size: peak live heap of aceapex_compress on 32 MiB text
# and DNA, levels 1-4, 1 and 4 threads, within 3 x input + 32 MiB x threads; main a26a6e9: 925-961 MiB (~29 x the input)
if ${CXX:-g++} -std=c++17 -O2 -Isrc -o $T/emt_test verify/repro/enc_mem/enc_mem_test.cpp src/aceapex_api.cpp -lzstd -lpthread 2>$T/emt.err; then
  $T/emt_test 2>/dev/null | grep '^head_enc_mem' || printf 'head_enc_mem\tfail\tno result line\n'
else printf 'head_enc_mem\tfail\tbuild failed: %s\n' "$(head -c 150 $T/emt.err | tr '\n\t' '  ')"; fi
# 2.6.4 step 4: the streaming decoder refuses the #12 archives (33-34 KB declaring 128 MiB token chunks / a 1 GiB slice)
# with a peak (child VmHWM) <= 64 MiB; main 8ae26bf held 2.1 GB on both
if ${CXX:-g++} -std=c++17 -O2 -Isrc -o $T/spt_test verify/repro/cpp_alloc/stream_peak_test.cpp src/aceapex_api.cpp -lzstd -lpthread 2>$T/spt.err; then
  $T/spt_test verify/repro/cpp_alloc 2>/dev/null | grep '^head_stream_peak' || printf 'head_stream_peak\tfail\tno result line\n'
else printf 'head_stream_peak\tfail\tbuild failed: %s\n' "$(head -c 150 $T/spt.err | tr '\n\t' '  ')"; fi
# lzbench #336: the library built without ACEAPEX_ENV_TUNING ignores the environment - five rows of tuning variables
# give the same bytes at level 1 / one thread (text + silesia/xml when ~/CORPORA/silesia.tar is there), and no thread
# is started at threads=1 (strace: no clone)
if ${CXX:-g++} -std=c++17 -O2 -Isrc -o $T/env_test scripts/env_test.cpp src/aceapex_api.cpp -lzstd -lpthread 2>$T/env.err; then
  X=""; [ -f "$HOME/CORPORA/silesia.tar" ] && tar -xOf "$HOME/CORPORA/silesia.tar" xml > $T/xml 2>/dev/null && X=$T/xml
  if command -v strace >/dev/null; then
    out=$(strace -f -qq -e trace=clone,clone3 -o $T/st.txt $T/env_test $X 2>/dev/null); rc=$?; nc=$(grep -c 'clone' $T/st.txt 2>/dev/null); nc=${nc:-0}
    [ $rc = 0 ] && [ "$nc" = 0 ] && r=pass || r=fail
    printf 'head_env_ignored\t%s\tlibrary without ACEAPEX_ENV_TUNING: 6 rows of tuning variables -> the same bytes at level 1 / 1 thread (%s differing or failed; sizes:%s), threads started at threads=1: %s (strace)\n' "$r" "${out%% *}" "${out#* }" "$nc"
  else printf 'head_env_ignored\tdeclared\tstrace not installed\n'; fi
else printf 'head_env_ignored\tfail\tbuild failed: %s\n' "$(head -c 150 $T/env.err | tr '\n\t' '  ')"; fi
# streaming decoder: bit-perfect and a peak memory that does not grow with the archive (16 vs 256 MiB in a child process)
if ${CXX:-g++} -std=c++17 -O2 -DACEAPEX_ENV_TUNING -Isrc -o $T/stream_test scripts/stream_test.cpp src/aceapex_api.cpp -lzstd -lpthread 2>$T/stt.err; then
  $T/stream_test 2>/dev/null || true
else printf 'head_stream\tfail\tbuild failed: %s\n' "$(head -c 150 $T/stt.err | tr '\n\t' '  ')"; fi
# T-H4 on the CPU (scripts/gpu_stress_emu.cpp): the saved corrupt copy that hung the GPU (verify/repro/gpu_hang) is refused
# by the plan, and the first 1000 of the 10 000 copies (918 among them) through plan + executor: 0 hangs, 0 silent with XXH3
if [ -s $HOME/golden/genome/chr1.fa ] && [ -x ./aceapex ] && ${CXX:-g++} -std=c++17 -O2 -Isrc -Iscripts -o $T/semu scripts/gpu_stress_emu.cpp src/aceapex_api.cpp -lzstd -lpthread 2>$T/semu.err; then
  tail -c +100000001 $HOME/golden/genome/chr1.fa | head -c 16777216 > $T/stress.fa
  env -i PATH=$PATH ACEAPEX_BS=16384 LIT_CHUNK=65536 AX_PROFILE=open FSE_CHUNK=65536 AX_BSUM=0 ./aceapex c --in $T/stress.fa --out $T/stress.aet >/dev/null 2>&1   # the archive of the Colab run: 64 KiB token chunks
  rp=$($T/semu --check verify/repro/gpu_hang/th4_copy00918.aet); se=$($T/semu $T/stress.aet $T/stress.fa 1000 | grep '^STRESSEMU')
  if [ "$rp" = refused ] && [ "$(md5sum < $T/stress.aet | cut -c1-32)" = 84eba8783bbb5f91508308429c4c9d1c ] && [ "$(echo "$se" | cut -f9)" = ok ]; then
    printf 'head_gpu_stress_emu\tpass\tT-H4 copy 918 (ncse 2 986 345 694 for raw 65 536) refused by the plan; 1000 corrupt copies through plan + executor: refused %s, hangs %s, silent with XXH3 %s\n' "$(echo "$se" | cut -f3)" "$(echo "$se" | cut -f8)" "$(echo "$se" | cut -f7)"
  else printf 'head_gpu_stress_emu\tfail\trepro: %s; run: %s\n' "$rp" "$se"; fi
fi
# open archives written before 02.10 (64 KiB token chunks; the open profile writes 16 KiB since): chr1 in the old open
# profile (FSE_CHUNK=65536 and AX_BSUM=0, no block digest trailer, give its bytes, md5 pinned) decodes byte for byte with the C++ CLI, the C99 axdec, the Python
# reader (ctypes over the C99 library) and the GPU plan + executor
if [ -s $HOME/golden/genome/chr1.fa ] && [ -x ./aceapex ] && [ -x $T/semu ]; then
  env -i PATH=$PATH ACEAPEX_BS=16384 LIT_CHUNK=65536 AX_PROFILE=open FSE_CHUNK=65536 AX_BSUM=0 ./aceapex c --in $HOME/golden/genome/chr1.fa --out $T/old.aet >/dev/null 2>&1
  want=$(md5sum < $HOME/golden/genome/chr1.fa | cut -c1-32); am=$(md5sum < $T/old.aet | cut -c1-32)
  m1=$(./aceapex d --in $T/old.aet -c 2>/dev/null | md5sum | cut -c1-32)
  m2=$($T/axdec $T/old.aet $T/old.c99 >/dev/null 2>&1 && md5sum < $T/old.c99 | cut -c1-32); rm -f $T/old.c99
  [ -s $T/libaceapex_decode.so ] || ${CC:-gcc} -std=c99 -O2 -fPIC -shared -DACEAPEX_ENV_TUNING -Ic -o $T/libaceapex_decode.so c/aceapex_decode.c -lzstd 2>/dev/null
  m3=$(ACEAPEX_DECODE_SO=$T/libaceapex_decode.so PYTHONPATH=python python3 -c "import aceapex,hashlib,sys; a=aceapex.open(sys.argv[1]); print(hashlib.md5(a.decompress()).hexdigest())" $T/old.aet 2>/dev/null)
  m4=$($T/semu --decode $T/old.aet $HOME/golden/genome/chr1.fa)
  if [ "$am" = 347ccd8b950cfb4e499249302bb809f8 ] && [ "$m1" = "$want" ] && [ "$m2" = "$want" ] && [ "$m3" = "$want" ] && [ "$m4" = bit-perfect ]; then
    printf 'head_open_compat\tpass\told open archive of chr1 (64 KiB token chunks, md5 %s) byte for byte with the C++ CLI, C99 axdec, Python reader and the GPU plan + executor\n' "${am:0:12}"
  else printf 'head_open_compat\tfail\tarchive %s, cli %s, c99 %s, python %s, gpu-emu %s\n' "${am:0:12}" "${m1:0:12}" "${m2:0:12}" "${m3:0:12}" "$m4"; fi
  rm -f $T/old.aet
fi
# windows batch of the GPU library (aceapex_gpu_decompress_windows_async) on the CPU: the device selection replayed from
# the plan, the jobs and blocks by the plan executor, every window of 8 batches (1 / 8 / 32 KiB x 256 / 4096 / 65536)
# == the original; chr1 in the open profile
if [ -s $HOME/golden/genome/chr1.fa ] && [ -x ./aceapex ] && ${CXX:-g++} -std=c++17 -O2 -Isrc -Iscripts -o $T/wemu scripts/gpu_windows_emu.cpp src/aceapex_api.cpp -lzstd -lpthread 2>$T/wemu.err; then
  env -i PATH=$PATH ACEAPEX_BS=16384 LIT_CHUNK=65536 AX_PROFILE=open ./aceapex c --in $HOME/golden/genome/chr1.fa --out $T/w.aet >/dev/null 2>&1
  r=$($T/wemu $T/w.aet $HOME/golden/genome/chr1.fa | grep '^H5EMU'); rm -f $T/w.aet
  if [ "$(echo "$r" | awk -F'\t' '{print $NF}')" = ok ]; then printf 'head_gpu_windows_emu\tpass\twindows batch, device selection on the CPU, chr1 open: %s\n' "$(echo "$r" | cut -f2 | cut -c1-300)"
  else printf 'head_gpu_windows_emu\tfail\t%s\n' "$(echo "$r" | cut -c1-300)"; fi
fi
# aceapex faidx against samtools faidx (1000 regions, exit codes, -r, .fai)
[ -x ./aceapex ] && bash scripts/faidx_test.sh ./aceapex 2>/dev/null
# AX_LINEMODEL (tuning builds): bit-perfect on 4 kinds of input, full and regions, fused and two-pass decode
if ${CXX:-g++} -std=c++17 -O2 -DACEAPEX_ENV_TUNING -Isrc -o $T/lmtest scripts/linemodel_test.cpp src/aceapex_api.cpp -lzstd -lpthread 2>$T/lmt.err; then
  l1=$($T/lmtest 2>/dev/null); l2=$(AX_LIT_TILE=0 $T/lmtest 2>/dev/null)
  if echo "$l1" | grep -q $'^head_linemodel\tpass' && echo "$l2" | grep -q $'^head_linemodel\tpass'; then echo "$l1" | sed 's/$/; also with AX_LIT_TILE=0 (two-pass)/'
  else printf 'head_linemodel\tfail\t%s | AX_LIT_TILE=0: %s\n' "$(echo "$l1" | cut -f2- | tr '\t' ' ' | cut -c1-200)" "$(echo "$l2" | cut -f2- | tr '\t' ' ' | cut -c1-200)"; fi
else printf 'head_linemodel\tfail\tbuild failed: %s\n' "$(head -c 150 $T/lmt.err | tr '\n\t' '  ')"; fi
# AX_REFSEG prototype (tuning build, own container): assembly B = A with 1/1000 substitutions, its third MiB
# reverse-complemented and 70 columns; both FASTA files back byte for byte from the container, B under 10 % of A with references,
# and the default encoder bytes untouched by the hook (A's part identical with and without AX_REFSEG)
if ${CXX:-g++} -std=c++17 -O2 -DACEAPEX_ENV_TUNING -Isrc -o $T/refseg scripts/refseg.cpp -lzstd -lpthread 2>$T/rsg.err; then
  python3 - "$T" <<'PYEOF'
import random, sys
T = sys.argv[1]; random.seed(11); B = b'ACGT'
a = bytearray(random.choice(B) for _ in range(6_000_000))
for s in range(0, len(a), 50_000): a[s:s+300] = a[s:s+300].lower()
b = bytearray(a)
for i in random.sample(range(len(b)), len(b) // 1000): b[i] = random.choice(B) | (b[i] & 0x20)
comp = bytes.maketrans(b'ACGTacgt', b'TGCAtgca')
b[2 << 20:3 << 20] = bytes(b[2 << 20:3 << 20]).translate(comp)[::-1]     # one block reverse-complemented (one segment per block)
for nm, x, w in (('A', a, 60), ('B', b, 70)):
    with open(f'{T}/rs_{nm}.fa', 'wb') as f:
        f.write(b'>' + nm.encode() + b' test\n')
        for i in range(0, len(x), w): f.write(bytes(x[i:i+w]) + b'\n')
PYEOF
  r0=$(AX_REFSEG=0 AX_HASH12=1 $T/refseg $T/rs0.axr $T/rs_A.fa $T/rs_B.fa 2>/dev/null | grep REFSEGROW)
  r1=$(AX_REFSEG=1 AX_HASH12=1 $T/refseg $T/rs1.axr $T/rs_A.fa $T/rs_B.fa 2>/dev/null | grep REFSEGROW)
  a0=$(echo "$r0" | tr '\t' '\n' | grep '^rs_A.fa:' | cut -d: -f2); a1=$(echo "$r1" | tr '\t' '\n' | grep '^rs_A.fa:' | cut -d: -f2)
  b1=$(echo "$r1" | tr '\t' '\n' | grep '^rs_B.fa:' | cut -d: -f2)
  ok0=$(echo "$r0" | awk -F'\t' '{print $NF}'); ok1=$(echo "$r1" | awk -F'\t' '{print $NF}')
  if [ "$ok0" = ok ] && [ "$ok1" = ok ] && [ -n "$a1" ] && [ "$a0" = "$a1" ] && [ $((b1 * 100)) -lt $((a1 * 10)) ]; then
    printf 'head_refseg\tpass\tAX_REFSEG prototype: A and B (1/1000 substitutions, a reverse-complemented MiB) bit-perfect from the container; B %s B with references against A %s B alone; A unchanged by the hook\n' "$b1" "$a1"
  else printf 'head_refseg\tfail\tno refs: %s | refs: %s\n' "$(echo $r0 | cut -c1-120)" "$(echo $r1 | cut -c1-120)"; fi
else printf 'head_refseg\tfail\tbuild failed: %s\n' "$(head -c 150 $T/rsg.err | tr '\n\t' '  ')"; fi
# python layer over the same fixtures, without installing: ctypes loads a fresh .so
if python3 -c "import pytest" 2>/dev/null; then
  if ${CC:-gcc} -std=c99 -O2 -fPIC -shared -DACEAPEX_ENV_TUNING -Ic -o $T/libaceapex_decode.so c/aceapex_decode.c -lzstd 2>/dev/null \
     && ACEAPEX_DECODE_SO=$T/libaceapex_decode.so PYTHONPATH=python python3 -m pytest -q python/tests >$T/py.log 2>&1; then r=pass; else r=fail; fi
  printf 'head_python_tests\t%s\t%s\n' "$r" "$(tail -n 1 $T/py.log | tr '\t' ' ' | head -c 120)"
else
  printf 'head_python_tests\tdeclared\tpytest not installed on this host\n'
fi
# GUARD-1: run_template.sh starts a run only with a committed CALIBRATION line carrying the prediction fields, the killer
# criterion and the counting rule (scratch git repository, 8 cases; the previous template passes 0 of them)
bash scripts/run_template_test.sh 2>/dev/null || true
# RT-PG-1 (28.11.2026): the watchdog of run_template.sh ends the command's whole process group (a grandchild included);
# negative control RT_NO_PGROUP=1 (the template before) leaves the grandchild alive
bash scripts/run_template_pg_test.sh 2>/dev/null || true
rm -rf $T
