# CM-1 — a context-mixing profile in ACEPX2 (design, for ACEAPEX 2.7.0)

Status: design accepted by Yakiv 30.11.2026 with three corrections (memory by measurement, split into model and block
buffers; std::sort ties checked; C99 / Python refuse version 4 in 2.7.0) — applied below. Code follows this text.
Branch `cm-1` from `dev` d4e4e0a. `release-2.6.7` and the J5 run are not touched.

## 0. What is embedded

- **Model v1 = xqbpb core0 rev 31.2** (word of Yakiv 01.12.2026: model v1 = rev 31, re-frozen at rev 31.2). Tag
  `model-v1-r31.2` → 96836de, `fast/evolve_fast.cpp` sha256 `de6fc9ec…6ea4`.
  - rev 31.1 = rev 31 + the bounded encoder output of item 12.
  - rev 31.2 = rev 31.1 + the decoder-side fixes of items 13–14: no global divisor, bounded header varints, words ≤ 32
    bytes, header length bounds, W1 table bound, model freed on every return.
  - The archives are those of rev 31.1, byte for byte; G1 13/13 on rev 31.1 and again on rev 31.2. MIT, (c) 2026 yasha1971-coder, the same owner as ACEAPEX. Reference archives: LAB/CM1/model_v1_r31_ref (13
  pieces DEV-2 + HOLD-2; `verify/cm/ref_r31.sha256`). TRINITY (the agent session that develops the core):
  - aarch64 = x86-64 13/13 (g++ 11.4);
  - decoder peak 66 MB stand-alone;
  - DEV-2 +1.916 %, HOLD-2 +1.527 % against kanzi 9.
- **Development history.**
  - rev 26 (fba637e) was the working snapshot. G1 on it: 13/13 both ways.
  - The swap to rev 31.1 replaced one file (`src/ax_cm_model.h`, contract section rewritten for rev 27's case escape,
    rev 28's record regions and rev 31's front-coded dictionary words) and the reference list. G1 on rev 31.1: 13/13
    both ways (yasha-context ACEAPEX/cm1/G1_r31.log).
- **Model state measured** (heap of `new Model` / `new ModelX` after `init_tables`, mallinfo2, `g++ -O2`): Model 34 054 128
  B, ModelX 38 213 136 B, structures 4 048 / 5 464 B → `model_mem_kib` = 37 323.
- **Not used as is: the stand-alone file format.** It has no magic, version or checksum, writes `n` / `m` in host byte
  order, and its decoder:
  - reads varints without an end check;
  - does not bound the dictionary output;
  - does not bound front-coded word length.
  CM-1 keeps the model and its coded bytes and replaces the container (sections 1–2).
- **Snapshot hazards** (TRINITY items 12–14): fixed in the snapshot itself since rev 31.2 (encoder output bound, no
  mutable global, decoder input bounds). The contract section keeps its own bounds as a second layer; a ModelX is deleted as
  a ModelX.

## 1. Profile: header version 4 (CM)

Under the same magic and the same first 36 header bytes as versions 2 and 3, like the FAST profile (FORMAT_FAST.md). The
header is 68 bytes. All integers are little-endian on every host.

| off | size | field | value |
|---|---|---|---|
| 0 | 8 | magic | `ACEPX2\0\0` |
| 8 | u32 | version | **4** |
| 12 | u64 | orig_size | > 0 (the empty input stays a version-2 archive, one header) |
| 20 | u32 | block_size | 1 ≤ block_size ≤ 2^23 (8 MiB, the DEV-2 piece size); the reference encoder writes 8 MiB |
| 24 | u32 | num_blocks | ceil(orig_size / block_size), ≥ 1 |
| 28 | 8 | xxhash | XXH3-64 of the original input |
| 36 | u32 | profile | **2 = CM** (1 = FAST in version 3) |
| 40 | u32 | model_mem_kib | KiB of model state one block decoder holds; a constant of the model version (v1: **37 323**) |
| 44 | u32 | block_mem_kib | KiB of block buffers the decoder needs for the largest block of this archive (section 3) |
| 48 | u8 | model_version | **1 = xqbpb core0 rev 31.1** (tag model-v1-r31) |
| 49 | u8 | model_hb | log2 of the hashed tables; model v1: exactly 22 |
| 50 | u16 | reserved | 0 |
| 52 | u64 | payload_size | bytes of the payload |
| 60 | u64 | reserved | zero; a reader rejects any other value |

