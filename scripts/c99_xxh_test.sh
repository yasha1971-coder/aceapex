#!/usr/bin/env bash
# claims head_c99_xxh and head_c99_xxh_control (2.9.2, C99XXH-1, rule 16 p.4: damaged data is never output as valid).
# One fixed 1 MiB input, archives at level 1 (FAST, version 3) and level 12 (version 2) from the C++ library; one-byte mutants
# in the header, literals, distances, lengths (and the block / stream tables). Each mutant goes through the C99 CLI axdec as
# shipped (whole archive, no flag) and through the C++ library's verified whole decode (what `aceapex d` checks).
# head_c99_xxh: no silent wrong output on either side (success means the original's bytes), and both sides give the same
# result per mutant (same error code, or both the original); every part has a mutant both refuse. Also: --no-check decodes
# the unmutated archive and says so on stderr; a refused decode leaves no output file.
# head_c99_xxh_control: axdec built with -DAXDEC_NO_DEFAULT_CHECK (the 2.9.1 default) - the claim's check must catch it
# (silent wrong outputs > 0): pass = caught.
# Usage: scripts/c99_xxh_test.sh [source dir]   Prints two judge lines.
set -uo pipefail
S=$(cd "${1:-.}" && pwd); T=$(mktemp -d); cd "$S" || exit 1
out() { printf '%s\t%s\t%s\n' "$1" "$2" "$3"; }
${CXX:-g++} -std=c++17 -O2 -Isrc -o "$T/tool" scripts/c99_xxh_tool.cpp src/aceapex_api.cpp -lzstd -lpthread 2>"$T/b.err" \
  || { out head_c99_xxh fail "tool build: $(head -c 150 "$T/b.err" | tr '\n\t' '  ')"; out head_c99_xxh_control fail "tool build failed"; rm -rf "$T"; exit 1; }
"$T/tool" gen "$T/raw" "$T/a1.aet" "$T/a12.aet" || { out head_c99_xxh fail "gen"; out head_c99_xxh_control fail "gen"; rm -rf "$T"; exit 1; }
mkdir -p "$T/m1" "$T/m2"
{ "$T/tool" muts "$T/a1.aet" "$T/m1" | sed 's/$/\tv3/'; "$T/tool" muts "$T/a12.aet" "$T/m2" | sed 's/$/\tv2/'; } > "$T/list"
run() {   # $1 axdec binary -> prints: total silent_c99 silent_cpp disagree refused_parts
  local ax=$1 tot=0 sc=0 sp=0 dis=0 ex
  : > "$T/ref"
  while IFS=$'\t' read -r f p v; do
    "$ax" "$f" "$T/o" >/dev/null 2>"$T/e"; ex=$?
    # the C99 error code: axdec prints it on stderr ("bad archive (-2)", "decode error -2"); its exit code is 2 for a bad header
    local c99=0 eq=0; if [ $ex = 0 ]; then cmp -s "$T/o" "$T/raw" && eq=1; [ $eq = 1 ] || sc=$((sc+1)); else c99=$(grep -o -- '-[0-9]\+' "$T/e" | tail -1); c99=${c99:-none}; [ -e "$T/o" ] && dis=$((dis+1)); fi
    read -r cr ceq < <("$T/tool" dec "$f" "$T/raw")
    [ "$cr" -ge 0 ] && [ "$ceq" != 1 ] && sp=$((sp+1))
    if [ $ex = 0 ]; then [ "$cr" -ge 0 ] && [ "$ceq" = 1 ] || dis=$((dis+1)); else [ "$cr" = "$c99" ] || dis=$((dis+1)); fi
    [ $ex != 0 ] && [ "$cr" -lt 0 ] && echo "$v.$p" >> "$T/ref"
    rm -f "$T/o"; tot=$((tot+1))
  done < "$T/list"
  echo "$tot $sc $sp $dis"; }
parts=$(cut -f2,3 "$T/list" | awk -F'\t' '{print $2"."$1}' | sort -u)
for v in "" "-DAXDEC_NO_DEFAULT_CHECK"; do
  ${CC:-gcc} -std=c99 -O2 $v -Ic -o "$T/axdec" c/axdec.c c/aceapex_decode.c -lzstd 2>"$T/c.err" \
    || { out head_c99_xxh${v:+_control} fail "axdec build: $(head -c 150 "$T/c.err" | tr '\n\t' '  ')"; continue; }
  read -r tot sc sp dis < <(run "$T/axdec")
  miss=""; for q in $parts; do grep -qx "$q" "$T/ref" || miss="$miss $q"; done
  if [ -z "$v" ]; then
    "$T/axdec" --no-check "$T/a1.aet" "$T/o" 2>"$T/nc.err"; nce=$?
    nc=fail; [ $nce = 0 ] && cmp -s "$T/o" "$T/raw" && grep -q "NOT checked" "$T/nc.err" && nc=ok; rm -f "$T/o"
    if [ "$sc" = 0 ] && [ "$sp" = 0 ] && [ "$dis" = 0 ] && [ -z "$miss" ] && [ $nc = ok ]; then
      out head_c99_xxh pass "$tot one-byte mutants (v3 level 1 and v2 level 12: header, literal, distance, length, tables): axdec as shipped and the C++ verified decode - silent wrong outputs 0 / 0, results differ 0, every part refused by both ($(echo $parts | tr ' ' ',')); refused decodes leave no file; --no-check decodes and warns"
    else out head_c99_xxh fail "$tot mutants: silent wrong C99 $sc, C++ $sp; results differ $dis; parts never refused:${miss:- none}; --no-check $nc"; fi
  else
    if [ "$sc" -gt 0 ]; then out head_c99_xxh_control pass "the 2.9.1 default (no check) caught: $sc of $tot mutants decode with success to wrong bytes through axdec"
    else out head_c99_xxh_control fail "the 2.9.1 default (no check) not caught: 0 silent wrong outputs in $tot mutants"; fi
  fi
done
rm -rf "$T"
