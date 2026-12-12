# ACEPX2 header version 4 — the CM profile

Since ACEAPEX 2.7.0 (model 1); 2.8.0 adds model 2 and writes it at level 21; the next release adds model 3 (written at level
21) and model 4 (written at level 23); every earlier model stays readable. Design and gates:
[CM-1.md](CM-1.md). Reference code:
- `src/ax_cm.h` — container, memory checks, block pool, the model table; C++ library and CLI;
- `src/ax_cm_model.h` — model 1: the snapshot verbatim plus its contract section;
- `src/ax_cm_model_v2.h` — model 2: the same for its snapshot (2.8.0);
- `src/ax_cm_model_v3.h`, `src/ax_cm_model_v4.h` — models 3 and 4: their snapshots verbatim; one contract section for both,
  `src/ax_cm_contract_r66.inc` (after 2.8.0).

Conformance fixtures: `verify/fixtures/cm/*.aet` (`verify/fixtures/cm/gen.py`), judged by `scripts/cm_test.sh`
(`make test`).

The profile keeps the two properties of ACEPX2 that the rest of the project is built on:
- every block is independent, so a region decodes from its blocks alone and blocks decode in parallel;
- the archive is the same bytes on every host.

Each block is coded by a context-mixing model with a binary arithmetic coder.

All integers are little-endian on every host. Offsets are from the start of the archive unless stated otherwise.

## 1. Archive

    [0]                       header, 68 bytes
    [68]                      u64 boff[num_blocks + 1]   start of each block inside the payload; boff[0] = 0
    [68 + 8 (num_blocks + 1)] payload: the blocks, in order; boff[num_blocks] = payload_size

### Header — 68 bytes, the same size and the same first 36 bytes as versions 2 and 3

| offset | size | field | value |
|---|---|---|---|
| 0 | 8 | magic | `ACEPX2\0\0` |
| 8 | 4 | version | 4 |
| 12 | 8 | orig_size | bytes of the original input, > 0 (the empty input is a version-2 archive, one header) |
| 20 | 4 | block_size | 1 ≤ block_size ≤ 2^23 (8 MiB); the reference encoder writes 8 MiB |
| 24 | 4 | num_blocks | ceil(orig_size / block_size) |
| 28 | 8 | xxhash | XXH3-64 of the original input |
| 36 | 4 | profile | 2 = CM |
| 40 | 4 | model_mem_kib | KiB of model state one block decoder holds; a constant of the model version (v1: 37 323; v2: 41 587; v3: 153 976; v4: 47 468) |
| 44 | 4 | block_mem_kib | KiB of block buffers the decoder needs for the largest block of this archive (§3), ≥ 1 |
| 48 | 1 | model_version | 1 (2.7.x), 2 (2.8.0), 3 or 4 (after 2.8.0) |
| 49 | 1 | model_hb | log2 of the model's hashed tables; v1, v2 and v4: 22; v3: 24 |
| 50 | 2 | reserved | 0 |
| 52 | 8 | payload_size | bytes of the payload, ≥ num_blocks |
| 60 | 8 | reserved | 0 |

- **Readers that ignore the version.** A version-2 reader that ignores the version field reads bytes 36..43 as the
  literal-stream size: 2 + 2^32 · model_mem_kib, more than any archive. It rejects the file as truncated.
- **Readers of 2.4.0 … 2.6.x** reject version 4: they accept 2 and 3 only.

### Block table

`boff[0] = 0`, `boff[num_blocks] = payload_size`, strictly increasing: every block has at least one byte. Block i holds
original bytes `[i × block_size, min((i + 1) × block_size, orig_size))` and is coded with a fresh model; no block reads
another block's bytes.

## 2. Block

### Model 1

    u8   mode           bits: 0 W1 (fixed mixer weights), 1 E8/E9 filter, 2 word dictionary, 3 escape dictionary,
                        4 x86 context, 5 SQLite context (4 + 5 together: record mode), 6 case transform, 7 CRLF
    u32  m              present iff mode & (2 | 7): the length the model codes
    u8   regions[]      present iff mode & 4: varint k, then k × (gap, length, stride) varints
    u8   w1[]           present iff mode & 0: 512-byte map of used mixer rows (4 096 rows), then 9 int16 per used row (10
                        with bit 4 or bit 5 alone), little-endian
    u8   coded[]        the arithmetic coder's bytes, to the end of the block