- **Old readers.** A version-2 reader that ignores `version` (2.3.1 copies in lzbench, TurboBench and pip) reads bytes 36..43 as
  zlit_sz: 2 + 2^32 · model_mem_kib, more than any archive, and rejects the file as truncated. This is the same
  placement trick as FAST.
- **Readers of 2.4.0 … 2.6.x** reject version 4 (they accept 2 and 3 only, FORMAT_ACEPX2 §6).

### Block table and block

    [68]                       u64 boff[num_blocks + 1]   boff[0] = 0, non-decreasing, boff[num_blocks] = payload_size
    [68 + 8 (num_blocks + 1)]  payload: the blocks in order

Block i (bytes `boff[i] .. boff[i+1]`) holds original bytes `[i·block_size, min((i+1)·block_size, orig_size))`. It is
coded **with a fresh model**, so every block decodes alone, a region decodes from its blocks, and blocks decode in
parallel (FORMAT_ACEPX2 §1.3).

    u8   mode           mode bits: 0 W1, 1 E8/E9, 2 dict, 3 escape dict, 4 x86 ctx, 5 SQLite ctx (4 + 5 = record mode), 6 case, 7 CRLF
    u32  m              present iff mode & (dict | CRLF): the length the model codes (stand-alone: 8 bytes, host order)
    u8   regions[...]   present iff mode & x86 ctx (alone or in record mode): varint k <= m/4096 + 1, then k x (gap, length,
                        stride) varints; stride 1..64, every region inside [0, m)
    u8   w1[...]        present iff mode & W1: 512-byte map of used mixer rows (4 096 rows), then per used row 9 int16
                        weights (10 with x86 / SQLite context), little-endian: at most 512 + 81 920 bytes
    u8   coded[]        the rev 26 arithmetic-coder bytes, to the block end

- `m` is u32 here (a block is ≤ 8 MiB). Bound (v1): m ≤ 2n + n/128 + 1 MiB, n the block's output size. The case
  transform at most doubles its input (a marker per single capital letter), the dictionaries add at most their word
  list (≤ 16 640 words of ≤ 32 B + separators). Checked before allocation (section 3).
- Mode bits that rev 26's own decoder refuses (bit 5 with any of 1–4 or 6; bit 6 without bit 2) are refused here too; the
  rev 26 bytes of a stand-alone archive after its n / mode / m header are `coded` (W1 first if bit 0).
- `coded[]` must be **byte for byte** what rev 26 writes after its header for the same block. That is the basis of
  gate G1.

## 2. How decoders of later versions read v1

- **Freeze.** `model_version = 1` is frozen at the start of the 2.7.0 gates, like the FAST profile 1. After that its model
  file (section 2a) never changes its output.
- **New models.** A later model gets a new `model_version` (2, 3, …) and a new file next to v1. A reader dispatches on
  `model_version` and keeps every decoder it ever shipped. Rule: a reader that implements model N reads every
  v ≤ N; a writer writes one declared v.
- **The slot (03.12).**
  - In code: the table `axc::kModels` in `src/ax_cm.h`, one line per shipped model: version, hb, model bytes, the
    contract's `m_bound` / `decode` / `encode`. `axc::WRITE_VERSION` is the one the encoder writes.
  - Model 2 enters as a file `src/ax_cm_model_v2.h` with its own namespaces and one table line — after its gates.
  - Claims: `head_cm_model_slot` — versions 0, 2, 3, 255 refused on six entry points, under 1 MiB allocated;
    `head_cm_model_slot_dispatch` — a stand-in model 2 routes a version-2 archive through its own line.
- **Unknown values.** An unknown `model_version`, a `model_hb` other than the one the version fixes, a `model_mem_kib` other than the one the
  version implies, a nonzero reserved byte, an unknown mode bit — all are `ACEAPEX_ERR_DATA` (fail closed, FORMAT_ACEPX2
  §6, §8). The new rules are added to the §8 table.
