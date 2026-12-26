"""Pair perfguard driver runs and write GitHub Actions evidence."""

import argparse
from contextlib import contextmanager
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


LEVELS = (1, 3, 9, 10, 13, 21, 22, 23)
CONTROLS = ("identical", "slow-d", "archive-change")
CORPUS_SHA256 = "a667bac80089b3d04d5496772149e632f0758974b0579d743cd8d6e5e0d63eb2"
CORPUS_BYTES = 211_947_520
ROUNDS = 5
PAGE = 4096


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
    base_rates = [(a + b) / 2 for a, _, b in samples]
    aa = median(abs(a - b) / ((a + b) / 2) for a, _, b in samples)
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


def compression_info(rounds):
    base = [r["C"] for row in rounds for r in (row[0], row[2]) if r["C"] is not None]
    head = [row[1]["C"] for row in rounds if row[1]["C"] is not None]
    if len(base) != 1 or len(head) != 1:
        raise RuntimeError("expected one full compression per build")
    return {"base_mb_s": base[0], "head_mb_s": head[0], "change": head[0] / base[0] - 1,
            "aa": None, "limit": None, "state": "INFO"}


@contextmanager
def driver(executable, raw, archive, level, delay=0):
    with subprocess.Popen([str(executable.resolve()), str(raw), str(archive), str(level), str(delay)],
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True) as process:
        try:
            if process.stdout.readline().strip() != "ready":
                raise RuntimeError("benchmark worker did not start")
            yield process
        except BaseException:
            process.kill()
            raise
        finally:
            process.stdin.close()
        if process.wait() != 0:
            raise RuntimeError("benchmark worker returned an error")


def parse_phases(text):
    """GATE-PHASE-1: 'malloc' - the buffers as malloc gives them (the default); 'IN:OUT[,IN:OUT...]' - every round is measured at each of these
    offsets (bytes past a 4096-byte boundary) of the archive and of the output, the same for both builds."""
    if text == "malloc":
        return [None]
    pairs = []
    for entry in text.split(","):
        match = re.fullmatch(r"[ \t]*(\d+):(\d+)[ \t]*", entry)
        if not match or int(match[1]) >= PAGE or int(match[2]) >= PAGE:
            raise ValueError("--phases is 'malloc' or IN:OUT[,IN:OUT...] with offsets below 4096")
        pairs.append((int(match[1]), int(match[2])))
    if len(pairs) != len(set(pairs)):
        raise ValueError("--phases repeats a pair")
    return pairs


def phase_summary(rounds):
    """The phases met, whether base and head had the same ones in every triplet, and the D change at each phase."""
    met = {}
    for triplet in rounds:
        met.setdefault(tuple(tuple(r["phase"]) for r in triplet), []).append([r["D"] for r in triplet])
    rows = []
    for key, samples in met.items():
        result = speed_result(samples)
        rows.append({"base": list(key[0]), "head": list(key[1]), "change": result["change"], "aa": result["aa"]})
    return {"same": all(len(set(key)) == 1 for key in met), "met": rows}


def measure_round(process, input_bytes, phase=None):
    process.stdin.write("round\n" if phase is None else f"round {phase[0]} {phase[1]}\n")
    process.stdin.flush()
    response = process.stdout.readline().split()
    if len(response) != 6:
        raise RuntimeError("benchmark worker returned no timing record")
    stored, d_ns = int(response[0]), float(response[2])
    c_ns = None if response[1] == "-" else float(response[1])
    if stored <= 0 or not all(math.isfinite(t) and t > 0 for t in (c_ns, d_ns) if t is not None):
        raise RuntimeError("invalid benchmark worker timing")
    phases = [int(value) for value in response[3:]]
    if phase is not None and phases[:2] != list(phase):
        raise RuntimeError("the benchmark worker did not use the requested phases")
    return {"stored": stored, "c_ns": c_ns, "d_ns": d_ns, "phase": phases,
            "C": None if c_ns is None else input_bytes * 1000 / c_ns, "D": input_bytes * 1000 / d_ns}


