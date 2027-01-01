# Changelog

Software releases are tagged `vX.Y.Z` and follow `ACEAPEX_VERSION_*` in `src/aceapex.h`.
Tags `v2.0`, `v3.0`, `v4.0` and `paperN-v1` are paper artifacts, frozen (ADR-005, ADR-013).
Every number below is reproduced by `make test && ./verify.sh` on the tagged commit.

## Unreleased

- **`--ra` and `--ra-gpu` archives carry the XXH3-64 of every block (BLOCKSUM-1, `docs/FORMAT_ACEPX2.md` 5.1).** An optional trailer behind the
  command stream, 24 bytes + 8 per block (+0.03 to +0.06 %); header version 2 stays. Releases from 2.0 to 2.13 ignore it; in front of it the
  archives are the bytes of 2.13.0. The levels without `--ra` do not change.
  - C++ and C99: region and range reads check every block they decode (until now: structure only). 4 KiB, one thread, EPYC 4344P: +0.9 to
    +1.5 us. Whole decodes keep the header's XXH3.
  - GPU library: whole decodes check the digests instead of the one serial XXH3; ranges, windows and plans of blocks are checked too.
  - A region read depends on the digests of the blocks it returns, not on the rest of the trailer: a changed digest refuses the reads of its block, a cut
    trailer all of them; damage to another block's digest or to the seal does not. The cost of a read no longer grows with the archive. Whole decodes fall
    back to the header's XXH3. Claims `head_bsum_local`, `_c99` and controls.
  - A trailer whose magic is damaged counts as damaged, not as
    missing: it is known by its size or by its count (TRINITY-REVIEW-181: one bit of the magic and one of the data gave a region with other bytes and
    success). A file cut exactly in front of its trailer cannot be told from an archive that never had one. Claims `head_bsum_magic`, `_c99`,
    `_python` and controls.
  - **Region reads as fast as before 2.10 again (REGION-REGR-1).** Since 2.10.0 every zstd frame carries a checksum, and libzstd hashed the whole
    chunk, 66 to 90 KB, for a 4 KiB read. With a valid trailer the C++ and C99 readers leave the frame checksums to the block digests. 4 KiB
    reads, EPYC 4344P, against archives without frame checksums: 2.14.0 +4.3 to +19.0 %; now -0.7 to +2.3 % (C99 handle) and +1.1 to +3.0 %
    (C++, one call per read). Archives of 2.10 to 2.14 have no trailer and stay as slow; they have to be written again.
    Claims `head_region_frame_sum`, `_c99` and controls.
  - Claims `head_bsum_*`.
- **The trailer goes with small blocks (Yakiv, 28.12.2026):** every version-2 archive with blocks of at most 64 KiB carries it, not only `--ra` and
  `--ra-gpu`: `ACEAPEX_BS` ≤ 65536 in the CLI and in tuning builds. Such archives grow by 24 bytes + 8 per block (4 KiB blocks: +0.4 %, 16 KiB:
  +0.1 %); every release from 2.1.0 reads them as it reads the same archive without the trailer (1416 of 1416 calls). No level cuts blocks below 256 KiB by itself, so the bytes of the levels do not change.
  `AX_BSUM=0` writes the archives of before. Claim `head_bsum_small_blocks` and its control.
- **C++ region and ranges reads keep their buffers from call to call (REGION-ALLOC-1).** The windows of the four streams, the blocks and libzstd's context
  stay with the thread; until now every read allocated and freed them, and in a process whose heap had not grown each 4 KiB read made up to 3 `brk`
  calls and 17 page faults. A buffer above 256 KiB is freed when the call ends: a thread keeps at most 1.5 MiB, until it ends. No API, ABI
  or format change; the C99 handle has always kept its buffers. Claims `head_region_alloc`, `head_region_alloc_bound` and controls.
- **`aceapex_decompress_ranges`, C++: a damaged block refuses only the ranges that need it (RANGES-1),** as `aceapex.h` says and the C99 decoder does. Until now
  ranges in neighbouring blocks were decoded together and refused together, and one damaged DNA literal chunk could refuse groups decoded after it. No
  wrong bytes were returned. Claims `head_ranges_local`, its control and `head_ranges_local_c99`.
- **Level 27 decompresses faster, the archive bytes stay (HUFTAB27-1).** The Huffman decoding tables, 2048 entries for each stream of a 256 KiB block, are
  built by doubling. EPYC 4344P, one thread: silesia.tar 3002 -> 3057 MB/s, +1.8 % (median of 12 copies of each binary, noise 0.1 %). Level 22, which uses
  the same decoder for one of its block methods, and level 1: -0.1 to +0.2 %. Claims `head_huff_table` and its control.
- **RISC-V (64 bit, no `__riscv_misaligned_fast`): decoding without a call to `memcpy` per copy (RV27-5).** With `-march=rv64gc` every 32-byte copy was a call
  to the C library. The decoders are now compiled in two forms, with these calls and with `ld` / `sd` at any address; a process times both once, on its first
  decode, and takes the faster one, because some cores emulate misaligned accesses; where the kernel says so, or refuses them, none is made. Level 27
  also reads its Huffman streams by aligned words and counts the bits without `clz`, and XXH3 reads aligned words at every address (C99 decoder and
  Python package too). Scaleway EM-RV1 (TH1520), silesia.tar, one thread, 2.14.0's decoders -> now: level 1 262 -> 1014 MB/s, 26 164 -> 709, 27 64 -> 141,
  12 67 -> 78, 13 50 -> 51, 22 unchanged. Archives and the objects for x86-64 and AArch64 stay the same. Claims `head_dense_dec_rv`,
  `head_rv_probe`, `head_xxh_rv`.

## v2.14.0 — 2026-12-27

Level 27 compresses faster. No archive byte of any level changes against 2.13.0, and no decoder changes.
- **Level 27: the same archive bytes, faster compression** (CROWN27-2, variant A). The big arrays of a frame are
  asked for on 2 MiB pages (Linux; a hint the kernel may refuse), the next hash candidates are prefetched, and a branch the processor could
  not predict is gone. silesia.tar, AMD EPYC 4344P, 1 thread, the whole command: 18.2 -> 20.2 MB/s, +11.0 % (median of 9; a second copy of 2.13.0
  moved by 0.03 %). Peak memory is the same.
- **Price: level 1 decompresses about 1 % slower on the same machine, though its code is unchanged**: -1.09 % over 8 copies of each binary and 40
  rounds, noise 0.00 %; a first series of 9 rounds showed -2.63 %. The same build without the level 27 change shows no loss.
  Levels 12, 22, 26 and 27: -0.3 to +0.8 %. The remaining levels were compared by bytes only.
- `NOTICE`, `THIRD_PARTY_LICENSES`: libsais also serves the encoders of levels 10 and 27, not only the BWT profile.
- `main` is the default branch and the last release; the check "main is release" compares its tree with the tag every day (MAIN-GUARD-1).

## v2.13.0 — 2026-12-24

Level 27, a dense profile that decodes fast on one thread, and a faster level 22 encoder.
- **Level 27 writes header version 9.** No release up to 2.12 reads it, nor do the C99 decoder, the Python package and the GPU library:
  each refuses such an archive with an error code and hands out no bytes. Until 2.12.0 level 27 was an unlisted level that wrote the
  default profile.
- Unchanged: the bytes of levels 0-26, of `--ra`, `--ra-gpu` and `--profile fastq`.

