#!/usr/bin/env python3
# gen.py - inputs of the DENSE-level fixtures (TRINITY-DENSEL-EMBED-1, ACEAPEX-DENSEL-LEVEL-1), deterministic (xorshift, no random module). Usage: gen.py <out dir>
import sys, os
s = 0x9E3779B97F4A7C15
M = 0xFFFFFFFFFFFFFFFF
def rnd():
    global s
    s ^= (s << 13) & M; s ^= s >> 7; s ^= (s << 17) & M
    return s
W = [b"the ", b"block ", b"archive ", b"genome ", b"of ", b"and\n", b"Context ", b"DENSE "]
def text(n, crlf=False):
    o = bytearray()
    while len(o) < n:
        w = W[rnd() % 8]
        if crlf: w = w.replace(b"\n", b"\r\n")
        o += w
    return bytes(o[:n])
def dna(n):
    o = bytearray(); col = 0
    while len(o) < n:
        o += b"ACGT"[rnd() & 3:(rnd() & 3) + 1] or b"A"; col += 1
        if col == 60: o += b"\n"; col = 0
    return bytes(o[:n])
def rand(n): return bytes(rnd() & 255 for _ in range(n))
def x86(n):   # near calls E8 rel32 among other bytes: the E8/E9 filter
    o = bytearray()
    while len(o) < n:
        if rnd() % 6 == 0: o += b"\xE8" + (((rnd() % 4096) - 2048) & 0xFFFFFFFF).to_bytes(4, "little")
        else: o.append(rnd() % 7 + 0x40)
    return bytes(o[:n])
def walk(n):  # 8-bit random walk: the delta filter
    o = bytearray(); v = 0
    for _ in range(n): v = (v + rnd() % 7 - 3) & 255; o.append(v)
    return bytes(o)
d = sys.argv[1]; os.makedirs(d, exist_ok=True)
cases = {"dense_text_64k": text(65536), "dense_crlf_40k": text(40000, True), "dense_dna_100k": dna(100000), "dense_rand_70k": rand(70000),
         "dense_allbytes_256k": bytes(i & 255 for i in range(262144)), "dense_one": b"Z", "dense_x86_100k": x86(100000), "dense_walk_100k": walk(100000)}
for k, v in cases.items(): open(os.path.join(d, k), "wb").write(v)
