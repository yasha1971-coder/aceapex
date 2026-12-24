#!/usr/bin/env python3
# spec_reader.py - a reader of ACEPX2 version 9 written from docs/FORMAT_DENSE.md alone (table df1 is read out of the document), slow and plain.
# It exists to keep the document complete: claim head_dense_spec compares its output and its digests with the library's archives.
# Usage: spec_reader.py <FORMAT_DENSE.md> <xxh3 shared library: uint64 h(const void*, size_t)> <archive> <output>. Exit 0, or 1 with the refusal.
import ctypes, re, struct, sys

class Refused(Exception): pass
def need(c, why):
    if not c: raise Refused(why)
def u24(b, p): return b[p] | b[p + 1] << 8 | b[p + 2] << 16

def table(doc):
    t = {}
    for m in re.finditer(r'^\| ([0-9A-F])x \|(.*)\|$', open(doc, encoding='utf-8').read(), re.M):
        for lo, cell in enumerate(m.group(2).split('|')):
            k, a = cell.split(); lit, ln = a.split(','); t[int(m.group(1), 16) << 4 | lo] = (k, int(lit), int(ln))
    need(sorted(t) == list(range(256)), 'the document has no complete table df1')
    return [t[c] for c in range(256)]

def crc32c(b):
    c = 0xFFFFFFFF
    for x in b:
        c ^= x
        for _ in range(8): c = c >> 1 ^ (0x82F63B78 if c & 1 else 0)
    return c ^ 0xFFFFFFFF

def huffman(s, m):                                                           # 4.4
    need(len(s) >= 137, 'Huffman stream size')
    L = [s[a >> 1] >> (4 * (a & 1)) & 15 for a in range(256)]; used = [a for a in range(256) if L[a]]
    kraft = sum(1 << (11 - L[a]) for a in used if L[a] <= 11)
    need(max(L) <= 11 and (kraft == 1 << 11 or (len(used) == 1 and L[used[0]] == 1)), 'Huffman lengths')
    code = 0; last = 0; dec = {}
    for a in sorted(used, key=lambda a: (L[a], a)):
        code <<= L[a] - last; last = L[a]; dec[last, code] = a; code += 1
    if len(used) == 1: dec[1, 1] = used[0]
    sz = [u24(s, 128), u24(s, 131), u24(s, 134)]
    need(min(sz) >= 8 and 137 + sum(sz) + 8 <= len(s), 'Huffman sub-streams')
    sz.append(len(s) - 137 - sum(sz)); q = (m + 3) // 4; out = bytearray(); at = 137
    for j in range(4):
        run = max(0, min(m, (j + 1) * q) - min(m, j * q)); bits = 8 * (sz[j] - 8); b = 0
        for _ in range(run):
            c = 0; l = 0
            while True:                                                      # bit-reversed codes, LSB first: the first bit is the code's top bit
                need(b < bits, 'Huffman bit budget')
                c = c << 1 | (s[at + (b >> 3)] >> (b & 7) & 1); b += 1; l += 1
                if (l, c) in dec: out.append(dec[l, c]); break
        at += sz[j]
    return bytes(out)

