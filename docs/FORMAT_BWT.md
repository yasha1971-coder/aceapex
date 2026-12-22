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
inflated (the format allows up to 2^24; the codec reads up to 2^27 since BWT-TAR-1) needs more than the limit and is refused before its buffers.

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

## 6. Version 7: blocks along the records of a tar (BWT-TAR-1, ACEAPEX 2.12.0)

Library level 22 writes version 7 instead of version 5 when its input is a tar archive whose blocks, cut as below, are not the
blocks of 8 MiB of version 5; every other input (and a tar whose cuts are those of 8 MiB blocks, e.g. a tar of up to 8 MiB) is
version 5, byte for byte as before. Each block is a block of §2 (stored, or a C2BWT001 frame of up to 2^26 original bytes); only
the container differs. Readers of 2.11 and earlier refuse version 7 (they read 2 to 6).

### 6.1 Container

The 68-byte header of §1 with `version` = 7 and two fields read differently:

| offset | size | field | version 7 |
|---|---|---|---|
| 20 | 4 | block_size | the size of the largest block: 1 ≤ block_size ≤ 2^26 (64 MiB), and some block has exactly this size |
| 24 | 4 | num_blocks | 1 ≤ num_blocks ≤ orig_size, num_blocks · block_size ≥ orig_size |
| 44 | 4 | table_crc | CRC32C of both tables below (16 · (num_blocks + 1) bytes) |
| 40 | 4 | mem_kib | as §3, against the version-7 limit of §6.3 |

Then two tables of `num_blocks + 1` u64 each: the block table of §1 (offsets into the payload), then the **original table**:
`soffs[0] = 0`, strictly increasing, `soffs[num_blocks] = orig_size`, `soffs[b+1] − soffs[b] ≤ block_size`. Block b decodes to
`blen(b) = soffs[b+1] − soffs[b]` bytes at offset `soffs[b]` of the original. The archive is exactly
`68 + 16·(num_blocks + 1) + payload_size` bytes. A region read finds its first block by binary search in the original table.

**Method of a block (reserved, BWT-TAR-1 step 2).** The first byte of every block record, `kind` (§2), is the block's method:
0 stored, 1 a C2BWT001 frame, 2 (version 7 only) a CLD2 record (§6.5). The values 3..255 are reserved for further block codecs
of this version (another coder per block can be added by defining a new kind, without a new header version). Each such method will be defined here with its own record layout, its `need` for §3 / §6.3 and its refusal rules.
A reader refuses a block whose kind it does not implement (`ACEAPEX_ERR_DATA`, before any buffer of that block): an archive using
a kind defined later is refused by the readers that predate it, never decoded wrongly. The reference encoder writes kinds 0, 1
and 2.

### 6.2 Where the encoder cuts (not a reader rule)

A tar record is a 512-byte header whose checksum (bytes 148..155, octal) equals the sum of its 512 bytes with that field read
as spaces and whose size field (bytes 124..135, octal) is valid, followed by the data padded to a multiple of 512. The encoder
reads records from the start while they are valid and cuts only at a record's end:
- before a record of `TAR_MIN` = 8 MiB or more when the current block holds something (such a record gets its own block);
- after a record once the current block holds `TAR_MIN` bytes or more;
- a stretch longer than 2^26 is cut into pieces of 2^26.
The records left after the last cut form one more block; what follows the last valid record (the end blocks, anything else) joins
the last block when it is shorter than `TAR_MIN` and the block stays within 2^26, else it is cut the same way. The choice uses the
content only (headers and sizes), never file names. `TAR_MIN` was chosen on the development sets (DEV-2 and HOLD-2 source tars:
smaller blocks lost 4-19 %); the rule "a large record gets its own block" was checked on silesia only.

### 6.3 Memory of a version-7 reader

`need(frame)` and the per-block rule are those of §3. The per-thread limit is `ACEAPEX_BWT7_MEM_LIMIT` = 640 MiB in the reference
library (a block of 64 MiB with a filter needs up to about 10 × 64 MiB); `mem_kib · 1024` above it is refused before any buffer.
The threads that decode at once are at most `max(1, ACEAPEX_BWT7_TOTAL_MEM / (mem_kib · 1024))`, `ACEAPEX_BWT7_TOTAL_MEM` = 2 GiB
in the reference library, whatever the caller asks. A build may set other values (the fuzzing builds: 48 MiB per thread). The
encoder leaves out a candidate frame whose need is above the per-thread limit (§3).

### 6.5 Block method 2: CLD2 (BWT-TAR-1 step 3)

A match coder for the blocks where it is about as small as the BWT frame and decodes faster. The parse and the entropy streams are
those of DENSE-L ([FORMAT_DENSE.md](FORMAT_DENSE.md), frame version 1: command table df1, filters, Huffman-or-raw streams); CLD2
re-codes each E block's literals with a predictor and drops DENSE-L's frame header. Port of HW-CROWN-LAB-1's prototype (yasha-context
`HW/crown-lab-1/2026-12-21`, `cld2.cpp`): the same bytes for the same input. Code: `src/ax_cld2.h`, `src/dense/dense_codec.h`.

**Record** of a block of `n` bytes, after the kind byte 2 (all integers little-endian):

