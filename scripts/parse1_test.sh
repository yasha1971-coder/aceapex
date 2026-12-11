#!/usr/bin/env bash
# parse1_test.sh - fast levels from PARSE-1 (TRINITY 11.12.2026; src/ax_fast_enc.h enc_parse1): public levels 10 (level 1's
# minimum match 16, lambda 14, matches of 65-128 bytes split as level 1 writes them) and 20 (level 3's minimum match 8, lambda 3)
# - provisional numbers. Same format (header version 3, profile 1) and decoder as levels 1-9. Judged without a corpus.
# Output lines: claim_id <TAB> verdict <TAB> measured.   Usage: bash scripts/parse1_test.sh [aceapex binary]
#  head_parse1_roundtrip  the 6 MB generated mix of fast_test.sh at levels 10 and 20: c / d at 1 and 2 threads bit-perfect and the
#                         same archive, streaming decode (d --out -), a region across a block boundary, header 3 / profile 1 /
#                         min match 16 and 8
#  head_parse1_fixture    levels 10 and 20 of the mix == the pinned archives: the bytes of xqbpb parse1/axfopt.cpp 8de7711
#                         (axfopt in 16 14 512 128 / in 8 3 512 0) on the same input, made once on ace-core 11.12.2026
#                         (silesia, HOLD-2, DEV-2 and boundary inputs: gate PARSE-EMBED-G1). Negative control: level 9
#                         against the level-10 pin must differ (it is reported, not hidden)
set -uo pipefail
B=${1:-./aceapex}; T=$(mktemp -d); trap 'rm -rf $T' EXIT
PIN10=24e6d1148d2a32fe14fc9a4f1f5a6e832933887c5ff1b11f68b9bee0aea642dc; PIN20=761c59c34674016fdf6d60510c875a335e01de18248b578b4698d01da917b32e
sed -n '/^python3 - "\$T" <<.PY.$/,/^PY$/p' scripts/fast_test.sh | sed '1d;$d' > $T/gen.py
python3 $T/gen.py "$T"; S=$T/in
X() { env -i PATH="$PATH" "$@"; }
bad=""; n=0
for lv in 10 20; do mm=$([ $lv = 10 ] && echo 16 || echo 8)
  for th in 1 2; do n=$((n+1))
    X $B c --in $S --out $T/f${lv}_$th.aet --threads $th --level $lv >/dev/null 2>&1 || bad="$bad c$lv/$th"
    X $B d --in $T/f${lv}_$th.aet --out $T/o${lv}_$th --threads $th >/dev/null 2>&1 && cmp -s $S $T/o${lv}_$th || bad="$bad d$lv/$th"
  done
  n=$((n+1)); cmp -s $T/f${lv}_1.aet $T/f${lv}_2.aet || bad="$bad threads_bytes$lv"
  n=$((n+1)); X $B d --in $T/f${lv}_2.aet --out - --threads 2 2>/dev/null | cmp -s - $S || bad="$bad stream$lv"
  n=$((n+1)); X $B r --in $T/f${lv}_2.aet --out $T/reg --region 1048000 3000 >/dev/null 2>&1; dd if=$S bs=1000 skip=1048 count=3 2>/dev/null | cmp -s - $T/reg || bad="$bad region$lv"
  n=$((n+1)); [ "$(python3 -c "import struct,sys; b=open(sys.argv[1],'rb').read(68); print(struct.unpack('<I',b[8:12])[0], struct.unpack('<II',b[36:44]))" $T/f${lv}_2.aet)" = "3 (1, $mm)" ] || bad="$bad header$lv"
done
[ -z "$bad" ] && printf 'head_parse1_roundtrip\tpass\t%d/%d checks on the 6 MB mix: levels 10 and 20 c/d at 1 and 2 threads bit-perfect and the same archive, stream, region across the block boundary, header 3 / profile 1 / min match 16 and 8 (%s B, %s B)\n' $n $n "$(stat -c%s $T/f10_2.aet 2>/dev/null)" "$(stat -c%s $T/f20_2.aet 2>/dev/null)" \
  || printf 'head_parse1_roundtrip\tfail\tfailed:%s\n' "$bad"
h10=$(sha256sum < $T/f10_2.aet 2>/dev/null | cut -c1-64); h20=$(sha256sum < $T/f20_2.aet 2>/dev/null | cut -c1-64)
X $B c --in $S --out $T/f9.aet --threads 2 --level 9 >/dev/null 2>&1; h9=$(sha256sum < $T/f9.aet | cut -c1-64)
ctl=$([ "$h9" != "$PIN10" ] && echo "control: level 9 differs from the level-10 pin" || echo "CONTROL NOT CAUGHT")
[ "$h10" = "$PIN10" ] && [ "$h20" = "$PIN20" ] && [ "$h9" != "$PIN10" ] \
  && printf 'head_parse1_fixture\tpass\tlevels 10 and 20 of the 6 MB mix == the pinned axfopt bytes (%s B sha256 %.16s, %s B sha256 %.16s); %s\n' "$(stat -c%s $T/f10_2.aet)" "$h10" "$(stat -c%s $T/f20_2.aet)" "$h20" "$ctl" \
  || printf 'head_parse1_fixture\tfail\tlevel 10 sha256 %.16s (pinned %.16s), level 20 %.16s (pinned %.16s); %s\n' "${h10:-none}" "$PIN10" "${h20:-none}" "$PIN20" "$ctl"