def frame(f, n, mem, T, xxh):                                                # 4
    need(len(f) >= 9 and f[0] == 1 and int.from_bytes(f[1:8], 'little') == n and f[8] in (0xA1, 0xE1), 'frame header')
    p = 9; filt = b''
    if f[8] & 0x40:
        need(len(f) - p >= 4, 'filter count'); nf = struct.unpack_from('<I', f, p)[0]; p += 4
        need(nf == max(1, (n + (1 << 20) - 1) >> 20) and nf <= len(f) - p, 'filter count'); filt = f[p:p + nf]; p += nf
        need(max(filt) <= 5, 'filter byte')
    need(p < len(f) and f[p] == 24, 'frame log'); p += 1
    out = bytearray(); rep = 0; dig = b''; first = True
    while first or len(out) < n:
        first = False; need(len(f) - p >= 18, 'E block header')
        bo, tc, lc, c0, c1, c2 = (u24(f, p + 3 * k) for k in range(6)); p += 18; start = len(out)
        need(start + bo <= n and tc <= bo and lc <= bo and max(c0, c1, c2) <= tc, 'E block sizes')
        need(tc + 64 + lc + 192 + sum(max(c, tc) + 64 for c in (c0, c1, c2)) <= mem, 'E block memory')
        S = []
        for m in (tc, lc, c0, c1, c2):
            need(len(f) - p >= 4, 'stream header'); mode = f[p]; size = u24(f, p + 1); p += 4; need(size <= len(f) - p, 'stream size')
            s = f[p:p + size]; p += size
            if mode == 0: need(size == m, 'raw stream size')
            elif mode == 1: s = huffman(s, m)
            else: raise Refused('stream mode')
            S.append(s)
        cmd, lits, off = S[0], S[1], S[2:]; li = 0; oi = [0, 0, 0]
        for c in cmd:
            k, lit, ln = T[c]
            need(len(out) + lit + ln <= n - 32 and lit <= lc - li, 'token bounds'); out += lits[li:li + lit]; li += lit
            if ln == 0: continue
            if k != 'R':
                v = 0
                for i in range({'S': 1, 'N': 2, 'F': 3}[k]): need(oi[i] < len(off[i]), 'offset bytes'); v |= off[i][oi[i]] << (8 * i); oi[i] += 1
                rep = 33 + v
            need(0 < rep <= len(out), 'distance')
            for _ in range(ln): out.append(out[-rep])
        need(oi == [c0, c1, c2] and len(out) + lc - li == start + bo, 'E block end'); out += lits[li:]
        dig += struct.pack('<Q', xxh(bytes(out[start:])))
    need(p == len(f), 'frame end'); dig = xxh(dig + filt)
    for c, v in enumerate(filt):                                             # 4.1
        o = c << 20; k = min(n - o, 1 << 20); i = 0
        if v == 1:
            while i + 5 <= k:
                if out[o + i] in (0xE8, 0xE9):
                    x = struct.unpack_from('<I', out, o + i + 1)[0]; struct.pack_into('<I', out, o + i + 1, (x - (i + 5)) & 0xFFFFFFFF); i += 5
                else: i += 1
        elif v >= 2:
            for i in range(v - 1, k): out[o + i] = (out[o + i] + out[o + i - (v - 1)]) & 255
    return bytes(out), dig

def archive(a, T, xxh):                                                      # 1, 2
    need(len(a) >= 68, 'header'); mg, ver, orig, bs, nb, hx, prof, mem, tcrc, hcrc, pay, rsv = struct.unpack_from('<8sIQIIQIIIIQQ', a)
    need(mg == b'ACEPX2\0\0' and ver == 9 and prof == 6 and rsv == 0 and orig > 0 and 1 <= bs <= 1 << 24, 'header fields')
    need(crc32c(a[:48] + bytes(4) + a[52:68]) == hcrc and nb == (orig + bs - 1) // bs and 1 <= mem <= 16384, 'header fields')
    tab = a[68:68 + 8 * (nb + 1)]; need(len(a) == 68 + 8 * (nb + 1) + pay and crc32c(tab) == tcrc, 'table')
    of = struct.unpack('<%dQ' % (nb + 1), tab); need(of[0] == 0 and of[-1] == pay and all(x < y for x, y in zip(of, of[1:])), 'table offsets')
    out = b''; base = 68 + 8 * (nb + 1); kinds = [0, 0]
    for b in range(nb):
        r = a[base + of[b]:base + of[b + 1]]; n = min(bs, orig - b * bs); need(r[0] <= 1, 'block kind'); kinds[r[0]] += 1
        if r[0] == 0: need(len(r) == 5 + n and crc32c(r[5:]) == struct.unpack_from('<I', r, 1)[0], 'stored block'); out += r[5:]
        else:
            need(len(r) >= 9, 'block size'); o, dig = frame(r[9:], n, mem * 1024, T, xxh); need(dig == struct.unpack_from('<Q', r, 1)[0], 'digest'); out += o
    need(xxh(out) == hx, 'XXH3-64 of the original'); return out, kinds

if __name__ == '__main__':
    lib = ctypes.CDLL(sys.argv[2]); lib.h.restype = ctypes.c_uint64; lib.h.argtypes = [ctypes.c_char_p, ctypes.c_size_t]
    try: o, k = archive(open(sys.argv[3], 'rb').read(), table(sys.argv[1]), lambda b: lib.h(b, len(b)))
    except Refused as e: print('refused:', e); sys.exit(1)
    open(sys.argv[4], 'wb').write(o); print('%d bytes, %d stored blocks, %d frames' % (len(o), k[0], k[1]))
