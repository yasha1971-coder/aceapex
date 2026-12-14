# ACEPX2 header version 5 — the BWT profile (BWT-1, 2.8.0)

Status: the specification BWT-1 implements (plan approved 05.12.2026; layout agreed 05.12; the memory bound of §3 fixed by
the measurement of step 2, 06.12). Implementation: `src/ax_bwt.h` (container), `src/bwt` (block codec); claims `head_bwt_*`. Source of the block format: H2.32 of hw-apex-bench, tag
`crown2-h232-freeze` (423acef, research/crown2-bwt, MIT); `verify/bwt/source.sha256`. Reference frames:
`verify/fixtures/bwt/` (`manifest.tsv`, `gen.py`).

The profile keeps the two properties of ACEPX2: every block is independent (regions and parallel decode by block), and the
archive is the same bytes on every host. Each block is a Burrows–Wheeler transform (libsais) of the block after an optional
filter (plain, E8/E9, dictionary), coded by one of two entropy coders (V3 or QFCdf), or stored.

Library level 22, CLI `--profile bwt` (= `--level 22`). The empty input is a version-2 archive (one header), as in every
profile. A library built without `AX_BWT` refuses level 22 and version 5 with `ACEAPEX_ERR_DATA`.

All integers are little-endian. Offsets are from the start of the archive unless stated otherwise. CRC32C everywhere:
CRC-32C (Castagnoli), polynomial 0x1EDC6F41 (0x82F63B78 reflected), input and output reflected, initial value and final XOR
0xFFFFFFFF; check value: the 9 ASCII bytes "123456789" give 0xE3069283.

## 1. Archive

### Header — 68 bytes, the same size and first 36 bytes as versions 2, 3 and 4

| offset | size | field | value |
|---|---|---|---|
| 0 | 8 | magic | `ACEPX2\0\0` |
| 8 | 4 | version | 5 |
| 12 | 8 | orig_size | bytes of the original, > 0 |
| 20 | 4 | block_size | 1 ≤ block_size ≤ 2^23 (8 MiB); the reference encoder writes 8 MiB |
| 24 | 4 | num_blocks | ceil(orig_size / block_size) |
| 28 | 8 | xxhash | XXH3-64 of the original |
| 36 | 4 | profile | 3 = BWT |
| 40 | 4 | mem_kib | KiB of buffers one block decoder needs for the largest block of this archive (§3), ≥ 1 |
| 44 | 4 | table_crc | CRC32C of the block table (§1, `num_blocks + 1` u64) |
| 48 | 4 | header_crc | CRC32C of the 68 header bytes computed with this field (bytes 48..51) set to 0 |
| 52 | 8 | payload_size | bytes of the payload, ≥ num_blocks |
| 60 | 8 | reserved | 0 |

### Block table

`num_blocks + 1` u64 offsets from the start of the payload, right after the header: `offs[0] = 0`, strictly increasing
(no empty block), `offs[num_blocks] = payload_size`; the archive is exactly `68 + 8·(num_blocks + 1) + payload_size` bytes.
Block b decodes to `min(block_size, orig_size − b·block_size)` bytes (the last block is not empty).

## 2. Block

    u8   kind           0 = stored, 1 = C2BWT001 frame; any other value is refused
    kind 0:  u32 crc    CRC32C of the original bytes of the block, then those bytes: exactly blen(b) of them, so the block is
                        exactly 5 + blen(b) bytes (blen(b) = min(block_size, orig_size − b·block_size)); any other length is refused
    kind 1:  the C2BWT001 frame of H2.32, the rest of the block (below)

**C2BWT001 frame** (H2.32 `archive_h23.hpp`): magic `C2BWT001`, then u32 fields at offsets 8 orig_n, 12 trans_n, 16 frame_n,
20 entropy_n, 24 r, 28 index_count, 32 filter (0 plain, 1 E8/E9, 2 dictionary), 36 entropy (0 V3, 4 QFCdf in the reference
encoder), 40 original CRC32C, 44 body CRC32C, 48 header CRC32C (over the 64 bytes with this field 0), 52/56/60 reserved 0; then
index_count u32 BWT sampling indexes, then the entropy payload. `orig_n` equals the block's decoded size; `r` is the smallest
power of two ≥ ceil(trans_n / 8), at least 2; `index_count = 1 + (trans_n − 1) / r` ≤ 256; every index unique, in 1..trans_n.

