# Regression inputs for LZ-TINY-1 (03.12.2026; trigger: OTel Collector GHSA-vf52-ppm4-c35w, a 10-byte zstd frame -> a
# 512 MiB allocation). Archives of 300 B - 7 KB whose header fields are each inside the checks of 2.6.4-2.7.0, built so
# that orig is large through many blocks of the largest legal size (block_size = 64 MiB = ACEAPEX_MAX_BLOCK): the
# checks of 2.6.4 bound the literal stream by orig and the token streams by 4 x orig + 1 MiB, which nb = 1 and
# block_size <= 4 KiB (the inputs of ../c99_alloc and ../cpp_alloc) kept small. Each asks a decoder for a buffer far above
# what its bytes can produce, before a byte of it is decoded. Written byte for byte by this script.
import struct
MB64 = 64 << 20
def v2(nb, bs, orig, zs, table, streams):
    h = b"ACEPX2\0\0" + struct.pack("<IQII", 2, orig, bs, nb) + b"\0"*8 + struct.pack("<QQQQ", *zs)
    return h + table + streams
def bo(*v): return struct.pack("<8Q", *v)   # lit_off, off_off, len_off, cmd_off, lit_sz, off_sz, len_sz, cmd_sz
def table(nb, first):                       # block 0's slices as given, every later block empty and contiguous after it
    lo, oo, no, co = first[4], first[5], first[6], first[7]
    return bo(*first) + b"".join(bo(lo, oo, no, co, 0, 0, 0, 0) for _ in range(nb - 1))

NB = 100; ORIG = NB * MB64                  # 6.7 GB claimed by 68 + 64 x 100 B of header and table

# t_lit4p: the 4-part literal layout (§3.2.1, the default of levels >= 3 on non-DNA input) with S = orig: part 0 decodes to
# ceil(S/4) = 1.68 GB and is stored as 1 byte. Block 0 takes 1 literal: a region of 1 byte sizes the part buffer (1.68 GB).
lit = struct.pack("<Q", (1 << 62) | ORIG) + struct.pack("<4Q", 1, 0, 0, 0) + b"\0"
open("t_lit4p.aet", "wb").write(v2(NB, MB64, ORIG, (len(lit), 0, 0, 0), table(NB, (0,0,0,0, 1,0,0,0)), lit))

# t_litch: the chunked literal layout (§3.2.2) with one chunk CH = S = orig (6.7 GB; CH >= 65536 and a multiple of 4096,
# NW = 1), stored as 1 byte: the chunk buffer is 6.7 GB.
lit = struct.pack("<QQ", (1 << 62) | (1 << 61) | ORIG, ORIG) + struct.pack("<Q", 1) + b"\0"
open("t_litch.aet", "wb").write(v2(NB, MB64, ORIG, (len(lit), 0, 0, 0), table(NB, (0,0,0,0, 1,0,0,0)), lit))

# t_tokwin: one block of 64 MiB (nb = 1). The offset stream declares 16 chunks of 16 MiB (256 MiB = 4 x block_size, inside
# the 2.6.4 bounds: chunk <= 16 MiB, stream <= 4 x orig + 1 MiB, block slice <= 4 x block_size + 4 KiB), each stored as
# 1 byte. Block 0's offset slice is the whole stream: it spans 16 chunks and the assembly window is 256 MiB.
CH = 16 << 20; S = 16 * CH
off = struct.pack("<Q", ((CH >> 12) << 48) | S) + struct.pack("<16Q", *([1] * 16)) + b"\0" * 16
open("t_tokwin.aet", "wb").write(v2(1, MB64, MB64, (0, len(off), 0, 0), bo(0,0,0,0, 0,S,0,0), off))

# t_claim: the output claim alone. 100 blocks of 64 MiB, all streams empty: every block fails to decode (a block of 64 MiB
# from no tokens). A caller that sizes the output from aceapex_decoded_size before decoding (Python Archive.decompress,
# axdec d) asks for 6.7 GB on 6.5 KB.
open("t_claim.aet", "wb").write(v2(NB, MB64, ORIG, (0, 0, 0, 0), table(NB, (0,0,0,0, 0,0,0,0)), b""))

# t_littag: t_litch with tagged chunks (bit 60): the one chunk is mode 0 (a zstd frame after the mode byte) of 1 byte -
# the bound by mode, checked before the chunk's buffer (C99 cur_chunk_get, C++ ax_lit_chunks / lit_range / stream).
lit = struct.pack("<QQ", (1 << 62) | (1 << 61) | (1 << 60) | ORIG, ORIG) + struct.pack("<Q", 2) + b"\0\0"
open("t_littag.aet", "wb").write(v2(NB, MB64, ORIG, (len(lit), 0, 0, 0), table(NB, (0,0,0,0, 1,0,0,0)), lit))

# t_litrans: the same with mode 3 (open plain, one rANS piece): a rANS piece of ~166 B decodes any length, so no bound by
# bytes exists (residual, a format-valid bomb); here the piece is 1 byte (invalid). Only the opt-in ACEAPEX_LZ_MEM_LIMIT
# refuses it before the chunk's 6.7 GB buffer - the judge runs it under that limit only.
lit = struct.pack("<QQ", (1 << 62) | (1 << 61) | (1 << 60) | ORIG, ORIG) + struct.pack("<Q", 3) + b"\x03\x01\0"
open("t_litrans.aet", "wb").write(v2(NB, MB64, ORIG, (len(lit), 0, 0, 0), table(NB, (0,0,0,0, 1,0,0,0)), lit))
