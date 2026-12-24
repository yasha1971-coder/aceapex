# ACEPX2 header version 9 — the DENSE profile, and the DENSE-L frame

Status: released in ACEAPEX 2.13.0 (ACEAPEX-DENSEL-LEVEL-1). No release up to 2.12.0 reads version 9: they refuse it with an error code.
- **The frame (section 4)** is also what block method 2 of header version 7 (CLD2, [FORMAT_BWT.md](FORMAT_BWT.md) 6.5) is built from.
- **The container (sections 1-3)** comes from the draft TRINITY-DENSEL-EMBED-1 (PR #100, never merged: header version 6 and profile 4 there,
  both since taken by the FASTQ profile). It differs from the draft by its numbers and by the digest of every frame (2.1).

The profile keeps the two properties of ACEPX2: every block is independent (regions and parallel decode by block), and the
archive is the same bytes on every host. Each block is one DENSE-L frame: an LZ stream of byte-aligned tokens from a fixed table,
coded per E block in five Huffman or raw streams, after an optional filter per 1 MiB (x86 E8/E9, byte delta).

Library level 27, CLI `--profile dense` (= `--level 27`). The empty input is a version-2 archive (one header), as in every
profile. A library built without `AX_BWT` (no libsais) refuses level 27 and version 9 with `ACEAPEX_ERR_DATA`; there is no
fallback to another profile. Until 2.12.0 level 27 was an unlisted level that wrote the default profile, as level 14.

All integers are little-endian. CRC32C as in FORMAT_BWT.md (Castagnoli, reflected; "123456789" → 0xE3069283).

## 1. Archive

### Header — 68 bytes, the same size and first 36 bytes as versions 2 to 5

| offset | size | field | value |
|---|---|---|---|
| 0 | 8 | magic | `ACEPX2\0\0` |
| 8 | 4 | version | 9 |
| 12 | 8 | orig_size | bytes of the original, > 0 |
| 20 | 4 | block_size | 1 ≤ block_size ≤ 2^24 (16 MiB); the reference encoder writes 16 MiB |
| 24 | 4 | num_blocks | ceil(orig_size / block_size) |
| 28 | 8 | xxhash | XXH3-64 of the original |
| 36 | 4 | profile | 6 = DENSE |
| 40 | 4 | mem_kib | KiB of buffers one block decoder needs besides its output (§3), ≥ 1 |
| 44 | 4 | table_crc | CRC32C of the block table (`num_blocks + 1` u64) |
| 48 | 4 | header_crc | CRC32C of the 68 header bytes computed with this field (bytes 48..51) set to 0 |
| 52 | 8 | payload_size | bytes of the payload, ≥ num_blocks |
| 60 | 8 | reserved | 0 |

### Block table

As version 5: `num_blocks + 1` u64 offsets from the start of the payload, `offs[0] = 0`, strictly increasing,
`offs[num_blocks] = payload_size`; the archive is exactly `68 + 8·(num_blocks + 1) + payload_size` bytes. Block b decodes to
`blen(b) = min(block_size, orig_size − b·block_size)` bytes.

Every decode - whole, region, ranges, stream - checks the digest (2.1) or CRC32C of every block it decodes, so changed bytes are refused
by the plain functions too. `aceapex_decompress_ex` with `ACEAPEX_VERIFY_XXH3`, the stream decoder with `ACEAPEX_STREAM_VERIFY` and the CLI
check the XXH3-64 of the whole original as well.

## 2. Block

    u8   kind           0 = stored, 1 = DENSE-L frame; any other value is refused
    kind 0:  u32 crc    CRC32C of the original bytes of the block, then exactly blen(b) bytes (the block is 5 + blen(b) bytes)
    kind 1:  u64 digest (2.1), then the frame (§4), the rest of the block

The reference encoder writes the frame unless the stored block is not larger.

### 2.1 Digest
XXH3-64 (seed 0) of the list, its u64 little-endian: for every E block of the frame in order, the u64 XXH3-64 of the bytes it makes, taken before the inverse filters;
then the frame's filter bytes (nf bytes; none when the frame has no filter block). A reader refuses the block when the digest differs.
The bytes are hashed E block by E block, before the filters are undone, because they are still in the cache then; the filters are a
bijection given their bytes, which the list contains.

## 3. Memory a reader may be asked for