A whole-archive decode also checks the XXH3-64 of the output against the header (the blocks' CRC32C do not bind their order);
a region decode checks the CRCs of the blocks it covers.

Decoding a frame: check the frame header and body CRCs, sizes and indexes; entropy-decode `trans_n` BWT bytes; inverse BWT
(libsais `unbwt_aux`); undo the filter; check the original CRC32C. The reference encoder writes the smaller complete frame of
V3 and QFCdf (ties V3) over the three filters, and a stored block when it is smaller than both.

## 3. Memory a reader may be asked for

The buffers a frame's decode takes, from its own header fields (by measurement, BWT-1 06.12: 10 frames of 8 MiB blocks, real
peaks 16.2–44.3 MiB, every one below this bound; yasha-context ACEAPEX/bwt1/PEAK.log):

    need(frame) = 5 · (trans_n + 1) + 2 · entropy_n + (filter ≠ 0 ? 2 : 1) · orig_n + 1 MiB      (a stored block: 0)

(trans_n + 1 int32 of the inverse BWT, trans_n BWT bytes, the frame's copy and the entropy decoder's working copy, the block's
output and the filter's output. The measured peaks left out the frame's copy and the output; the bound counts them.)
Checked before anything is allocated:
1. `mem_kib · 1024 ≤ ACEAPEX_BWT_MEM_LIMIT`, the reader's limit per decoding thread: 80 MiB in the reference library (as the
   CM profile); a decoder with T threads holds T sets - the budget is the limit × the threads of `ax_decode_budget`;
2. per block, before its buffers: `need(frame) ≤ mem_kib · 1024`.
The encoder writes `mem_kib` = the largest need of the archive's blocks and leaves out a candidate frame whose need is above the
limit (a block of 8 MiB needs at most about 75 MiB: trans_n = orig_n, a filter, entropy_n near n). A frame whose trans_n was
inflated (the format allows up to 2^24) needs more than the limit and is refused before its buffers.

## 4. Readers

| reader | version 5 in 2.8.0 |
|---|---|
| C++ library and CLI built with `AX_BWT` (the project's Makefile, CMake, release package; since 2.9.1 also `src/aceapex_api.cpp` built alone on a 64-bit target, as TurboBench builds it) | read and write it |
| the library built without the codec (`AX_NO_BWT`, a 32-bit target, or src/bwt and third_party/libsais absent, as in lzbench) | refuse it with `ACEAPEX_ERR_DATA` |
| C99 decoder, Python package, GPU library | refuse it with `ACEAPEX_ERR_DATA` |

`aceapex_decode_streams` refuses it. Readers of 2.7.x and earlier refuse version 5 (they accept 2, 3, 4).

## 5. Refusal rules

Every rule of §1–§3 and every frame check is a refusal (`ACEAPEX_ERR_DATA`), never partial bytes: header CRC, table CRC,
version, profile, block_size, num_blocks, reserved bytes, the table (offsets, monotonic, end = payload_size, archive size),
block kind, stored length and CRC, frame magic, frame sizes against the block, frame CRCs, r and the indexes, entropy payload
framing, the filter's metadata, the original CRC, the memory rules; in particular a block kind other than 0 and 1, a stored
block whose length is not 5 + blen(b), and a stored block whose CRC32C does not match its bytes. One mutant per rule: `verify/repro/bwt/` (claim
`head_bwt_reject`, with a negative control).

## 6. Dependencies and licences

libsais b1aa1fde (Apache-2.0; its LICENSE and a NOTICE in the packages). The H2.32 code is MIT (same owner); transforms taken
from xqbpb keep `LICENSE_XQBPB` and their attribution. libbsc is not part of the product (claim `head_bwt_no_libbsc`).
