#!/usr/bin/env bash
# race.sh - POST214-1 item 2: which process outlives the watchdog of run_template.sh? N runs, K at a time, WATCHDOG=1, the command of the claim
# (bash -c 'sleep M & sleep M'); 5 s after each run returns, every process whose command line holds the run's marker is listed with its command:
# "watchdog" = a copy of run_template.sh itself, "marker" = a sleep or the bash -c of the command. Usage: race.sh <run_template.sh> <N> <K>
set -uo pipefail
RT=$1; N=$2; K=$3; T=$(mktemp -d); export RT T
git -C "$T" init -q; git -C "$T" config user.email t@t; git -C "$T" config user.name t
echo '| 2026-11-28 | PG-1 (записан до прогона) | прогноз X, вероятность 60 %; убийственный критерий: Y; правило подсчёта: Z. Опора: A. Потолок: B | | |' > "$T/CALIBRATION.md"
git -C "$T" add CALIBRATION.md; git -C "$T" commit -q -m c
one() { local m="7$1.$$"; CALIB="$T/CALIBRATION.md" RUN_DIR="$T/r$1" WATCHDOG=1 bash "$RT" PG-1 -- bash -c "sleep $m & sleep $m" >/dev/null 2>&1; echo "$?" > "$T/rc$1"; sleep 5
  for p in $(pgrep -f "sleep $m"); do c=$(ps -o command= -p "$p"); case "$c" in *run_template.sh*) echo "watchdog $c";; "") ;; *) echo "marker $c";; esac; done > "$T/left$1"; pkill -f "sleep $m" 2>/dev/null; true; }
export -f one; seq 100 103 | xargs -P 4 -I{} bash -c 'one {}'   # method check: the watchdog must have ended every run (rc 2)
[ "$(cat "$T"/rc10[0-3] | grep -c '^2$')" = 4 ] || { echo "STOP: rc $(cat "$T"/rc10[0-3] | tr '\n' ' ')- the script does not reach its watchdog here"; exit 2; }
rm -f "$T"/rc10[0-3] "$T"/left10[0-3]; seq 1000 $((999 + N)) | xargs -P "$K" -I{} bash -c 'one {}'
echo "runs $N, rc 2: $(cat "$T"/rc* | grep -c '^2$'), runs with a survivor: $(find "$T" -name 'left*' -size +0 | wc -l | tr -d ' '); watchdog $(cat "$T"/left* | grep -c '^watchdog'), marker $(cat "$T"/left* | grep -c '^marker')"
cat "$T"/left* | sed 's/7[0-9]*\.[0-9]*/M/g; s#/[^ ]*/##g' | sort | uniq -c | head