def check_profile(archive, level):
    with archive.open("rb") as stream:
        header = stream.read(50)
    # BWT-TAR-1: level 22 writes version 7 for a tar whose record cuts differ from 8 MiB blocks (silesia.tar), else version 5
    expected = {3} if level in (1, 3, 9, 10) else {4} if level in (21, 23) else {5, 7} if level == 22 else {2}
    if header[:8] != b"ACEPX2\0\0" or int.from_bytes(header[8:12], "little") not in expected:
        raise RuntimeError(f"expected profile for level {level} is absent in one revision; rebase on dev")
    if level == 23 and (len(header) < 50 or header[48] != 4):
        raise RuntimeError("CM model for level 23 is absent in one revision; rebase on dev")


def measure(args):
    args.work.mkdir(parents=True, exist_ok=True)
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

    # Pin both comparison workers to the first allowed logical CPU.
    os.sched_setaffinity(0, {min(os.sched_getaffinity(0))})
    size = raw.stat().st_size
    base_path, head_path = args.work / "base.ace", args.work / "head.ace"
    head_level = 3 if case == "archive-change" else level
    head_binary = args.base if case else args.head
    delay = 40 if case == "slow-d" else 0
    worker_digests = [sha256(path) for path in (args.base, head_binary)]
    rounds = []
    with driver(args.base, raw, base_path, level) as base, driver(head_binary, raw, head_path, head_level, delay) as head:
        for index in range(ROUNDS):
            for phase in args.phases:
                values = [measure_round(p, size, phase) for p in (base, head, base)]
                if index % 2:
                    values[0], values[2] = values[2], values[0]
                rounds.append(values)
                print(f"Round {index + 1}: {values}", flush=True)
    check_profile(base_path, level)
    check_profile(head_path, head_level)
    archive_sizes = [path.stat().st_size for path in (base_path, head_path)]
    if any([a["stored"], h["stored"], b["stored"]] != [archive_sizes[0], archive_sizes[1], archive_sizes[0]]
           for a, h, b in rounds):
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
    speed = {"C": compression_info(rounds),
             "D": speed_result([[r["D"] for r in triplet] for triplet in rounds], same_invocation=same_invocation,
                               declared=declared_speed.get(level))}
    failed = archive_state == "FAIL" or speed["D"]["state"] == "FAIL"
    receipt = {"level": level, "control": case, "base": args.base_sha, "head": args.head_sha,
               "worker_sha256": worker_digests, "archive_sizes": archive_sizes,
               "archive_sha256": digests, "archive_state": archive_state, "archive_reason": archive_reason,
               "released_decoder": {"tag": args.release_tag, "commit": args.release_sha} if release_checked else None,
               "speed": speed, "phases": phase_summary(rounds), "rounds": rounds, "would_fail": failed}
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
    placed = [row for row in sorted(rows, key=lambda row: row["level"]) if row.get("phases")]
    if placed:
        lines += ["", "Decode buffers, bytes past a 4096-byte boundary (input, output, input - output) and the D change there:", ""]
    for row in placed:
        met = "; ".join(f"{tuple(m['base'])}" + ("" if m["base"] == m["head"] else f" → {tuple(m['head'])}") + f" {m['change']:+.2%}"
                        for m in row["phases"]["met"])
        lines.append(f"- level {row['level']}: {'base and PR alike' if row['phases']['same'] else 'BASE AND PR DIFFER'}: {met}")
    return "\n".join(lines) + "\n"


def summarize(args):
    files = sorted(args.input.glob("perfguard-*/perfguard-result.json"))
    rows = [json.loads(path.read_text(encoding="utf-8")) for path in files]
    production = [row for row in rows if row["control"] is None]
    controls = {row["control"]: row for row in rows if row["control"]}
    control_failures = 0
    print("## Performance guard\n")
    if production:
        print(render(production))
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
               or control_failures or any(row["would_fail"] for row in production))


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    modes = cli.add_subparsers(dest="mode", required=True)
    run = modes.add_parser("measure")
    for name in ("base", "head", "input", "work", "output", "event"):
        run.add_argument(f"--{name}", type=Path, required=True)
    run.add_argument("--level", type=int, choices=LEVELS, required=True)
    run.add_argument("--control", choices=CONTROLS)
    run.add_argument("--declared", default="")
    run.add_argument("--declared-speed", default="")
    run.add_argument("--phases", type=parse_phases, default=[None], metavar="malloc|IN:OUT[,...]")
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