A frame decodes straight into the block's output (exactly blen(b) bytes; no write past it). Its other buffers are those of one E
block's five streams:

    need(E block) = (tc + 64) + (lc + 192) + Σ over the offset streams k of (max(ck, tc) + 64)

(tc commands, lc literals, c0..c2 offset bytes, §4.3). The 4 KiB table a Huffman decoder needs is not part of `need` and not compared
with `mem_kib`. Checked before anything is allocated:
1. `mem_kib · 1024 ≤ ACEAPEX_DENSE_MEM_LIMIT`, the reader's limit per decoding thread (16 MiB in the reference library; the
   reference encoder needs about 0.05–2.6 MiB); `mem_kib` = 0 is refused;
2. per E block, before its buffers: `need ≤ mem_kib · 1024`.
The encoder writes `mem_kib` = the largest need of the archive's E blocks.

## 4. Frame (version 1)

One frame = the compressed form of one block (≤ 2^24 bytes). Frames share nothing.

| field | size | value |
|---|---|---|
| version | u8 | 1 |
| n | u56 | decoded size = blen(b) |
| flags | u8 | 0xA1 or 0xE1: bit 7 = 1 (entropy-coded streams), bit 6 = filter block present, bit 5 = 1 (frame log present), bits 0–4 = table id 1 |
| filter block | 4 + nf | only when flags & 0x40: u32 nf = max(1, ⌈n / 2^20⌉) exactly, then nf bytes, one per 1 MiB chunk |
| frame log | u8 | 24 |
| E blocks | … | at least one; together exactly n bytes; n = 0: exactly one empty E block |

The frame ends exactly after its last E block. Any other flags value, nf, filter byte or frame log is refused.

### 4.1 Filters (undone after all E blocks, per chunk c = bytes [c·2^20, min(n, (c+1)·2^20)))
- 0: none.
- 1: x86 E8/E9: i from 0 while i + 5 ≤ chunk length: if byte i is E8 or E9, the u32 at i + 1 becomes u32 − (i + 5) (mod 2^32), i += 5; else i += 1.
- 2…5: byte delta, stride s = value − 1: for i ≥ s in increasing order, b[i] = b[i] + b[i − s] (mod 256).

The encoder chooses per chunk (not normative): E8/E9 when the chunk has ≥ 400 calls / jumps with |rel32| < 2^20 per MiB; else delta
with the stride of the lowest order-0 entropy when the raw chunk has ≥ 7 bits / byte and the delta saves ≥ 0.5 bits / byte. The
entropies are computed in 32.32 fixed point with integer arithmetic only, so the choice is the same on every host.

### 4.2 Window
A frame is one window: a match may start at any earlier byte of the frame, in any E block, and never before the first byte of the frame.
The repeat distance is 0 at the start of the frame and is carried from one E block to the next. (The frame log byte is left from drafts
with smaller windows, 20…23; no release wrote or read version 9 with another value than 24.)

### 4.3 E block
Header 18 bytes: u24 out (bytes the E block makes), u24 tc (commands), u24 lc (literal bytes), u24 c0, c1, c2 (offset-stream bytes).
Limits (out may be 0): position + out ≤ n; tc ≤ out; lc ≤ out; c0, c1, c2 ≤ tc; need ≤ mem_kib · 1024 (§3).
Then 5 streams in order: commands (tc), literals (lc), off0 (c0), off1 (c1), off2 (c2). Stream: u8 mode, u24 size, size bytes:
- mode 0: raw, size = the stream's length;
- mode 1: Huffman (4.4);
- any other mode is refused.

### 4.4 Huffman stream of m symbols
- 128 bytes: the 4-bit code length of symbols 0…255, two per byte, low nibble first. 0 = absent.
- Lengths ≤ 11; the code is complete (Kraft sum = 2^11 in units of 2^−11), or a single symbol of length 1 (one bit per symbol, its value is
  not looked at). Otherwise refused, also when m = 0.
- Canonical codes (by length, then symbol), written bit-reversed, LSB first.
- u24 s0, s1, s2: byte sizes of sub-streams 0…2; sub-stream 3 takes the rest; each s_k ≥ 8 and 137 + s0 + s1 + s2 + 8 ≤ size.
- The symbols are 4 runs of q = ⌈m / 4⌉ (the last runs may be shorter or empty); run j comes from sub-stream j.
- The last 8 bytes of each sub-stream are padding: the encoder writes zeros, a reader does not look at their values. The bits a run
  consumes must not pass its sub-stream minus those 8 bytes.
