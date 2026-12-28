"""Pair perfguard worker processes and write GitHub Actions evidence."""

import argparse
from fractions import Fraction
import filecmp
import hashlib
import json
import math
import os
from pathlib import Path
import random
import re
from statistics import median
import subprocess
from tempfile import TemporaryDirectory


LEVELS = (1, 3, 9, 10, 13, 21, 22, 23, 27)
CONTROLS = ("identical", "slow-d", "archive-change")
CORPUS_SHA256 = "a667bac80089b3d04d5496772149e632f0758974b0579d743cd8d6e5e0d63eb2"
CORPUS_BYTES = 211_947_520
# PERFGUARD-PAIR-1: every decode figure comes from a new process. Level 1 has two speed states about 3 % apart, picked when a process starts;
# with 15 rounds the median settles (simulated on 140 measured processes: a 5 % slowdown is caught in 99.9 %, equal versions never fail). A decode
# of the slow profiles takes seconds to a minute and does not show the two states: 5 rounds.
ROUNDS = 15
SLOW_ROUNDS = {21: 5, 22: 5, 23: 5}
# REGION-REGR-1: reads of these sizes from a --ra archive, each side from the archive it wrote itself. 2.10.0 made them 4 to 19 % slower and no gate
# saw it: every one of them decoded whole files only.
REGION_BYTES = (4096, 16384, 65536)


