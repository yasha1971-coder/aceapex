# CM-1 — a context-mixing profile in ACEPX2 (design, for ACEAPEX 2.7.0)

Status: **design only, no code** (word of Yakiv 30.11.2026). Code starts after review by Yakiv and Claude.
Branch `cm-1` from `dev` d4e4e0a. `release-2.6.7` and the J5 run are not touched.

## 0. What is embedded

- **The model.** The CM core of the private repository `yasha1971-coder/xqbpb`: `fast/evolve_fast.cpp`, "core0", at
  **rev 26**.
  - Commit `fba637e90eaa7fd45398bdb082c3994b075c9b30`, 2026-11-30.
  - File sha256 `1e40cf93…88f3`; judged binary sha256 `a1600e60b653aff6…6910c` (`hold2/bin_sha256.txt`).
  - Licence: MIT, (c) 2026 yasha1971-coder. The same owner as ACEAPEX (MIT).
  - "TRINITY" is the name of the agent session that develops it, not of the codec. Here **model v1** means rev 26.
- **What rev 26 is** (from its source and result files, not measured here):
  - Single-threaded; integer arithmetic only, with a 32-bit binary arithmetic coder. The claim "output identical on
    every platform" (`evolve_fast.cpp:26`) is untested for rev 26. Arm64 byte identity was shown only for its
    predecessors evolve1/evolve2.
  - Hashed tables of 2^22 states, set at compile time (HB = 22). Model state about 32–36 MiB — **computed from the
    table list, not measured.**
  - The encoder codes each transform candidate in full and keeps the smallest. Candidates: plain, E8/E9, dictionary,
    x86 context, case + dictionary, SQLite context, fixed weights. That is 5–7 model passes.
  - Results:
    - DEV-2: 10 406 574 B, +2.354 % against kanzi 9; decode 153.3 cycles/bit against 198.5 (×1.295).
    - HOLD-2: 8 823 920 B, +5.257 % against kanzi 9.
- **Its stand-alone file format is not used as is.** It has no magic, version or checksum, it writes `n` and `m` in host
  byte order, and its decoder allocates by the unbounded field `m` and reads varints without an end check. CM-1 keeps
  the model and its coded bytes, and replaces the container with ACEPX2 (sections 1–2).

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
| 40 | u32 | model_mem_kib | KiB of model state one block decoder allocates (section 3) |
| 44 | u8 | model_version | **1 = xqbpb core0 rev 26** |
| 45 | u8 | model_hb | log2 of the hashed tables; model v1: exactly 22 |
| 46 | u16 | reserved | 0 |
| 48 | u64 | payload_size | bytes of the payload |
| 56 | 12 | reserved | zero; a reader rejects any other value |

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

    u8   mode           rev 26 mode bits: 0 W1, 1 E8/E9, 2 dict, 3 escape dict, 4 x86 ctx, 5 SQLite ctx, 6 case, 7 CRLF
    u32  m              present iff mode & (dict | case | CRLF): the transformed length (rev 26: 8 bytes, host order)
    u8   w1[...]        present iff mode & W1: the rev 26 used-row map (512 B) and int16 weights, little-endian
    u8   coded[]        the rev 26 arithmetic-coder bytes, to the block end

- `m` is u32 here (a block is ≤ 8 MiB). It is checked against a bound before any allocation (section 3).
- The exact layout of `w1` and the meaning of `m` per mode come from TRINITY (section 6, items 2 and 5).
- `coded[]` must be **byte for byte** what rev 26 writes after its header for the same block. That is the basis of
  gate G1.

## 2. How decoders of later versions read v1

- **Freeze.** `model_version = 1` is frozen like the FAST profile 1: the v1 decoder source (`src/ax_cm_v1.h`, a snapshot
  of rev 26 with bounded parsing only) never changes its output.
- **New models.** A later model gets a new `model_version` (2, 3, …) and a new file next to v1. A reader dispatches on
  `model_version` and keeps every decoder it ever shipped. Rule: a reader that implements model N reads every
  v ≤ N; a writer writes one declared v.
- **Unknown values.** An unknown `model_version`, a `model_hb` other than the one the version fixes, a `model_mem_kib` other than the one the
  version implies, a nonzero reserved byte, an unknown mode bit — all are `ACEAPEX_ERR_DATA` (fail closed, FORMAT_ACEPX2
  §6, §8). The new rules are added to the §8 table.
- **Fixtures.** Version-4 fixtures (`verify/fixtures/conf/*_cm1_*.aet`) are added in 2.7.0 and judged by every
  later release, as fixtures for versions 2 and 3 are.

## 3. Model memory in the header, checked before allocation