- **m.** Without bits 2 and 7, m is the block's length n. With them: m ≤ 2n + n/128 + 1 MiB, and with bit 7 alone m ≤ n.
- **Mode rules.**
  - bit 5 without bit 4 (SQLite context) combines with none of bits 1–4 and 6;
  - bit 6 requires bit 2.
- **Regions.** k ≤ m / 4096 + 1; stride 1..64; length ≥ 1; every region inside `[0, m)`; varints at most 5 bytes and
  < 2^32.
- **Decoding.** The model decodes m bytes from `coded`. Then, in this order, undo:
  1. E8/E9 (bit 1);
  2. the dictionary (bit 2, escape form with bit 3);
  3. the case transform (bit 6);
  4. CRLF (bit 7: a CR before every LF).
  The result is exactly n bytes.
- **Dictionary words** are at most 32 bytes. A reader refuses a longer word, including one built by the front-coded header.

The model and coder — context hashing, bit-history states, mixer, SSE, the coder's arithmetic — are not restated here:
- they are defined by the model file `src/ax_cm_model.h` of model version 1: the snapshot xqbpb core0 rev 31.2, tag
  model-v1-r31.2, sha256 `de6fc9ec…6ea4`, verbatim between its BEGIN / END lines (claim `head_cm_model_verbatim`). Its
  archives are those of rev 31.1, byte for byte;
- model version 1 is frozen: the bytes it reads and writes never change;
- integer arithmetic only, the same output on every host — checked on x86-64, aarch64, armv7 and macOS-15 (gate G2).

### Model 2 (2.8.0)

    u8   mode           the bits of model 1
    u64  w              present iff mode & (2 | 7): the length word - bits 0..39 m; with bit 2 only: bit 59 indentation,
                        bit 60 closing tags, bit 62 re-wrap with bits 48..55 the width W, 40..47 the no-break byte X and
                        bit 61 slot 7; every other bit 0
    u8   regions[], w1[], coded[]   as model 1

- **m.** Without bits 2 and 7, m = n. With them: m ≤ 2n + 1 MiB, and with bit 7 alone m ≤ n.
- **Decoding.** The model decodes m bytes; then, in this order, undo: E8/E9 (bit 1); the dictionary (bit 2; escape form with
  bit 3; in the plain form an escape byte E may follow a zero L2 byte, and E + b stands for b); the case transform (bit 6);
  indentation (w bit 59); closing tags (bit 60); re-wrap at width W (bit 62); CRLF (bit 7). The result is exactly n bytes.
- **Indentation and closing tags** expand their input (up to 4 096 spaces per marker byte, up to 259 bytes per closing
  marker): a reader bounds every output as §3 says.
- Defined by `src/ax_cm_model_v2.h`: the snapshot xqbpb core0 rev 53, tag model-v2-r53, sha256 `a94d7e37…ef54`, verbatim
  (claim `head_cm2_model_verbatim`); its archives are those of rev 53 byte for byte (gate G1, 13 pieces both ways). Model 2 is
  frozen as model 1 is. Model 2 reads no model-1 block: the header's `model_version` chooses the model.

### Models 3 and 4 (after 2.8.0)

    u64  nf             bits 0..33 n, bit 60 ELF class context, 61 shape context, 62 skip context; every other bit 0
    u8   mode           the bits of model 2, or 0x26 (ELF section grouping)
    u64  w, u8 regions[], w1[], coded[]   as model 2

    or, with mode 0x26:
    u64  n              no flag bit
    u8   0x26
    varint S            1 ≤ S ≤ n/16 + 16 spans
    S × (varint gap, varint len, u8 class 0..4)   in order, inside n, len ≥ 1
    varint bl           = the bytes left
    u8   inner[bl]      a block of the same model (not grouped) that decodes to the n grouped bytes

- **m** and **decoding** as model 2; a grouped block then puts the spans of each class back in their places (exactly n
  bytes). One level of grouping only.
- Model 3 is defined by `src/ax_cm_model_v3.h`: the snapshot xqbpb core0 rev 66, tag model-v3-r66, sha256 `f57e79a8…7cb8`,
  verbatim (claim `head_cm3_model_verbatim`); its archives are those of rev 66 byte for byte (gate G1, 47 pieces, x86-64 and
  aarch64, both ways).