- The encoder writes a stream of m = 0 symbols in mode 0 with size 0.

### 4.5 Tokens
Table df1 (from xqbpb `dense1/table_dev2.txt`), frozen: 256 entries "kind lit,len"; the entry of command byte c is in the row of its high
and the column of its low hexadecimal digit. Kinds: L - literals only (len 0); R - copy at the repeat distance; S, N, F - copy at a new
distance of 1, 2, 3 offset bytes.

|   | x0 | x1 | x2 | x3 | x4 | x5 | x6 | x7 | x8 | x9 | xA | xB | xC | xD | xE | xF |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 0x | L 1,0 | L 2,0 | L 4,0 | L 8,0 | L 16,0 | L 32,0 | L 64,0 | L 128,0 | R 0,64 | R 0,128 | R 0,256 | R 0,512 | R 0,1024 | N 0,4 | N 0,5 | N 0,6 |
| 1x | N 0,7 | N 0,8 | F 0,4 | F 0,5 | N 0,9 | F 0,7 | F 0,6 | S 0,4 | F 0,8 | F 0,9 | N 0,10 | N 1,4 | F 0,10 | F 1,4 | N 0,11 | F 0,11 |
| 2x | R 1,1 | S 0,5 | N 0,12 | F 0,12 | N 2,4 | F 1,5 | F 2,4 | N 1,5 | S 0,6 | F 0,13 | N 0,13 | R 1,3 | R 2,1 | S 0,7 | F 1,6 | F 3,4 |
| 3x | R 1,2 | F 0,14 | R 2,2 | N 0,14 | F 2,5 | N 1,6 | N 2,5 | N 3,4 | S 1,4 | N 1,7 | N 0,15 | R 3,1 | S 0,8 | F 0,15 | R 1,4 | N 0,16 |
| 4x | F 1,7 | N 0,17 | F 4,4 | F 3,5 | S 0,9 | N 2,6 | N 2,7 | F 0,16 | F 1,8 | R 2,3 | F 2,6 | N 0,18 | R 1,7 | N 1,8 | N 3,5 | F 1,9 |
| 5x | F 0,17 | S 1,5 | R 2,5 | S 0,10 | N 4,4 | F 5,4 | N 0,19 | R 1,5 | S 2,4 | F 0,18 | R 1,6 | R 2,6 | N 1,9 | S 0,11 | F 3,6 | S 1,6 |
| 6x | S 1,7 | F 0,19 | N 0,20 | F 6,4 | F 1,10 | S 2,6 | R 3,5 | S 0,12 | F 2,7 | R 2,4 | F 0,20 | N 0,21 | N 2,8 | N 3,6 | N 5,4 | R 1,9 |
| 7x | R 3,2 | F 7,4 | N 1,10 | F 4,5 | S 0,13 | F 1,11 | F 0,21 | S 0,14 | S 2,5 | N 0,22 | F 2,8 | F 8,4 | N 2,9 | S 0,15 | N 4,5 | N 1,11 |
| 8x | F 1,12 | F 0,22 | F 2,9 | R 2,8 | N 6,4 | N 0,23 | F 3,7 | R 4,1 | N 0,56 | F 31,4 | F 9,5 | S 3,4 | S 0,17 | N 1,12 | N 2,14 | N 1,16 |
| 9x | N 0,24 | S 1,8 | N 4,8 | F 0,23 | F 5,5 | F 1,13 | N 1,14 | N 2,10 | R 2,7 | S 2,12 | S 1,9 | N 7,4 | F 1,15 | R 3,3 | F 1,14 | N 0,25 |
| Ax | F 4,6 | N 3,7 | N 12,4 | S 0,61 | F 0,40 | N 1,13 | F 2,10 | N 1,15 | N 0,26 | F 3,8 | R 2,9 | F 12,4 | N 1,17 | R 3,4 | R 1,11 | N 2,11 |
| Bx | S 0,19 | S 2,7 | F 0,36 | N 8,4 | N 0,27 | S 3,5 | F 0,26 | N 0,28 | N 31,4 | S 6,4 | N 5,5 | N 0,64 | N 0,45 | F 0,34 | N 3,8 | N 3,10 |
| Cx | F 3,9 | N 9,5 | S 1,10 | S 2,8 | F 2,11 | F 5,7 | N 14,4 | N 4,6 | N 5,6 | N 2,13 | F 0,42 | N 9,4 | S 3,6 | N 2,12 | N 13,4 | S 0,21 |
| Dx | N 2,18 | N 0,37 | N 0,54 | F 1,22 | F 5,6 | N 0,31 | F 1,16 | S 5,4 | R 1,21 | R 1,22 | S 4,4 | F 4,8 | F 4,7 | F 0,58 | N 0,59 | N 10,4 |
| Ex | F 16,4 | F 2,14 | N 3,9 | R 1,24 | R 1,15 | S 0,42 | F 2,12 | N 3,11 | F 3,10 | N 0,33 | F 0,44 | F 20,4 | F 2,13 | N 7,5 | S 0,64 | N 6,5 |
| Fx | N 2,16 | N 11,4 | S 0,37 | R 1,19 | N 0,66 | F 0,59 | F 22,4 | N 15,4 | N 0,65 | N 4,23 | S 4,5 | F 0,70 | R 2,12 | S 0,29 | F 1,20 | N 4,7 |

