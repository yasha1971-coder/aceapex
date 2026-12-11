#!/usr/bin/env python3
# gen_bwt.py - inputs of the BWT-level fixtures (BWT-1), deterministic (xorshift, no random module). Usage: gen_bwt.py <out dir>
import sys, os
s = 0x9E3779B97F4A7C15
def rnd():
    global s
    s ^= (s << 13) & 0xFFFFFFFFFFFFFFFF; s ^= s >> 7; s ^= (s << 17) & 0xFFFFFFFFFFFFFFFF
    return s
W = [b"the ", b"block ", b"archive ", b"genome ", b"of ", b"and\n", b"Context ", b"BURROWS "]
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
d = sys.argv[1]; os.makedirs(d, exist_ok=True)
cases = {"bwt_text_64k": text(65536), "bwt_crlf_40k": text(40000, True), "bwt_dna_100k": dna(100000), "bwt_rand_70k": rand(70000),
         "bwt_allbytes_256k": bytes(i & 255 for i in range(262144)), "bwt_empty": b"", "bwt_one": b"Z",
         "bwt_text_8m": text(8 << 20)}
for k, v in cases.items(): open(os.path.join(d, k), "wb").write(v)