def sha256(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def archive_declarations(text):
    lines = re.findall(r"^PERFGUARD-ARCHIVE-CHANGES:[ \t]*([^\r\n]*)", text, re.MULTILINE)
    if not lines:
        return set()
    if len(lines) != 1 or not re.fullmatch(r"\d+(?:[ \t]*,[ \t]*\d+)*[ \t]*", lines[0]):
        raise ValueError("PERFGUARD-ARCHIVE-CHANGES must be one line with comma-separated levels")
    levels = [int(value) for value in lines[0].split(",")]
    if len(levels) != len(set(levels)) or not set(levels) <= set(LEVELS):
        raise ValueError("PERFGUARD-ARCHIVE-CHANGES contains an unknown or duplicate level")
    return set(levels)


def approved_levels(event, manual_levels):
    pr = event.get("pull_request")
    if pr is None:
        text = f"PERFGUARD-ARCHIVE-CHANGES: {manual_levels}" if manual_levels else ""
        return archive_declarations(text)
    if not any(label["name"] == "bytes-change" for label in pr.get("labels", [])):
        return set()
    levels = archive_declarations(pr.get("body") or "")
    if not levels:
        raise ValueError("bytes-change requires a PERFGUARD-ARCHIVE-CHANGES level declaration")
    return levels


SPEED_ENTRY = re.compile(r"(\d+)[ \t]+D[ \t]+-(\d+(?:\.\d+)?)%[ \t]+reason=([A-Za-z0-9._-]+)")


def speed_declarations(text):
    """PERFGUARD-SPEED-CHANGES: <level> D -<percent>% reason=<word>[; ...] - an accepted decode slowdown per level
    (ZCHKD-SPEED-1, 2.10). Only D can be declared; the declared percent is the most the level may lose."""
    lines = re.findall(r"^PERFGUARD-SPEED-CHANGES:[ \t]*([^\r\n]*)", text, re.MULTILINE)
    if not lines:
        return {}
    if len(lines) != 1:
        raise ValueError("PERFGUARD-SPEED-CHANGES must be one line")
    declared = {}
    for entry in (e.strip() for e in lines[0].split(";")):
        match = SPEED_ENTRY.fullmatch(entry)
        if not match:
            raise ValueError("PERFGUARD-SPEED-CHANGES entries are '<level> D -<percent>% reason=<word>'")
        level, percent, reason = int(match[1]), float(match[2]), match[3]
        if level not in LEVELS or level in declared or not 0 < percent <= 50:
            raise ValueError("PERFGUARD-SPEED-CHANGES contains an unknown or duplicate level or a percent outside (0, 50]")
        declared[level] = {"fraction": percent / 100, "reason": reason}
    return declared


def approved_speed(event, manual):
    pr = event.get("pull_request")
    if pr is None:
        return speed_declarations(f"PERFGUARD-SPEED-CHANGES: {manual}" if manual else "")
    if not any(label["name"] == "speed-change" for label in pr.get("labels", [])):
        return {}
    declared = speed_declarations(pr.get("body") or "")
    if not declared:
        raise ValueError("speed-change requires a PERFGUARD-SPEED-CHANGES declaration")
    return declared


SIZE_ENTRY = re.compile(r"(\d+)[ \t]+\+(\d+(?:\.\d+)?)%[ \t]+reason=([A-Za-z0-9._-]+)")
SIZE_MAX_PERCENT = Fraction(1, 2)   # a declaration may allow at most +0.5 %


def size_declarations(text):
    """PERFGUARD-SIZE-CHANGES: <level> +<percent>% reason=<word>[; ...] - an accepted archive growth per level above the 0.05 % limit
    (TRINITY-PERFGUARD-SIZE-1, 23.12). The declared percent is the most the level's archive may grow, at most 0.5 %; the level must
    also be listed in PERFGUARD-ARCHIVE-CHANGES, and the released decoder must still restore the original bytes."""
    lines = re.findall(r"^PERFGUARD-SIZE-CHANGES:[ \t]*([^\r\n]*)", text, re.MULTILINE)
    if not lines:
        return {}
    if len(lines) != 1:
        raise ValueError("PERFGUARD-SIZE-CHANGES must be one line")
    declared = {}
    for entry in (e.strip() for e in lines[0].split(";")):
        match = SIZE_ENTRY.fullmatch(entry)
        if not match:
            raise ValueError("PERFGUARD-SIZE-CHANGES entries are '<level> +<percent>% reason=<word>'")
        level, percent, reason = int(match[1]), Fraction(match[2]), match[3]
        if level not in LEVELS or level in declared or not 0 < percent <= SIZE_MAX_PERCENT:
            raise ValueError("PERFGUARD-SIZE-CHANGES contains an unknown or duplicate level or a percent outside (0, 0.5]")
        declared[level] = {"percent": percent, "text": match[2], "reason": reason}
    return declared


def approved_size(event):
    """Pull requests only: the size-change label and its declaration line, else no declared growth (the 0.05 % limit holds)."""
    pr = event.get("pull_request")
    if pr is None or not any(label["name"] == "size-change" for label in pr.get("labels", [])):
        return {}
    declared = size_declarations(pr.get("body") or "")
    if not declared:
        raise ValueError("size-change requires a PERFGUARD-SIZE-CHANGES declaration")
    return declared


# The exception to the released-decoder rule for a level whose new archives use a header version newer than every release (FORMAT_ACEPX2
# 6: older readers refuse it by design): {level: version}. BWT-TAR-1 had {22: 7} until 2.12.0, the first release that reads version 7
# (TRINITY-PERFGUARD22-1, 23.12): since then level 22 is checked by the released decoder like every other level. Empty = no exception.
NEW_HEADER_VERSION = {}


def archive_verdict(changed, allowed, sizes, verify_release, new_header_version=None, declared_size=None):
    if not changed:
        return "PASS", "byte-identical"
    if not allowed:
        return "FAIL", "change outside approved levels"
    # Compare against exactly +0.05% (or the declared growth), without rounding a displayed percentage.
    if declared_size is None:
        if sizes[1] * 2000 > sizes[0] * 2001:
            return "FAIL", "archive grew by more than 0.05%"
    elif sizes[1] * 100 > sizes[0] * (100 + declared_size["percent"]):
        return "FAIL", f"archive grew by more than the declared +{declared_size['text']}% (reason={declared_size['reason']})"
    if new_header_version is not None:
        return "CHANGED", f"new header version {new_header_version}: the released decoder refuses it by design; the head decoder restored it in every round"
    if not verify_release():
        return "FAIL", "released decoder did not restore the original bytes"
    if declared_size is not None and sizes[1] * 2000 > sizes[0] * 2001:
        return "CHANGED", f"declared growth +{declared_size['text']}% (reason={declared_size['reason']}); released decoder restored byte-identically"
    return "CHANGED", "released decoder restored byte-identically"


def release_round_trip(decoder, archive, raw, work):
    if decoder is None:
        return False
    with TemporaryDirectory(dir=work) as directory:
        restored = Path(directory) / "restored"
        result = subprocess.run([str(decoder.resolve()), "d", "--in", str(archive),
                                 "--out", str(restored), "--threads", "1"], check=False)
        return result.returncode == 0 and restored.is_file() and filecmp.cmp(raw, restored, shallow=False)


def speed_result(samples, *, same_invocation=False, declared=None):
    """samples: one (base, head, base) rate triple per round, the two base rates from different processes. A/A is the change's own statistic
    taken base against base, |median of the signed differences|: a median of absolute differences would be about 3 % on a level with two
    speed states, the limit 6 %, and a 5 % slowdown would pass (PERFGUARD-PAIR-1)."""
    base_rates = [(a + b) / 2 for a, _, b in samples]
    aa = abs(median((a - b) / ((a + b) / 2) for a, _, b in samples))
    change = median(new / ref - 1 for (_, new, _), ref in zip(samples, base_rates, strict=True))
    limit = max(0.03, 2 * aa)
    slower = change < -limit and not math.isclose(change, -limit, rel_tol=1e-12, abs_tol=1e-12)
    state = "NOISY" if aa > 0.05 else "FAIL" if slower else "WATCH" if change < 0 else "PASS"
    result = {"base_mb_s": median(base_rates), "head_mb_s": median(new for _, new, _ in samples),
              "change": change, "aa": aa, "limit": limit, "state": state}
    if declared and state == "FAIL":
        # ZCHKD-SPEED-1: a declared slowdown passes only up to the declared percent plus this run's A/A noise; beyond it,
        # or on an undeclared level, the guard fails as before (the 3 % limit itself is unchanged)
        allowed = declared["fraction"] + aa
        within = change >= -allowed or math.isclose(change, -allowed, rel_tol=1e-12, abs_tol=1e-12)
        result.update(declared=declared["fraction"], reason=declared["reason"], allowed=allowed,
                      state="DECLARED" if within else "FAIL")
    if same_invocation:
        result["raw_state"] = state
        result["state"] = "IDENTICAL"
    return result


def compression_info(base, head):
    return {"base_mb_s": base, "head_mb_s": head, "change": head / base - 1, "aa": None, "limit": None, "state": "INFO"}


def run_worker(executable, mode, raw, archive, number, size=None):
    """One measurement in a process of its own: (archive bytes, MB/s of the input, or of a read of size bytes)."""
    result = subprocess.run([str(executable.resolve()), mode, str(raw), str(archive), str(number)],
                            stdout=subprocess.PIPE, text=True, check=False)
    fields = result.stdout.split()
    if result.returncode != 0 or len(fields) != 2:
        raise RuntimeError(f"benchmark worker failed: {mode}, exit {result.returncode}")
    stored, ns = int(fields[0]), float(fields[1])
    if stored <= 0 or not math.isfinite(ns) or ns <= 0:
        raise RuntimeError("invalid benchmark worker timing")
    return stored, (size or raw.stat().st_size) * 1000 / ns


def round_order(index):
    """Base first in even rounds, head first in odd ones; each side runs twice and both hold the same mean place in the round."""
    return "bhhb" if index % 2 == 0 else "hbbh"


def decode_rounds(count, decode):
    """decode('b' or 'h') -> MB/s of a new process. Returns per round its order and the rates of each side in the order they ran."""
    rounds = []
    for index in range(count):
        row = {"order": round_order(index), "b": [], "h": []}
        for side in row["order"]:
            row[side].append(decode(side))
        rounds.append(row)
        print(f"Round {index + 1}: {row}", flush=True)
    return rounds


def check_profile(archive, level):
    with archive.open("rb") as stream:
        header = stream.read(50)
    # BWT-TAR-1: level 22 writes version 7 for a tar whose record cuts differ from 8 MiB blocks (silesia.tar), else version 5
    expected = {3} if level in (1, 3, 9, 10) else {4} if level in (21, 23) else {5, 7} if level == 22 else {9} if level == 27 else {2}
    if header[:8] != b"ACEPX2\0\0" or int.from_bytes(header[8:12], "little") not in expected:
        raise RuntimeError(f"expected profile for level {level} is absent in one revision; rebase on dev")
    if level == 23 and (len(header) < 50 or header[48] != 4):
        raise RuntimeError("CM model for level 23 is absent in one revision; rebase on dev")


def measure_region(args):
    """Region reads: base and head each write a --ra archive of level 12 and read it. The speed limit is that of the decode; the archive's bytes are
    not judged here (level 12 and --ra have their claims in the judge)."""
    raw = args.input
    if raw.stat().st_size != CORPUS_BYTES or sha256(raw) != CORPUS_SHA256:
        raise RuntimeError("silesia.tar does not match the pinned corpus")
    workers = {"b": (args.base, args.work / "base.ra"), "h": (args.head, args.work / "head.ra")}
    sizes = {side: run_worker(worker, "compress-ra", raw, archive, 12)[0] for side, (worker, archive) in workers.items()}
    os.sched_setaffinity(0, {min(os.sched_getaffinity(0))})
    rows = {}
    for size in REGION_BYTES:
        rounds = decode_rounds(ROUNDS, lambda side: run_worker(workers[side][0], "region", raw, workers[side][1], size, size)[1])
        rows[str(size)] = speed_result([(row["b"][0], sum(row["h"]) / 2, row["b"][1]) for row in rounds])
    receipt = {"level": 12, "control": None, "region": rows, "archive_sizes": [sizes["b"], sizes["h"]], "base": args.base_sha, "head": args.head_sha,
               "would_fail": any(row["state"] == "FAIL" for row in rows.values())}
    args.output.write_text(json.dumps(receipt, indent=2, allow_nan=False) + "\n", encoding="utf-8")
    print(render_region(receipt), end="")
    return int(receipt["would_fail"])


def render_region(row):
    lines = ["| Region read, `--ra` | us, base → PR (paired Δ of the rate) | A/A / limit | |", "|---:|---:|---:|---|"]
    for size, d in row["region"].items():
        base, head = (int(size) / d[key] for key in ("base_mb_s", "head_mb_s"))
        lines.append(f"| {int(size) >> 10} KiB | {base:.1f} → {head:.1f} ({d['change']:+.2%}) | {d['aa']:.2%} / {d['limit']:.2%} | {d['state']} |")
    return "\n".join(lines) + "\n"


def measure(args):
    args.work.mkdir(parents=True, exist_ok=True)
    if args.region:
        return measure_region(args)
    level = args.level
    case = args.control
    if case:
        raw = args.work / "control.bin"
        generator = random.Random(209)
        raw.write_bytes(generator.randbytes(2 << 20) + b"0123456789 example match length " * 65536)
        declared = set()
        declared_speed = {}
        declared_size = {}
        level = 1
    else:
        raw = args.input
        if raw.stat().st_size != CORPUS_BYTES or sha256(raw) != CORPUS_SHA256:
            raise RuntimeError("silesia.tar does not match the pinned corpus")
        event = json.loads(args.event.read_text(encoding="utf-8"))
        declared = approved_levels(event, args.declared)
        declared_speed = approved_speed(event, args.declared_speed)
        declared_size = approved_size(event)

    # Pin the workers (children inherit it) to the first allowed logical CPU.
    os.sched_setaffinity(0, {min(os.sched_getaffinity(0))})
    base_path, head_path = args.work / "base.ace", args.work / "head.ace"
    head_level = 3 if case == "archive-change" else level
    head_binary = args.base if case else args.head
    delay = 40 if case == "slow-d" else 0
    worker_digests = [sha256(path) for path in (args.base, head_binary)]
    workers = {"b": (args.base, base_path, 0), "h": (head_binary, head_path, delay)}
    stored, c_rates = {}, {}
    for side, side_level in (("b", level), ("h", head_level)):
        stored[side], c_rates[side] = run_worker(workers[side][0], "compress", raw, workers[side][1], side_level)

    def decode(side):
        executable, archive, pause = workers[side]
        size, rate = run_worker(executable, "decode", raw, archive, pause)
        if size != stored[side]:
            raise RuntimeError("archive sizes differ from timed receipts")
        return rate

    rounds = decode_rounds(SLOW_ROUNDS.get(level, ROUNDS), decode)
    check_profile(base_path, level)
    check_profile(head_path, head_level)
    archive_sizes = [path.stat().st_size for path in (base_path, head_path)]
    if archive_sizes != [stored["b"], stored["h"]]:
        raise RuntimeError("archive sizes differ from timed receipts")
    digests = [sha256(path) for path in (base_path, head_path)]
    changed = archive_sizes[0] != archive_sizes[1] or digests[0] != digests[1]
    release_checked = False

    def verify_release():
        nonlocal release_checked
        if args.release_decoder is None or not args.release_tag or not args.release_sha:
            return False
        release_checked = True
        return release_round_trip(args.release_decoder, head_path, raw, args.work)

    with head_path.open("rb") as stream:
        head_version = int.from_bytes(stream.read(12)[8:12], "little")
    new_version = head_version if NEW_HEADER_VERSION.get(level) == head_version and not case else None
    archive_state, archive_reason = archive_verdict(changed, level in declared, archive_sizes, verify_release, new_version,
                                                   declared_size.get(level))
    same_invocation = not changed and not delay and head_level == level and worker_digests[0] == worker_digests[1]
    speed = {"C": compression_info(c_rates["b"], c_rates["h"]),
             "D": speed_result([(row["b"][0], sum(row["h"]) / 2, row["b"][1]) for row in rounds], same_invocation=same_invocation,
                               declared=declared_speed.get(level))}
    failed = archive_state == "FAIL" or speed["D"]["state"] == "FAIL"
    receipt = {"level": level, "control": case, "base": args.base_sha, "head": args.head_sha,
               "worker_sha256": worker_digests, "archive_sizes": archive_sizes,
               "archive_sha256": digests, "archive_state": archive_state, "archive_reason": archive_reason,
               "released_decoder": {"tag": args.release_tag, "commit": args.release_sha} if release_checked else None,
               "speed": speed, "rounds": rounds, "would_fail": failed}
    args.output.write_text(json.dumps(receipt, indent=2, allow_nan=False) + "\n", encoding="utf-8")
    print(render([receipt]), end="")
    if case == "identical":
        return int(archive_state != "PASS" or failed)
    if case == "slow-d":
        return int(archive_state != "PASS" or speed["D"]["state"] != "FAIL")
    if case == "archive-change":
        return int(archive_state != "FAIL")
    return int(failed)


def render(rows):
    lines = ["| Level | Archive B, base → PR (Δ) | Archive | C MB/s, base → PR (single Δ) | C | "
             "D MB/s, base → PR (paired Δ) | D A/A / limit | D |",
             "|---:|---:|---|---:|---|---:|---:|---|"]
    for row in sorted(rows, key=lambda row: row["level"]):
        size_a, size_h = row["archive_sizes"]
        verdict = row["archive_state"]
        reason = row.get("archive_reason")
        if reason and verdict != "PASS":
            verdict += f" ({reason})"
        released = row.get("released_decoder")
        if released:
            verdict += f" · {released['tag']} `{released['commit'][:12]}`"
        cells = [str(row["level"]), f"{size_a:,} → {size_h:,} ({(size_h-size_a)/size_a:+.3%})", verdict]
        c, d = (row["speed"][phase] for phase in ("C", "D"))
        d_state = d["state"]
        if "declared" in d:
            d_state += f" (declared -{d['declared']:.2%} + A/A = -{d['allowed']:.2%}, reason {d['reason']})"
        if "raw_state" in d:
            d_state += f" (observed {d['raw_state']})"
        cells.extend((f"{c['base_mb_s']:,.1f} → {c['head_mb_s']:,.1f} ({c['change']:+.2%})", c["state"],
                      f"{d['base_mb_s']:,.1f} → {d['head_mb_s']:,.1f} ({d['change']:+.2%})",
                      f"{d['aa']:.2%} / {d['limit']:.2%}", d_state))
        lines.append("| " + " | ".join(cells) + " |")
    return "\n".join(lines) + "\n"


def summarize(args):
    files = sorted(args.input.glob("perfguard-*/perfguard-result.json"))
    rows = [json.loads(path.read_text(encoding="utf-8")) for path in files]
    regions = [row for row in rows if "region" in row]
    rows = [row for row in rows if "region" not in row]
    production = [row for row in rows if row["control"] is None]
    controls = {row["control"]: row for row in rows if row["control"]}
    control_failures = 0
    print("## Performance guard\n")
    if production:
        print(render(production))
    for row in regions:
        print(render_region(row))
    for case in CONTROLS:
        if case in controls:
            row = controls[case]
            expected = {"identical": not row["would_fail"] and row["archive_state"] == "PASS",
                        "slow-d": row["speed"]["D"]["state"] == "FAIL" and row["archive_state"] == "PASS",
                        "archive-change": row["archive_state"] == "FAIL"}[case]
            control_failures += not expected
            print(f"- Control `{case}`: {'PASS' if expected else 'FAIL'}")
    expected_levels = () if args.controls_only else LEVELS
    return int(tuple(sorted(r["level"] for r in production)) != expected_levels
               or tuple(sorted(controls)) != tuple(sorted(CONTROLS))
               or len(regions) != (0 if args.controls_only else 1)
               or control_failures or any(row["would_fail"] for row in production + regions))


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    modes = cli.add_subparsers(dest="mode", required=True)
    run = modes.add_parser("measure")
    for name in ("base", "head", "input", "work", "output", "event"):
        run.add_argument(f"--{name}", type=Path, required=True)
    run.add_argument("--level", type=int, choices=LEVELS, required=True)
    run.add_argument("--control", choices=CONTROLS)
    run.add_argument("--region", action="store_true")
    run.add_argument("--declared", default="")
    run.add_argument("--declared-speed", default="")
    run.add_argument("--release-decoder", type=Path)
    run.add_argument("--release-tag")
    run.add_argument("--release-sha")
    run.add_argument("--base-sha", required=True)
    run.add_argument("--head-sha", required=True)
    report = modes.add_parser("summarize")
    report.add_argument("input", type=Path)
    report.add_argument("--controls-only", action="store_true")
    intent = modes.add_parser("intent")
    intent.add_argument("--event", type=Path, required=True)
    intent.add_argument("--declared", default="")
    intent.add_argument("--level", type=int, choices=LEVELS, required=True)
    args = cli.parse_args()
    if args.mode == "intent":
        event = json.loads(args.event.read_text(encoding="utf-8"))
        print("yes" if args.level in approved_levels(event, args.declared) else "no")
        return 0
    return measure(args) if args.mode == "measure" else summarize(args)


if __name__ == "__main__":
    raise SystemExit(main())
