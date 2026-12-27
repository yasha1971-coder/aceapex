#!/usr/bin/env bash
# mac_check.sh - macOS gate body (macos_gate.yml): $1 = aceapex, $2 = expected lines "<input>.<level> <version> <sha256>".
# Control: with one expected hash altered the check must fail.
set -uo pipefail
A=$1; E=$2; sha() { shasum -a 256 < "$1" | cut -c1-64; }
check() { local exp=$1 bad=0 n=0 k v h f lv; while read -r k v h; do f=${k%.*}; lv=${k##*.}; n=$((n+1))
    [ -s "$f.$lv.aet" ] || "$A" c --in "$f" --out "$f.$lv.aet" --level "$lv" --threads 3 >/dev/null 2>enc.err || { echo "$k ENCODE_FAIL rc $? $(tail -1 enc.err)"; bad=1; continue; }
    local gv gh rt=FAIL; gv=$(od -An -tu4 -j8 -N4 "$f.$lv.aet" | tr -d ' '); gh=$(sha "$f.$lv.aet")
    "$A" d --in "$f.$lv.aet" --out o.bin --threads 3 >/dev/null 2>&1 && cmp -s o.bin "$f" && rt=ok
    [ "$gv" = "$v" ] && [ "$gh" = "$h" ] && [ $rt = ok ] && r=pass || { r=FAIL; bad=1; }
    echo "$k version $gv (expected $v) $(wc -c < "$f.$lv.aet" | tr -d ' ') B sha ${gh:0:16} (x86 ${h:0:16}) roundtrip $rt $r"; done < "$exp"
    [ $n = 6 ] || { echo "cases $n, not 6"; bad=1; }; return $bad; }
check "$E"; rc=$?
awk 'NR==1{$3="00"substr($3,3)} {print}' "$E" > ctl.txt; check ctl.txt > ctl.log && { echo "negative control NOT caught"; rc=1; } || echo "negative control caught"
echo "MAC gate $([ $rc = 0 ] && echo pass || echo FAIL)"; exit $rc
