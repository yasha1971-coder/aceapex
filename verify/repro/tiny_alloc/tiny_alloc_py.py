"""tiny_alloc_py.py - claim head_lz_tiny_python (2.7.1, LZ-TINY-1): the Python package on verify/repro/tiny_alloc.
Each case runs in a fresh interpreter (its peak RSS from getrusage):
  t_claim decompress()      DecodeError, peak RSS under 256 MiB (v2.7.0: ctypes.create_string_buffer zero-filled the
                            claimed 6.7 GB first - 6.5 GB of RSS)
  t_claim decompress(max_size=1 MiB)   DecodeError naming max_size, before the decoder runs
  t_lit4p, t_litch, t_littag, t_tokwin   open() or read(0, 1) raises DecodeError, peak RSS under 256 MiB
Control (the gate must be able to fail): a child that allocates a buffer of t_claim's declared size the 2.7.0 way (capped at
1.5 GiB, for small CI machines) and writes it with incompressible bytes must exceed 1 GiB of peak RSS, or the measurement does
not see what it claims to.
Usage: python3 tiny_alloc_py.py <dir of tiny_alloc>   (ACEAPEX_DECODE_SO and PYTHONPATH as for the package tests)
Prints one line: head_lz_tiny_python <pass|fail> <detail>."""
import os, subprocess, sys

CHILD = r'''
import resource, sys, aceapex, ctypes
path, case = sys.argv[1], sys.argv[2]
out = "ok"
try:
    if case == "control":
        a = aceapex.open(open(path, "rb").read()); k = min(a.size, 1536 << 20); b = ctypes.create_string_buffer(k)
        # the bytes written are incompressible (a random 1 MiB block repeated): macOS's memory compressor can keep zero pages
        # out of the resident set, so a zero-filled buffer alone does not always show in ru_maxrss there (CI, PR #83)
        import os; blk = os.urandom(1 << 20)
        for o in range(0, k, 1 << 20): ctypes.memmove(ctypes.addressof(b) + o, blk, min(1 << 20, k - o))
        out = "allocated"
    else:
        a = aceapex.open(open(path, "rb").read())
        if case == "decompress": a.decompress()
        elif case == "max_size": a.decompress(max_size=1 << 20)
        else: a.read(0, 1)
except aceapex.DecodeError as e:
    out = "DecodeError: " + str(e)
except MemoryError:
    out = "MemoryError"
print(out, resource.getrusage(resource.RUSAGE_SELF).ru_maxrss)
'''

def run(path, case):
    p = subprocess.run([sys.executable, "-c", CHILD, path, case], capture_output=True, text=True, timeout=300)
    line = (p.stdout.strip().splitlines() or ["died " + str(p.returncode) + " 0"])[-1]
    msg, rss = line.rsplit(" ", 1)
    # ru_maxrss: KiB on Linux, bytes on macOS
    return msg, int(rss) // (1024 * 1024 if sys.platform == "darwin" else 1024)   # MiB

d = sys.argv[1]; bad = []; parts = []
for name, case in [("t_claim", "decompress"), ("t_claim", "max_size"), ("t_lit4p", "read"), ("t_litch", "read"),
                   ("t_littag", "read"), ("t_tokwin", "read")]:
    msg, rss = run(os.path.join(d, name + ".aet"), case)
    ok = msg.startswith("DecodeError") and rss < 256 and (case != "max_size" or "max_size" in msg)
    parts.append(f"{name} {case}: {msg[:40]}, {rss} MiB"); bad += [] if ok else [name + " " + case]
msg, rss = run(os.path.join(d, "t_claim.aet"), "control")
ctl = rss > 1024
parts.append(f"control (the claim allocated the 2.7.0 way, written with incompressible bytes, at most 1.5 GiB): {msg}, {rss} MiB")
if not ctl: bad.append("control did not exceed 1 GiB")
print("head_lz_tiny_python\t%s\t%s" % ("fail" if bad else "pass", "; ".join(parts) + ("; FAIL: " + ", ".join(bad) if bad else "")))
sys.exit(1 if bad else 0)
