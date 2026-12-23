#!/usr/bin/env python3
"""cli_test.py - the command-line half of claim head_unknown_version: `aceapex d` to a file and to stdout, `aceapex r`, axdec (checked,
--no-check, region) and the Python package on archives relabelled with an unknown version: non-zero exit, nothing on stdout, no output
file, DecodeError. Usage: cli_test.py <aceapex> <axdec> <libaceapex_decode.so> <tmp dir> <archive> ..."""
import os, struct, subprocess, sys
A, X, SO, T = sys.argv[1:5]; os.environ["ACEAPEX_DECODE_SO"] = SO; sys.path.insert(0, "python")
import aceapex
n = 0; bad = []
f, o = os.path.join(T, "uv_in.aet"), os.path.join(T, "uv_out")
for path in sys.argv[5:]:
    b = open(path, "rb").read(); tag = "empty" if len(b) == 68 else "v%d" % b[8]
    for u in (0, 1, 10, 11, 99, 0x102, 0x02000000, 0x80000002, 0xFFFFFFFF):
        z = bytearray(b); struct.pack_into("<I", z, 8, u); open(f, "wb").write(z)
        for name, c in (("d file", [A, "d", "--in", f, "--out", o]), ("d -", [A, "d", "--in", f, "--out", "-"]), ("r", [A, "r", "--in", f, "--out", o, "--region", "0", "1"]),
                        ("axdec", [X, f, o]), ("axdec --no-check", [X, "--no-check", f, o]), ("axdec region", [X, f, o, "0", "1"])):
            if os.path.exists(o): os.remove(o)
            p = subprocess.run(c, capture_output=True, timeout=60); n += 1
            if p.returncode <= 0 or p.stdout or os.path.exists(o): bad.append("%s as %d: %s rc %d, stdout %d B, file %s" % (tag, u, name, p.returncode, len(p.stdout), os.path.exists(o)))
        n += 1
        try: aceapex.open(bytes(z)).read(0, 1); bad.append("%s as %d: python accepted" % (tag, u))
        except aceapex.DecodeError: pass
print("%d/%d%s" % (n - len(bad), n, "; first: " + bad[0] if bad else "")); sys.exit(1 if bad else 0)