- **Fixtures.** Version-4 fixtures (`verify/fixtures/conf/*_cm1_*.aet`) are added in 2.7.0 and judged by every
  later release, as fixtures for versions 2 and 3 are.

## 2a. The model file: one file per snapshot

The container, the bounds of section 3, the thread budget and every API entry point are aceapex code and know nothing
of the model's insides. Everything that depends on the snapshot is in **one file**, `src/ax_cm_model.h`, and in its
reference archives `verify/cm/ref/` (sha256 list). Swapping rev 26 for rev 28 (or any accepted rev) is:

1. replace `src/ax_cm_model.h` with the new snapshot;
2. replace `verify/cm/ref/` with the new rev's reference archives and their SHA256SUMS;
3. G1–G4 run again.

There is no other edit. In particular there are no constants in aceapex code: the model memory comes from the file,
and `model_mem_kib` is checked against it.

The file is TRINITY's source verbatim (its `main` renamed by a macro, everything inside a namespace), followed by a
**contract section** that the file must provide:

    namespace axcm {
      constexpr const char* AXCM_SNAPSHOT;      // e.g. "xqbpb core0 rev 26 fba637e"
      constexpr size_t      AXCM_MODEL_BYTES;   // model state of one block decoder, measured (rev 26: 38 218 536)
      constexpr unsigned    AXCM_HB;            // log2 of the hashed tables (rev 26: 22)
      // block size bound on m (the length the model codes) for an n-byte block
      size_t axcm_m_bound(size_t n);
      // buffers the decoder needs for one block, from its header fields; 0 = the header is invalid
      size_t axcm_block_bytes(size_t n, const uint8_t* blk, size_t blk_len);
      // encode n bytes into blk (mode, m, W1, coded: the block layout of section 1); returns bytes or 0
      size_t axcm_encode_block(const uint8_t* src, size_t n, std::vector<uint8_t>& blk);
      // decode one block to exactly n bytes into dst; every read bounded by blk_len, every write by n;
      // returns 0 on success, < 0 on any malformed input (never partial bytes as success)
      int    axcm_decode_block(const uint8_t* blk, size_t blk_len, uint8_t* dst, size_t n);
    }

- For the development snapshot (rev 26) the contract section is written here, from rev 26's own `main` (its `c` and `d`
  paths on memory buffers instead of files), with the bounded parsing of section 3.
- For the frozen v1 the contract section comes with the file from TRINITY (section 6, item 11). G4's claims judge
  the contract on every swap: bounds, refusal inputs, the memory hook.

## 3. Model memory in the header, checked before allocation (by measurement; model and block buffers apart)

- **model_mem_kib.** The model state of one block decoder. A constant of the model version, set by measurement: v1 =
  ceil((38 213 104 + 5 432) / 1024) = **37 323 KiB** (ModelX, the larger of the two models; section 0). A reader
  refuses any other value for `model_version` 1.
- **block_mem_kib.** The block buffers, written by the encoder as the maximum over the archive's blocks of
  F(n, m, mode) = (m + 8) [model history] + m [model output] + (dict ? n : 0) + (case ? n : 0) + (CRLF ? n + n/16 : 0),
  in KiB, rounded up. These are the buffers of the rev 26 decoder (`evolve_fast.cpp` `d` path, lines 671–685 at
  model-v1). The CM decoder of aceapex writes the last stage into the caller's buffer when it can, so its real use is at
  most F.
- **The decoder, before allocating anything:**
  1. `model_mem_kib` equals the version's constant;
  2. `block_mem_kib` ≤ F_max(block_size) = 2·m_bound(bs) + 8 + 3·bs + bs/16, with m_bound(bs) = 2·bs + bs/128 + 1 MiB:
     F with every stage on and m at its bound (`axc::fmax_bytes`);
  3. (model_mem_kib + block_mem_kib) · 1024 ≤ the per-thread limit;
  4. per block, F(n, m, mode) ≤ block_mem_kib (a block cannot ask for more than the header announced).