| offset | size | field |
|---|---|---|
| 0 | 4 | `"CLD2"` |
| 4 | 4 | count = ceil(n / 2^24): frames of 2^24 bytes of the block, the last one shorter |
| 8 | 8 | n - must equal the block's length from the original table (§6.1) |
| 16 | 8 | XXH3-64 of the block's n bytes |
| 24 | 8 · (count + 1) | frame offsets, from the end of this header: offs[0] = 0, strictly increasing, offs[count] = the frames' bytes |
| 32 + 8 · count | 8 | XXH3-64 of the 32 + 8 · count bytes before it |
| 40 + 8 · count | | the frames; the record is exactly 40 + 8 · count + offs[count] bytes |

**Frame** i of k = min(2^24, n − i · 2^24) bytes: u32 k; u8 nf = max(1, ceil(k / 2^20)); nf filter bytes (0 none, 1 x86 E8/E9,
2..5 byte delta 1..4 of DENSE-L, one per 1 MiB chunk); then E blocks until k bytes are written: u8 tag (0..4); u24 bo (bytes of the
E block, ≥ 1), tc (commands), lc (literals), nc0, nc1, nc2 (distance bytes 1, 2, 3; each ≤ tc); five streams of exactly tc, lc, nc0,
nc1, nc2 bytes (DENSE-L `put_stream`); after the last E block u64 XXH3-64 of the frame's bytes before it. Decoding an E block:
for each command t (table df1 entry: kind, lit, len) a new distance (kinds other than KR) is `MIND + ` the next 1..3 distance bytes;
lit literals follow, each `l + (d ≠ 0 and d ≤ pos ? out[pos − d] : 0)` with d the predictor of the tag (0 none, 1 the distance
before this command, 2 the distance of this command, 3 one byte back, 4 four bytes back); then len bytes copied from distance rep
(1 ≤ rep ≤ pos); the literals left after the last command end the E block. Then the frame's filters are undone. Every stream is
used exactly, every count and distance is within the E block, and the block's XXH3 must match its decoded bytes.

**Memory.** `need(block) = 5 · (min(n, 2^24) + 192) + 1 MiB` (the five streams of one E block and the Huffman table; the output
is the caller's), checked against `mem_kib` before the record's buffers, as §3 / §6.3.

**Refusals** (`ACEAPEX_ERR_DATA`): method 2 in a version-5 archive; magic; count or n not those of the block; any hash; offsets;
frame k, nf, a filter above 5, tag above 4, an E block of 0 bytes or past the frame, a stream or a count out of its bound, a
distance before the start, streams not used exactly, trailing bytes; need above mem_kib. One mutant per rule: `bwt_test cld2rej`
(claim `head_bwt7_cld2_reject`, negative control `head_bwt7_cld2_reject_control`).

**The encoder's choice (not a reader rule).** For each block of a version-7 archive the encoder writes method 2 when
`100 · (1 + record) ≤ 101 · (the method 0 / 1 record)` (HW-CROWN-LAB-1's local rule). A block above 2 MiB is probed first: three
slices of 512 KiB (start, middle, end) are coded both ways and CLD2 is coded in full only if its sample is at most 95 % of the BWT
sample (110 % until BWTENC-2; the samples of the blocks CLD2 wins are at most 93.7 % on silesia, DEV-2 and HOLD-2) - the coding speed
of level 22 stays where CLD2 loses anyway. Tuning builds: `ACEAPEX_BWT7_CLD` = off / force / noprobe.

### 6.6 The encoder's entropy coder in version 7 (BWT-TAR-1 step 4; not a reader rule)

Every BWT reader reads the five entropy coders of the C2BWT001 frame (field `entropy`: 0 V3, 1 QF, 2 QF4, 3 QF6, 4 QFCdf). Version 5's
encoder writes V3 or QFCdf. In version 7 the encoder codes QFCdf and QF over the same three filters (BWTENC-2; until then V3, QFCdf,
QF, QF4 and QF6) and takes QF only when its frame is at least 1.25 % smaller than the QFCdf frame: QF decodes about 2 times slower
than QFCdf on x86, so a small gain is not worth its decode time. On silesia QF wins on 4 of the 11 BWT blocks (with QF4 and QF6 the
alternatives won on 5; QF4 was never the frame kept on silesia, DEV-2 and HOLD-2): silesia +54 790 B (22.4410 %), DEV-2 -2 090 B,
HOLD-2 +207 B, level 22 codes silesia about 2 times faster. Archives of the earlier rule decode as
before (fixtures `bwt_tar3.aet`, `bwt_tar3_default.aet`). Tuning builds: `ACEAPEX_BWT7_ALT=off` keeps QFCdf alone.

### 6.4 Readers and refusal rules

The C++ library and CLI read version 7 (whole, `_ex` VERIFY, region, ranges, stream); the C99 decoder, the Python package and
the GPU library refuse it with `ACEAPEX_ERR_DATA`, as version 5. Every rule of §6.1 and §6.3 is a refusal: header CRC, the limits
of block_size and num_blocks, block_size not the largest block, both tables under the one CRC, the original table (start, order,
end, block length), a frame whose orig_n is not its block's length, the archive size, the memory rules; and every rule of §2 and
§5 for the blocks. One mutant per rule: `verify/repro/bwt/bwt_test.cpp reject7` (claim `head_bwt7_reject`, negative control
`head_bwt7_reject_control`); the layout: `head_bwt7_tarcut`; reference archive: `verify/fixtures/bwt/v7` (`head_bwt7_fixtures`).

## 7. Dependencies and licences

libsais b1aa1fde (Apache-2.0; its LICENSE and a NOTICE in the packages). The H2.32 code is MIT (same owner); transforms taken
from xqbpb keep `LICENSE_XQBPB` and their attribution. libbsc is not part of the product (claim `head_bwt_no_libbsc`).
