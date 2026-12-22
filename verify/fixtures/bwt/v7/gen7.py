#!/usr/bin/env python3
# gen7.py - input of the version-7 fixture (BWT-TAR-1): a ustar archive of three records, deterministic (xorshift, no random module):
# a.txt 100 000 B of words; big.bin 9 MiB of one 4 KiB pseudo-random chunk repeated (a record of TAR_MIN bytes or more: its own block);
# z.txt 3 000 B of words; then the two end blocks. Layout: [a.txt] [big.bin] [z.txt + end blocks] - not that of 8 MiB blocks, so the
# encoder writes version 7. Usage: gen7.py <out file>
import sys
s = 0x9E3779B97F4A7C15
def rnd():
    global s
    s ^= (s << 13) & 0xFFFFFFFFFFFFFFFF; s ^= s >> 7; s ^= (s << 17) & 0xFFFFFFFFFFFFFFFF
    return s
W = [b"the ", b"block ", b"archive ", b"genome ", b"of ", b"and\n", b"Context ", b"BURROWS "]
def text(n):
    o = bytearray()
    while len(o) < n: o += W[rnd() % 8]
    return bytes(o[:n])
def record(name, data):
    h = bytearray(512); h[0:len(name)] = name; h[100:107] = b"0000644"; h[108:115] = b"0001750"; h[116:123] = b"0001750"
    h[124:135] = b"%011o" % len(data); h[136:147] = b"14732451060"; h[156] = ord("0"); h[257:263] = b"ustar\0"; h[263:265] = b"00"
    h[148:156] = b" " * 8; h[148:155] = b"%06o\0" % sum(h); h[155] = ord(" ")
    return bytes(h) + data + b"\0" * ((512 - len(data) % 512) % 512)
chunk = bytes(rnd() & 255 for _ in range(4096))
t = record(b"a.txt", text(100000)) + record(b"big.bin", chunk * (9 * 256)) + record(b"z.txt", text(3000)) + b"\0" * 1024
open(sys.argv[1], "wb").write(t)
