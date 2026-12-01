#!/usr/bin/env bash
# stdin_rewind_test.sh - claim head_cli_stdin_rewind (MAC-STDIN-1, 2.6.7, word of Yakiv 29.11): an archive whose literal
# stream is not chunked (4-part layout: text_legacy4, dna_depth_legacy, text_rans_200K) decodes byte for byte from a pipe,
# `cat a.aet | aceapex d --in - --out -` and `--out FILE`. These go through the whole-file decoder (fopen + fread), not the
# streaming one (pread). On macOS the CLI buffers stdin in a tmpfile reached as /dev/fd/N, and opening /dev/fd/N there is
# dup(): the offset is shared and stood at the end of the buffer, so fread got nothing until ax_cli_stdin rewound it
# (2.6.7). On Linux /proc/self/fd/N reopens the file at offset 0: the claim passes there before and after the fix; its
# check is the macos-15 CI job (red on the commit before the fix). Output: claim_id <TAB> verdict <TAB> measured.
# Usage: bash scripts/stdin_rewind_test.sh [aceapex binary]
set -uo pipefail
B=${1:-./aceapex}; F=verify/fixtures/conf; T=$(mktemp -d); trap 'rm -rf $T' EXIT
bad=""; n=0
for name in text_legacy4 dna_depth_legacy text_rans_200K; do
  line=$(awk -F'\t' -v n="$name" '$1==n' $F/manifest.tsv); sha=$(echo "$line" | cut -f3); denv=$(echo "$line" | cut -f4); E=""; [ "$denv" != "-" ] && E="$denv"
  n=$((n+1)); got=$(cat $F/$name.aet | env -i PATH="$PATH" $E $B d --in - --out - 2>$T/e1 | sha256sum | cut -c1-64)
  [ "$got" = "$sha" ] || bad="$bad $name:stdout($(head -c 80 $T/e1 | tr '\n\t' '  '))"
  n=$((n+1)); rm -f $T/o; cat $F/$name.aet | env -i PATH="$PATH" $E $B d --in - --out $T/o >/dev/null 2>$T/e2
  got=$(sha256sum < $T/o 2>/dev/null | cut -c1-64); [ "$got" = "$sha" ] || bad="$bad $name:file($(head -c 80 $T/e2 | tr '\n\t' '  '))"
done
[ -z "$bad" ] && printf 'head_cli_stdin_rewind\tpass\t%d/%d: the 3 archives with an unchunked literal stream decode byte for byte from a pipe to stdout and to a file (%s)\n' $n $n "$(uname -s)" \
  || printf 'head_cli_stdin_rewind\tfail\t%s:%s\n' "$(uname -s)" "$bad"
