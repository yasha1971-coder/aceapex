# ACEPX2 header version 3 — the FAST profile

Since ACEAPEX 2.4.0. Reference code: `src/ax_fast.h` (format constants, archive reader, the one block decoder, C99,
identical copies in `c/` and `python/csrc/`), `src/ax_fast_enc.h` (encoder, C++). Conformance fixtures:
`verify/fixtures/conf/*_fast_*.aet` (`scripts/make_fixtures.py`), judged by `scripts/fast_test.sh` (`make test`).
Prior art and what is not ours: `research/fastblk/PRIOR_ART_axf_vs_misa77.md`.

The profile keeps the two properties of ACEPX2 that the rest of the project is built on — every block is
independent (a match never reaches outside its block, so a region decodes from its blocks alone and blocks decode
in parallel) and one archive serves every reader (the C++ library, the C99 decoder, the Python package) — and
drops the entropy stage. What remains is a fixed-width token stream the decoder runs without per-token branching
on lengths. Density is lower than the default profile's and set by the minimum match length; the decoder is the
fastest in the project (research measurements: `research/fastblk/d1-lzbench-2026-10-26.md`).

All integers are little-endian. Offsets are from the start of the archive unless stated otherwise. Readers and the
reference encoder convert on big-endian hosts (2.6.1): an archive is the same bytes on every host. (The default
profile, header version 2, is little-endian only.)

## 1. Archive

    [0]                       header, 68 bytes
    [68]                      u64 boff[num_blocks + 1]   start of each block inside the payload; boff[0] = 0
    [68 + 8 (num_blocks + 1)] payload: the blocks, in order; boff[num_blocks] = its size

### Header — 68 bytes, the same size and the same first 36 bytes as version 2

| offset | size | field | value |
|---|---|---|---|
| 0 | 8 | magic | `ACEPX2\0\0` |
| 8 | 4 | version | 3 |
| 12 | 8 | orig_size | bytes of the original input, > 0 (the empty input is a version-2 archive, one header) |
| 20 | 4 | block_size | 1 ≤ block_size ≤ 2^20; the reference encoder writes 1048576 (well inside the 64 MiB bound of FORMAT_ACEPX2.md: encoders do not write larger blocks, decoders may refuse them) |
| 24 | 4 | num_blocks | ceil(orig_size / block_size), ≥ 1 |
| 28 | 8 | xxhash | XXH3-64 of the original input |
| 36 | 4 | profile | 1 = FAST |
| 40 | 4 | min_match | 4 ≤ min_match ≤ 32; the reference encoder writes 16, 12, 8 or 5 (the level, §4) |
| 44 | 8 | payload_size | bytes of the payload |
| 52 | 16 | reserved | zero; a reader rejects any other value |

A version-2 reader that ignores the version field (none of ours does since 2.4.0, but 2.3.1 libraries exist in
lzbench, TurboBench and pip) reads bytes 36..43 as the literal-stream size: 2^32 × min_match + 1 bytes, more than
any archive, and rejects the file as truncated. The placement of `profile` and `min_match` is chosen for that.

### Block table

`boff[i]` is the offset of block i inside the payload, `boff[num_blocks] = payload_size`. A reader checks once
that the sequence is non-decreasing, starts at 0, ends at `payload_size`, and that every block is at least
12 + 64 bytes (a block header and the pad). Block i holds original bytes `[i × block_size, min((i + 1) ×
block_size, orig_size))`; the last block is never empty.

## 2. Block

    u32 ntok          tokens
    u32 next          bytes of the extension stream
    u32 tail          literal bytes after the last token
    u32 tok[ntok]     ll (bits 0..5) | mc (bits 6..11) | d (bits 12..31)
    u8  ext[next]     length extensions, in token order: the ll extension of a token, then its mc extension
    u8  lit[]         literals in token order, then the `tail` literals
    u8  pad[64]       64 bytes the decoder may read and never uses; the reference encoder writes zeros

The block size as stored is `boff[i + 1] − boff[i]`; the literal run is what remains after the header, tokens,
extensions and the pad: `lit_bytes = size − 12 − 4 ntok − next − 64`.

### Token

A token is `ll` literals followed by one match:

- `ll < 63`: copy `ll` literal bytes. `ll = 63`: 63 + extension bytes.
- Then `ml` bytes copied from `dist = d + 64` bytes back in the output of this block:
  `mc < 63`: `ml = mc + min_match`; `mc = 63`: `ml = 65 + extension`.
- An extension is a run of bytes equal to 255 followed by one byte below 255; its value is their sum. A value
  above 2^30 is an error.