- Model 4 is defined by `src/ax_cm_model_v4.h`: the same source built with three switches (DROP=0x250: no order-4, match or
  APM input; HB=22; LS=1), xqbpb branch cmlite2 014f0db, sha256 `768567c2…28f6`, verbatim (claim `head_cm4_model_verbatim`);
  its block format is model 3's, only the model differs (gate G1, 33 pieces both ways).
- Both are frozen as models 1 and 2 are; the header's `model_version` chooses the model.

## 3. Memory a reader may be asked for

Checked before anything is allocated:
1. `model_mem_kib` equals the constant of the model version;
2. `block_mem_kib` ≤ F_max(block_size) / 1024, where F_max(bs) = 2·M(bs) + 8 + 3·bs + bs/16 with M the model's bound on m
   (model 1: 2·bs + bs/128 + 1 MiB; models 2–4: 2·bs + 1 MiB), plus bs for models 3 and 4 (the grouped bytes);
3. (model_mem_kib + block_mem_kib) · 1024 ≤ the reader's limit per decoding thread;
4. per block, before its model is allocated: (m + 8) + (m unless neither bit 2 nor bit 7) + the regions ≤ block_mem_kib ·
   1024;
5. while the block decodes: model 1 — the dictionary output may not exceed `block_mem_kib · 1024 − m − (bit 6 ? n : 0)`;
   model 2 — each inverse transform's output may not exceed `block_mem_kib · 1024` minus its input (the input is freed after
   it), nor 2n + 1 MiB.

The reference limit is 80 MiB per thread (`ACEAPEX_CM_MEM_LIMIT`). It was set by measurement: on 13 pieces of 4–8 MiB the
declared amount is at most 58.9 MiB and the real peak at most 44.7 MiB, and the worst block the model-v1 encoder can write
at 8 MiB fits. Model 2 (2.8.0): model state 42 584 920 B; on the same 13 pieces the largest block needs 17 122 374 B of
buffers, declared ≤ 56.9 MiB in all. Models 3 and 4 (after 2.8.0): model state 157 670 560 B and 48 606 720 B (the measured heap plus ModelX as on x86-64 -
the same constant on every host, a 32-bit host holds less); on 47 pieces
the largest block needs at most 17.45 MiB of buffers. The reference limit is therefore 176 MiB per thread from that release
(model 3: 150.4 MiB + buffers); models 1, 2 and 4 fit in 80 MiB. A reader with T threads holds T models.

## 4. Readers

| reader | version 4 in 2.7.0 / 2.8.0 |
|---|---|
| C++ library | reads models 1 (and 2 from 2.8.0, 3 and 4 after it); writes model 1 in 2.7.x, model 2 in 2.8.0, then model 3 (level 21) and model 4 (level 23) |
| CLI | the same |
| C99 decoder | refuses it with `ACEAPEX_ERR_DATA` (claims `head_cm_c99_reject`, `head_cm_python_reject`) |
| Python package | refuses it with `ACEAPEX_ERR_DATA` (same claims) |
| GPU library | refuses it with `ACEAPEX_ERR_DATA` |

`aceapex_decode_streams` refuses it: there are no entropy streams.

## 5. Versioning

- **New model versions.** A later model is a new `model_version` with its own model file next to the earlier ones
  (2.8.0: model 2, `src/ax_cm_model_v2.h`; after it: models 3 and 4).
- **What readers keep.** A reader keeps every model it shipped and refuses an unknown `model_version`, before allocating
  anything. In the reference library: the table `axc::kModels` (`src/ax_cm.h`), claims `head_cm_model_slot` and
  `head_cm_model_slot_dispatch`.
- **Compatibility.** A reader of version 4 reads versions 2 and 3; FORMAT_ACEPX2 §6 applies.

## 6. Refusal rules

Every rule of §1–§3 is a refusal (`ACEAPEX_ERR_DATA`), never partial bytes. One mutant per rule:
`verify/repro/cm/cm_test.cpp` (claim `head_cm_reject`, 22 mutants; negative control `-DAX_CM_HDR_NO_CHECK` for the memory
rules). Damage that breaks no rule decodes to n bytes of other content; only `xxhash` sees it. Read untrusted data through
`aceapex_decompress_ex` with `ACEAPEX_VERIFY_XXH3`.