`TAB` in `src/dense/dense_codec.h` is the same table. Claim `head_dense_spec` decodes archives with a reader written from this document
(`verify/repro/dense/spec_reader.py`), which takes the table from here.

For each command byte c, entry c:
1. copy lit bytes from the literal stream;
2. if len > 0: distance d = the repeat distance (R), or 33 + v with v the little-endian value of the next offset bytes - byte 0 from
   off0, byte 1 from off1 (N, F), byte 2 from off2 (F); S / N / F set the repeat distance to d;
3. copy len bytes from d back (d ≥ 33, so copies in 32-byte steps are exact).
Refused: position + lit + len > n − 32, the position being the one before the command (n < 32: no tokens); fewer than lit literals left;
len > 0 with d = 0 or d above the position after the lit literals (a source before the frame); after the last token, offset bytes not used exactly (c0, c1, c2), or the rest of the literal
stream not bringing the E block to exactly out bytes.

### 4.6 The encoder of level 27 (not a reader rule)
`src/dense/dense_enc.h`. Candidates: the two suffix-order neighbours of a position (libsais) and a 2-way hash table; a dynamic-programming
parse over 64 KiB segments with prices in bits after Huffman; E blocks of 512 KiB; a stream that Huffman would shorten by less than
140/1024 is stored raw. Integer arithmetic only. `axdl::encode_frame` in `src/dense/dense_codec.h` is the first, slower encoder of the
same frames (E blocks of 256 KiB); header version 7 keeps it, and with it the bytes of level 22.

## 5. Readers

| reader | version 9 |
|---|---|
| C++ library and CLI built with `AX_BWT` (the project's Makefile, CMake, release package, TurboBench) | read and write it |
| the library built without `AX_BWT` | refuses it with `ACEAPEX_ERR_DATA` |
| C99 decoder, Python package | refuse it with `ACEAPEX_ERR_DATA` |
| GPU library | refuses it with `ACEAPEX_GPU_E_ARCHIVE` |

`aceapex_decode_streams` refuses it. Every released reader refuses a version it does not know.

## 6. Refusal rules

Every rule of §1–§4 is a refusal (`ACEAPEX_ERR_DATA`), never partial bytes: header CRC, table CRC, version, profile, block_size,
num_blocks, mem_kib, reserved bytes, the table, block kind, stored length and CRC, digest, frame version, n against the block, flags,
filter count and bytes, frame log, E block sizes and need, stream mode and size, Huffman lengths and bit budget, every token rule.
One mutant per rule and every truncation of four frames: `verify/repro/dense/` (claim `head_dense_reject`, with a negative
control); this document against the code: claim `head_dense_spec`. The frame decoder alone is fuzzed by `fuzz/fuzz_dense.cpp` (ClusterFuzzLite), the archive by `fuzz/fuzz_api.cpp` and
`scripts/api_fuzz.cpp` (level 27).

## 7. Dependencies

libsais (already part of the BWT profile; Apache-2.0). The frame codec is own code (MIT, same owner); no misa77 code.