The reference encoder keeps `ml ≤ 64` for direct codes (`mc ≤ 64 − min_match`) and escapes any longer match
with `mc = 63`; a decoder accepts `mc` up to 62 for any `min_match` (`ml ≤ 94`). The match source must lie
inside the block: `dist ≤` bytes already produced in the block, so the first token of a block carries
literals. Distances below 64 cannot be expressed: the minimum distance is what makes a copy of up to 64
bytes a plain forward copy with no overlap handling, and a block of 2^20 bytes fits the 20-bit field
(`d ≤ 2^20 − 1`, `dist ≤ 2^20 + 63`).

After the last token the remaining `tail` literals complete the block; the decoder checks that exactly `tail`
literal bytes and `tail` output bytes are left.

## 3. Decoder contract

`axf_dec_block` takes the block as stored (`ssz` bytes, pad included) and an output buffer of exactly the
block's original length. Any input either decodes to that length or is rejected; the decoder never reads
outside `[src, src + ssz)` or writes outside `[dst, dst + n)`. There is no second decoder with looser
guarantees: the unconditional 32-byte copies of the fast path run only while a whole token fits in the output
(160 bytes of room: a literal copy of up to 64 and a match copy of up to 96 after it) and while the literal
pointer is at or before the end of the literal run, so a 64-byte literal read ends inside the pad. Every other
token — the last 160 bytes of a block, extended literal runs, extended matches — goes through exact copies.
Corrupted input is judged by `scripts/fast_fuzz.cpp` under ASan/UBSan (`make test`); the research decoder of
the same layout passed 27.3 M mutants (`research/fastblk/fuzz-safe-2026-10-27.log`).

`xxhash` covers the whole original; a full decode verifies it (`aceapex d`, the stream decoder with
`ACEAPEX_STREAM_VERIFY`). A region read is guaranteed by the block structure: every length matched, every
bound held.

## 4. Levels

`aceapex_compress(level = 1..9)` and the CLI (`--level 1..9`, or `--profile fast --level 1..9`) select - numbering of 2.8.0;
until 2.7.x levels 1..8 were 11..18 (a 2.7.x level N is 2.8.0 level N − 10, the same bytes); level 9 is new in 2.8.x
(until then 9 was not a fast level and wrote the default profile):

| level (2.8.0) | 2.7.x | min_match | parse |
|---|---|---|---|
| 1 | 11 | 16 | sparse probe: probes every 3 bytes, every 2nd position in a one-slot hash table, matches extended backward (since 2.5.0; before: as level 2) |
| 2 | 12 | 12 | greedy with lazy evaluation, hash chain depth 64 |
| 3 | 13 | 8 | same |
| 4 | 14 | 5 | same |
| 5 | 15 | 16 | optimal parse: price = literal bytes + 4 per token + 2 per token, chain depth 512 |
| 6 | 16 | 12 | same |
| 7 | 17 | 8 | same |
| 8 | 18 | 5 | same |
| 9 | — | 5 | level 8's parse re-solved (FASTP4, 2.8.x): every match cut to pieces of at most 32 bytes, plus a hash chain at each position (sources ≥ 64 back, the longest match per distance tier ≤ 32 KiB / ≤ 256 KiB / farther), then a DP over 4 × stored bytes + 4 × branch units (a token; a literal run of 17–32, 33–62, ≥ 63 bytes adds 1, 2, 3) + 4 × tier per match. No match above 32 bytes: every token of a level-9 block fits the decoder's widest fast path |