- **The field.** `model_mem_kib` states the per-block-decoder model state. For v1 it is a constant of the version: the
  table list at HB = 22, set exactly from the measured allocation when the code exists. The decoder:
  1. checks `model_version`, `model_hb` and that `model_mem_kib` equals the constant of that version;
  2. checks `model_mem_kib · 1024 + 2 · block_size + slack ≤ the caller's memory limit`. The default limit is
     64 MiB per decoding thread (the CLAUDE.md §4.4 fuzz limit); there is an API parameter, as `ACEAPEX_MAX_BLOCK`
     is for the C99 decoder;
  3. only then allocates.
- **Threads.** A decoder with T threads holds T models: the thread count is cut to fit the limit (the ADR-014
  budget). It never allocates more and then fails.
- **Inputs from the archive** (`m`, `w1` sizes, dictionary sizes, varints) are each checked against the bytes left
  in the block and against the block's output size, as in FORMAT_ACEPX2 §8.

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
- **Decision for Yakiv:** is C99/Python support required in 2.7.0? It breaks "one archive serves every reader" for
  this profile until it is ported.

## 6. Needed from TRINITY

1. **The frozen reference.**
   - rev 26 source `fba637e`, the exact build command and compile keys of the judged binary `a1600e60…`;
   - a copy in a place ACEAPEX may read. The clone is under `/home/ubuntu/ACE_TRINITY_EVO/LAB/XQBPB/repo/`: outside
     `~/pubrepo` / `~/yasha-context`, needs Yakiv's word.
2. **The full stand-alone format of rev 26.**
   - all mode bits; the comment at `:608` lists only bits 0–4;
   - the W1 section (map size, weight count, order);
   - `m` per mode; whether the dictionary is sent or fixed (`DICT_FIXED`).
3. **Determinism.**
   - Every `std::sort` comparator in the encoder is a total order: ties between libstdc++ and libc++ (macOS) must not
     change the dictionary.
   - No output depends on `unordered_map` order, on a signed shift or on overflow.
   - The `__builtin_*` uses have a portable fallback (MSVC).
4. **Memory.** The exact allocation list and the peak RSS of `c` and `d` for an 8 MiB block; any dependence on the input
   (dictionary size, `m`).
5. **Bounds for every decoder input** that keep the coded bytes unchanged: `m`, varints, word ids and lengths. The
   "unsafe parser" note of `crown2-bwt/evidence/h23-s0/REGISTRATION.md:400`.
6. **Edge cases:** blocks of 0 / 1 byte, the largest supported block, all-CRLF and mixed endings (rev 26 tested
   21/21 DEV-2 round trips plus four edge blocks).
7. **Speed of rev 26** in MB/s, compress and decompress, on ace-core under the lock. Today only cycles/bit are known.
   Is there an encoder mode with fewer candidates and the same decoder?
8. **Test vectors:** for each DEV-2 and HOLD-2 piece, the sha256 of the rev 26 archive and of its `coded[]` part.
9. **An aarch64 run** of rev 26 on the same pieces (byte identity), if TRINITY has one.
10. **Ownership:** the attribution line for `src/ax_cm_v1.h` (MIT, same owner).

## 7. Gates CM-1 (predictions in CALIBRATION CM-1-GATES before any code)

| | gate | how | threshold |
|---|---|---|---|
| G1 | cross decode with xqbpb rev 26, both ways, DEV-2 (7 pieces) and HOLD-2 (6) | (a) rev 26 `c` → its coded bytes wrapped in a version-4 block → aceapex `d` → sha256 = piece; (b) aceapex `c` (level 21) → block rewrapped in the rev 26 header → rev 26 `d` → sha256 = piece; (c) `coded[]` byte-equal both ways | 13 / 13 pieces, both ways, (c) equal |
| G2 | the same archive bytes on x86-64, aarch64 and macOS-15 (arm64, Apple clang + libc++) in CI | level 21 on the conformance inputs + a 4 MiB chr1 slice; sha256 per archive compared across the three jobs; plus Windows MSYS2 if cheap | every sha256 equal; negative control: a changed table seed must differ |
| G3 | corrupted archives, ASan + UBSan | api_fuzz with a version-4 seed kind (gcc and clang), 60 s per push, 1 h before release; allocation limit 64 MiB | 0 sanitizer reports, 0 verified-silent, 0 bad rc; ASan control caught |
| G4 | judge and memory limit | `make test` 0 FAIL with new claims: `head_cm_roundtrip`, `head_cm_fixtures`, `head_cm_reject` (one input per refusal rule, each with a negative control), `head_cm_memlimit` | 0 FAIL; peak decode RSS with 1 thread ≤ model_mem + 2 · block_size + 2 MiB; an archive whose `model_mem_kib` exceeds the limit is refused before allocation (the allocator hook sees no request above the limit) |

Also on every gate run: the reference silesia line (aceapex_fast,1 = 61.57 %, CLAUDE.md §1). Archive bytes of levels 1–4
and 11–18 stay equal to 2.6.7 (J6). C99, Python and GPU refuse version 4 with an error code, judged.
