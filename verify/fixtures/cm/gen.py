#!/usr/bin/env python3
# gen.py - inputs of the CM-profile fixtures (header version 4, docs/CM-1.md 2a / 7), deterministic (xorshift, no random module):
#   cm_text_64k   words and lines (the dictionary stages)
#   cm_crlf_40k   text with CRLF line breaks only (the CRLF stage)
#   cm_mix_100k   text, DNA lines and noise in turn; encoded with ACEAPEX_BS=32768 (4 blocks)
# Usage: gen.py <out dir>
import sys
s = 0x9E3779B97F4A7C15
def rnd():
    global s
    s ^= (s << 13) & 0xFFFFFFFFFFFFFFFF; s ^= s >> 7; s ^= (s << 17) & 0xFFFFFFFFFFFFFFFF
    return s
W = [b"the ", b"block ", b"archive ", b"genome ", b"of ", b"and\n", b"Context ", b"MIXING "]
def text(n, crlf=False):
    o = bytearray()
    while len(o) < n:
        w = W[rnd() % 8]
        if crlf: w = w.replace(b"\n", b"\r\n")
        o += w
    o = o[:n]
    if crlf and o.endswith(b"\r"): o[-1:] = b"x"
    return bytes(o)
def mix(n):
    o = bytearray()
    while len(o) < n:
        k = rnd() % 3
        if k == 0: o += text(2000)
        elif k == 1: o += bytes(b"ACGT"[rnd() % 4] for _ in range(1500)) + b"\n"
        else: o += bytes(rnd() & 255 for _ in range(500))
    return bytes(o[:n])
d = sys.argv[1]
open(d + "/cm_text_64k", "wb").write(text(65536))
open(d + "/cm_crlf_40k", "wb").write(text(40960, crlf=True))
open(d + "/cm_mix_100k", "wb").write(mix(102400))
