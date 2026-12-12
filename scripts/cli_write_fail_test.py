#!/usr/bin/env python3
"""cli_write_fail_test.py - claim head_cli_write_fail (CLI-WRITE-1, 2.8.x): a write error while `aceapex d` writes the original
is an error. Until 2.8.0 the fast profile ignored a failed fopen / fwrite / fclose: exit 0, and on a full disk the truncated
temporary file was renamed to FILE. For every profile of the build (fast levels 1 and 4, default 12, CM 21, BWT 22 when built
in) on a seeded 3 MB input:
  (a) `d --out /dev/full` (ENOSPC on every write)            -> exit 1;
  (b) `d --out FILE` with RLIMIT_FSIZE = half the original (EFBIG, SIGXFSZ ignored) -> exit 1, FILE absent, no temporary
      file left;
  (c) control: `d --out FILE` without the limit -> exit 0 and FILE == input (the checks can tell success from failure);
  (d) `r --out FILE` of the whole input under the same limit -> exit 1.
Prints one judge line. Usage: cli_write_fail_test.py ./aceapex"""
import glob, os, random, resource, shutil, signal, subprocess, sys, tempfile
cli = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else "./aceapex")
d = tempfile.mkdtemp(prefix="ax_wfail_"); r = random.Random(20261209)
words = [b"the ", b"archive ", b"of ", b"block ", b"genome\n", b"decoder ", b"ACGT", b"\x00\x01"]
src = b"".join(words[r.randrange(8)] for _ in range(600000))[:3000000]   # 3 MB: 3 fast blocks, so d at the default threads takes the mapped output (CLI-MT-1)
open(f"{d}/in", "wb").write(src)
lim = len(src) // 2
def limited():
    signal.signal(signal.SIGXFSZ, signal.SIG_IGN)
    resource.setrlimit(resource.RLIMIT_FSIZE, (lim, lim))
def run(args, pre=None):
    return subprocess.run([cli] + args, capture_output=True, preexec_fn=pre, env={"PATH": os.environ.get("PATH", "")}).returncode
fails = []; n = 0; levels = []
for L in (1, 4, 12, 21, 22):
    z = f"{d}/z{L}.aet"
    if run(["c", "--in", f"{d}/in", "--out", z, "--level", str(L), "--threads", "2"]) != 0:
        if L == 22: continue                                  # a build without the BWT codec refuses level 22
        fails.append(f"c{L}"); continue
    levels.append(L)
    n += 1; rc = run(["d", "--in", z, "--out", "/dev/full"]);                       rc == 1 or fails.append(f"L{L}:/dev/full rc={rc}")
    out = f"{d}/o{L}"
    n += 1; rc = run(["d", "--in", z, "--out", out], limited)
    left = glob.glob(out + ".aceapex-tmp.*")
    (rc == 1 and not os.path.exists(out) and not left) or fails.append(f"L{L}:fsize rc={rc} file={os.path.exists(out)} tmp={len(left)}")
    n += 1; rc = run(["d", "--in", z, "--out", out])
    (rc == 0 and os.path.exists(out) and open(out, "rb").read() == src) or fails.append(f"L{L}:control rc={rc}")
    n += 1; rc = run(["r", "--in", z, "--out", f"{d}/r{L}", "--region", "0", str(len(src))], limited); rc == 1 or fails.append(f"L{L}:region rc={rc}")
shutil.rmtree(d)
ok = not fails and levels[:4] == [1, 4, 12, 21]
print(f"head_cli_write_fail\t{'pass' if ok else 'fail'}\t{n - len(fails)}/{n} checks, levels {','.join(map(str, levels))}: d --out /dev/full exit 1; d --out FILE under RLIMIT_FSIZE {lim} B exit 1, no FILE, no temporary file; control without the limit exit 0 and FILE == input; r under the limit exit 1{'; failed: ' + ' '.join(fails) if fails else ''}")
sys.exit(0 if ok else 1)