- **Block buffers, exact (01.12).** The encoder writes per block the exact need of this decoder in two stages:
  - stage 1, while the model is live: `(m + 8) + (direct ? 0 : m)`;
  - stage 2, after the model is freed: `m + d + (case ? n : 0)`, with d the length of the dictionary output.
  `block_mem_kib` is the maximum over the blocks. The decoder checks stage 1 from the block header before allocating, and
  keeps stage 2 inside the budget as it decodes (the dictionary output may not exceed `budget − m − (case ? n : 0)`).
  The first draft's sum of all stages overstated the need: 61.8 MB declared against 46.9 MB real on h2_src_pg.
- **Limit: 80 MiB per decoding thread, by measurement** (`ACEAPEX_CM_MEM_LIMIT`, an API parameter).
  - Measured 01.12 (yasha-context ACEAPEX/cm1/PEAK.log) on the 13 pieces, 1-thread decode, live bytes of operator new:
    the real peak is at most 46.91 MB (44.74 MiB, h2_src_pg); the declared model + block is at most 61.79 MB (58.93 MiB).
    No piece exceeds its declaration, and the bytes are equal.
  - The check compares the declared amount with the limit, so the limit is set from the declared maximum: 58.93 MiB +
    25 % = 73.7 MiB.
  - It is raised to 80 MiB so that every archive the model-v1 encoder can write at 8 MiB blocks fits. The worst case
    is ModelX plus stage 2 with m and the case-coded text at their bounds: 77.5 MiB; stage 1 at its bound is 70.6 MiB.
  - T threads hold T models; the thread count is cut to fit (the ADR-014 budget), never allocate-then-fail.
- **Encoder output buffer** (hardening, 30.11). rev 26 codes into `m + m/4 + 64` bytes through an unbounded pointer. Its
  probabilities are clamped to 1/4096, so an input built against the deterministic model can reach about 12 bytes per byte
  — a heap overflow when compressing untrusted data. The contract section codes into 16·m + 1024 bytes from `malloc`
  (pages never written are not committed) and checks the length after coding. The coded bytes are unchanged.