- **Level 27: the DENSE profile, header version 9 (`docs/FORMAT_DENSE.md`; DENSEL-LEVEL-1, from the draft PR #100).** Blocks of 16 MiB,
  each an LZ stream of byte-aligned commands in Huffman or raw streams, after an optional filter per 1 MiB. Between the default profile
  and level 22: silesia.tar 56 957 763 bytes, 26.8735 %. CLI `--profile dense`.
  - Every read - whole, region, ranges, stream, the plain functions included - checks an XXH3-64 digest of every block it decodes.
  - Readers: the C++ library and CLI built with `AX_BWT`. The C99 decoder, the Python package and the GPU library refuse version 9 with
    an error code, as every release up to 2.12.0 does. Until 2.12.0 level 27 was an unlisted level that wrote the default profile.
  - The bytes of every other level are unchanged. The archive is the same on every host and with any number of threads.
  - Speed of the 2.13.0 package on silesia.tar, EPYC 4344P, 1 thread, median of 5: compression 18.3 MB/s, decompression 2579 MB/s
    (blocks only, without the hash of the whole file and the write).
  - Price: compression is slow, and the encoder holds about 210 MiB per thread for a 16 MiB block.
  - How it was tuned: parameters were chosen on DEV-2, but the size limit it had to stay under (57.48 MB on silesia.tar) was taken from
    the TurboBench table for that file.
  - `docs/FORMAT_DENSE.md` is enough to write a reader: `verify/repro/dense/spec_reader.py` is one, written from it alone.
  - Claims `head_dense_*` (11), level 27 in `head_san_multiblock`, `head_unknown_version`, api_fuzz, fuzz_api and fuzz_dense.
- Level 22 compresses faster with the same archive bytes (BWTENC-2 a): silesia.tar +13.6 %, about 1.5 ->
  1.7 MB/s (packages 2.12.0 and 2.13.0, EPYC 4344P, 1 thread, median of 5). The run transform of a BWT image is computed once for its four coders; the match finder and the parse of method 2 do less work for the same choices.
- Level 22, blocks coded by method 2 (CLD2, FORMAT_BWT 6.5): their streams and filters are decoded faster, the same bytes and the
  same refusals (DENSEL-PATH-1). The inverse filters work on 16 bytes at a time (SSSE3, AArch64 NEON), the Huffman loop keeps no bit
  counter per symbol. EPYC 4344P, 1 thread, GCC 11.4: a tar of ELF files 625 -> 704 MB/s, silesia.tar 105.1 -> 105.8 MB/s (one of
  its 12 blocks is method 2). Claims `head_dense_dec` (+ control): the fast paths against the plain loops of the same header.
- Level 10 compresses 3.4 % slower, 25.6 -> 24.8 MB/s (silesia.tar, packages 2.12.0 and 2.13.0, EPYC 4344P, 1 thread, median of 9; the same
  bytes; seen in two series, cause not established). Compression of levels 1-9, 11-14, 21, 23 and 26: -1.5 to +2.0 %, a second copy of 2.12.0
  moved by up to 1.6 %; decompression of levels 1-14, 21-23 and 26: -1.0 to +1.5 %, the copy by up to 2.3 %.
- Fixed, level 22 archives of a tar, blocks coded by method 2 (affects 2.12.0): a Huffman stream with a sub-stream shorter than its 8 bytes
  of padding was decoded instead of refused. No encoder writes one, and the block's XXH3-64 is checked in either case. Found by the
  review of the version 9 document; 15 inputs in `head_dense_reject`.

## v2.12.0 — 2026-12-22

Level 26, tar-aware blocks at level 22, and a fix in the C99 decoder.
- **Level 22 on a tar archive now writes header version 7.** No release up to 2.11 reads it, nor do the C99 decoder, the Python
  package and the GPU library. Level 22 on any other input writes the bytes of 2.11.0.
- **Level 26 writes header version 8.** No release up to 2.11 reads it, nor does the GPU library. Until 2.11 level 26 was an
  unlisted level that wrote the default profile.
- Each of these readers refuses such an archive with an error code and hands out no bytes.
- Price: level 22 compresses a tar about four times slower than 2.11.0 - silesia.tar 5.7 -> 1.5 MB/s (2.11.0 and 2.12.0 packages,
  AMD EPYC 4344P, 1 thread, median of 5); decompression 88.6 -> 93.7 MB/s.
- Unchanged: the bytes of levels 0-21 and 23-25, of `--ra`, `--ra-gpu` and `--profile fastq`.

- **Fixed, C99 decoder, `aceapex_decompress_ranges` (affects 2.1.0 to 2.11.0): on a damaged archive one range could return
  success with other bytes.** After a block failed to decode, a later range of the same call that lies wholly in the block
  before it was served from the buffer the failed decode had overwritten. The failing range itself was reported and the call
  returned fewer ranges than asked. Intact archives are not affected; neither are the C++ library and CLI, the GPU library, the
  persistent handle (`aceapex_dec_ranges`), the Python package (it uses the handle), `aceapex_decompress_region` and whole
  decodes. Claim `head_c99_ranges_stale` (+ control), inputs `verify/repro/c99_ranges_stale/`.
- **Level 26: the fast profile with absolute-source commands and an XXH3-64 per block, header version 8 (FASTP7-EMBED-1,
  `docs/FORMAT_FAST.md` 7).** Level 9's parse recoded: a command stores the match source as an
  offset in the block, matches of the common command are at most 32 bytes, long runs of copies are one command, far short
  matches are dropped under a cap - the archive is never larger than the level-9 archive plus 8 bytes per block. Origin:
  HW's research prototype "fast 9 with the cap" (HW-MISA-WIN-1), measured on ARM in ACEAPEX-MISAWIN-ARM-1.
  - Bytes of levels 0-25, `--ra`, `--ra-gpu` and `--profile fastq`: unchanged. The bytes of level 26 do not depend on the
    number of threads.
  - Integrity: every block carries the XXH3-64 of its original bytes. `aceapex_decompress_ex` with `ACEAPEX_VERIFY_XXH3`,
    the stream decoder with `ACEAPEX_STREAM_VERIFY`, `aceapex d`, `axdec` and - new for a region - `aceapex_decompress_region`
    and `aceapex_decompress_ranges` check the blocks they decode; `aceapex_decompress` / `_mt` do not hash, as for every
    version.
  - Readers: the C++ library and CLI, the C99 decoder (`axdec`, the Python package). The GPU library refuses version 8
    (`ACEAPEX_GPU_E_ARCHIVE`); releases up to 2.11 refuse it with an error code.
  - Open debt: the encoder is level 9's optimal parse plus a recoding pass, about 1 MB/s per core.
  - Claims `head_fast8_roundtrip`, `head_fast8_reject` (+ control), `head_fast8_fixture`, `head_fast8_c99` (+ 2 controls),
    `head_fast8_cli` (+ control), `head_fast8_python`, `head_fast8_gpu_reject`, `head_fast8_copy256` (the 32-byte copies of
    the AVX2 clone are 256-bit moves), `head_fast8_fuzz` (the block decoder against a
    byte-by-byte model of the specification under ASan/UBSan, two negative controls); level 26 in api_fuzz and in the
    ClusterFuzzLite seeds; regression inputs `verify/repro/fast8/`.
- **Level 22 (BWT profile): blocks along the records of a tar (BWT-TAR-1, header version 7, `docs/FORMAT_BWT.md` §6).** For a
  tar archive level 22 cuts its blocks only at the ends of tar records - a record of 8 MiB or more gets its own block, smaller
  records are grouped to at least 8 MiB, blocks up to 64 MiB - and writes header version 7 (a second table of block lengths).
  Every other input is version 5, the same bytes as 2.11.0; levels other than 22 unchanged.
  - Price: a version-7 block of up to 64 MiB needs up to about 640 MiB per decoding thread (explicit limit
    `ACEAPEX_BWT7_MEM_LIMIT`; `ACEAPEX_BWT7_TOTAL_MEM` = 2 GiB bounds the threads that decode at once). Releases up to 2.11 refuse
    version 7; the C99 decoder, Python and the GPU library refuse it.
  - Block method 2 (CLD2, FORMAT_BWT 6.5): in version 7 a block may be a match-coder record instead of the BWT frame - DENSE-L's
    parse with predicted literals (port of HW-CROWN-LAB-1's prototype); the encoder takes it when it is at most 1 % larger than the
    BWT frame, after a probe on three 512 KiB slices (CLD2 coded in full only if its sample is <= 110 % of the BWT sample). Its decoder writes into the output and needs 5 x (block, at most 16 MiB) + 1 MiB.
  - silesia.tar: 47 508 293 bytes = 22.4151 % (2.11.0: 49 764 935 = 23.4798 %), compressed at 1.5 MB/s (2.11.0: 5.7 MB/s; EPYC
    4344P, 1 thread).
  - The DENSE-L parse of this encoder read one entry past the match finder's buffers in every 1 MiB chunk but the last (found as a
    Bus error on Apple M1; the value was not used, the archives were right). Fixed before this release; no release had this
    code. Claims `head_cld2_chunk_edge` (+ control), inputs `verify/repro/dense_oob/` (DENSE-OOB-1).
- Level 22 on AArch64: the QF entropy coder uses NEON instead of a scalar emulation, the CRC32C of the BWT frames uses the ARMv8
  instructions where the CPU has them. The same bytes. Measured on header version 5 (silesia.tar, 1 thread, GCP c4a, median of 3):
  decompression 41.5 -> 55.2 MB/s; not measured on version 7 (BWT-ARM-1).

- Decompression of the fast levels (header version 3) in builds made with GCC 11 or 12 for x86-64, the release package among
  them: the 32-byte copy of the block decoder is one 256-bit move (V3COPY-1). These compilers expanded `memcpy(d, s, 32)` into two
  16-byte moves even with AVX2 enabled. One thread, EPYC 4344P, the package's flags, levels 1, 2, 3, 4, 7, 10 of the block
  decoder in `ax_fast.h`: silesia +2.2 to +4.9 %; whole CLI, 2.12.0
  against the 2.11.0 package: levels 1, 2, 3 +1.1, -0.1, +2.0 %. In the C++ library levels 4, 8 and 9 use another decoder on AVX2 CPUs, which had
  the 256-bit moves already; the C99 decoder and the Python package use this one at every fast level. Builds with GCC 13, 14 or
  Clang: the same machine code as before. No archive byte changes. Claim `head_fast_copy256`.

- `xxhash.h` (xxHash 0.8.3, copies in `src/`, `c/`, `python/csrc/`): on AArch64 with GCC the NEON load goes through an unaligned
  type, as proposed upstream (Cyan4973/xxHash#1199). XXH3 read through a type with 16-byte alignment from addresses without it:
  undefined behaviour in C, reported by UBSan on every input above 240 bytes; the hash values were right. The sanitizer claims of the
  judge now run on AArch64 (ARMSAN-1).

## v2.11.0 — 2026-12-20

The FASTQ record-block profile, header version 6.
- New: `c --profile fastq` (`aceapex_compress_fastq`) writes version 6; the C++ library and CLI and the C99 decoder (Python)
  read it, whole and by region.
- Unchanged: the bytes of every level 0-25 and of `--ra` / `--ra-gpu`; 2.10 and 2.11 read each other's archives of versions 2-5.
- Price: the GPU library does not read version 6 (it refuses it with `ACEAPEX_GPU_E_ARCHIVE`); releases up to 2.10 refuse it
  with an error code.
- Decompression of level 4 is 2.5-4.5 % slower than in 2.10.0 (two runs, silesia, 1 thread): binary layout; the decoder code of
  levels 1-10 did not change.

- **FASTQ record-block profile (FQPROF-1, header version 6, `docs/FORMAT_FASTQ.md`): `aceapex_compress_fastq`, CLI
  `c --profile fastq`.** Blocks of whole records (about 32 KiB), five zstd-12 frames each (names, sequences, plus lines,
  qualities, lengths), with their content checksums; what does not parse as FASTQ goes into raw blocks, so every input
  round-trips. Header and table carry CRC32C; a region read finds its blocks by binary search.
  - Readers: the C++ library and CLI (whole, region, ranges, stream) and the C99 decoder (Python); the GPU library refuses
    version 6; releases up to 2.10 refuse it with an error code. Default bytes of every level unchanged.
  - The 2.11.0 package (static zstd 1.6.0), ace-core (AMD EPYC 4344P), 1 thread, archive opened once, 1000 random 4 KiB
    reads (`docs/research/fastq_211/RESULTS.md`):

    | input | FASTQ profile | level 12 | zstd-seekable/3, 64 KiB frames | zstd-seekable/3, 32 KiB frames |
    |---|---:|---:|---:|---:|
    | ERR194147 1 GB: % of input | 21.40 | 24.83 | 25.81 | 26.46 |
    | ERR194147: 4 KiB read p50, us | 24.19 | — | 33.95 | 18.48 |
    | SRR19746232 1 GiB: % of input | 47.31 | 50.99 | 51.13 | 51.39 |
    | SRR19746232: 4 KiB read p50, us | 32.12 | — | 43.28 | 24.46 |

    At equal 32 KiB blocks zstd-seekable/3 reads a 4 KiB region in less time (p50); the FASTQ profile stores fewer bytes.
  - Claims `head_fastq_roundtrip`, `head_fastq_reject` (+ control), `head_fastq_c99`; FASTQ archives in api_fuzz and the
    ClusterFuzzLite seeds.
  - The CLI decodes version 6 to a file (`aceapex d`): until this fix it refused its own FASTQ archives ("Unsupported format
    version 6"), found on the 2.11 candidate; `r` and `d --out -` already read them. Claim `head_fastq_cli` (+ control),
    regression input `verify/repro/fastq_cli/`.

## v2.10.0 — 2026-12-19

Region reads without decoding the file, on the CPU and on the GPU, in the same format v2.
- New: two writer options, `--ra` (CPU region reads) and `--ra-gpu` (GPU region reads); zstd frames carry their content
  checksum; the GPU library does not hang and does not output unchecked bytes by default (GPUSAFE-2); one nvCOMP call per
  region; the version tree `docs/VERSIONS.md`.
- Unchanged: the format (version 2 for the default levels; 2.9.3 readers read every 2.10.0 archive, 2.10.0 reads every older
  one); the bytes of levels 1-10 and 21-23; the default writer (no option = the 2.9.3 block layout).
- Price: decompression of levels 0, 11-20, 24, 25 up to about 6 % slower (zstd checks each frame's XXH64; level 13 on
  silesia -6.13 %, declared to the performance guard); their archives +0.1 % on DNA; `--ra` +0.43 % size on chr1, `--ra-gpu`
  +4.84 % against level 12.

- **GPU region mode (ARCH-GPU-1D, Yakiv 18.12): `aceapex_compress_ra_gpu`, CLI `c --ra-gpu`.** `--ra` with the open profile of
  v2 (no zstd frame, own GPU kernels).
  - Same format: 2.9.3 readers (C++, C99) restore it; default bytes of every level unchanged.
  - chr1: 62 364 802 B (+4.84 % against level 12); 4 KiB GPU region p50 0.62 ms on an L4, 0.76 ms on a T4 (zstd `--ra`:
    1.22 / 2.17 ms); whole decode on an L4 without the check 41 GB/s.
  - Claims `head_ra_profile` and `head_ra_c99` cover both modes.
- **GPU: one nvCOMP call per region and per whole decode (ARCH-GPU-1C P2, Yakiv 18.12).** A range read decoded each run of
  selected zstd frames (3 token streams, literals) with its own nvCOMP call; the selected frames are now packed and decoded
  by one call, and the whole decode passes tokens and literals in one call. chr1, 4 KiB region p50, 1 MiB blocks: T4
  9.27 -> 7.08 ms, L4 7.04 -> 5.62 ms; 64 KiB blocks (`--ra`): -0.06 ms; whole decode 3-7 % faster. Every window and
  whole decode byte for byte (Colab, `ACEAPEX/archgpu` research logs).
- **Region-access mode (ARCH-GPU-1C, Yakiv 18.12): `aceapex_compress_ra`, CLI `c --ra`.** The default profile with 64 KiB
  blocks, 64 KiB literal chunks and 4 KiB token chunks, so a small region read decodes about 64 KiB instead of a 1 MiB block.
  - Same format v2: 2.9.3 readers (C++ and C99) restore it.
  - chr1, ace-core, C99 handle, 1 thread, 1000 random 4 KiB reads: p50 468 -> 51.3 us, p99 729 -> 84 us; archive +0.43 %
    (59 485 965 -> 59 739 191 B).
  - Other levels refused. Default bytes of every level unchanged (silesia and chr1 4 MiB, levels 0-25 compared with dev).
  - Claims `head_ra_profile` (+ control), `head_ra_c99`.
- **zstd frames carry their content checksum (ZCHKD-210, Yakiv 17.12):** every zstd frame the writer makes (default profile
  levels 0, 11-14 and their synonyms; DNA pack frames) sets zstd's `Content_Checksum_flag` (4 bytes per frame). libzstd checks
  it on every read, so a damaged literal or offset frame is refused even without the XXH3 check and in a region read
  (FORMAT_ACEPX2 §5). Archive bytes of these levels change; the format does not (old archives read as before, 2.9.x readers
  read the new ones). Claim `head_zstd_checksum` (+ control with the 2.9 frames).
  Price, accepted by Yakiv (17.12, ZCHKD-SPEED-1):
  - levels 0, 11-20, 24 and 25: decompression up to 6 % slower — libzstd checks each frame's XXH64; level 13 on silesia
    is 6.13 % slower on the performance guard, the price declared to it;
  - size +0.1 % on DNA (chr1 level 12: +0.096 %), +48 B on silesia level 13;
  - levels 1-10 and 21-23: byte-identical, speed unchanged.
- **GPU library 2.4 (GPUSAFE-2, Yakiv 17.12): no hang and no unchecked output by default.** Archive bytes unchanged.
  - `flags = 0` of a full decode now checks the XXH3 of the output on the device (`ACEAPEX_GPU_NO_VERIFY` turns it off;
    the 2.3 flag `ACEAPEX_GPU_VERIFY_XXH3` still accepted). nvCOMP checks no zstd frame checksum, raw bytes carry none.
  - `aceapex_gpu_decompress_isolated`: the decode of an untrusted archive in a worker process (`aceapex-gpu-worker`,
    `make gpu-worker`) killed at the deadline - a hung nvCOMP kernel ends with it, the caller gets
    `ACEAPEX_GPU_E_TIMEOUT`. `aceapex_gpu_decompress_sync`: a bounded wait in this process; after a timeout every call
    returns `ACEAPEX_GPU_E_POISONED`. New codes `E_TIMEOUT`, `E_POISONED`, `E_WORKER`, `E_STATUS`.
  - Claims `head_gpu_isolate` (+ 2 controls); `head_gpu_abi` checks the poisoned process.
- **Docs and CI:** `docs/VERSIONS.md` and `scripts/versions.py` - every release with its commit, Release files, sha256 and DOI,
  from git and the GitHub API (#136); README opens with one measured table and its receipts, the install version set by
  `scripts/readme_version.sh` (#137); FORMAT_ACEPX2 reserves header version 6 for the FASTQ profile planned for 2.11 - no
  2.10 code writes or reads it (#138); the performance guard accepts a declared speed change (`PERFGUARD-SPEED-CHANGES`, #132);
  the CI byte comparison of gcc and clang builds runs levels 5-8 on the first 16 MiB of chr1 (#139).

## v2.9.3 — 2026-12-17

Archive bytes unchanged.

- **The XXH3 check costs less (CHK293 path (a), XXHD-293):** on x86-64 (GCC, Clang) the AVX2 kernel of XXH3 is chosen at run
  time beside the SSE2 one the x86-64-v2 builds compile (`src/ax_xxh_dispatch.h`, one copy in `c/` and `python/csrc/`; no
  global XXH symbol); aarch64 already uses NEON. The C99 verified decode (`aceapex_decompress_ex` with the flag, `axdec`, the
  Python `verify=True`) hashes each block right after decoding it, while it is in cache, instead of a second pass over the
  output. Same XXH3 values, so archives and checks do not change. C99, 1 thread, ace-core, silesia levels 1 / 3 / 12: the check
  costs +18 / +13 / +3 % of the decode (2.9.2: +48 / +35 / +5 %). The C++ library hashes the encoder input and the
  verified outputs with the same kernel choice; its multi-threaded `aceapex_decompress_ex` still hashes after the decode.
  Claim head_xxh_dispatch (+ control): 600 buffers, one-shot and streamed, equal to XXH3_64bits.

## v2.9.2 — 2026-12-16

Archive bytes unchanged: every level writes the bytes of 2.9.1, and 2.9.1 and 2.9.2 read each other's archives.

- **Faster compression, same bytes** (code readings GEMINI-CODEREAD-1A/1B/1C checked one by one; TRINITY-WASTE-1):
  - levels 2-4: the lazy probe's match at `pos + 1` is reused when inserting `pos` cannot change that search (#111);
  - level 10: PSV and NSV over the suffix array in one stack pass (#113);
  - levels 11-14: `find_matches` skips the 4-byte branch when 8 compared bytes differ and the match needs at least 8, and the
    origin table is filled lazily (#117);
  - level 22: the RAW container of a BWT block is built only when it wins (#116).
- **CI:** apt steps retry and skip the packages.microsoft.com source (#118).
- **`axdec` checks the archive's XXH3 by default (rule 16: damaged data is never output as valid):** the C99 reader CLI
  decodes a whole archive with `ACEAPEX_VERIFY_XXH3`, as the C++ CLI does; a mismatch exits with the data error and leaves no
  output file. Until 2.9.1 a changed literal or distance byte decoded with exit 0 to wrong bytes. `--no-check` skips the check
  and says so on stderr. Region and ranges reads stay structure-checked only (the XXH3 covers the whole original, FORMAT 5).
  The library functions are unchanged: `aceapex_decompress` (C++ and C99) does not hash, `aceapex_decompress_ex` with the
  flag does. Claim head_c99_xxh (+ control): 137 one-byte mutants at levels 1 and 12 - no silent wrong output, same result as
  the C++ verified decode.
- **GPU library accepts the empty archive (rule 16: one format on CPU and GPU):** the plan builder takes the empty archive
  (FORMAT_ACEPX2 1.2) on the CPU decoders' rule - num_blocks 0, orig_size 0, version 2, 0 < block_size <= 64 MiB, all stream
  sizes 0 - and its decode writes nothing and reports status 0 (ACEAPEX_GPU_VERIFY_XXH3: the header's XXH3 of zero bytes).
  Until 2.9.1 plan_create refused it (ACEAPEX_GPU_E_ARCHIVE) while the CPU decoders accept it. Claim head_gpu_plan_empty
  (+ control): the empty archive and three mutants, CPU library and plan agree. Archive bytes unchanged.
- **Installed example (DOOR-2A):** `cmake --install` adds `share/aceapex/examples/region_read` — a C99 program that writes bytes
  `[offset, offset+length)` of the original to stdout, decoding only the blocks that cover them, with a CMakeLists.txt; it builds
  against the installed package through `pkg-config aceapex` or `find_package(aceapex)`. Claim `head_install_example`.
  Archive bytes unchanged.

## v2.9.1 — 2026-12-14

Archive bytes change only at levels 21 and 23 (encoder only; the 2.9.0 decoder reads the new archives). Every other level writes
the bytes of 2.9.0; 2.9.1 reads every 2.9.0 archive.

- **Levels 21 and 23: a stride-4 record candidate (A4, TRINITY-CMSIL-2 / A4-EMBED-1):** the encoder also tries one record region with
  stride 4 over the whole block (32-bit words: the Alpha COFF code of silesia's mozilla) and keeps it if smaller (a switch into record
  mode needs >= 1 %, as for the 8-32-byte records). Encoder only, in the contract section `src/ax_cm_contract_r66.inc`: the record mode
  and any stride 1..64 were already read, so the 2.9.0 decoder reads the new archives; the model files stay verbatim. A block whose A4 trial
  won is encoded once more without A4 and the smaller final block is kept, so no block grows (NEXT-1). xqbpb cmsil2:
  silesia level 21 42 082 379 -> 41 581 893 B (kanzi 9: 41 807 061), DEV-2 / HOLD-2 unchanged, decode +2.2 % (cloud VM).
  A4-COST-1 (same bytes): the second encoding repeats only the block's last choices, not the trials before A4; it is skipped where the
  A4 trial won by > 1.4 %; the A4 trial stops after 1 / 2 MiB when its output is above 0.995 / 0.990 x the current choice's (thresholds
  from the per-block curves of every block of silesia, DEV-2 and HOLD-2 at levels 21 and 23, xqbpb a4cost1). Level 21 compression,
  1 thread, three silesia pieces: x0.73 -> x0.955 of the build without A4; archives byte-equal on silesia, DEV-2 and HOLD-2.
- **Level 23: record regions with any stride and flags on every block (TRINITY-NEXT-2):** the level-23 encoder (model 4) also tries
  record regions found over strides 2..64 per 4 KiB window (find_regions' rule; it checks 8 / 16 / 24 / 32) and the two best whole-block
  strides besides 4 (checked by both finishes, as A4), each kept if smaller with its region list counted; the flags sh / sk / ec are tried
  on every block (were: plain or dictionary blocks / x86 or ELF / ELF). Encoder only, in `src/ax_cm_contract_r66.inc`: the decoder
  already read these flags on any block and any stride 1..64, so the 2.9.0 decoder reads the new archives. Level 21 writes the bytes it
  wrote before. xqbpb next2: silesia level 23 43 501 688 -> 43 122 284 B (kanzi 8: 43 287 482; sao -397 342), no DEV-2 / HOLD-2 piece larger.
- **Level 23: trials that cannot change the bytes are skipped (TRINITY-GEMFIX-1, from Gemini's code reading 1D):** the skip-context
  trial and the slot-7 trial only replace the slot-6 context, which model 4 removed; they gave the current bytes. Same bytes; level 23
  compression, 1 thread, three silesia pieces: x0.879 -> x0.895 of the build before.
- **Level 22 (and 10) in builds of `src/aceapex_api.cpp` alone (TB22MAC-1):** TurboBench compiles that one file with
  `-I<aceapex>/src`; 2.8.0 - 2.9.0 then had no BWT codec and refused level 22 (its macOS BWT table showed "?aceapex 22 | 100 %").
  On a 64-bit target, with `src/bwt` and `third_party/libsais` beside it, the unit now compiles the codec in itself
  (`src/ax_bwt_cfg.h`, `src/ax_bwt_embed.inc`; libsais's external names prefixed `ax_`, so it links beside another libsais).
  Levels 22 and 10 write the bytes of the separate build (claim `head_bwt_embed`, control `-DAX_NO_BWT`). `make AX_BWT=0` and
  CMake `-DACEAPEX_BWT=OFF` pass `AX_NO_BWT` and stay without the codec. lzbench (flat copy of the sources) is unchanged.
- **DNA decode (DNA-ALIGN):** the two hot loops of the default-profile DNA decode are separate, non-inlined, 64-byte aligned
  functions, so their code no longer follows unrelated edits of the translation unit; the case mask is applied branch-free
  (one 64-bit OR per 8 positions). chr1 level 12, 1 thread, ace-core: 2 525 MB/s vs 1 793 (2.8.0) and 1 634 (2.9.0), median
  of 15 shuffled rounds; the same build after an unrelated edit 2 530. Archive bytes unchanged (decoder only).
- **CLI builds on glibc 2.17:** reading an archive or input from a pipe (`--in -`) creates its in-memory buffer with the raw
  `memfd_create` system call (Linux 3.17+) instead of glibc's wrapper (glibc 2.27+); a kernel without it gets an unlinked
  temporary file. The conda-forge default sysroot (glibc 2.17) can build the CLI. No change to archives or the library.

## v2.9.0 — 2026-12-12

Archive bytes change only where stated: level 21 (CM model 3), level 9 (now FASTP4; in 2.8.0 an unlisted level that wrote the
default profile), level 10 (new). Every other level writes the bytes of 2.8.0; 2.9.0 reads every 2.8.0 archive.

- **Fast level 10 (PARSE-1):** level 1 re-parsed - per 1 MiB block the longest earlier match at every position, found from
  the block's suffix array (libsais, the nearest earlier neighbours in suffix order on both sides; FASTOPT-1). The same bytes in
  every build: a build without libsais (`AX_BWT` off, as lzbench builds the library) refuses level 10 like level 22, and a
  libsais failure is an error (`ACEAPEX_ERR_MEMORY`), never another encoder, and a forward DP priced by the block's real size (literal-run and match extensions included) plus lambda 14 per token,
  level 1's minimum match 16, matches of 65-128 bytes split as level 1 writes them. Same format (header version 3) and
  decoder: the 2.8.0 release binary reads it byte for byte. silesia.tar: 58.04 % (level 1: 61.57 %), decode x1.06 of level 1
  (TurboBench, ace-core, 2 runs); encode about 1.4 MB/s. The bytes of xqbpb parse1/axfopt.cpp 8de7711 (TRINITY-PARSE-1,
  same owner; `axfopt in 16 14 512 128`) on silesia, HOLD-2, DEV-2 and boundary inputs (gate PARSE-EMBED-G1); claims
  `head_parse1_roundtrip`, `head_parse1_fixture` (pinned bytes of the judge's 6 MB mix); in api_fuzz and ClusterFuzzLite.
  Levels 1-9 and 11-23 write the same bytes as before. The same parse at level 3's minimum match was measured and not taken.
- **Unlisted levels:** until now every level the library does not list (10, 15-20, 24 and above) silently wrote the default
  profile; level 10 now writes the fast profile (PARSE-1), the others still fall back to the default profile. A 2.7.x
  level 20 (the default profile) therefore no longer writes the bytes of 2.8.x level 10.
- **Level 22 (BWT) compresses faster, same bytes (SWIFT-22):** the two entropy coders of a block (V3 and QFCdf) share one
  preprocess and one libsais BWT per filter instead of running them twice, and an E8E9 candidate that changed nothing is
  skipped (its frame would equal Plain's and the tie rule keeps Plain). The selection rule is unchanged: archives are those of
  2.8.0 byte for byte (gate SWIFT22-G). Port of xqbpb bwtenc1/swift22.patch (TRINITY-BWTENC-1, same owner): silesia
  compression 4.16 -> 5.84 MB/s there.
- **CM model 3 at level 21 (V3EMBED-1):** level 21 writes model 3 = xqbpb core0 rev 66 (tag model-v3-r66, MIT, same owner),
  verbatim in `src/ax_cm_model_v3.h` with a contract section (`src/ax_cm_contract_r66.inc`: bounded copies of every inverse
  transform and of rev 59's ELF section grouping; model flags passed per block, no global written, so blocks code on several
  threads). Header version 4 unchanged (`model_version` 3, `model_mem_kib` 153 976, `model_hb` 24). Gate G1: 47 pieces,
  x86-64 and aarch64, archives = the tag's reference archives byte for byte, cross decoding both ways. Models 1 and 2 stay
  readable. silesia.tar → 42 082 379 B (TurboBench, 1 thread). Decoder memory limit 176 MiB per thread (`ACEAPEX_CM_MEM_LIMIT`,
  was 80 MiB): model 3 holds 150.4 MiB of model state.
- **Level 23 = CM model 4 (L23-1):** the same source with the order-4, match and APM inputs removed and 2^22-state tables
  (xqbpb cmlite2 014f0db, DROP=0x250 HB=22 LS=1), verbatim in `src/ax_cm_model_v4.h`, the same contract section and block
  format as model 3 (`model_version` 4, `model_mem_kib` 47 468). Gate G1: 33 pieces both ways. silesia.tar → 43 633 367 B
  (TurboBench, 1 thread); about 64 MiB per decoding thread. CLI: `--profile cm --level 2`.
- Claims `head_cm3_model_verbatim`, `head_cm4_model_verbatim`; fixtures `verify/fixtures/cm/cm3_*`, `cm4_*`; level 23 in
  `api_fuzz` and ClusterFuzzLite (`fuzz_api`). The C99 decoder, the Python package and the GPU library refuse version 4 as before.

- **Fast level 9 (FASTP4):** the level-8 parse re-solved for decode speed - matches cut to at most 32 bytes, a hash
  chain per position for the best match of each distance tier (≤ 32 KiB, ≤ 256 KiB, farther), a DP over stored bytes,
  branch units and a penalty per tier. Same format (header version 3, min match 5) and decoder: every reader decodes it.
  Port of the HW prototype (hw-apex-bench fast2-step10 a55c472): the same archive bytes on silesia, enwik8 and the judge's
  6 MB mix. Levels 1–8 write the same bytes as before. Public level 9 was not a fast level until now (it wrote the
  default profile).
- **Decoder A (C++ library, x86-64 with AVX2, min match 5 = levels 4, 8, 9):** groups of 4 tokens with one 16-byte literal
  and one 32-byte match copy (blocks without matches above 32 bytes) or with second copies (other blocks), picked per
  block; the bytes are those of `axf_dec_block`, which the C99 and Python readers, other CPUs and `ACEAPEX_FAST_DEC=scalar`
  (CLI) use. Claims `head_fastp4_*` (round trip, pinned level-9 bytes, scalar = default decode, differential fuzzing of
  both group paths against `axf_dec_block` under ASan/UBSan with a negative control).
- **CLI file → file at several threads (CLI-MT-1):** `aceapex d --out FILE` maps the archive instead of reading it with one
  `fread`. On Linux with 2 or more decode threads it decodes straight into a shared mapping of the output (temporary) file
  instead of a buffer written by one `fwrite`. Space is reserved with `posix_fallocate`, except on tmpfs (ftruncate; a
  SIGBUS there removes the temporary file and exits 1). The file is still renamed only after the XXH3 matched. One thread,
  macOS and Windows keep the buffer path. pwrite of block ranges from the threads was measured first and does not scale
  (the inode lock serialises buffered writes to one file).

### Packaging and portability (planned as 2.8.1, shipped in 2.9.0)

- **Shared library names and pkg-config (SOVER-1):** the CMake build sets the library's VERSION and SOVERSION as zstd and lz4
  do - `libaceapex.so.2.8.1` with SONAME `libaceapex.so.2` (links `.so.2`, `.so`) - and installs `lib/pkgconfig/aceapex.pc`
  (Requires.private libzstd; the C++ runtime and threads in Libs.private for `pkg-config --static`). One source of the
  version: the `ACEAPEX_VERSION_*` macros of `src/aceapex.h`; configure stops when the string disagrees with
  MAJOR.MINOR.PATCH. Exported symbols of the shared library: the same 227 as a 2.8.0 shared build (none removed).
  Claim `head_install_sover` (shared and static install, a C99 consumer from pkg-config alone, find_package; control: a
  mismatched version string stops configure; the 2.8.0 tree fails it).
- **CM model 2 on 32-bit hosts (281-1):** the header's `model_mem_kib` of model 2 is now a constant of the model (the heap
  plus `sizeof(ModelX)` as on x86-64, with a compile-time check that no host's ModelX is larger) instead of `sizeof` of the
  host. 2.8.0 wrote the same 41 587 KiB on armv7 only by rounding; no archive changes (x86-64 value unchanged, armv7 under
  qemu encodes and decodes the x86 fixtures byte for byte). Models 3 and 4 got the same fix before they shipped.
- **README:** the first screen says what the codec does (the old first sentence - every back-reference resolved at encode
  time - contradicted Core Idea), with an install command (release package) and a region read (`aceapex r`); the security
  history of 2.6.x moved to SECURITY.md (supported release: 2.8.x); terms (chr1, T2T, ace-core, G) explained; the
  C99 decoder described as reading versions 2 and 3 only; the zstd 1.4.8 reference dated; DietGPU marked as not part of
  ACEAPEX. Review: GEMINI-REVIEW-1, each remark checked against the source.

## v2.8.0 — 2026-12-11

- **Fix (CLI-WRITE-1, since 2.4.0):** `aceapex d --out FILE` on a fast-profile archive ignored a failed open, write or close
  of the output: exit 0 and, when the disk filled up, a truncated FILE in place of the original. Now exit 1, FILE not
  created, the temporary file removed. A failed close is also an error in the default profile, `r` and the tuning-only
  line-model path. The library was not affected. Claim `head_cli_write_fail` (`/dev/full` and a file-size limit, every profile).
  If you decompressed fast-profile archives (2.7.x levels 11–18) with `aceapex d --out FILE` of 2.4.0–2.7.1 onto a disk
  that filled up or under a file-size limit, check those files: `aceapex d --in A.aet --out - | cmp - FILE` (decompression
  to stdout checks XXH3 and reports a failed write with a non-zero exit status, in 2.4.0 and later).

- **Level numbers (incompatible numbering, same bytes; TurboBench #78):** 1–8 = the fast profile (until 2.7.x 11–18),
  11–14 = the default profile (until 2.7.x 1–4), 21 = CM unchanged; no level (0) = 12, the bytes of 2.7.x level 2. The
  map is 1…10 ↔ 11…20 (TurboBench's `(lev + 10) % 20`): a 2.7.x level N writes the bytes of 2.8.0 level N±10. CLI:
  `--level N` is the library's number; `--profile fast|default|cm --level k` is the profile's k-th level; `--fast` = 11.

- CM model 2 (CM-2): level 21 writes model 2 = xqbpb core0 rev 53 (tag model-v2-r53, MIT, same owner), verbatim in
  `src/ax_cm_model_v2.h` with a contract section (bounded copies of every inverse transform; no write to the snapshot's
  slot-7 global, so blocks code on several threads); model 1 (2.7.x archives) stays readable through the same model table.
  Header version 4 unchanged (`model_version` 2, `model_mem_kib` 41 587). Gate G1: 13 pieces, archives built from the tag's
  source = the author's reference list, cross decoding both ways byte for byte. Claims `head_cm2_model_verbatim`, model-2
  fixtures in `verify/fixtures/cm` (model-1 fixtures decode only).

- **BWT profile (BWT-1): level 22, header version 5** (`docs/FORMAT_BWT.md`; CLI `--profile bwt`). Blocks of 8 MiB, each
  independent (regions, parallel and streaming decode as every profile): a Burrows-Wheeler transform (libsais) after an
  optional filter (E8/E9, dictionary), coded by the V3 or QFCdf entropy coder, the smaller frame kept, or stored. The block
  codec is H2.32 of hw-apex-bench (tag `crown2-h232-freeze`, MIT, same owner) ported to C++17 in `src/bwt`; libsais
  b1aa1fde is vendored in `third_party/libsais` (Apache-2.0 WITH LLVM-exception; NOTICE, LICENSE.libsais in the package).
  Header and block table carry CRC32C; every block a CRC32C of its original; memory a decoder may be asked for is in the
  header and checked before anything is allocated (80 MiB per thread, `ACEAPEX_BWT_MEM_LIMIT`). Built with `AX_BWT`
  (Makefile, CMake option `ACEAPEX_BWT`, release package); a library built without it (TurboBench, lzbench), the C99
  decoder, the Python package and the GPU library refuse level 22 and version 5 with `ACEAPEX_ERR_DATA`. Claims
  `head_bwt_*` (round trip, one mutant per refusal rule, memory, allocation failure, reference frames byte for byte with
  and without SIMD, C99 / Python refusal, no libbsc code); the fuzz jobs and ClusterFuzzLite build it in.

- **Performance (gate J5, 2.8.0 against 2.7.1, the per-row noise method, AMD EPYC 4344P):** six rows within their
  thresholds; chr1 at level 12 (2.7.x level 2) decompresses faster, +10.1 % on 1 thread and +8.9 % on 16, outside the ±1 % /
  ±2.6 % thresholds. Accepted by the maintainer's decision: the same user-space instructions (−0.002 %) and the same output
  bytes; the gain is code and data placement around the DNA decoder, not new work. Pinning that placement is planned for 2.8.x.

## v2.7.1 — 2026-12-04 (security fix)

- LZ-TINY-1: a small damaged archive could make the version-2 decoders (C++ library and CLI, C99, Python) allocate far
  more memory than its bytes justify, before decoding. Fixed: a zstd chunk must be able to hold its output (RFC 8878 block
  limits, FORMAT_ACEPX2 rule 21; every archive of a release encoder passes), checked before its buffer is sized; windows
  and tiles are sized after that check; `aceapex_decompress_mt` refuses a buffer below the declared size before decoding;
  `aceapex d` writes only a decoded, checked original; Python `decompress()` no longer zero-fills its output first.
  New, off by default: `ACEAPEX_LZ_MEM_LIMIT` (caps every buffer the version-2 decoders size from archive fields),
  Python `decompress(max_size=)`, CLI `d --max-out`. Claims `head_lz_tiny_alloc`, `head_lz_tiny_python`; regression
  inputs in `verify/repro/tiny_alloc`. Archive bytes of every level are those of 2.7.0 (gate J6, 81 cases).
- Performance (gate J5, 2.7.1 against 2.7.0, the per-row noise method): decompression within the thresholds on all eight
  rows (silesia level 2, 1 thread: −0.99 %). Exception, by the maintainer's decision: the fix was merged into dev with
  J5 against the previous dev at −1.16 % on that row (threshold 1 %); its cause is code placement, not work - user-space
  instructions +0.0003 %, the hot decode function unchanged and moved by 48 bytes in the binary. Pinning the alignment of
  the hot loop is planned for 2.8.0.

## v2.7.0 — 2026-12-01

- CM profile, header version 4 (CM-1, docs/CM-1.md, docs/FORMAT_CM.md): library level 21, CLI `--profile cm`. A
  context-mixing model per 8 MiB block (blocks independent: regions, ranges, streaming and parallel decode as in the other
  profiles). Model version 1 = xqbpb core0 rev 31.2 (MIT, same owner), verbatim in `src/ax_cm_model.h` with a contract section
  that bounds every read of the archive. The header announces the model state (`model_mem_kib`, a constant of the model
  version) and the block buffers (`block_mem_kib`, exact per archive); a reader checks both against its limit (default 80 MiB
  per thread, by measurement) before allocating. The C99 decoder, the Python package and the GPU library refuse version 4
  (`ACEAPEX_ERR_DATA`). Gates: G1 cross decoding with the model's own archives on 13 pieces (byte for byte both ways), G2 the
  same archive bytes on x86-64, aarch64, armv7 and macOS 15, G3 fuzzing, G4 judge claims `head_cm_*` and the memory limit.
- `aceapex_compress_bound` covers the CM profile (n + n/4 + 64 per block, larger than the other profiles' bounds).
- CM profile measured on the release package's CLI (AMD EPYC 4344P, ace-core; every run byte-checked, 2 runs):
  - 13 pieces (DEV-2 + HOLD-2: text, source, x86, tables, image, XML; 92 097 318 B), 1 thread: 18 874 169 B (20.49 %),
    compression 0.43 MB/s, decompression 4.62 MB/s;
  - silesia.tar (211 947 520 B): 44 379 278 B (20.94 %); 16 threads: compression 2.47 MB/s, decompression 23.1–23.9 MB/s;
    1 thread: decompression 4.0–4.3 MB/s;
  - for scale, on the same machine: zstd 22 52 288 827 B (24.67 %) on silesia.tar (TurboBench 05a7bf0, -i1,3).
- Performance of the other levels (gate J5, 2.7.0 against 2.6.7, the per-row noise method): decompression within ±1 % on
  six of eight rows; the two 16-thread rows at level 2 within their own noise thresholds (−0.39 %, +0.06 %). Archive bytes
  of levels 1–4 and 11–18 are those of 2.6.7 (gate J6).

## v2.6.7 — 2026-12-01

- SPEC-VAL-1: the refusal rules of readers are one list, FORMAT_ACEPX2 8, and the C++ library, the C99 decoder (Python)
  and the GPU host plan follow it. Changed: an empty archive is checked for version 2 and the block_size bound in the C++
  in-memory paths (D1, D2); chunked literals need CH >= 65536, a multiple of 4096, at most 65535 chunks (D6, D7, D12); a zstd
  chunk is exactly one frame (D8); a varint cut by its slice, of 6 bytes or above 31 bits is an error (D9: the partial
  value was used); a DNA pack with no exceptions has no gap / value frames (D18); the C99 region read of 0 bytes checks the
  archive (D13) and accepts a 4-part literal stream of 0 bytes (D5); the GPU plan has the bounds of the CPU decoders (D3)
  and their LEGACY FSE_CHUNK rounding (D11). FORMAT also states: the literal FSE layout is LEGACY (no release wrote it)
  and the streaming and GPU readers may refuse it; region readers check their span and its neighbours; bytes no block
  slice references may stay unchecked. No archive of a release changes: 3 013 stored archives decode to the same bytes
  before and after. Claims `head_spec_val`, `head_gpu_plan_267` (`verify/repro/spec_val`, negative controls).
- API-CHK-1: `aceapex_decompress_ex(src, src_size, dst, dst_capacity, threads, flags)` - the whole decode with
  `ACEAPEX_VERIFY_XXH3`: the output is hashed and compared with the archive's XXH3-64 of the original, a mismatch returns
  `ACEAPEX_ERR_DATA`. In the C++ library and, with the same prototype (threads ignored), in the C99 decoder; the Python
  package: `Archive.decompress(verify=True)`. For untrusted data use the checked call: `aceapex_decompress` / `_mt` do not
  hash their output and are unchanged. Claim `head_api_verify` (`verify/repro/api_verify`: one flipped bit that both
  decoders return as success with wrong bytes; negative control `-DAX_VERIFY_NO_CHECK`). xxhash.h is now also in `c/` and
  `python/csrc/` (private to the decoder: no global XXH* symbols).
- GPU library (`libaceapex_gpu`): the host plan refuses an archive whose block slices do not follow each other, bit 63 of a
  token stream's first word and a tagged literal stream without the chunked layout - the rules the CPU decoders follow since
  2.6.6 (fixes 4 and 5; the Known issues of 2.6.6). It already refused a header version other than 2. Claim
  `head_gpu_plan_266` (host only; negative control `-DAX_BOFFS_CONTIG_NO_CHECK -DAX_STREAM_HDR_NO_CHECK`).
- CLI on macOS (MAC-STDIN-1): `aceapex d --in -` (archive from a pipe) failed with "Cannot read: /dev/fd/N (shorter than
  the header)" on archives whose literal stream is not chunked (the whole-file decode path): outside Linux the buffered
  stdin is reopened as /dev/fd/N, which on macOS shares the offset left at the end of the buffer. The buffer is rewound
  before use. An error, never wrong bytes; Linux was not affected. Claim `head_cli_stdin_rewind`.
- Version strings: the C99 decoder's `ACEAPEX_DECODE_VERSION` and the Python package's `aceapex.__version__` said 2.6.4 in
  2.6.5 and 2.6.6; they follow `ACEAPEX_VERSION_STRING` again (2.6.7).
- CI: the judge also runs with clang on Ubuntu (archive bytes equal to the gcc build) and on macOS 15 arm64 (Apple clang;
  the Linux-only claims are listed in `verify/platform/darwin.tsv` and reported as SKIP with the reason), and the C API
  fuzzer runs under clang ASan+UBSan.
- Performance: decompression speed against 2.6.6 is not measured. Gate J5's A/A check on 16 threads was outside its threshold
  from the method's noise (two identical builds differ by up to 3.6 % between rounds on chr1, level 2, 16 threads; on 30.11 and
  again on 01.12 on a quiet machine); the gates were accepted without J5 (word of the maintainer, 01.12). The decode path of
  2.6.7 changes by header and stream-header checks only (SPEC-VAL-1); the checked call is a separate function.

## v2.6.6 — 2026-11-28

Security (patch release: v2.6.5 + these five fixes only).

1. A block whose tokens end before its size is an error on every C++ entry point. The C++ match decoder (`decompress_streams`) stopped silently on a bad token or on a command stream that ran out: the
block's tail stayed unwritten and the call returned the full size, so the output carried the old bytes of the caller's buffer
or, through `region` / `ranges` and the streaming decoder, uninitialized heap. In every release from v2.0 to v2.6.5 (checked
on the tags). Affected: the C++ library (`aceapex_decompress`, `_mt`, `_region`, `_ranges`, `_stream`) and what embeds it
(lzbench, TurboBench); the CLI `aceapex d --out -` (streaming to stdout) handed out the block's bytes before it reported the
error. Not affected: the CLI writing a file (its XXH3 check of the whole output writes no file on a mismatch), the C99 decoder
(`axdec`, `libaceapex_decode.so`) and the Python package (they already refused such a block), the GPU library (status
`_MATCH`), the fast profile. Only damaged or crafted archives reach this path; intact archives decode to the same bytes, and
the archives written are byte for byte those of 2.6.5.

2. The C++ library refuses a header version it does not read. Until 2.6.5 it read any version other than 3 (the fast profile)
as version 2, so an archive of a later format version, or one with a damaged version field, was decoded silently; the CLI
and the C99 decoder already refused it. Now `ax_header_ok` and the streaming decoder accept version 2 only on that path.
Regression `verify/repro/hdr_version` (claim `head_hdr_version_reject`): two conformance fixtures with versions 0, 1, 4 and
0xCE02 refused on decompress, mt, region, ranges, stream and decode_streams; the negative control decodes them.

3. A DNA pack (literal chunk mode 1) that declares exceptions but carries no exception frames is refused (FORMAT_ACEPX2 3.3:
the gap and value frames are empty only when there are no exceptions). Until 2.6.5 the C++ decoder took the exception
positions and bytes from a heap buffer it never wrote, the C99 decoder (and the Python package) put zeros - both returned
success with bytes different from the original and from each other. Affected: the C++ library, the C99 decoder, the Python
package; not affected: the CLI writing a file (XXH3), the GPU library (it refused it already). Found by the J3-K gate of
2.6.6 (C++ against C99 on fuzz mutants). Regression `verify/repro/dna_exc` (claim `head_dna_exc_reject`): refused by six
C++ and three C99 entry points; the negative control `-DAX_DNA_EXC_NO_CHECK` returns the full size.

4. The C99 decoder and the Python package check the stream headers as the C++ decoder does: bit 63 of a token stream's
first word must be 0, a literal stored size carries no flag bit (bit 63 was masked off), and a literal stream may be tagged
only in the chunked layout. Until 2.6.5 they decoded such archives, which the C++ library refused, in the fuzz mutants to
wrong bytes. Affected: the C99 decoder and the Python package only. Regression `verify/repro/stream_hdr` (claim
`head_stream_hdr_reject`): four archives refused by three C99 and six C++ entry points; the negative control
`-DAX_STREAM_HDR_NO_CHECK` decodes all four.

5. Block slices must follow each other: block b's slices start where block b-1's end, block 0's at 0 (the running sums
every encoder writes; 2 485 stored archives of all versions, 3.69 M blocks, all of them so). Until 2.6.5 a damaged
BlockOffsets entry whose slices stayed inside their streams made a block decode another block's literals: success with
wrong bytes. Affected: the C++ library (`decompress`, `_mt`, `_stream`; `_region` / `_ranges` when the damaged block was
inside the span), the CLI `d --out -`, the C99 decoder and the Python package; not affected: the CLI writing a file (XXH3).
All J3-K silent outputs on candidate 18e6da5 were of this kind. The C++ whole-archive paths and the C99 decoder check the
whole table; C++ region and ranges check the span and its two neighbours. FORMAT_ACEPX2 §1.3 states the rule (readers
MUST reject any other table). Regression `verify/repro/boffs_contig` (claim `head_boffs_contig_reject`); negative control
`-DAX_BOFFS_CONTIG_NO_CHECK` (2.6.5): the wrong bytes come back with success. Not yet in the GPU library (Known issues).

- CLI streaming: `aceapex d --out -` checks the archive's XXH3 at the end of the stream - by then the bytes have been handed
  out; a mismatch gives exit code 1 after the output. To get only verified bytes, decode to a file (written only on a match).
- Regression `verify/repro/short_block` (claim `head_short_block_reject`): four archives found by `scripts/api_fuzz.cpp`,
  refused by decompress, mt (1 and 2 threads), region, ranges and stream; with the check compiled out
  (`-DAX_SHORT_BLOCK_NO_CHECK`, the negative control) all 24 calls return the full size.
- What the format checks: one XXH3-64 of the whole original, in the header. The CLI checks it by default (before writing a
  file; at the end when streaming). The C++ API checks it only in `aceapex_decompress_stream` with `ACEAPEX_STREAM_VERIFY`,
  the GPU library with `ACEAPEX_GPU_VERIFY_XXH3`; `decompress`, `_mt`, `region`, `ranges`, GPU ranges and windows and the
  C99 / Python decoders do not (a range cannot: the hash covers the whole file). For archives from others, decode with the
  CLI to a file or with `stream + VERIFY`.
- zstd: zstd 1.6.0 (2026-11-23) fixes CVE-2026-124851 in streaming decompression; ACEAPEX calls only the one-shot
  `ZSTD_decompress` / `ZSTD_decompressDCtx`. Builds on a system libzstd should still use libzstd >= 1.6.0; the release
  binaries link zstd 1.6.0 statically (since 2.6.5).

Performance (2.6.6 against 2.6.5, same build, ace-core EPYC 4344P, 1 thread pinned, paired runs; gate J5): decompression of
silesia at level 2 with 1 thread -0.5...-0.8 % (the block integrity check of fix 1, SEC-DEC-2); chr1 at level 2 +2 %
(fix 3, 18e6da5); the fast profile and 16 threads unchanged within 1 %. Archives are byte for byte those of 2.6.5.

Known issues: the GPU decoder (`libaceapex_gpu`) does not yet check that block slices follow each other (fix 5), nor two
stream-header rules of fix 4 (bit 63 of a token stream's first word; a tagged literal stream without the chunked layout); a
damaged archive of these kinds can decode there with success. It already refuses a header version other than 2 (its host
plan, checked on `verify/repro/hdr_version`). Fixed in the next release. Until then, decode archives from others on the GPU
with `ACEAPEX_GPU_VERIFY_XXH3`, or with the CLI to a file.

## v2.6.5 — 2026-11-26

Security: only zstd v1 frames reach libzstd. `ZSTD_decompress` / `ZSTD_decompressDCtx` decode every concatenated frame,
and a libzstd built with `ZSTD_LEGACY_SUPPORT` (Debian / Ubuntu system libzstd: formats v0.5-v0.7) ran its legacy
decoders on a v0.x frame placed in an archive. Every decoder now walks the frames of each zstd chunk before libzstd
sees it (magic 0xFD2FB528 at each start, size from `ZSTD_findFrameCompressedSize`) and refuses a legacy or skippable
frame anywhere, or a truncated one, as a corrupt archive (`src/ax_zframe.h`, identical in `c/` and `python/csrc/`).
The released static binaries had no legacy decoder; builds on a system libzstd (C99 `axdec`, `libaceapex_decode.so`,
the Python package, `make` without `ZSTD_SRC`, Homebrew) did. Decoding in magicless mode does not help: zstd 1.4.8
tests for legacy frames whatever the format (`verify/repro/zstd_legacy/magicless_probe.c`).

- Regression `verify/repro/zstd_legacy` (claim `head_zstd_legacy_reject`): a v0.7 frame, a v1 + v0.7 frame, a skippable +
  v1 frame and a valid v1 frame through every C++, C99 and Python entry point; the negative control (no check, system
  libzstd) decodes the legacy ones through the legacy decoder.
- Archives of the released encoders v2.1.0-v2.6.4 (810: silesia, enwik8, chr1 32 MiB, six small inputs; levels 1-4, 11,
  14) read on every path. Archive bytes are those of 2.6.4 at every level.
- Cost: decoding inputs with many small zstd frames is slower (ace-core, A/B under the shared lock: chr1 level 2,
  ~14 200 frames, +2.0-2.7 %; enwik8 8 threads +1.3 %; silesia within ±0.8 %), accepted for safety.
- The release package links zstd 1.6.0 (was 1.5.7): the archives of levels 1-4 are byte-identical with both on
  silesia and enwik8 (8/8).

## v2.6.4 — 2026-11-22

Decoder hardening and encoder memory; the archive bytes of every level are those of 2.6.3. FORMAT_ACEPX2.md now states three bounds a decoder may enforce (block_size ≤ 64 MiB, token chunk ≤ 16 MiB, a block's token slice ≤ 4 x block_size + 4 KiB); no released encoder writes past them by default.

- Block size bound: a version-2 archive with `block_size` above 64 MiB is refused (`ACEAPEX_ERR_DATA`) by the C99 and C++ decoders; encoders never write such blocks (`ACEAPEX_BS` of tuning builds included) (FORMAT_ACEPX2.md). Build with `-DACEAPEX_MAX_BLOCK=<bytes>` to raise it.
- C99 decoder (`c/`, the Python package): allocations bounded by the archive and its declared output (header sum checked per term, last block non-empty, DNA exceptions ≤ chunk size, decoded stream sizes ≤ the original); a block entry whose offset + size wrapped no longer makes the block decoder read past the archive; a refused header no longer frees uninitialised cursors; 32-bit undefined shift removed. The DNA literal unpack loops are unrolled x4: their speed had depended on code placement alone (-4 .. +9 % across build flags); C99 decode of chr1 is 5-10 % faster than 2.6.3 under each of five flag sets (EPYC 4344P, gcc 11.4). Regression archives `verify/repro/c99_alloc/` (claim `head_c99_alloc`); fuzz target `fuzz/fuzz_c99.c` in ClusterFuzzLite and the judge (`head_c99_fuzz`); Python fuzzer `python/tests/fuzz_python.py` (`head_python_fuzz`).
- C++ decoder and CLI: one header check on every path (region, ranges and the CLI summed the stream sizes, which a crafted archive made wrap); region / ranges bound the decoded stream sizes by the original, check every block slice of the span against the decoded windows and no longer read the header of an empty stream past the archive; a legacy literal table is checked against its stream; the 4-part literal layout of no bytes no longer divides by zero; the CLI bounds the literal stream by the original; `aceapex faidx` checks the header before sizing its buffer, refuses `.fai` rows with 0 line bases and regions outside the archive; the fast streaming decoder sizes its buffer by the blocks that exist. Regression archives `verify/repro/cpp_alloc/` (claims `head_cpp_alloc`, `head_cpp_alloc_san`), fuzz target `fuzz/fuzz_region.cpp` (ClusterFuzzLite, `head_region_fuzz`).
- `CMakeLists.txt` builds, installs and exports the library (`find_package(aceapex CONFIG)`, target `aceapex::aceapex`) and the CLI, zstd through its CMake package or pkg-config, no forced flags (claim `head_cmake`); the 2.6.3 file did not link.
- Encoder memory (MEM): each worker writes a block into one worst-case buffer set for the whole call and the block is kept at its real size; until 2.6.3 every block kept its worst-case buffers (about 28.5 x the block) until the streams were joined. Levels 1-4 on the whole silesia.tar now succeed in a 32-bit process (VmPeak 0.99-1.13 GB; 2.6.3: ERROR, 4.19 GB of address space); 32 MiB inputs: peak live heap 50-195 MiB instead of 925-961 MiB (claim `head_enc_mem`). Archive bytes unchanged.
- Streaming decoder (`aceapex_decompress_stream`, default profile): token streams bounded by 4 x orig + 1 MiB before their chunks are decoded (AUDIT_ALLOC_262 #11: an archive declaring 8.6 GB in 1-byte chunks had them decoded, 128 MiB each); chunked literals of 0 bytes no longer read an empty chunk table (SIGSEGV); token chunks above 16 MiB and a block's token slice above 4 x block_size + 4 KiB are refused by every decoder (FORMAT_ACEPX2.md; a 33 KB archive had made the streaming decoder hold 2.1 GB, AUDIT_ALLOC_262 #12). Regression archives `verify/repro/cpp_alloc/st_*` (claims `head_cpp_alloc`, `head_stream_peak`). Not changed: on levels 3-4 of non-DNA input the streaming decoder holds about half of the literal stream (Known issues).

## v2.6.3 — 2026-11-20

Correctness only; the format and the archive bytes of every level are those of 2.6.2.

- Out of memory: every public function returns `ACEAPEX_ERR_MEMORY` when an allocation fails - `malloc` or
  `operator new`, on the caller's thread or on a thread the call starts, in libzstd too - and no C++ exception leaves
  the library. Until 2.6.2 a `std::bad_alloc` left `aceapex_compress` at levels 11-18 (the fast profile) through the
  C API, and one thrown on a worker thread of any function ended the process (`std::terminate`). Found on 32-bit:
  lzbench `-eaceapex,1/aceapex_fast,1` on silesia.tar (211 MB in one call) aborted on x86-32 and ARMv7.
- Levels 1-4: a failed call frees everything it allocated. Until 2.6.2 the failure paths of the encoder left its hash
  tables, the block buffers (about the size of the input) and the worker arrays allocated; on 32-bit the next call
  then had no memory left (the abort above: level 1 fails as before on 32-bit - the codec cuts the input into 1 MiB
  blocks and the encoder reserves about 28.5 MiB of address space per block, holding all of them, about 3.4 GiB for
  silesia.tar on x86-32 - and the fast profile after it ran out of memory). Corrected 20.11 after the tag: the text in
  the tag said "one 211 MB block" / "one block over ~64 MB"; the measured cause is the per-block reservation.
- Out-of-memory paths that gave wrong results instead of an error: a zstd error code taken for a size when compressing
  literals (heap corruption), DNA literal buffers read unchecked when decoding, a range of `aceapex_decompress_ranges`
  reported written when its buffer could not be allocated, a part of the literal stream left empty when no zstd
  context could be created (a corrupt archive returned as a success). Out of memory inside zstd is no longer reported
  as a corrupt archive (`ACEAPEX_ERR_DATA`).
- The decode error flag is per call: an error left by one call no longer fails the next call on the same thread.
- `aceapex.h`: the declarations of `aceapex_stream_new` / `_update` / `_finish` / `_free` are removed - they were never
  implemented (a call failed to link).
- Levels 15-18 compression ~3 % slower on AMD EPYC 4344P (code layout; output identical): lzbench, silesia, 5 rounds
  against 2.6.2, 1 and 8 internal threads; every other level and every decompression within ±1.3 %.
- Claims `head_alloc_encode_leak`, `head_alloc_lit_ctx`, `head_alloc_ranges_span` (every refusal point on one thread for
  the encode_file failure paths, the literal stage without a zstd context, the ranges span buffer) and `head_dec_err_call`
  (a corrupt archive on a thread, then the intact one streamed on the same thread); each fails with its fix reverted.
- Claim `head_alloc_fail` (`verify/repro/alloc_fail/`): malloc replaced, allocation k refused (once, and every one from
  k on) at up to 100 points k evenly over the call's allocations (all of them when fewer), for compress (levels 1-4, 11, 14, 18), decompress, `_mt`, stream, region,
  ranges and `decode_streams` at 1 and 4 threads: the right result or `ACEAPEX_ERR_MEMORY`, no leak. v2.6.2 aborts.

## v2.6.2 — 2026-11-17

- Platforms: the CLI builds on Linux and macOS only (`aceapex faidx` maps the archive with `mmap`, since 02.10.2026, so
  2.6.1 is the same - not a regression). On Windows the library builds and is checked by the new CI job `windows-msys2`
  (MSYS2 UCRT64 gcc: 27 conformance fixtures through `aceapex_decompress_stream` + VERIFY and `aceapex_decompress_mt`,
  24 round trips through the API at levels 1-4, 11, 14 and 1 / 4 threads; `scripts/windows_test.sh`).
- Levels 1–2 of the default profile cut the literals of non-DNA input into 1 MiB chunks (the chunked layout of
  FORMAT_ACEPX2 §3.2.2, which every decoder since 2.3 reads in parallel) instead of 4 equal parts: decompression with
  8 threads ×1.19–1.20 on Zen 4 (ace-core) and ×1.21–1.24 on Zen 5 (c4d-standard-64), silesia and the enwik9 tail,
  1 thread unchanged; archives +0.40–0.63 % (CLI with zstd 1.4.8; lzbench with zstd 1.5.7 +0.53–0.65 %). Archives of
  levels 1–2 differ from 2.6.1 and are read by 2.6.1. DNA input and levels 3–4 are unchanged. **Level 4 no longer has the
  bytes of level 2**: it keeps the 4-part layout (`results/w5-2026-11-12.txt`).

- Levels 15–18 (optimal parse) stop the chain walk at a 256-byte match: 5.7–5.9 MB/s on short-period data (was 0.197),
  silesia 1.35–1.40 MB/s (was 1.07), ratio +0.007 pp; archives at levels 15–18 differ from 2.6.1, still valid and readable
  by any 2.4+ reader; levels 1–3 and 11–14 unchanged (`results/lvl18-2026-11-05.txt`).
- CLI `aceapex d --out FILE` is atomic: it decodes into `FILE.aceapex-tmp.<pid>` and renames it to FILE only when the
  XXH3 of the output matches the header; otherwise the temporary file is removed, an existing FILE is left as it was,
  exit 1. Output to stdout unchanged. Claim `head_cli_atomic`: 200 one-bit-flip archives (levels 1, 2, 3, 11, 14) give
  exit 1, FILE created 0, temporary files left 0 (2.6.1: FILE created 200; `results/freeze4-cli-atomic-2026-11-05.txt`).
- The CLI checks every `fread`: a short read of the input or of an archive prints a message and exits 1.
- Streaming decoder (`aceapex_decompress_stream`) reads the 4-part literal layout of the default profile on non-DNA
  data, refused by 2.6.1; its chunks are decoded once and shared by the groups (claim `head_stream`: 24 MiB text at
  levels 1-3 byte for byte). README section Integrity: the raw API guarantees memory safety, the checked paths (CLI,
  stream with `ACEAPEX_STREAM_VERIFY`, Python `decompress`) also the bytes, through XXH3; api_fuzz under ASan + UBSan:
  0 verified-silent (`results/freeze3-api-fuzz-2026-11-05.txt`, `results/freeze3-cli-verify-2026-11-05.txt`).
- Reliability fix, affects versions <= 2.6.1: `aceapex_decompress_mt`'s header check added the four 64-bit stream sizes
  in one expression, so a crafted sum near 2^64 wrapped past the `need <= src_size` guard and the stream pointers ran
  past the archive (an out-of-bounds read in the lzbench / TurboBench decompress path). The sizes are now added one at a
  time against the bytes left. Claim `head_hdr_sum_overflow` (a 132-byte archive with zcmd_sz 2^64-150: ASan reads out of
  bounds on <= 2.6.1, the fix returns ACEAPEX_ERR_DATA). The streaming decoder already checked this.
  (`results/hdr-sum-overflow-2026-11-13.txt`)
- Reliability fix, affects versions <= 2.6.1: the streaming decoder of the default profile (`aceapex_decompress_stream`
  on a version-2 archive) sized each worker's output and tile from the header's block_size and zero-filled them, so a
  corrupt block_size made it allocate ~2 GiB per worker (api_fuzz under ASan, seed 20261113001, killed by the OOM killer
  under MemoryMax 8G). Worker buffers are now not zero-filled and grow only to what a group really writes (to the end of
  the block being decoded, at most doubling and 16 MiB per step). Claim `head_stream_alloc` (block_size 0x80040000 in a
  one-block text and DNA archive: 2.6.1 and the earlier 2.6.2 candidate request 2 147 745 856 B; now at most 200 064 B,
  the valid archive decodes, the corrupt one gives ACEAPEX_ERR_DATA). Format unchanged: archives with blocks of 2-64 MiB
  (ACEAPEX_BS in a tuning build) still stream byte for byte (`results/stream-alloc-2026-11-13.txt`).
- Reliability fix, affects versions <= 2.6.1: the fast streaming decoder (`aceapex_decompress_stream` on a version-3
  archive) sized its buffers from the block count and the block table of the archive, so a corrupt archive could make it
  allocate and zero-fill memory the archive does not have (2^59 B in the fuzz case). The block table and each group's
  compressed bytes are now read into buffers that grow with the bytes that arrive (16 MiB steps). Found by api_fuzz under
  ASan (two of four 900 s seeds); claim `head_fast_stream_alloc` (a header with nb = UINT32_MAX and a table claiming
  2^59 B: 2.6.1 requests 32 GiB and 2^59 B, 2.6.2 at most 32 MiB, both ACEAPEX_ERR_DATA); format and validation unchanged
  (`results/fuzz262-2026-11-13.txt`).
- Streaming decoder: a corrupt literal chunk size no longer drives a huge allocation (bounded by the literal stream,
  overflow-checked sums, the archive must reach its declared end); found by CI API fuzzing, seed 42064533943
  (`results/fuzzfix-api-fuzz-2026-11-05.txt`).
- xxHash is private to the library (`XXH_INLINE_ALL` instead of `XXH_IMPLEMENTATION`): no global `XXH*` symbols, so a
  host with its own unprefixed xxHash (lz4 in lzbench, inikep/lzbench#366) links without `multiple definition`. Archives
  unchanged (silesia levels 1–4 and 11–18 byte-identical); `ACEAPEX_NO_XXH` still uses the host's xxHash
  (`results/xxhns-2026-11-08.txt`).

## v2.6.1 — 2026-11-03

**Fixes from the lzbench review of 2.6.0 (inikep/lzbench#357, 03.11.2026) and a big-endian fast profile.** Format
unchanged; on x86 every archive of levels 1-3 and 11-18 is byte-identical to 2.6.0.

- Decoder thread budget: `aceapex_decompress_mt(threads)` has at most `threads` threads alive at once. The match phase
  spawned `threads` workers while the caller waited, and token streams under half a thread's share (DNA) got one thread
  on top of the budget. Now the caller decodes the last range, and the token thread is taken from the literal threads.
  Claim `head_dec_budget` (pthread_create wrapped): peak <= budget for 2/3/4/8 threads; 2.6.0 gave 3/4/5/9 on text.
- A corrupt DNA literal chunk returns `ACEAPEX_ERR_DATA`. `dna_decompress` reported only through the per-call error flag,
  `ax_lit_chunk_decode` returned true and nothing checked the flag after the tiled decode, so 2.6.0 returned orig_size
  with wrong bytes. Claim `head_dna_err`: damaged sequence frame -> `ACEAPEX_ERR_DATA` at 1, 2 and 4 threads (2.6.0: 0/3).
- The stdin helper (`memfd_create`, glibc 2.27+) is compiled only into the CLI, not into library builds such as lzbench's.
- The AVX-512 rANS decoder (`avx512vbmi2`, `_mm256_maskz_expandloadu_epi16`) is built only with GCC 8+ / Clang 6+; older
  compilers build the AVX2 and scalar decoders.
- Fast streaming decoder (`aceapex_decompress_stream` on a version-3 archive): the header is validated before the block
  table is allocated (a header claiming 2^32 - 1 blocks returned `std::bad_alloc` through the C API in 2.6.0), the archive
  size is 64-bit on 32-bit builds too, and a failed allocation returns `ACEAPEX_ERR_MEMORY`.
- Big-endian: the fast profile (levels 11-18) reads and writes every field as little-endian, and its hash keys and 8-byte
  XOR compares read little-endian words, so `ctz`/`clz` count from the right end. Under qemu-s390x (zig c++ -target
  s390x-linux-musl) levels 11-18 round-trip on silesia.64k and edge inputs and give the x86 archive bytes; the empty
  archive is the same bytes on both. The default levels 1-3 support only little-endian hosts (README, FORMAT_FAST).
- Not changed (noted in the review, not a blocker): fast levels 15-18 (optimal parse) are very slow on short-period data.

## v2.6.0 — 2026-10-30

**Fast profile, level 11 (`aceapex_fast -1`): faster compression, now ahead of zxc -1 at a better ratio.** Format and
decoder unchanged; level-11 archives differ from 2.5.0, levels 12-18 are byte-identical; every older archive decodes.
lzbench on Zen 5 (Google Cloud C4D, AMD EPYC 9B45; lzbench 1cda8a2, gcc 13.3, silesia.tar, one core, median of 5, zxc in the same run; `results/skip10-zen5-lzbench-2026-10-30.log`):

| | ratio | compression | decompression |
|---|---|---|---|
| aceapex_fast -1 (2.6.0) | 61.57 % | 969 MB/s | 15858 MB/s |
| zxc 0.15.0 -1 | 61.67 % | 869 MB/s | 11135 MB/s |

- Level 11 with one thread (how lzbench and TurboBench call it) encodes blocks straight into the output buffer; table
  inserts without branches through a spare slot; the backward-extension tail in one compare (ENC3, bytes unchanged).
- The probe key is 10 bytes instead of 8, and a key hit rejected for length (< 16 after the extensions) steps like a
  miss (probe step + literal-run skip) instead of one probe step (SKIP10). Fewer candidates pass the key, the rejected
  ones no longer slow the step.
- Ratio of level 11 against zxc 0.15.0 -1 (`results/skip10-ratio-l11-2026-10-30.md`): silesia 61.57 % / 61.67 %,
  enwik8 83.37 % / 89.23 %, chr1 88.39 % / 73.54 %. chr1 loses: the fast profile has no DNA packing. Against 2.5.0 the
  level-11 archives are 0.19 / 0.69 / 0.72 percentage points larger on silesia / enwik8 / chr1.
- New conformance fixture `text_fast_l11_16K` (level 11; the 2.5.0 encoder gives other bytes, so it pins this logic);
  fast_test: 6 fast fixtures, conformance 28.
- Checked: round trip levels 11..18 at 1 and 4 threads on silesia, enwik8, chr1 and generated bin/dna/mix/rand/text/zeros,
  1-thread archive == 4-thread archive (`results/skip10-gates-roundtrip-*`); level 11 under ASan+UBSan on exact-size
  buffers 22/22 with a negative control caught (`results/skip10-gates-asan*`).

## v2.5.0 — 2026-10-28

**The fast profile: a new level-11 encoder (25.8 -> ~575 MB/s) and a faster decoder.** Format unchanged: archives of
2.4.x decode with 2.5.0 and the other way round. lzbench on Zen 5 (Google Cloud C4D, AMD EPYC 9B45; lzbench aee1d72,
gcc 13.3, silesia.tar, one pinned core, `-t8,8 -o1c4`, median of 5; `results/zen5-lzbench2-2026-10-28.log`):

| | ratio | compression | decompression |
|---|---|---|---|
| aceapex_fast -1 (2.5.0) | 61.38 % | 575 MB/s | 15950 MB/s |
| zxc 0.15.0 -1 | 61.67 % | 852 MB/s | 11027 MB/s |
| memcpy | 100 % | | 28285 MB/s |

On ace-core (EPYC 4344P, Zen 4 at 5+ GHz) one core writing to DRAM caps every fast decoder at ~11 GB/s, so there the
two are within a few percent; the published lzbench machine (EPYC 9555P, 3.2 GHz) is in the compute-bound regime of the
Zen 5 run.

- The sparse-probe parse (`enc_sparse` in `src/ax_fast_enc.h`): an 8-byte hash key, one slot per hash; probes every
  3 bytes and every 2nd position in the table (coprime strides), a match found inside its span is extended backward to
  its start; a candidate closer than the 64-byte minimum distance is lifted to the first legal multiple of its distance.
- Measured on ace-core (EPYC 4344P, one core, median of 7; `results/hwenc2-2026-10-28-8201fb2.log`): silesia 61.21 %
  (was 61.35 %) at 482 MB/s (was 25.8), decode 11138 MB/s (was 11011); enwik8 82.65 % (was 96.80 %); chr1 87.67 %
  (was 91.44 %) with decode 11024 MB/s (was 13233). zxc 0.15.0 -1 on the same run: silesia 61.67 %, 1016 MB/s, 10624 MB/s.
- Encoder workers keep one scratch buffer instead of zeroing a block-sized vector per block.
- **Fast-profile decoder (DEC2, all levels, every reader: C++, C99, Python):** the fast path copies 64 literal and 96 match
  bytes per token without length branches (the 160-byte room check already covers them); literal runs and matches on the
  escape path go in 32-byte steps instead of calls to memcpy when 32 bytes of room remain. Output unchanged byte for byte.
- Level 11 writes a match of 65..128 bytes as tokens of at most 64 bytes, which take the branch-free path.
- The fast-profile block decoder is cloned for AVX2 on x86-64 Linux (GCC 6+, Clang 14+; `target_clones`, picked at load
  time): a binary built without `-march` - lzbench, distribution packages - ran its 32-byte copies as two 16-byte moves
  (callgrind: 0.60 against 0.45 instructions per output byte). Other targets keep one generic function; `AXF_NO_CLONES`
  turns it off.
- Measured (DEC4: each Silesia member decoded on one core, time summed as lzbench sums it; `results/zen5-2026-10-28.log`,
  `results/dec4-2026-10-28-8201fb2.log`): on Zen 5 (Google Cloud C4D, EPYC 9B45) 17128 MB/s against zxc 0.15.0 -1 11663
  (+46.9 %) and 2.4.2 level 11 12416, ratio 61.34 % against 61.24 %; silesia.tar decoded whole 15520 against 10778.
  On ace-core (Zen 4, one core writing to DRAM) the whole-file decode stays at the memory ceiling (~11 GB/s for both).
- Conformance fixture `zeros_fast_1500K` re-encoded (same input, new level-11 bytes).
- Research tool `research/fastblk/hwenc2/` (encoder variants, selftest, stream statistics, decode cost under perf).

## v2.4.2 — 2026-10-28

Build fixes for gcc 9/10 and 32-bit ARMv5, found by the lzbench CI (#355), and a portability gate. Format, archive
bytes, encoders and decoders are those of 2.4.0 and 2.4.1.

- gcc 9 and 10 (lzbench #355; also MinGW-w64 built on gcc 10): `ax_rans.h` used `_mm256_cvtsi256_si32`, an intrinsic
  those compilers do not have; now `_mm_cvtsi128_si32(_mm256_castsi256_si128(x))`, the same instruction. Copies in
  `c/` and `python/csrc/` identical.
- 32-bit ARMv5 (lzbench #355, arm-linux-gnueabi): the fast profile's range batch counted results in a 64-bit atomic,
  which that target has no lock-free form of (`__atomic_load_8` unresolved at link time); the counter is `size_t` now.
  Checked: no `__atomic_*_8` reference left in the lzbench wrapper object for arm-linux-gnueabi (there were three).
- So that it does not happen again: `scripts/portability_test.sh` (claim `head_portability`, a CI job `portability`
  and the HEAD judge) builds the library TU with MinGW-w64 x86_64/i686, gcc 10 and arm-linux-gnueabi and checks the
  ARMv5 object for 64-bit atomics. On the 2.4.0 sources it fails on all three causes, on 2.4.1 on two; on 2.4.2 it passes.

## v2.4.1 — 2026-10-28

Build fix for Windows (MinGW). Format, archive bytes, the library's decoders and encoders are those of 2.4.0.

- The CLI's streaming paths (`d --out -`, `faidx` index build) read the archive with `pread`, which MinGW does not
  have; since 2.3.0 the library did not compile there, also inside lzbench (lzbench #355: the four MinGW jobs failed
  on `aceapex_main.cpp`). Positional reads now go through `ax_pread`: POSIX `pread`, on Windows `ReadFile` with an
  OVERLAPPED offset (no shared file pointer), offsets as 64-bit values (a 32-bit `off_t` cut them at 2 GiB), and
  those files are opened with `O_BINARY`. Checked here: the lzbench wrapper compiles with x86_64 and i686 MinGW-w64
  (posix), clang, aarch64 and armhf; on Linux the pipe test 36/36, conformance 27/27, `d --out -` on a default and a
  fast archive and `faidx` bit-perfect.

## v2.4.0 — 2026-10-28

**The FAST profile**: header version 3 of ACEPX2, the same container (independent blocks, one archive for every
reader, regions, ranges, streaming) without the entropy stage — a fixed-width token stream for the decoder's speed.
Specification `docs/FORMAT_FAST.md`; code `src/ax_fast.h` (C99 decoder, one copy in `src/`, `c/`, `python/csrc/`),
`src/ax_fast_enc.h` (encoder), `src/ax_fast_glue.h` (library and CLI paths). Default-profile archives (version 2) are
unchanged byte for byte; every reader of 2.4.0 reads both versions and rejects any other.

- **Levels 11..18** of `aceapex_compress` (CLI `--level 11..18` or `--profile fast --level 1..8`): minimum match
  16 / 12 / 8 / 5 with a greedy-lazy parse (11-14), the same four with an optimal parse (15-18; ~1 MB/s per core).
  The minimum match is in the header; a larger one is fewer tokens, a faster decode, a lower ratio.
- **Block**: `u32 ntok, next, tail`, `u32 tok[]` (literal length 6 bits, match code 6 bits, distance 20 bits),
  extensions (bytes of 255), literals in token order, a 64-byte pad. Minimum distance 64, direct matches up to 64
  bytes, longer ones escaped. 1 MiB blocks; the block table is `u64 boff[num_blocks + 1]`.
- **One decoder, safe by construction** (`axf_dec_block`): exact-size buffers, never reads or writes outside them,
  any input either decodes to the declared size or is rejected. The unconditional 32-byte copies run while a token
  fits in the output (160 bytes of room) and the literal pointer is inside the run - the 64-byte pad takes the
  over-read - everything else through exact copies. There is no looser second decoder: the research pair
  (`research/fastblk/axf.h`, unsafe 11 523 vs safe 10 535 MB/s on silesia, `d1b-lzbench-2026-10-27.log`) is replaced
  by one decoder with the fast path's structure. Measured on the release host in `release/v2.4.0.md`.
- **Readers**: C++ library (`aceapex_decompress[_mt]`, `_region`, `_ranges`, `_stream` with `ACEAPEX_STREAM_VERIFY`),
  CLI (`d`, `d --out -`, `r`, `faidx`), C99 decoder (`axdec`, `libaceapex_decode.so`, the pip package through it).
  `aceapex_decode_streams` returns `ACEAPEX_ERR_DATA` (no entropy layer); the GPU library reports `E_HEADER` for
  version 3 (CPU only in 2.4.0). A version-2 reader (2.3.1 and older) rejects a fast archive deterministically: the
  profile and min-match fields sit where it reads a stream size.
- **Claims** (`make test`, `scripts/fast_test.sh`): `head_fast_cli_roundtrip`, `head_fast_fixture_encode` (five new
  conformance fixtures `*_fast_*` re-encoded byte for byte from regenerated inputs), `head_fast_cdecoder`,
  `head_fast_api` (2102 library checks: levels, sizes around the block boundary, thread counts, regions, ranges,
  refusals), `head_fast_fuzz` (ASan/UBSan mutants + a negative control), `head_fast_v2_reader`. The conformance set
  grows from 22 to 27 fixtures; the ARM judge, the pipe test and the Python tests take them from the manifest.
- **Decoder variant per min match** (b000c99): levels with min match 16 / 12 take the loop of 9f8a4ab (one bound check
  per token), 8 / 5 the guarded runs of 0d3a065 (k tokens without a check) - the faster of the two on ace-core per
  level (`results/fast-bench-2026-10-27-*.md`, `results/fast3-lzbench-2026-10-28.log`).
- **`ACEAPEX_BS` for the fast profile** (0c56026): the block size from `ACEAPEX_BS` in tuning builds (the CLI and the
  repository's tools), 4096..2^20 bytes; the library default stays 1 MiB.
- `aceapex_compress_bound` also covers the fast profile's worst case (below 1.02 n + table; the default bound stays the larger).
- Research record of the probe that led here (branch fast-probe, 25-27.10): `research/fastblk/` (F1 steps, the fair
  harness, D1 in lzbench, the safe decoder's fuzz, prior art against misa77 0.6.0), `research/v3proto/`,
  `docs/ARCH_V3.md`. The P1/P2 thresholds of ARCH_V3 §4 were not met (§4a); the fast profile is the measured branch.

## v2.3.1 — 2026-10-27

CLI streams stdin/stdout (`--in -`, `--out -`); empty or failed pipe input is an error, never an empty archive.
Format ACEPX2 unchanged; archive bytes unchanged (the library and the encoders are those of 2.3.0).

- **CLI as a pipe**: `c --in -` / `d --in -` (or `/dev/stdin` from a pipe) read the whole of stdin into an in-memory
  file and take the usual path; `c --out -` writes the archive to stdout. Archive bytes unchanged (a piped archive ==
  the archive of the same file). Fix: `cat f | aceapex c --in /dev/stdin` wrote an empty archive with rc 0 (the
  size of a pipe is 0); an empty pipe or a read error is now rc 1 with a message, and a failed write of the archive
  is rc 1 (it was unchecked). Claim `head_cli_stdin` (`scripts/stdin_test.sh`).

## v2.3.0 — 2026-10-26

Format ACEPX2 unchanged; archive bytes unchanged for a given libzstd (every change below is a decoder change;
encoder output byte-identical, checked by the conformance fixtures and the speed gate's pinned archive sizes).

- **GPU library with a C ABI** (`src/aceapex_gpu.h`, `libaceapex_gpu.so.1`, `docs/GPU_API.md`): host plan +
  async decode without allocation or synchronisation, range decode by coordinate, fail-closed status bits,
  `ACEAPEX_GPU_VERIFY_XXH3` (hash of the output on the device), `ACEAPEX_GPU_VALIDATE_ZSTD` (every zstd frame
  through libzstd on the host first: nvCOMP 5.3.0.16 does not return on some corrupt frames, repro in
  `verify/repro/nvcomp_zstd_hang/`). Frozen for 2.3: `plan_create(h, n, uint64_t flags)` (unknown bits ->
  `E_ARGS`), `ACEAPEX_GPU_API_VERSION` 20300 + `aceapex_gpu_version()`; later versions only add.
- **GPU fail-closed**: every kernel loop bounded (step limit -> `STATUS_LIMIT`), varints <= 5 bytes, 64-bit sizes in
  the descriptors; claims `head_gpu_flip_emu`, `head_gpu_zstd_validate`, `head_gpu_abi`.
- **GPU decode faster** (Blackwell, on-device, same archives): T2T open 27.14 -> 19.58 ms (library), chr1 open
  2.83 -> 1.93 ms; H100 library chr1 open 2.120 ms (119.8 GB/s), T2T 19.029 ms (165.9 GB/s), GRCh38 19.587 ms (167.1 GB/s), 9 HPRC assemblies 142.879 ms, all bit-perfect (`results/runpod-2026-10-02-h100-80gb-hbm3-summary-834d5d1.txt`). Steps: rANS refill from a register window (AX_OPEN_SEQ, seq -23 %), exception positions in the
  case-run kernel and the bytes in the bases store (AX_OPEN_EXC), the block's run ends in shared memory
  (AX_OPEN_SHB, T2T unpack -17 %), 16-byte stores (AX_VEC). AX_GPU_TILE (literals of a block built in shared
  memory, no literal stream): in the code, off by default: measured slower (H100 run summary, "tile" pair: chr1 1.143 -> 2.642 ms, T2T 13.223 -> 31.533 ms; Blackwell chr1 library 1.993 -> 3.601 ms).
- **CPU decode** (ace-core, EPYC 4344P 8 cores / 16 threads, median of 5, bit-perfect): T2T open 8 threads
  1.039 -> 0.229 s, all threads 0.955 -> 0.183 s (before = 374e4f0, 2.2.1 + AVX2 rANS); chr1 default 8 threads 0.094 -> 0.026 s; silesia default
  8 threads 0.074 -> 0.038 s. Steps: AVX2 rANS (AX_RANS_SIMD; open profile 1 thread x1.8-x2.4), compressed
  streams read in place, transparent huge pages + parallel prefault, literal tiles in L2 instead of a literal
  stream (AX_LIT_TILE), non-temporal output (AX_NT), default budget = physical cores (all threads >= 1 GiB).
  AVX-512 rANS (AX_RANS_SIMD=512) kept, not default: no gain on Zen 4.
- **Streaming decode (CPU)**: `aceapex_decompress_stream(read cb, write cb, threads, flags)` on the tile path, memory
  O(threads x tile), not O(archive): T2T open 16 threads 14.2 GB/s at 34.9 MB RSS, 1 thread 1.8 GB/s at 7 MB
  (`results/stream-2026-10-02.log`); `ACEAPEX_STREAM_VERIFY` checks XXH3 against the header; CLI `d --out -` / `-c`
  to stdout (archives without the chunked literal layout fall back to the whole-file decoder). Claim `head_stream`.
- **Thread start**: the encoder's two thread_local arrays (8 MiB of TLS, zeroed in every new thread of a process
  linking the library, decode threads included) are heap buffers on first use: T2T open full decode, all threads,
  0.202 -> 0.183 s.
- **GPU outputs larger than the card**: block-range plans `aceapex_gpu_plan_create_blocks(h, n, b0, b1, flags)` +
  `aceapex_gpu_plan_input_window` (ABI additions): streams restricted to the blocks' chunks, temp and output sized
  for the batch; `scripts/gpu_stream.cu` decodes batches sized from the free memory, two in flight (decode / D2H),
  XXH3 on the host. CPU judge: 121 batches through the plan emulator == original; H100: GRCh38 in batches with D2H and host XXH3 1.78 GB/s (`results/runpod-2026-10-02-h100-80gb-hbm3-gpu-946591a.log`).
- open: token chunk 16 KiB by default; region decode CPU p50 -21 % (T2T) / -37 % (chr1), p99 -35 % / -26 %; +452 B on T2T
  (+8 186 B on chr1); full decode unchanged within 2.3 %; old archives decode unchanged (`results/open-tok16-2026-10-02.log`).
- Region decode: the literal chunk table is no longer walked one entry at a time per call (check summed in runs, the
  first chunk's body found by a straight sum, only the region's chunks visited); `aceapex faidx` copies bases in runs.
  T2T 5000-base regions, 1 thread, p50: in process 92 -> 50 us (htslib `faidx_fetch_seq64` 102-104 us), `faidx -r`
  119 -> 71 us per region (samtools -r 103-108 us). Decoder change only (`results/faidx-2026-10-03.log`).
- C99 decoder and Python reader: rANS token chunks through the AVX2 decoder (`ax_rans.h` builds its SIMD paths in C
  too) and the region-table change above; T2T region p50 C99 one-shot 123 -> 49 us, handle 104 -> 42 us, Python
  111 -> 50 us; C99 full decode chr1 open 1 thread 0.313 -> 0.119 s (`results/region-c99-2026-10-03.log`).
- **Literal chunk cap lifted** (65 535 -> 2^30 chunks): a DNA input above ~4 GiB of literals keeps the chunked layout
  and the DNA transform - HPRC x 3 in one file 2 705 974 278 -> 2 140 557 191 B (ratio 3.36 -> 4.24) - and streams.
  Archive bytes change only for such inputs; the 2.2.2 C++ and C99 decoders read them (`results/litcap-2026-10-02.log`).
- **Measurement tools** (no format change; `results/dep-range-2026-10-01.log`, `results/reality-2026-10-02.log`,
  `results/pangenome-2026-10-02.log`): match reach, bits by region class, approximate-repeat estimate, block cost
  and thread tail (`AX_BLOCK_TIMES`, `AX_SCHED_COST`), and the AX_REFSEG pangenome prototype (`scripts/refseg.cpp`,
  its own container). Encoder knobs for them in tuning builds only: `AX_MAXDIST`, `AX_HASH12`; default bytes unchanged.
- **Speed gates**: `make perf-gate` (`results/baseline_ace-core.tsv`, > 5 % slower fails), per-card GPU baselines
  checked in the run's SUMMARY.
- **One GPU run script**: `scripts/gpu_run.sh` (RunPod / Colab / any host; corpus ladder chr1 -> T2T -> GRCh38 ->
  HPRC with checksums; outputs larger than the card in windows, `scripts/gpu_stream.cu`).
- Build: `make ZSTD_SRC=<zstd 1.5.x tree>` links zstd statically (1.5.x: chr1 default 1 thread -16 % against the
  system 1.4.8).

## v2.2.2 — 2026-10-01

DOI: [10.5281/zenodo.23090998](https://doi.org/10.5281/zenodo.23090998)

Archive bytes identical to 2.2.1 (the defaults are untouched; checked by the judge and on silesia/xml).

- **The library no longer reads the environment** (lzbench #336, Przemysław Skibiński). The 16 tuning variables
  (`ACEAPEX_BS`, `ACEAPEX_DUMP`, `AX_ATT`, `AX_ENC`, `AX_HLOG`, `AX_LIT`, `AX_MINL`, `AX_NOFLAT`, `AX_PROFILE`, `AX_SKIP`,
  `AX_TOK`, `FSE_CHUNK`, `LIT_CHUNK`, `LIT_LANES`, `LIT_LANES_DEC`, `LIT_LEVEL`) are read through one `ax_getenv()`
  (`src/ax_env.h`) that returns NULL unless the build defines `ACEAPEX_ENV_TUNING`. The library is built without it
  (lzbench, TurboBench, any program linking it); the CLI (`ACEAPEX_CLI`), the C99 reader CLI `axdec`, the Python reader
  and the repository's tools are built with it. On silesia/xml at level 1, one thread, with lzbench's zstd 1.5.7, five
  settings of these variables gave 724378 / 853990 / 812809 / 734621 / 829935 bytes in 2.2.1 and give 724378 in all five
  now. `LIT_LANES_DEC` no longer starts decode threads when the caller asked for one (strace: 7 clones before, 0 now).
  Claim `head_env_ignored`.

## v2.2.1 — 2026-09-30

DOI: [10.5281/zenodo.23070077](https://doi.org/10.5281/zenodo.23070077)

Archive bytes identical to 2.2.0 (compared on silesia, enwik8 and chr1, levels 1-3, 1 and 8 threads,
default / open / interactive profiles: 54 of 54 byte-identical; fixtures unchanged).

- fixed: the encoder did not keep to its thread budget. With threads=1 its entropy stage still ran the
  three token streams on three threads and the literal lanes on up to the CPU count (lzbench `-I1`:
  146 % CPU; level 3 on silesia 304 MB/s unpinned against 195 MB/s on one core). Now the literal lanes,
  the token streams and the LZ workers share the call's budget, the caller being one of the workers:
  threads=1 starts no thread at all. Claim `head_enc_threads` (24 round-trips at threads=1 over four
  profiles, DNA and text, levels 1-3, compress + decompress + region: 0 threads started). Multi-threaded
  encoding unchanged (silesia -2, 8 threads, 0.77 s against 0.78 s).
- The single-thread compression figures published with 2.2.0 for lzbench (level 1 96.1, level 2 71.6,
  level 3 305 MB/s on silesia) overstated one core for the same reason; on one core they are 86.1 / 66.2 /
  195 MB/s. Decompression was not affected (one thread at threads=1 since 2.1.0).

## v2.2.0 — 2026-09-30

DOI: [10.5281/zenodo.23061934](https://doi.org/10.5281/zenodo.23061934)

Format ACEPX2 unchanged (`version 2`). Archives of the default profile written by 2.2.0 (the l1
encoder included) decode with 2.1.0; archives of the rANS-token and open profiles (ADR-018/019)
need 2.2.0 (2.1.0 does not know chunk entry bit 62 or literal modes 2/3).

Fixed
- fixed: concurrent API calls could return wrong output; affected 2.1.0 (the aceapex copy in
  lzbench 2.4, "1.0.1", is not affected). The block size, the decode error flag and the DNA hint
  were process globals shared by calls running at once (lzbench `-T`, servers). Two threads over
  lzbench's source tree (4569 files): 2.1.0 returned wrong bytes for 22; 1.0.1 (lzbench copy) 0 in
  3 runs; 2.2.0 0. Now per call (thread-local, inherited by the call's worker threads); claim
  `head_api_concurrent` (4 threads, 96 jobs, full and region decode: 0 failures, 29-32 before).
- fixed: the library did not build with MinGW (sysconf, posix_memalign); the CLI stays POSIX (mmap).
- fixed: an empty stream (zeros, tiny inputs) no longer depends on malloc(0) returning non-NULL.

Platforms (release gate, `scripts/cross_matrix.sh`, libzstd 1.5.5 built per target): x86-64, x86-32
(i686), ARM32 (armhf), ARM64 and PPC64LE under qemu-user: 44/44 conformance decodes (C99 + CLI),
chr1 slice fixtures 4/4, chain re-encode == fixture, l1 encode == x86-64 bytes (3 profiles),
api_roundtrip 468/468, api_concurrent 0 failed on each; MinGW x86-64: library, C99 decoder and API
programs build (no Windows runner).

Encoder
- l1 is the default encoder for DNA input (ADR-020): an 8K-slot head table without a chain, window =
  the block, matches >= 32 bytes, literal-run skipping, no offset flattening; the short repeats are
  left to the literal coder. chr1 default 68 127 499 -> 59 429 097 B (-12.77 %), encode 65 -> 444 MB/s
  per thread (ace-core, EPYC 4344P). Text and other input keep the chain matcher; `AX_ENC=l1` /
  `AX_ENC=chain` or API/CLI level 3 choose explicitly. Judge claim `head_l1_dna_default` (5 profiles).
- Match length by 8-byte XOR/ctz: same bytes, chain encode ~10 % faster.

Zstd-free genome path (ADR-018, ADR-019)
- rANS token profile (`AX_TOK=rans`, chunk entry bit 62) and the open profile (`AX_PROFILE=open`:
  tokens rANS, literal chunks mode 2 open DNA pack / mode 3 open plain, spec §3.4): an archive without
  a single zstd frame. Read by the C++, C99, Python and GPU decoders; the GPU tool decodes it without
  any nvCOMP call (k_rans, k_open_seq/cse/exc). The open profile is +4.4 % (chr1) / +3.8 % (T2T)
  larger than the zstd profile with the same encoder: the price of no zstd.
- Open profile CPU decode: bases unpacked by table; 16 KiB region on chr1 (C99, 64 KiB literal
  chunks) 189 -> 157 us; the persistent region handle of 2.1.0 reads every profile.
- C++ reader hardening: literal chunk table validated against the stream, DNA pack (mode 1) framing
  checked, reserved literal flags rejected, varint shift bounded (fuzzing, 3000 runs, 0 crashes).

GPU tool (`aceapex_gpu.cu`, measurement harness, not a library yet)
- `--pipeline=auto`: the copy of batch k+1 under the decode of batch k when the estimated H2D is at
  least half the on-device time and there are >= 2 batches of >= 64 MB; else sequential.
- RTX PRO 6000 Blackwell Server Edition, Colab, 27b61b1, 16 KiB blocks / 64 KiB literal chunks,
  median of 3, every row bit-perfect (FNV of the GPU output == original), libzstd 1.5.5:

  | corpus | profile | bytes | on-device ms | GB/s | with H2D ms |
  |---|---|---|---|---|---|
  | chr1 | zstd | 60 442 704 | 3.501 | 72.5 | 4.547 |
  | chr1 | open | 63 083 287 | 2.826 | 89.9 | 3.919 |
  | T2T | zstd | 822 393 156 | 35.542 | 88.8 | 49.759 |
  | T2T | open | 853 264 869 | 27.135 | 116.3 | 31.063 (pipeline, 101.6 GB/s) |

  Before l1 (same GPU): chr1 zstd 69 410 925 B / 5.18 ms, open 67 975 888 B / 3.68 ms; T2T open
  887 641 942 B / 26.66 ms.
- Open profile on five GPUs (chr1, before l1): T4 20.51, L4 10.14, A100-40GB 6.17, A100-80GB 6.09,
  Blackwell 3.69 ms on-device (README, results/gpu-open-table.md).

Closed by measurement (kept out of the default path; numbers in ROADMAP "Не делать")
- Two-pass CPU block decode (ops list, then copies): 20-28 % slower on one thread.
- Match-source prefetch ring in the CPU decoder: 9-26 % slower at every depth 2-16.
- One GPU kernel for the seq piece and the base expansion: +49 % (chr1), +46 % (T2T).
- dense-open (order-1 literals) as a format mode: after l1 -0.36 % (chr1) / -2.18 % (T2T) bytes; the
  measurement code (components/rans1_seg.c, k_r2) stays.

## v2.1.0 — 2026-09-29

Format ACEPX2 (`version 2` in the header), specified in `docs/FORMAT_ACEPX2.md`. Archives
written by any 2.x build decode with this release; archives from before 2026-09-19
without the chunk field need `FSE_CHUNK` at decode time (spec §3.1, LEGACY).

Format and decoders
- Normative specification v1 of the container, block tokens, the four streams, the
  literal layouts (legacy 4-part, chunked, tagged: zstd or DNA pack), regions,
  fail-closed rules and versioning. Conformance set of 14 seeded archives with
  sha256 manifest (`verify/fixtures/conf`, `scripts/make_fixtures.py`).
- FSE streams are self-describing: chunk size in bits 48..62 of the first word (since
  2026-09-19); an empty input is a valid archive of one 68-byte header (ADR-011).
- Second decoder: `c/aceapex_decode.c`, C99, libzstd only, same names and error codes
  as `aceapex.h`; stateless calls plus a persistent handle (`aceapex_dec_open/region/
  ranges/close`) with per-stream `ZSTD_DCtx` and a 4-chunk cache (ADR-009, ADR-012).
  Fuzzed 2400 runs under ASan/UBSan; gcc/clang `-Wall -Wextra -pedantic` clean; block
  table read with byte copies (4-byte aligned header, ARM-safe).
- Cross-version fixtures: a 4 MiB chr1 slice encoded on libzstd 1.4.8 and 1.5.5 decodes
  on either, and the encoder reproduces the fixture bytes on the same libzstd line
  (ADR-008). Archive bytes do not depend on thread count or CPU architecture
  (x86-64 == aarch64 == armv7).

Platforms and bindings
- ARM: `scripts/arm_test.sh` cross-builds both decoders and the CLI for aarch64 and
  armv7 and runs every fixture under qemu-user; CI job `arm`.
- Python package `python/` (`pip install ./python`): `aceapex.open(path).read /
  ranges / decompress` over the C decoder; `aceapex.torch` datasets (`Windows`,
  `RandomWindows`, `TiledWindows`) that decode each block once per batch and survive
  `DataLoader` workers. Region read through Python: 135 us (64 MB DNA archive, 16 KiB).
- GPU: `aceapex_gpu.cu` decodes an archive as written in one process (nvCOMP batched zstd
  into the stream buffers, DNA unpack kernels, v7-RA match kernel; parser width probed
  at run time). Tesla T4, chr1: 27.8 ms on device, 33.4 ms with host-to-device.
  `gpu_zstd_batch.cu` is the entropy-layer harness. Requires nvCOMP 5.x (closed
  source); the CPU-entropy path (`aceapex_cuda` in lzbench) stays fully open.

Judge
- `make test` runs the HEAD judge without a corpus (fixtures only) and with one;
  claims are pass / fail / declared / skipped, never silently green. Fixed on foreign
  hosts this month: missing corpus reported as fail, symlinked corpus, `.gitignore`
  swallowing fixtures and the Python package.

Measured on ace-core (AMD EPYC 4344P, libzstd 1.4.8) unless stated: encode chr1
8 threads 0.94 s (270 MB/s, RSS 0.87 GB); C decoder full decode of a 64 MB DNA archive 0.245 s (261 MB/s).

## v1.0.1 — 2026-07-30 (lzbench line)

Format 1 as integrated in lzbench 2.3/2.4 (`lz/aceapex`): no DNA transform, no chunked
literals. Fixes landed upstream: threads passed to decompress, alignment-safe loads
(32-bit ARM), four small-input bugs, 64-bit hash positions, inputs < 768 bytes,
double-free on empty streams (Mark Zhuang). Superseded by 2.1.0 for new integrations.

## v1.0.0 — 2026-05-18

First release: parallel block LZ77 with absolute back-references, wall-clock timing,
lzbench 2.3 integration (PR #276).
