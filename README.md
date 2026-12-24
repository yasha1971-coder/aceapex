# ACEAPEX

**Map of the project — every claim with its source, where it loses, the seven papers:** https://yasha1971-coder.github.io/aceapex/map/

**A block-parallel LZ77 codec: match search never leaves its block, so any region of the original decodes from its own
blocks — on the CPU or on the GPU — without touching the rest of the file.**

| Measured (released code) | ACEAPEX v2 / 12 | BGZF / 3 | Zstd-seekable / 3 | nvCOMP Zstd | Receipt |
|---|---:|---:|---:|---:|---|
| chr1.fa stored, % of input | 23.397 | 31.716 | 31.777 | 31.551 | [HW-TRUNK-GPU-1](https://github.com/yasha1971-coder/hw-apex-bench/blob/48397711738966e4cd7bea977ee8d6095a5eaac2/evidence/hw-trunk-gpu-1/RESULTS.md) |
| clean.fastq stored, % of input | 25.012 | 27.443 | 25.982 | 26.887 | [HW-TRUNK-GPU-1](https://github.com/yasha1971-coder/hw-apex-bench/blob/48397711738966e4cd7bea977ee8d6095a5eaac2/evidence/hw-trunk-gpu-1/RESULTS.md) |
| one archive (one SHA-256) decoded byte for byte on the CPU and on an H100 | yes (both corpora) | — | — | — | [HW-TRUNK-GPU-1](https://github.com/yasha1971-coder/hw-apex-bench/blob/48397711738966e4cd7bea977ee8d6095a5eaac2/evidence/hw-trunk-gpu-1/RESULTS.md) |

*ACEAPEX 2.9.2 `e2cb046` (2.9.3 writes the same bytes; 2.10.0 adds the zstd frame checksums, chr1 level 12 +0.096 %), default v2 level 12, one encoder thread; AMD EPYC 4344P (ace-core) and
NVIDIA H100 80GB; chr1.fa 253,935,557 B (sha256 04ee6db2…), clean.fastq 1,339,040,170 B (sha256 4904f539…); stored bytes
include the required indexes; full decode and 4/64 KiB section timings of every codec are in the receipt.*

| Measured (2.11.0 package) | ACEAPEX `--profile fastq` | ACEAPEX v2 / 12 | Zstd-seekable / 3, 64 KiB | Zstd-seekable / 3, 32 KiB | Receipt |
|---|---:|---:|---:|---:|---|
| ERR194147 1 GB stored, % of input | 21.40 | 24.83 | 25.81 | 26.46 | [fastq_211](docs/research/fastq_211/RESULTS.md) |
| ERR194147 4 KiB read p50, µs | 24.19 | — | 33.95 | 18.48 | [fastq_211](docs/research/fastq_211/RESULTS.md) |
| SRR19746232 1 GiB stored, % of input | 47.31 | 50.99 | 51.13 | 51.39 | [fastq_211](docs/research/fastq_211/RESULTS.md) |
| SRR19746232 4 KiB read p50, µs | 32.12 | — | 43.28 | 24.46 | [fastq_211](docs/research/fastq_211/RESULTS.md) |

*FASTQ profile = header version 6 (2.11.0); the GPU library does not read it. AMD EPYC 4344P (ace-core), 1 thread, archive
opened once, 1000 random 4 KiB reads, each compared with the original; static zstd 1.6.0; inputs, sha256 and commands in the
receipt.*

Region-access modes `--ra` (CPU) and `--ra-gpu` (GPU), new in 2.10.0: results in [hw-apex-bench](https://github.com/yasha1971-coder/hw-apex-bench/blob/5b32aef93371f9704936ccff1d7668634ec5bed6/evidence/hw-trunk-gpu-2/RA_RESULTS.md).

```bash
V=2.13.0   # Linux x86-64 release package: a static binary (set by scripts/readme_version.sh from src/aceapex.h)
curl -LO https://github.com/yasha1971-coder/aceapex/releases/download/v$V/aceapex-$V-linux-x86_64.tar.gz
tar xzf aceapex-$V-linux-x86_64.tar.gz && cd aceapex-$V-linux-x86_64 && sha256sum -c SHA256SUMS
./aceapex c --in chr1.fa --out chr1.aet                                     # compress
./aceapex r --in chr1.aet --out part.fa --region 100000000 1000000          # 1 MB from offset 100 000 000, nothing else decoded
```

GPU: the open profile decodes on the device with no external GPU library; the default profile takes nvCOMP's zstd
(proprietary) for its entropy stage. Measured against bgzip and zstd-seekable on the same operations:
[hw-apex-bench](https://yasha1971-coder.github.io/hw-apex-bench/).

[![CI](https://github.com/yasha1971-coder/aceapex/actions/workflows/ci.yml/badge.svg)](https://github.com/yasha1971-coder/aceapex/actions/workflows/ci.yml)
[![lzbench](https://img.shields.io/badge/lzbench-2.4-blue.svg)](https://github.com/inikep/lzbench/releases/tag/v2.4)
[![License: MIT](https://img.shields.io/badge/License-MIT-green.svg)](LICENSE)
[![papers](https://img.shields.io/badge/papers-arXiv%20%C2%B7%20Zenodo-b31b1b.svg)](#papers)
[![DOI](https://zenodo.org/badge/DOI/10.5281/zenodo.20440964.svg)](https://doi.org/10.5281/zenodo.20440964)
[![OpenSSF Best Practices](https://www.bestpractices.dev/projects/16356/badge)](https://www.bestpractices.dev/projects/16356)

![ACEAPEX passport: 197 GB/s range-decode on T2T, +18.5% denser than nvCOMP zstd, 4/4 streams NVIDIA-decodable, 0.3-0.4 ms per 16 KiB block](docs/aceapex_passport.png)

*Historical card: pod run 2026-09-27, commit a833414 (before v2.1.0), NVIDIA H100 80GB HBM3 (RunPod), libzstd 1.4.8
([results/pod-2026-09-27.json](results/pod-2026-09-27.json)); not re-measured on 2.6.3. T2T = the human genome assembly
T2T-CHM13 (3.16 GB FASTA); "4/4 streams NVIDIA-decodable" = the four entropy streams of the default profile (tokens,
literals, offsets, lengths) decode with nvCOMP's zstd on the GPU.*

**Every number on that card has a judge. One command runs them all:**

    make test && ./verify.sh

Judges the contract, 200 random regions and all 6 paper tags from a clean environment;
writes `results/<tag>.json` with provenance (host, cores, libzstd, compiler) and prints
pass / fail / known-deviation per claim. GPU claims need an H100 + nvCOMP 5.3;
without one they are marked `skipped-gpu`, never `pass`.
Encode is CPU-only, one pass: chr1 (human chromosome 1, FASTA, 254 MB) in 0.94 s on 8 threads = 270 MB/s, peak RSS 0.87 GB; archive bytes do not depend on thread count (test host ace-core: AMD EPYC 4344P, libzstd 1.4.8).
Consumer-class GPU: Tesla T4 (Colab, CUDA 12.8, libzstd 1.5.5) decodes chr1 at 25.9 GB/s, bit-perfect, 7-run median; make test there: 21 pass / 0 fail. Log: [results/colab-t4-2026-09-28.log](results/colab-t4-2026-09-28.log).
The full GPU path decodes the archive as written in one process: nvCOMP's zstd, two unpack kernels and the match kernel (its thread-group size G picked by a short probe run). On the T4 chr1 decodes in 27.8 ms on the device (9.1 GB/s) and in 33.4 ms with the host-to-device copy (7.6 GB/s), bit-perfect; harness `aceapex_gpu.cu`.
Pod-day record: [`results/pod-2026-09-27.json`](results/pod-2026-09-27.json) (31 claims), raw log, [decisions](docs/DECISIONS.md).
Details: [Verify every published number](#verify-every-published-number).

**Embedding.** A standalone C99 decoder is [`c/aceapex_decode.c`](c/aceapex_decode.c) (515 lines; the fast-profile
reader is `c/ax_fast.h`): libzstd the only dependency, region and batch API with the names of [`src/aceapex.h`](src/aceapex.h);
`make axdec libaceapex_decode.so`. It reads the default and fast profiles (header versions 2 and 3); CM and BWT archives
(versions 4 and 5) need the C++ library.
The format is specified in [`docs/FORMAT_ACEPX2.md`](docs/FORMAT_ACEPX2.md) and pinned by the conformance fixtures in
[`verify/fixtures/`](verify/fixtures/) (14 archives + cross-libzstd + empty), which `make test` judges for both decoders.
Python: `pip install ./python` (needs libzstd-dev), then `aceapex.open("x.aet").read(offset, length)` or `.ranges([...])`.
GPU: [`aceapex_gpu.cu`](aceapex_gpu.cu) reads the same archive on the device through nvCOMP's zstd, two unpack kernels and the match kernel.

## What this is

ACEAPEX is a research-grade LZ77 codec built around one design decision: **match search never leaves the current block**. That makes every block self-contained and independently decodable, which unlocks parallel decode on CPU and GPU and **position-invariant random access** — decoding an arbitrary region without decompressing the whole file. Inside a block, the encoder additionally redirects explicit references to their earlier originating position where the substitution validates byte for byte, shortening dependency chains; the rest is resolved by the decoder.

It is not the densest compressor (see [Honest Status](#honest-status)). Its edge is **decode speed, region seek, and GPU residency** — useful when large static datasets are read far more often than written: genomic archives, columnar stores, GPU data-loading pipelines.

---

## Core Idea

Standard LZ77 codecs face a tradeoff:

- Global context gives better ratio but forces sequential decode
- Independent blocks enable parallel decode but lose ratio

ACEAPEX takes the second branch and works on the price of it:

- **Encode:** match search is confined to the block, so a block never references outside itself; where it can be validated byte for byte, an explicit reference is additionally **redirected to the earlier originating position**, shortening the dependency chain inside the block
- **Decode:** block-parallel reconstruction — each block is self-contained and independently decodable

Two separate mechanisms, not one. Confining the search is what removes cross-block dependency and makes a block independently decodable; flattening only shortens dependency chains inside a block, and what remains is handled by the decoder — by wavefront ordering, or in closed form where a match is a periodic fill. The price is paid in ratio, and we state it: under an equal 16 KB independent-block constraint the match layer recovers about three quarters of what blocking costs (see [CLAIMS.md](docs/research/CLAIMS.md)).

---

## Known limitations

- The raw API (`aceapex_decompress`, `_mt`, region, ranges) does not check the content of what it decodes; for
  untrusted archives use a checked path - see [Integrity](#integrity).
- Region and range reads are not fuzzed yet; the streaming decoder on default levels 13-14 (3-4 before 2.8.0) of
  non-DNA input holds about half of the literal stream in memory.
- Vulnerabilities fixed in 2.6.4 - 2.6.7 and who was affected: [SECURITY.md](SECURITY.md#fixed-in-earlier-releases).

Nine axes against bgzip and zstd-seekable, every answer verified byte for byte, in
[hw-apex-bench](https://yasha1971-coder.github.io/hw-apex-bench/). ACEAPEX does not lead every column there, and the
ones it loses are printed as they came out.

**Every published claim is answered with a number and a way to check it — see [CLAIMS.md](docs/research/CLAIMS.md).**

```bash
git clone https://github.com/yasha1971-coder/aceapex.git && cd aceapex
sudo apt-get install -y libzstd-dev g++
g++ -O3 -march=native -funroll-loops -std=c++17 -DACEAPEX_CLI \
    -o aceapex src/aceapex_api.cpp -lpthread -lzstd                    # or: make
./aceapex c --in myfile --out myfile.aet --threads 8
```

---

## Fast profile (2.6.3)

The same container, every block independent, no entropy stage: a fixed-width token stream the decoder runs without
per-token branching on lengths. One archive for the C++ library, the C99 decoder and the Python package; regions,
ranges and the streaming decode work as in the default profile. Levels 1–8 of `aceapex_compress` since 2.8.0 (11–18
until 2.7.x; `--level 1..8` or `--profile fast --level 1..8` in the CLI): minimum match 16 / 12 / 8 / 5 (level 1: a sparse-probe parse, ~480 MB/s per core; 2-4: greedy-lazy), then the
same four with an optimal parse. A larger minimum match is fewer tokens, a faster decode and a lower ratio.
Specification: [docs/FORMAT_FAST.md](docs/FORMAT_FAST.md).
Level 26 (2.12.0) is level 9's parse with absolute sources and the XXH3-64 of every block, header version 8: region reads of it
are checked. Releases up to 2.11 and the GPU library refuse it.

```bash
./aceapex c --in silesia.tar --out silesia.axf --profile fast --level 1      # = --level 1 (2.8.0)
./aceapex d --in silesia.axf --out silesia.tar                               # the version is in the header
```

What is checked for this decoder: corrupted archives under ASan/UBSan (`scripts/fast_fuzz.cpp` in `make test`,
ClusterFuzzLite in CI) for `aceapex_decompress`, `_mt` and `_stream`, and out-of-memory handling on every entry point
of the C++ library (claim `head_alloc_fail`, 2.6.3). Not yet checked: region / ranges and the C99 and Python decoders —
see [Known limitations](#known-limitations). There is no second, looser decoder. Research numbers
of the same layout before the release (ace-core EPYC 4344P, lzbench's single-thread method, silesia.tar, median of 7;
`research/fastblk/d1-lzbench-2026-10-26.md`): min match 16 at 61.3 % decodes 11 523 MB/s against zxc 0.15.0 -1
at 61.7 % and 10 634 MB/s in the same binary; min match 12 at 54.1 %, 11 237 MB/s. The release decoder is measured
on the same host in `release/v2.4.0.md`.

What it does not have: the DNA transform (use the default profile for genomes), the GPU path (2.4.0 reads version 3
on the CPU only), `aceapex_decode_streams`.

## CM profile (2.7.0)

The same container, every block independent (8 MiB blocks, each coded with a fresh model), a context-mixing model with a
binary arithmetic coder. Library level 21
(`--profile cm` in the CLI) writes model 3, a frozen snapshot of the CM core of xqbpb (core0 rev 66, MIT, the same owner);
level 23 (`--profile cm --level 2`) writes model 4, a smaller build of the same core. Models 1 (2.7.x) and 2 (2.8.0) stay
readable: a later model gets a new version number and readers keep every model they shipped.
Specification: [docs/FORMAT_CM.md](docs/FORMAT_CM.md); design and gates: [docs/CM-1.md](docs/CM-1.md).

```bash
./aceapex c --in file --out file.aet --profile cm     # = --level 21
./aceapex d --in file.aet --out file                  # the version is in the header
```

Memory is announced in the header and checked before anything is allocated: the model state (model 3: 150.4 MiB, model 4:
46.4 MiB) and the block buffers of the largest block; the default limit is 176 MiB per decoding thread (`ACEAPEX_CM_MEM_LIMIT`). The
C++ library and the CLI read and write version 4; the C99 decoder, the Python package and the GPU library refuse it with
`ACEAPEX_ERR_DATA` in 2.7.0. Archive bytes are the same on x86-64, aarch64, armv7 and macOS 15 (CI).

Measured on the 2.7.0 release package (AMD EPYC 4344P, every run byte-checked, 2 runs): silesia.tar 211 947 520 B →
44 379 278 B (20.94 %), compression 2.47 MB/s and decompression 23.1–23.9 MB/s on 16 threads, decompression 4.0–4.3 MB/s
on 1 thread. On 13 pieces of mixed data (92 097 318 B), 1 thread: 20.49 %, compression 0.43 MB/s, decompression 4.62 MB/s.
For scale on the same machine, zstd 22 writes 52 288 827 B (24.67 %) on silesia.tar (size only; its speed was not measured in this run).

## BWT profile (2.8.0)

The same container again (header version 5), every block of 8 MiB independent: a Burrows-Wheeler transform (libsais)
after an optional filter (E8/E9, dictionary), then one of two entropy coders (V3, QFCdf) - the encoder keeps the smaller
frame, or stores the block when that is smaller. Library level 22 (`--profile bwt` in the CLI). Specification:
[docs/FORMAT_BWT.md](docs/FORMAT_BWT.md).

```bash
./aceapex c --in file --out file.aet --profile bwt    # = --level 22
./aceapex d --in file.aet --out file
```

The header and the block table carry CRC32C checksums, each block stores the CRC32C of its original bytes, and the
memory a block decoder needs is declared in the header and checked before anything is allocated (80 MiB per decoding thread, `ACEAPEX_BWT_MEM_LIMIT`). It is
built with `AX_BWT` (the Makefile, CMake option `ACEAPEX_BWT`, the release package); a library built without it, the C99
decoder, the Python package and the GPU library refuse version 5 with `ACEAPEX_ERR_DATA`. libsais (Apache-2.0 WITH
LLVM-exception) is vendored in `third_party/libsais`; see NOTICE.

Since 2.12.0 level 22 cuts a tar at the ends of its records, up to 64 MiB per block, and writes header version 7 for it (other
inputs: version 5, the same bytes as before). Releases up to 2.11, the C99 decoder, the Python package and the GPU library
refuse version 7. A 64 MiB block needs up to about 640 MiB per decoding thread (`ACEAPEX_BWT7_MEM_LIMIT`).

## DENSE profile (2.13.0)

Header version 9, blocks of 16 MiB: an LZ stream of byte-aligned commands from a fixed table, in Huffman or raw streams, after an
optional filter (E8/E9, byte delta). Denser than the default profile and decoded faster than it on one thread; compression is slow.
Library level 27 (`--profile dense` in the CLI). Specification: [docs/FORMAT_DENSE.md](docs/FORMAT_DENSE.md).

```bash
./aceapex c --in file --out file.aet --profile dense    # = --level 27
./aceapex d --in file.aet --out file
```

Every read, a region or the plain functions included, checks an XXH3-64 digest of every block it decodes. Built with `AX_BWT` like the BWT
profile (it needs libsais). Releases up to 2.12, a library built without `AX_BWT`, the C99 decoder, the Python package and the GPU library
refuse version 9.

---

## lzbench 2.3 / 2.4

ACEAPEX (CPU) and `aceapex_cuda` (GPU) are included in the [official lzbench 2.3 release](https://github.com/inikep/lzbench/releases/tag/v2.3) and carried as `aceapex 1.0.1` in [lzbench 2.4](https://github.com/inikep/lzbench/releases/tag/v2.4) (format 1 line; this repository is format 2, see CHANGELOG.md); lzbench's maintainer builds and runs it in those releases. GPU decoders for LZ77-family formats have been in lzbench since nvcomp's LZ4 and GDeflate; what `aceapex_cuda` adds is a GPU decode path for a format with absolute offsets and position-invariant random access.

ACEAPEX is also part of [TurboBench](https://github.com/powturbo/TurboBench) since v2.2.1 ([PR #57](https://github.com/powturbo/TurboBench/pull/57)).

---

## Benchmarks

### CPU

The CPU table previously shown here (lzbench 2.3, `aceapex 1.0.1`, format 1) is out of date and was moved to
[docs/history/cpu-lzbench-2.3.md](docs/history/cpu-lzbench-2.3.md). Corrected 2026-11-21: its "3.65x faster than
zstd -3" compared ACEAPEX `-T8` with one zstd thread; there is no same-thread comparison for the current version, so
the claim is withdrawn. Numbers of the current version are in [TurboBench](https://github.com/powturbo/TurboBench/blob/master/benchmark.md)
(daily build of this repository's `main`) and [lzbench](https://github.com/inikep/lzbench); this README gives no CPU
throughput of its own until a fresh measurement with a log on a named CPU and a repeat.

### GPU — open profile on five GPUs (chr1, no zstd, no nvCOMP call)

chr1 (253 935 557 B), open profile with 16 KiB blocks and 64 KiB literal chunks, archive 67 975 888 B
(the matcher before [ADR-020](docs/DECISIONS.md)); `aceapex_gpu`, one process, median of 3-7, every row bit-perfect (FNV of the
GPU output == the original). Logs: `results/colab-2026-09-2*-<gpu>-gpu-open.log`, `results/gpu-open-table.md`.

| GPU | on-device, ms | on-device GB/s | + H2D, ms | H2D GB/s (pinned) |
|---|---|---|---|---|
| Tesla T4 (sm_75) | 20.51 | 12.4 | 25.94 | 12.3 |
| L4 (sm_89) | 10.14 | 25.0 | 15.57 | 12.3 |
| A100-SXM4-40GB (sm_80) | 6.17 | 41.2 | 11.59 | 12.3 |
| A100-SXM4-80GB (sm_80) | 6.09 | 41.7 | — | 12.4 |
| RTX PRO 6000 Blackwell SE (sm_120) | 3.69 | 68.8 | 4.87 | 56.6 |

With the l1 encoder (ADR-020, the DNA default since 2026-09-30) the same profile is 63 083 287 B and decodes
on the Blackwell in 2.82 ms on-device (90.1 GB/s, -23 %); T2T (3.16 GB) 27.13 ms against 26.67 (+1.8 %),
31.1 ms with H2D through the stream pipeline.

**How far from the limit** (the same runs; chr1 unless noted):

| GPU | H2D: measured / link peak | output rate / memory bandwidth | ratio / zstd -19 --long=27 |
|---|---|---|---|
| Tesla T4 | 12.3 / 15.8 GB/s (PCIe 3 x16) = 78 % | 12.4 / 320 GB/s = 3.9 % | |
| L4 | 12.3 / 31.5 (PCIe 4 x16) = 39 % | 25.0 / 300 = 8.3 % | |
| A100-SXM4-40GB | 12.3 / 31.5 = 39 % | 41.2 / 1555 = 2.6 % | |
| A100-SXM4-80GB | 12.4 / 31.5 = 39 % | 41.7 / 2039 = 2.0 % (T2T 60.4 = 3.0 %) | |
| RTX PRO 6000 Blackwell | 56.6 / 63.0 (PCIe 5 x16) = 90 % | 68.8 / 1792 = 3.8 % (l1: 90.1 = 5.0 %) | |
| any (archive bytes) | | | default (l1) 4.273x = 103.6 %; open (l1) 4.025x = 97.6 %; open (before l1) 3.736x = 90.6 % |

H2D on the Colab T4/L4/A100 VMs is the host link of the VM (12.3 GB/s on all three), not the GPU. The
memory column counts only the bytes written (the decoded output), a lower bound of the traffic: decode is
bound by the dependent steps of the match and entropy stages, not by memory bandwidth. Ratio reference:
`zstd -19 --long=27 -T16` on chr1 = 61 597 199 B (4.122x, zstd 1.4.8, ace-core, 54 s; measured 2026-09, not re-measured with zstd 1.5.x); ACEAPEX default
59 429 097 B, open profile 63 083 287 B.

### GPU — Full Device-Resident Pipeline (historical: June 2026, code of Paper 2 / tag v2.0, H100 SXM, 16 KB blocks, nvcomp-accelerated, bit-perfect; GB/s without the host-to-device copy, unlike the + H2D columns above)

| Dataset | Size | GB/s | Ratio |
|---------|------|------|-------|
| ~~FASTQ NA12878 | 1 GB | up to 260 | 11.19~~ | **WITHDRAWN 2026-07-12** |
| FASTQ ERR194147 | 5 GB | 168.9 | 3.31 |
| FASTQ ERR194147 | 50 GB† | 165.7 | 3.99 |

**Correction (2026-07-12):** the 1 GB "NA12878" row above is withdrawn. That local sample had
degenerate quality strings (2 distinct symbols instead of ~40), which inflated its ratio. The
ERR194147 rows are unaffected and were always measured on the real dataset. Re-measured on
ERR194147 (1 GB, md5 9af9ffaa0e15dba938408a711740e101): ratio 3.90 base / 3.97 tuned,
match-phase decode 142.6 / 178.6 GB/s, bit-perfect.

†Range-decode (output size decoupled from VRAM). H2D/D2H excluded from timer: target consumer is GPU-resident.

**Provenance of the two ERR194147 rows:** measured in June 2026 for Paper 2, on the code as it
stood then — before the domain transform, literal chunking and `FSE_CHUNK`. They are a historical
record, not a reading of the current build, and have not been re-measured.

**Two GPU modes:**
- **Mode 1** (nvcomp-free, in lzbench 2.3, ARM-portable): entropy on CPU, match on GPU — ships today, fully open.
- **Mode 2** (nvcomp-accelerated, device-resident): entropy + match both on GPU — performance ceiling, requires proprietary nvcomp.

### Random Access (historical: H100, 5 GB genome, 16 KB blocks, same period as the GPU table above; not re-measured on 2.6.3)

| Operation | Time | Note |
|-----------|------|------|
| Full decode | 29.71 ms | 168 GB/s baseline |
| Seek 1 block (16 KB) | 0.365 ms | point |
| Seek 100 blocks (1.6 MB) | 0.394 ms | region |

Single-block seek is **81× faster** than full decode of the same file. Latency is size-independent — it is dominated by fixed kernel-launch overhead, so seeking 1 block and 100 blocks cost almost the same.

**Against other formats, like for like:** at equal block granularity ACEAPEX reads a single region **1.74–2.57× slower than BGZF**. That comparison, and the eight other axes, are in [hw-apex-bench](https://yasha1971-coder.github.io/hw-apex-bench/). The index is smaller: the read-id-to-block index is **40 MB** against 250 MB for the `.fai` of the same data; both are files on disk, so their sizes compare directly.

> We do not publish a speed ratio against `samtools faidx`. It spawns a process per query while ACEAPEX is a resident library, so such a ratio measures process startup rather than retrieval.

> Boundary: this is read-level access (read id → block), not chr:pos coordinate access. Raw FASTQ precedes alignment; chr:pos belongs to BAM and is future work.

### DietGPU ANS - a candidate entropy stage, not part of ACEAPEX (H100, standalone)

Meta's open DietGPU ANS measured on its own: encode **364.9 GB/s**, decode **592.5 GB/s**, bit-perfect. These are DietGPU's numbers, not ACEAPEX's: it is a candidate open replacement for the proprietary entropy stage, not integrated.

---

## Honest Status

- **Ratio:** ACEAPEX is not best-in-class on ratio. zstd-19 is 1.2–1.55× denser on FASTQ. The position is decode speed + seek + GPU residency at *comparable* ratio, not maximal compression.
- **Mode 2** depends on proprietary nvcomp (closed-source since v2.3). Only Mode 1 is fully open today.
- **Encode** is slow (50 GB at ~340 MB/s) — appropriate for encode-once/decode-many workloads.
- **Seek** is read-level, not chr:pos. Raw FASTQ precedes alignment.

---

## Key Properties

- Bit-perfect (XXH3-64 for CPU paths, FNV for GPU paths)
- Global-analysis encoding with block-local decode representation
- Parallel block decode — scales with cores and GPU warps
- Position-invariant random access — any block decodable independently
- Mode 1: CUDA runtime only, no external GPU libraries, ARM-portable
- C++17, libzstd for entropy (Mode 1)
- MIT-licensed, research-grade

---

## Integrity

Two guarantees, kept apart:

- **The raw API** (`aceapex_decompress`, `aceapex_decompress_mt` - what lzbench calls - and
  `aceapex_decompress_stream`; region / ranges not yet, see [Known limitations](#known-limitations)) gives **memory safety**:
  any input, corrupted or not, returns either the size or an error, and never
  reads or writes outside the buffers it was given (fuzzed under ASan + UBSan on every push, with a negative control).
  Memory safety here means bounds only, not bounded allocation: `aceapex_decompress_stream` can still allocate more
  than the original size justifies for a damaged archive, and on default levels 13-14 (3-4 before 2.8.0) of non-DNA input it holds about half of the
  literal stream; for untrusted archives, limit the memory of the process (see [Known limitations](#known-limitations)). It
  does **not** check the content: it does not hash its output, so a damaged archive can decode to the declared size with
  other bytes.
- **The checked paths** - the CLI `aceapex d`, `aceapex_decompress_ex` with `ACEAPEX_VERIFY_XXH3` (C++ library and C99
  decoder, 2.6.7), `aceapex_decompress_stream` with `ACEAPEX_STREAM_VERIFY`, `Archive.decompress(verify=True)` of the
  Python package and `decompress()` of the aceapex-fast Python binding - compare the XXH3-64 of the output with the
  archive header and report a mismatch (CLI: exit 1; `_ex`: `ACEAPEX_ERR_DATA`, dst not to be used; stream:
  `ACEAPEX_ERR_DATA` after the bytes were handed out). On these paths no damaged archive of the runs below was accepted with other bytes (the 0 column; the raw API column shows what an unchecked read gives).
- **For untrusted data, use a function with the check**: `aceapex_decompress_ex(..., ACEAPEX_VERIFY_XXH3)` or the CLI.
  `aceapex_decompress` / `_mt` stay unchecked (and unchanged, for benchmarks and trusted data); region and range reads
  cannot be checked (the hash covers the whole original).
- `aceapex d --out FILE` decodes into a temporary file next to FILE and renames it to FILE only when the XXH3 matches:
  on a corrupt archive FILE is not created (an existing FILE is left as it was) and the exit status is 1 (claim
  `head_cli_atomic`). `--out -` (stdout) streams as before: the bytes go out first, the exit status is the verdict.
- **Memory against untrusted archives (2.7.1).** A decoder sizes no buffer from a chunk or slice that its stored bytes
  cannot back (claim `head_lz_tiny_alloc`). The declared size of the whole original is the archive's own claim (64 bytes
  of block table can declare 64 MiB): a caller that allocates the output from it should cap it - `aceapex d --max-out
  BYTES`, Python `decompress(max_size=...)`; both refuse before anything is allocated. `ACEAPEX_LZ_MEM_LIMIT=<bytes>[K|M|G]`
  (unset: no limit; read in every build) caps every buffer the version-2 decoders size from archive fields - a stream, a
  chunk, a window, a block - and refuses the archive as corrupt / unsupported above it: chunks of the open literal modes
  decode any length from ~166 bytes (no bound by bytes exists for them).

`scripts/api_fuzz.cpp`, 60 s, all profiles ([results/freeze3-api-fuzz-2026-11-05.txt](results/freeze3-api-fuzz-2026-11-05.txt)):

| profile | mutants | raw API: error / original / **other bytes** | stream + VERIFY: error / original / **other bytes** |
|---|---|---|---|
| default, levels 1-3 | 1 560 | 909 / 290 / **361** | 1 256 / 304 / **0** |
| fast, levels 11-18 | 5 160 | 2 894 / 1 125 / **1 141** | 4 051 / 1 109 / **0** |

The earlier run ([results/freeze2-api-fuzz-2026-11-05.txt](results/freeze2-api-fuzz-2026-11-05.txt)) streamed only
DNA archives of levels 1-3 (2 501 of 2 520 refused before the check); since then the streaming decoder reads the
4-chunk literal layout that the default profile writes for other data. CLI: 200 archives with one flipped bit (levels
1, 2, 3, 11, 14), exit 1 for all of them, none accepted with other bytes
([results/freeze3-cli-verify-2026-11-05.txt](results/freeze3-cli-verify-2026-11-05.txt)).

## Build

**CPU (Mode 1):**
```bash
sudo apt-get install -y libzstd-dev g++
g++ -O3 -march=native -funroll-loops -std=c++17 -DACEAPEX_CLI \
    -o aceapex src/aceapex_api.cpp -lpthread -lzstd                    # or: make
```
macOS / Linux (Homebrew): `brew install yasha1971-coder/aceapex/aceapex` ([tap](https://github.com/yasha1971-coder/homebrew-aceapex)).

**Platforms (2.6.2).** The command-line tool `aceapex` builds on Linux and macOS (POSIX: it maps archives with `mmap`;
macOS is not covered by CI). On Windows it does not build (`aceapex faidx` maps the archive with `mmap`, since 02.10.2026; 2.6.1 is the
same): Windows gets the library (`src/aceapex_api.cpp`, as lzbench and TurboBench build it), checked by the CI job
`windows-msys2` (MSYS2 UCRT64: conformance fixtures and round trips through the API).

**Byte order (2.6.1).** The fast profile (levels 1-8 since 2.8.0, 11-18 before; header version 3) runs on big-endian hosts too and writes the
same archive bytes there (checked under qemu-s390x). The default levels 1-3 (header version 2) support only
little-endian hosts (x86, ARM, RISC-V in their usual modes).

**GPU (aceapex_cuda, Mode 1 — nvcomp-free):**
```bash
nvcc -O3 -std=c++17 -o aceapex_cuda lz/aceapex/cuda/aceapex_cuda_wrapper.cu -lpthread -lzstd
```

---

## Usage

```bash
# Compress
./aceapex c --in myfile --out myfile.aet --threads 8

# Decompress
./aceapex d --in myfile.aet --out myfile_restored

# Benchmark (in-memory)
./aceapex t --in myfile --threads 8

# Fast profile (no entropy stage; library levels 1..8 since 2.8.0)
./aceapex c --in myfile --out myfile.aet --profile fast --level 1
```

The CLI also takes tuning knobs from the environment (`AX_PROFILE=open`, `ACEAPEX_BS`, `LIT_CHUNK`, ... - all 16 in
[docs/ENVIRONMENT.md](docs/ENVIRONMENT.md)). They are read only in builds with `ACEAPEX_ENV_TUNING` (the CLI and the
repository's tools); the library inside lzbench, TurboBench or your program ignores the environment (since 2.2.2).

---

## Reproducing the results

Every claim carries a level — **R** reproducible here, **M** measured but not bit-perfect, **E** estimated — and the script writes one JSON record per claim:

```bash
git clone https://github.com/yasha1971-coder/aceapex.git && cd aceapex
CHR1=/path/chr1.fa ENWIK9=/path/enwik9 ./reproduce_paper5.sh
```

A fresh clone of tag `paper5-v1` on a CPU-only host gives **17 pass, 0 fail, 6 skipped** (3 GPU claims need a CUDA device; 3 are the declared M and E entries). A fresh clone of tag `paper6-v1` gives **32 pass, 0 fail, 9 skipped** on an EPYC 4344P, and **19 pass, 0 fail, 17 skipped** on a four-core GitHub Actions runner — the difference being the GPU and large-corpus claims that runner cannot reach. The recorded run ships as `results.json`.

---

## Documentation

See [BENCHMARK.md](docs/research/BENCHMARK.md) for detailed benchmarks and [TECHNICAL_NOTE.md](docs/research/TECHNICAL_NOTE.md) for design notes.

- Article: [LZ encoder 25 -> 575 MB/s: what broke with the lz4 trick at min distance 64](https://dev.to/yasha1971coder/lz-encoder-25-575-mbs-what-broke-when-i-took-the-lz4-trick-into-a-format-with-min-distance-64-3gig)

---

## Verify every published number

Decisions and their reasons: [docs/DECISIONS.md](docs/DECISIONS.md).

    ./verify.sh            # all paper tags; or ./verify.sh paper6-v1 v4.0

Each paper's tag is checked out into a worktree and judged by a script kept in
`verify/judges/`; `results/<tag>.json` records provenance and one verdict per claim:
`pass`, `fail`, `skipped-no-gpu`, `skipped-no-corpus`, `skipped-no-tool`, `declared`
(measured, no expectation) or `unjudged` (runner not written yet). Skips are verdicts,
never silence. Corpora are read from `$GOLDEN` (default `~/golden`).

## Papers

> ACEAPEX is an ongoing engineering investigation. These papers document specific stages of the project and may be superseded by later ones. Current claims and their reproduction status are maintained in [CLAIMS.md](docs/research/CLAIMS.md) and `results.json`.

| # | Paper | What it establishes |
|---|-------|---------------------|
| 1 | [Parallel LZ77 Decoding via Encode-Time Absolute Offset Resolution](https://arxiv.org/abs/2606.04268) | The format. CPU scaling, GPU wavefront decoder, lzbench 2.3 integration. |
| 2 | [Compressed-Resident Genomics](https://arxiv.org/abs/2606.18900) | Full device-resident GPU pipeline, genomic seek, 50 GB range-decode. |
| 3 | [Unified Position-Invariant Random Access Through Two Compression Layers](https://arxiv.org/abs/2606.24531) | Seek through entropy and match by one coordinate, 0.334 ms, bit-perfect. |
| 4 | [What Governs Decode Throughput in Absolute-Offset GPU LZ77?](https://arxiv.org/abs/2607.18541) | Work granularity, not occupancy, governs throughput; an encode-time min-match-length lever moves ratio and throughput together. |
| 5 | [What Actually Serializes GPU LZ77 Decode](https://arxiv.org/abs/2608.10188) | Parse holds 64–72% of decode, not copy; self-overlap is periodic, giving 2.75–8.42× on the match layer; the last sequential parse element removed for 0.540% of ratio. Corrects Paper 4. |
| 6 | [The Price of Random Access](https://arxiv.org/abs/2609.16731) | Nine axes across four formats: 16 KiB independence costs 1.632% of the archive against 6.57% for seekable zstd. Three structural results, seventeen rejected directions. |
| 7 | [panvram: GPU-resident Random Access to a Human Pangenome Cohort](https://arxiv.org/abs/2610.25149) | 558 HPRC haplotype assemblies resident on one GPU: 16.642 GB of persistent pools by default, 11.634 GB in the compact form; a window-cost model for fixed independent granules and the cohort-scale locality effect. Code in a separate repository: [panvram](https://github.com/yasha1971-coder/panvram). |

Archived code, one deposit per paper:
[Papers 1–3](https://doi.org/10.5281/zenodo.20729380) ·
[Paper 4](https://doi.org/10.5281/zenodo.21316748) ·
[Paper 5](https://doi.org/10.5281/zenodo.21874972) ·
[Paper 6](https://doi.org/10.5281/zenodo.22758786)

Measurement tool and its 435 records: [hw-apex-bench, 10.5281/zenodo.22713364](https://doi.org/10.5281/zenodo.22713364)

## Citation

Software release v2.13.0 (2026-12-24): [10.5281/zenodo.25595291](https://doi.org/10.5281/zenodo.25595291).
v2.12.0 (2026-12-22) has no DOI: as of 2026-12-24 Zenodo has not created a record for it.
The DOIs of earlier releases (v2.2.0 … v2.11.0; v2.9.3 has no Zenodo record) are listed in [CITATION.cff](CITATION.cff).
All versions: concept DOI [10.5281/zenodo.20440964](https://doi.org/10.5281/zenodo.20440964).
Every release with its commit, DOI, Release files (sha256), format profiles, branches and how to roll back: [docs/VERSIONS.md](docs/VERSIONS.md).
Machine-readable metadata: [CITATION.cff](CITATION.cff) (GitHub "Cite this repository"). When a result
comes from a paper, cite the paper (table above).

---

## License

MIT — see [LICENSE](LICENSE).

[![GitHub Sponsors](https://img.shields.io/github/sponsors/yasha1971-coder?style=social)](https://github.com/sponsors/yasha1971-coder)

---

## Acknowledgements

Thanks to [inikep](https://github.com/inikep) for maintaining lzbench and reviewing the integration, tansy for code review, and the [encode.su](https://encode.su) community.
Research conducted in collaboration with Claude (Anthropic) as an AI research assistant.