A larger minimum match means fewer tokens per MiB, a faster decode and a lower ratio. The levels are an axis of
the format, not of the encoder: the decoder reads `min_match` from the header and nothing else changes. The
optimal parse is a slower encoder (about 1 MB/s per core) for a denser stream at the same decode speed. Level 9 trades
ratio back for decode speed at the same min_match (silesia: 42.47 % against level 8's 39.21 %).

The C++ library decodes min_match 5 on x86-64 CPUs with AVX2 with `src/ax_fast_wide.h` (decoder A: groups of 4 tokens
with 16-/32-byte copies, picked per block); the bytes are those of `axf_dec_block`, which every other reader uses.

## 5. What the profile does not have

No entropy stage, so no `aceapex_decode_streams` (returns `ACEAPEX_ERR_DATA`); no GPU path in 2.4.0 (the GPU
library reports `E_HEADER` for version 3); no DNA transform — the fast profile sees a genome as bytes. Use the
default profile for density and the GPU, the fast profile when the decoder's speed is what the workload buys.

## 6. Versioning

This document freezes header version 3, profile 1. A reader of 2.4.0 reads versions 2 and 3; it rejects any
other version, any profile other than 1, any `min_match` outside 4..32, non-zero reserved bytes. A new profile
takes a new `profile` value under version 3 with its own reserved-field semantics; an incompatible change to
the header takes version 4.

## 7. Header version 8 — absolute-source commands with block digests (level 26; draft, not in a release)

Status: specification written before the code (ACEAPEX-FASTP7-EMBED-1). Origin: HW's research prototype "fast 9 with
the cap" (HW-MISA-WIN-1: formats P7 / AGROUP02; measured on x86 and ARM in ACEAPEX-MISAWIN-ARM-1). Version 3 and its
levels 1-10 are not changed by this section: version 8 is written only by the new level, and readers up to 2.11 refuse
it (they know no version 8).

What changes against version 3: a command stores the match source as an offset from the start of the block, not as a
distance from an output position the decoder has not reached yet, so the source address of every command is known
before the previous copies finish; one comparison both validates the source and diverts every exceptional command;
matches are at most 32 bytes in the common command and long runs of copies are one command; every block carries the
XXH3-64 of its original bytes.

### 7.1 Archive

    [0]                            header, 68 bytes
    [68]                           u64 boff[num_blocks + 1]   as in version 3 (§1)
    [68 + 8 (num_blocks + 1)]      u64 bsum[num_blocks]       XXH3-64 (seed 0) of the original bytes of each block
    [68 + 16 num_blocks + 8]       payload: the blocks, in order

Header — the version-3 layout (§1) with these values:

| offset | size | field | value |
|---|---|---|---|
| 8 | 4 | version | 8 |
| 20 | 4 | block_size | 1 ≤ block_size ≤ 2^20; the reference encoder writes 1048576 |
| 36 | 4 | profile | 5 = FAST, absolute sources |
| 40 | 4 | min_dist | 32 (the only value; a reader rejects any other). As `min_match` of version 3, the field keeps a version-2 reader that ignores the version from parsing the file (§1) |
| 52 | 16 | reserved | zero; a reader rejects any other value |

magic, orig_size (> 0), num_blocks, xxhash (XXH3-64 of the whole original) and payload_size as in version 3. The block
table rules of §1 hold; every block is at least 12 + 64 bytes.

### 7.2 Block

    u32 ncmd          commands
    u32 next          bytes of the extension stream
    u32 tail          literal bytes after the last command
    u32 cmd[ncmd]
    u8  ext[next]     extensions, in command order: the literal extension of a command, then its match extension
    u8  lit[]         literals in command order, then the `tail` literals
    u8  pad[64]       64 zero bytes; a reader MUST reject a block whose pad is not all zero

`lit_bytes = size − 12 − 4 ncmd − next − 64`, as in version 3.

### 7.3 Command

A command is `ll` literal bytes followed by a match of `m` bytes copied from offset `src` of this block's output.
Bit 31 selects one of two layouts:

| | bits | field |
|---|---|---|
| normal (bit 31 = 0) | 0..4 | `ll`, 0..31 |
| | 5..9 | `m − 1`, so `m` = 1..32 |
| | 10..30 | `src` (21 bits; a block is at most 2^20 bytes, so a value of 2^20 or more always breaks the source rule) |
| escape (bit 31 = 1) | 0..5 | `lf`: `ll = lf` for `lf < 63`; `lf = 63`: `ll = 63 +` literal extension |
| | 6..10 | `mf` |
| | 11..30 | `src` (20 bits) |

Match length of an escape command:
- `lf < 32`: `m = 33 + mf` for `mf < 31`; `mf = 31`: `m = 64 +` match extension.
- `lf ≥ 32`: `m = 1 + mf` (1..32), no match extension.

So every pair (`ll`, `m`) has exactly one encoding: `ll ≤ 31` and `m ≤ 32` is a normal command, anything else an
escape; a long literal run followed by a match above 32 bytes is two commands (the encoder splits it).

Extensions:
- literal extension — as in version 3: bytes equal to 255, then one byte below 255; the value is their sum; above
  2^30 is an error;
- match extension — 1 to 3 bytes, 7 bits each, low group first, bit 7 set on every byte but the last; the shortest
  form only (a last byte of 0 after a continuation byte is an error).

Source rule: `src + 32 ≤ p`, where `p` is the block offset at which the match starts (the bytes of the block produced
so far, this command's literals included). A match may run past `p` (`src + m > p`): it is copied forward, as if byte
by byte, and the minimum distance of 32 makes 32-byte steps exact.

After the last command the remaining `tail` literals complete the block. A reader rejects the block unless: the
extension stream is consumed exactly; every literal run lies inside the literal bytes that remain before the tail;
every command's `ll + m` fits the output that remains; exactly `tail` literal bytes and `tail` output bytes are left
after the last command; the pad is zero.

### 7.4 Decoder contract

The contract of §3 holds for the version-8 block decoder: the block as stored (`ssz` bytes, pad included) and an
output buffer of exactly the block's original length; any input either decodes to that length or is rejected; no
read outside `[src, src + ssz)`, no write outside `[dst, dst + n)`.

The fast path runs groups of 4 commands while 4 whole commands remain, 4 × 64 bytes of output room remain and
4 × 32 literal bytes (pad included) can be read. In a group every command does: `if (src + 32 > o) leave` (with
`src` taken as the whole word shifted right by 10, so an escape command — bit 31 — always leaves, as does a source
that is not at least 32 bytes behind the output position `o` before the literals); 32 bytes from the literals to `o`;
32 bytes from `src` to `o + ll`; `o += ll + m`. Every other command — escapes, the last commands of a block, a source
inside the last 32 bytes — goes through exact, fully checked copies, one command at a time.

Integrity:
- `bsum[i]` is checked on the decoded bytes of block i by every checked read: `aceapex_decompress_ex` with
  `ACEAPEX_VERIFY_XXH3`, the stream decoder with `ACEAPEX_STREAM_VERIFY`, the CLIs (`aceapex d`, `axdec`), and
  the region and ranges reads (`aceapex_decompress_region`, `aceapex_decompress_ranges`), which check every block
  they decode. A mismatch fails the call: no byte is reported as valid.
- A checked whole decode verifies every block; with all `num_blocks` digests matching, the output is the original
  block by block. The header `xxhash` stays the XXH3-64 of the whole original (the identity of the content across
  versions); a version-8 checked decode does not hash the output a second time.
- `aceapex_decompress` / `aceapex_decompress_mt` do not hash (as for every version): structure checks only.

### 7.5 The encoder of level 26 (reference behaviour, not a reader rule)

1. Each block is parsed as level 9 (§4, FASTP4): commands of `ll` literals and a match of at most 32 bytes at a
   distance of at least 64.
2. Merge: a run of matches with no literals between them, starting at a 32-byte match, is joined while the next
   match continues the same source (the same distance, or equal bytes at the continued source); the run is kept as one
   match if it is at least 128 bytes long.
3. Drop policy `p` (4, 3, 2, 1 or 0): a match farther than 32768 bytes back whose length is at most
   `7 + (dist > 131072) + (dist > 262144)` for `p = 4`, at most `4 + p + (dist > 262144)` for `p = 1..3`, and
   whose literal run plus itself stays below 32 bytes, becomes literals. `p = 0` drops nothing.
4. The cap: let S9 be the sum of the stored sizes of the blocks in their version-3 level-9 encoding. The archive is
   written with the first `p` of 4, 3, 2, 1 whose blocks sum to at most S9, else with `p = 0`, which never exceeds S9
   (a merge replaces at least four 4-byte commands by at most two commands and three extension bytes; every other
   command costs what it costs in version 3). The choice is made once per archive from sums over all blocks, so the
   bytes do not depend on the number of threads.
5. `bsum` is computed from the input; the pad is zero.

The encoder's speed is level 9's (about 1 MB/s per core): the open debt of this level (§7.6).

### 7.6 Readers and limits

- C++ library and CLI, the C99 decoder (`c/`, the Python package): read version 8. The GPU library refuses it
  (`ACEAPEX_GPU_E_ARCHIVE`: its plan builder reads version 2 only; claim `head_fast8_gpu_reject`). The FPGA host reads
  version 3 only and refuses every other version (by its code; not run for version 8).
- Blocks are at most 2^20 bytes (the 20-bit source of an escape command).
- Open debt: the encoder (level 9's optimal parse, about 1 MB/s per core).

### 7.7 Conformance

`scripts/fast8_model.h` is a byte-by-byte decoder of one block written from §7.2 and §7.3 alone (about 30 lines, no code
shared with the library). The claims compare the library with it: `head_fast8_roundtrip` on every block of 77 generated
archives, `head_fast8_fuzz` on every mutant of a block under ASan/UBSan (both refuse, or both give the same bytes).
`head_fast8_reject`: one hand-built block with every command form, and one archive per broken rule of §7.1-§7.3
(`verify/repro/fast8/hb_*.aet`), each refused without any checksum; one-byte flips through every checked read give no
success with other bytes. `head_fast8_fixture` pins the bytes level 26 writes for five inputs. `head_fast8_c99`,
`head_fast8_cli`, `head_fast8_python`: the C99 decoder, both CLIs and the Python package.

Implementation note (not a reader rule): the 32-byte copies of `axf8_dec_block` are a 256-bit vector assignment on
x86-64 (`axf8_cp32`), not `memcpy`: GCC up to 11 expands a 32-byte `memcpy` into two 16-byte moves even where AVX2 is
enabled, and the decoder then runs 12-20 % more instructions per byte. Claim `head_fast8_copy256` checks the AVX2 clone.
