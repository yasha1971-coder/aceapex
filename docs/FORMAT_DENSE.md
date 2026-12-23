# ACEPX2 header version 9 — the DENSE profile, and the DENSE-L frame

Status: on `dev`, not in a release yet (ACEAPEX-DENSEL-LEVEL-1). No release up to 2.12.0 reads version 9: they refuse it with an error code.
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
XXH3-64 of the list: for every E block of the frame in order, the u64 XXH3-64 of the bytes it makes, taken before the inverse filters;
then the frame's filter bytes (nf bytes; none when the frame has no filter block). A reader refuses the block when the digest differs.
The bytes are hashed E block by E block, before the filters are undone, because they are still in the cache then; the filters are a
bijection given their bytes, which the list contains.

## 3. Memory a reader may be asked for

A frame decodes straight into the block's output (exactly blen(b) bytes; no write past it). Its other buffers are those of one E
block's five streams:

    need(E block) = (tc + 64) + (lc + 192) + Σ over the offset streams k of (max(ck, tc) + 64)

(tc commands, lc literals, c0..c2 offset bytes, §4.3), plus a 4 KiB decoding table. Checked before anything is allocated:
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
| frame log | u8 | 20…24 (the encoder writes 24) |
| E blocks | … | at least one; together exactly n bytes; n = 0: exactly one empty E block |

The frame ends exactly after its last E block. Any other flags value, nf, filter byte above 5 or frame log is refused.

### 4.1 Filters (undone after all E blocks, per chunk c = bytes [c·2^20, min(n, (c+1)·2^20)))
- 0: none.
- 1: x86 E8/E9: i from 0 while i + 5 ≤ chunk length: if byte i is E8 or E9, the u32 at i + 1 becomes u32 − (i + 5) (mod 2^32), i += 5; else i += 1.
- 2…5: byte delta, stride s = value − 1: for i ≥ s in increasing order, b[i] = b[i] + b[i − s] (mod 256).

The encoder chooses per chunk (not normative): E8/E9 when the chunk has ≥ 400 calls / jumps with |rel32| < 2^20 per MiB; else delta
with the stride of the lowest order-0 entropy when the raw chunk has ≥ 7 bits / byte and the delta saves ≥ 0.5 bits / byte. The
entropies are computed in 32.32 fixed point with integer arithmetic only, so the choice is the same on every host.

### 4.2 Frame log
F = 2^(frame log). No match reaches before the start of the F-aligned sub-frame of its position, and the repeat distance is 0 at
every multiple of F. With the encoder's 24 a sub-frame is the whole frame.

### 4.3 E block
Header 18 bytes: u24 out (bytes the E block makes), u24 tc (commands), u24 lc (literal bytes), u24 c0, c1, c2 (offset-stream bytes).
Limits: position + out ≤ n; tc ≤ out; lc ≤ out; c0, c1, c2 ≤ tc; need ≤ mem_kib · 1024 (§3).
Then 5 streams in order: commands (tc), literals (lc), off0 (c0), off1 (c1), off2 (c2). Stream: u8 mode, u24 size, size bytes:
- mode 0: raw, size = the stream's length;
- mode 1: Huffman (4.4);
- any other mode is refused.

### 4.4 Huffman stream of m symbols
- 128 bytes: the 4-bit code length of symbols 0…255, two per byte, low nibble first. 0 = absent.
- Lengths ≤ 11; the code is complete (Kraft sum = 2^11 in units of 2^−11), or a single symbol of length 1. Otherwise refused.
- Canonical codes (by length, then symbol), written bit-reversed, LSB first.
- u24 s0, s1, s2: byte sizes of sub-streams 0…2; sub-stream 3 takes the rest; 137 + s0 + s1 + s2 + 8 ≤ size.
- The symbols are 4 runs of q = ⌈m / 4⌉ (the last runs may be shorter or empty); run j comes from sub-stream j.
- Each sub-stream ends with 8 zero bytes; the bits a run consumes must not pass its sub-stream minus those 8 bytes.

### 4.5 Tokens
Table df1 (`TAB` in `src/dense/dense_codec.h`; xqbpb `dense1/table_dev2.txt`, frozen on DEV-2): 256 entries (kind, lit, len) -
kinds L (lit 1…128, len 0), R (repeat; lit 0…31, len 1…1024), S / N / F (1 / 2 / 3 offset bytes; lit 0…31, len 1…1024).
For each command byte c, entry c:
1. copy lit bytes from the literal stream;
2. if len > 0: distance d = the repeat distance (R), or 33 + v with v the little-endian value of the next offset bytes - byte 0 from
   off0, byte 1 from off1 (N, F), byte 2 from off2 (F); S / N / F set the repeat distance to d;
3. copy len bytes from d back (d ≥ 33, so copies in 32-byte steps are exact).
Refused: position + lit + len > n − 32 (n < 32: no tokens); fewer than lit literals left; len > 0 with d = 0 or d above the position
minus the start of its sub-frame; after the last token, offset bytes not used exactly (c0, c1, c2), or the rest of the literal
stream not bringing the E block to exactly out bytes.

### 4.6 The encoder of level 27 (not a reader rule)
`src/dense/dense_enc.h`. Candidates: the two suffix-order neighbours of a position (libsais) and a 2-way hash table; a dynamic-programming
parse over 64 KiB segments with prices in bits after Huffman; E blocks of 512 KiB; a stream that Huffman would shorten by less than
100/1024 is stored raw. Integer arithmetic only. `axdl::encode_frame` in `src/dense/dense_codec.h` is the first, slower encoder of the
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
One mutant per rule and every truncation of four frames: `verify/repro/dense/` (claims `head_dense_reject`, with a negative
control). The frame decoder alone is fuzzed by `fuzz/fuzz_dense.cpp` (ClusterFuzzLite), the archive by `fuzz/fuzz_api.cpp` and
`scripts/api_fuzz.cpp` (level 27).

## 7. Dependencies

libsais (already part of the BWT profile; Apache-2.0). The frame codec is own code (MIT, same owner); no misa77 code.
