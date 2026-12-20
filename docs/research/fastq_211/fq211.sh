#!/usr/bin/env bash
# fq211.sh - REL211-1 FASTQ numbers (CALIBRATION "FQ-211 numbers:"): on each input, the 2.11 package CLI writes the FASTQ profile
# and level 12 (16 threads), each archive decoded by the package and compared with the input, the 2.10.0 package must refuse the
# FASTQ archive (non-zero exit); then fqbench (FASTQ, 1 thread, 4 KiB reads) and seekbench (zstd-seekable/3, 64 and 32 KiB frames),
# both pinned to CPU 2. Run under bench-lock. Usage: bash fq211.sh <aceapex 2.11> <aceapex 2.10> <bench dir> <work dir>
set -uo pipefail
P=$1; OLD=$2; B=$3; W=$4; mkdir -p "$W"
echo "env: $(date -u +%FT%TZ) load $(cut -d' ' -f1-3 /proc/loadavg); NEW $("$P" --version | head -1) $(sha256sum < "$P" | cut -c1-16); OLD $("$OLD" --version | head -1); fqbench $(sha256sum < "$B/fqbench" | cut -c1-16); seekbench $(sha256sum < "$B/seekbench" | cut -c1-16)"
for f in "<golden>/genome/ERR194147_1gb.fastq" <trinity>/SRR19746232_1gib_records.fastq; do
    n=$(stat -Lc%s "$f"); echo "input $f $n B sha256 $(sha256sum < "$f" | cut -c1-16)"
    for m in fastq 12; do
        if [ $m = fastq ]; then a="--profile fastq"; else a="--level 12"; fi
        "$P" c --in "$f" --out "$W/x.aet" $a --threads 16 >/dev/null 2>&1 || { echo "STOP encode $m"; exit 1; }
        "$P" d --in "$W/x.aet" --out "$W/x.out" >/dev/null 2>&1 && cmp -s "$W/x.out" "$f" && d=ok || d=FAIL
        z=$(stat -c%s "$W/x.aet"); echo "CLI $m $(basename "$f") archive $z B ($(awk -v z=$z -v n=$n 'BEGIN{printf "%.4f", z/n}')) sha256 $(sha256sum < "$W/x.aet" | cut -c1-16) decode $d"
        if [ $m = fastq ]; then
            rm -f "$W/o.out"; if "$OLD" d --in "$W/x.aet" --out "$W/o.out" >"$W/old.err" 2>&1; then echo "2.10 on FASTQ: SILENT ACCEPT"; else echo "2.10 on FASTQ: refused rc $? ($(head -c 120 "$W/old.err" | tr '\n' ' ')), output $( [ -s "$W/o.out" ] && echo PRESENT || echo none)"; fi
        fi
    done
    taskset -c 2 "$B/fqbench" "$f" 1000 4096
    for fr in 65536 32768; do taskset -c 2 "$B/seekbench" "$f" 3 $fr 1000 4096; done
done
echo "done $(date -u +%FT%TZ)"
