# ACEPX2 header version 6 — the FASTQ record-block profile (FQPROF-1, planned for 2.11)

Status: in dev for 2.11, not in a release. FQPROF-1 gates 1-6 (specification first, then code: encoder, C++ and C99
readers, claims, fuzzing); the GPU library refuses version 6.
Prior art and numbers: TRINITY-RA-FASTQ-1 (prototype xqbpb `rafastq1` 5901b6b, frozen; this profile is a clean
reimplementation): blocks of about 32 KiB made of whole records, five streams per block, each a zstd frame - ERR194147
−14.2 % against level 12, 4 KiB region p50 22 µs (ace-core, prototype's passport).

The profile keeps the properties of ACEPX2: every block is independent (regions and parallel decode by block), the archive is
the same bytes on every host, and every input round-trips byte for byte - what does not parse as FASTQ is stored in raw
blocks (§2.3). The empty input is a version-2 archive (one header), as in every profile.

All integers are little-endian. CRC32C as in FORMAT_BWT.md (CRC-32C Castagnoli, reflected, init and final XOR 0xFFFFFFFF;
"123456789" → 0xE3069283). zstd frames: RFC 8878 zstd frames, one frame each, written with `Content_Checksum_flag`
(FORMAT_ACEPX2 §5) and `Frame_Content_Size` present.

## 1. Archive

### Header — 68 bytes, the same size and first 36 bytes as versions 2 to 5

| offset | size | field | value |
|---|---|---|---|
| 0 | 8 | magic | `ACEPX2\0\0` |
| 8 | 4 | version | 6 |
| 12 | 8 | orig_size | bytes of the original, > 0 |
| 20 | 4 | block_size | the encoder's target raw block size, 4096 ≤ block_size ≤ 2^24; the reference encoder writes 32768. Blocks are cut at record ends, so their raw sizes vary (§1.2) |
| 24 | 4 | num_blocks | ≥ 1 |
| 28 | 8 | xxhash | XXH3-64 of the original |
| 36 | 4 | profile | 4 = FASTQ |
| 40 | 4 | max_block | the largest raw size of a block in this archive, 1 ≤ max_block ≤ 2^26 (64 MiB) |
| 44 | 4 | table_crc | CRC32C of the block table (§1.1) |
| 48 | 4 | header_crc | CRC32C of the 68 header bytes with this field (bytes 48..51) set to 0 |
| 52 | 8 | payload_size | bytes of the payload |
| 60 | 8 | reserved | 0 |

### 1.1 Block table

Right after the header: `num_blocks` entries of 8 bytes, `{u32 raw_size, u32 stored_size}`. Block `i` restores the original
bytes `[R_i, R_i + raw_size_i)` with `R_0 = 0`, `R_{i+1} = R_i + raw_size_i`, and is stored at payload bytes
`[P_i, P_i + stored_size_i)` with `P_0 = 0`, `P_{i+1} = P_i + stored_size_i`. The payload starts at `68 + 8 * num_blocks`.
A region reader builds the prefix sums once (a persistent handle) and finds a block by binary search.

### 1.2 Rules (each one refused by every reader with an error, never with bytes — §4)

- `1 ≤ raw_size_i ≤ max_block`, `1 ≤ stored_size_i`; Σ raw_size = orig_size; Σ stored_size = payload_size; header, table and
  payload within the input (each term checked, no sum that can wrap).
- The archive is exactly `68 + 8 * num_blocks + payload_size` bytes.

## 2. Blocks

A block starts with one type byte.

### 2.1 Type 0 — records

| field | size | value |
|---|---|---|
| type | 1 | 0 |
| nrec | 4 | records in the block, 1 ≤ nrec ≤ raw_size / 6 |
| z[0..4] | 5 × 4 | stored size of each stream's zstd frame: names, sequences, plus lines, qualities, lengths (0 = empty stream, no frame) |
| frames | Σ z | the five frames, in that order |

`1 + 4 + 20 + Σ z = stored_size`. A record is four lines, each ended by LF (0x0A):

    '@' name LF   seq LF   '+' plus LF   qual LF        with |qual| = |seq|

Lines are split at LF only: a CR is an ordinary byte of its line (CRLF files round-trip; their CRs stay in the streams).
The streams of a block, over its records r = 0 … nrec − 1:

| stream | content | decoded size |
|---|---|---|
| names | Σ (name_r LF) | number of LF = nrec |
| sequences | Σ seq_r | Σ len_r |
| plus lines | Σ (plus_r LF) | number of LF = nrec (an empty `+` line is one LF) |
| qualities | Σ qual_r | Σ len_r |
| lengths | len_r = \|seq_r\| as unsigned LEB128, at most 4 bytes each (len_r < 2^26) | nrec varints, nothing after them |

The block restores to `Σ (1 + |name_r| + 1 + len_r + 1 + 1 + |plus_r| + 1 + len_r + 1)` bytes, which MUST equal raw_size.

### 2.2 Type 1 — raw

| field | size | value |
|---|---|---|
| type | 1 | 1 |
| frame | stored_size − 1 | one zstd frame of the block's raw_size original bytes |

### 2.3 The encoder (reference behaviour, not a reader rule)

- The input is parsed record by record from its start. A record is appended to the current block; the block closes when its
  raw size reaches block_size (blocks are whole records, so a block may exceed block_size by its last record, up to max_block).
- At the first byte where the input does not parse as a record - a line not starting with `@` or `+` where required,
  |qual| ≠ |seq|, a record cut by the end of the input (no final LF), a record over 2^26 bytes - the rest of the input,
  from the start of the record that failed, goes into type-1 blocks of block_size bytes (the last one shorter). So any file
  round-trips; a file that is not FASTQ becomes raw blocks only (zstd per 32 KiB block - no gain, and the CLI says so).
- Streams are zstd level 12, one frame each, with the content checksum.
- CLI `--profile fastq`; API `aceapex_compress_fastq(src, n, dst, cap, threads)`. The default levels are unchanged.

## 3. Memory

A block decoder needs at most `max_block` bytes for the block's original plus the decoded streams: names and plus lines
≤ raw_size each, sequences and qualities ≤ raw_size each, lengths ≤ 4 × nrec ≤ raw_size - so 6 × max_block in the worst
case, ≤ 384 MiB for the largest allowed max_block; the reference encoder keeps blocks near 32 KiB (about 200 KiB of buffers).
Every decoded size is checked against its bound before the buffer is allocated.

## 4. Refusals (every reader; checked before the bytes they describe are used)

| # | rule |
|---|---|
| 1 | magic, version 6, profile 4, reserved = 0; header_crc, table_crc |
| 2 | block_size, max_block, num_blocks out of their ranges; the table rules of §1.2 |
| 3 | type other than 0 or 1; type 0: nrec = 0 or nrec > raw_size / 6; 25 + Σ z ≠ stored_size; a z_k that is not one whole zstd frame |
| 4 | a frame whose content checksum fails, whose decoded size differs from what the block declares or implies, or that is not a zstd v1 frame (FORMAT_ACEPX2 §2.2 frame rules apply) |
| 5 | lengths: a varint over 4 bytes, cut, or bytes after the nrec-th; names / plus lines: LF count ≠ nrec; sequences / qualities ≠ Σ len |
| 6 | the restored size of a block ≠ raw_size; type 1: frame content ≠ raw_size |
| 7 | a verified whole decode: XXH3-64 of the output ≠ xxhash (FORMAT_ACEPX2 §5) |

Readers that do not implement version 6 refuse it (FORMAT_ACEPX2 §6). The C99 decoder is to read it (FQPROF-1 gate 5);
the GPU path is a later step (gate 7).

## 5. Region reads

A region `[off, off + len)` decodes the blocks whose `[R_i, R_i + raw_size_i)` overlap it (binary search on the prefix
sums) and copies the slice. A 4 KiB region usually lies in one or two blocks of about 32 KiB; each needs five small zstd
frames decoded and the records rebuilt.