- **The 64 MiB fuzz limit** (CLAUDE.md §4.4) holds for fuzz inputs: api_fuzz seeds are ≤ 2.3 MiB, so model 36.44 MiB
  plus buffers at most 7.125 × 2.3 MiB + 2 MiB ≈ 18.4 MiB stays under 64 MiB. Full 8 MiB blocks are above it (≈ 36.4 + up to ~28 MiB in
  TRINITY's measurement) and are judged by G4, not by the fuzz limit.
- **Inputs from the archive.** `m`, the W1 map and weights, varints, word counts and lengths are each checked against
  the bytes left in the block. The dictionary and escape decoders also check their output against the block size n
  as they go: a word code expands up to 32 bytes, and rev 26 does not bound this.

## 4. Levels

- **Library:** level **21 = CM model v1**, with all rev 26 candidates and the smallest kept. 11..18 stay FAST, 1..4
  stay the default profile.
- **CLI:** `aceapex c --profile cm --level 1` (as `--profile fast --level 1..8` maps to 11..18); `--level 21` also
  works. `d` takes the profile from the header.
- **TurboBench and lzbench:**
  - a new codec `aceapex_cm`, level 1: `{ P_ACECM, "aceapex_cm", _ACEAPEX, "aceapex cm", "1/t#" }`, the same
    `aceapex_compress` / `aceapex_decompress_mt` with level 21;
  - in lzbench `aceapex_cm 1`, from `scripts/lzbench_sync.sh`;
  - which robot group to join is decided after the measurement. Cost at the model speeds: about 300 s to compress
    silesia, about 50 s per decode — this is an estimate.

## 5. Readers in 2.7.0

- The C++ library and the CLI read and write version 4.
- The C99 decoder, the Python package and the GPU library return `ACEAPEX_ERR_DATA` on version 4 in 2.7.0. This is
  documented and judged; porting the v1 decoder to C99 is a separate step.
- Decided by Yakiv 30.11: C99 and Python refuse version 4 with an error code in 2.7.0.

## 6. Needed from TRINITY

1. **The frozen reference** — given: tag `model-v1` → fba637e, `fast/evolve_fast.cpp` sha256 1e40cf93…88f3 (checked
   30.11), build `g++ -O2 -w`, MIT; reference archives in LAB/CM1/model_v1_ref. Reading allowed by Yakiv: read only,
   only this tag.
2. **The full stand-alone format of rev 26.**
   - all mode bits; the comment at `:608` lists only bits 0–4;
   - the W1 section (map size, weight count, order);
   - `m` per mode; whether the dictionary is sent or fixed (`DICT_FIXED`).
3. **Determinism.**
   - `std::sort` — checked here (30.11), no equal elements. The three calls (`:411`, `:415`, `:554` at model-v1) sort
     `std::pair<long long, std::string>` = (−score, word). The words of one vector are distinct keys of a `std::map`,
     so ties in score are ordered by the word. `std::string` compares through `char_traits<char>` (as unsigned char),
     and the words are ASCII letters. The order is total, so libstdc++, libc++ and MSVC give the same sequence. No
     tie-break added, no re-freeze needed.
   - No output depends on `unordered_map` order, on a signed shift or on overflow.
   - The `__builtin_*` uses have a portable fallback (MSVC).
4. **Memory.** Done: cm1/REPORT_CM1.md (5396237) peak RSS; model state measured here (section 0).
5. **Bounds for every decoder input** that keep the coded bytes unchanged: `m`, varints, word ids and lengths. The
   "unsafe parser" note of `crown2-bwt/evidence/h23-s0/REGISTRATION.md:400`.
6. **Edge cases:** blocks of 0 / 1 byte, the largest supported block, all-CRLF and mixed endings (rev 26 tested
   21/21 DEV-2 round trips plus four edge blocks).
7. **Speed of rev 26** in MB/s, compress and decompress, on ace-core under the lock. Today only cycles/bit are known.
   Is there an encoder mode with fewer candidates and the same decoder?
8. **Test vectors** — given: LAB/CM1/model_v1_ref (13 archives + SHA256SUMS); cm1/ref_arc_sha256_x86.txt.
9. **aarch64** — done by TRINITY: 13/13 archives identical to x86-64 (g++ 11.4, Google C4A); clang / MSVC / -O3 not covered.
10. **Ownership:** the attribution line for `src/ax_cm_model.h` (MIT, same owner).
11. **The contract section (section 2a) in the delivered file of the frozen v1:** the four functions and three constants,
    bounded parsing included. The rev 26 version written here is the template.

## 7. Gates CM-1 (predictions in CALIBRATION CM-1-GATES before any code)

| | gate | how | threshold |
|---|---|---|---|
| G1 | cross decode with xqbpb (now rev 26; again on the frozen v1), both ways, DEV-2 (7 pieces) and HOLD-2 (6) | (a) rev 26 `c` → its coded bytes wrapped in a version-4 block → aceapex `d` → sha256 = piece; (b) aceapex `c` (level 21) → block rewrapped in the rev 26 header → rev 26 `d` → sha256 = piece; (c) `coded[]` byte-equal both ways | 13 / 13 pieces, both ways, (c) equal |
| G2 | the same archive bytes on x86-64, aarch64 and macOS-15 (arm64, Apple clang + libc++) in CI | level 21 on the conformance inputs + a 4 MiB chr1 slice; sha256 per archive compared across the three jobs; plus Windows MSYS2 if cheap | every sha256 equal; negative control: a changed table seed must differ |
| G3 | corrupted archives, ASan + UBSan | api_fuzz with a version-4 seed kind (gcc and clang), 60 s per push, 1 h before release; allocation limit 64 MiB | 0 sanitizer reports, 0 verified-silent, 0 bad rc; ASan control caught |
| G4 | judge and memory limit | `make test` 0 FAIL with new claims: `head_cm_roundtrip`, `head_cm_fixtures`, `head_cm_reject` (one input per refusal rule, each with a negative control), `head_cm_memlimit` | 0 FAIL; peak decode RSS with 1 thread ≤ model_mem + 2 · block_size + 2 MiB; an archive whose `model_mem_kib` exceeds the limit is refused before allocation (the allocator hook sees no request above the limit) |

Also on every gate run: the reference silesia line (aceapex_fast,1 = 61.57 %, CLAUDE.md §1). Archive bytes of levels 1–4
and 11–18 stay equal to 2.6.7 (J6). C99, Python and GPU refuse version 4 with an error code, judged.
