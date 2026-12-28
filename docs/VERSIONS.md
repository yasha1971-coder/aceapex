# ACEAPEX — древо версий

Сгенерировано `scripts/versions.py` из git и GitHub API (ref `HEAD`); руками не править — перезапустить скрипт (шаг выпуска, RELEASE-команды).

Concept DOI (все версии): [10.5281/zenodo.20440964](https://doi.org/10.5281/zenodo.20440964).

## 1. Выпуски

| тег | дата | коммит | DOI версии | GitHub Release: файлы (sha256) | что нового (CHANGELOG) |
|---|---|---|---|---|---|
| v2.14.0 | 2026-12-27 | `8d74d7f8c3` | [10.5281/zenodo.25703286](https://doi.org/10.5281/zenodo.25703286) | [v2.14.0](https://github.com/yasha1971-coder/aceapex/releases/tag/v2.14.0): `aceapex-2.14.0-linux-x86_64.tar.gz` 6d249c3ab08cd0eb…; `aceapex-2.14.0-linux-x86_64.tar.gz.sha256` 1ce2bf645044a5ff… | Level 27: the same archive bytes, faster compression (CROWN27-2, variant A). The big arrays of a frame are asked for on 2 MiB pages (Linux; a hint the kernel may refuse),… |
| v2.13.0 | 2026-12-24 | `217bdb986b` | [10.5281/zenodo.25595291](https://doi.org/10.5281/zenodo.25595291) | [v2.13.0](https://github.com/yasha1971-coder/aceapex/releases/tag/v2.13.0): `aceapex-2.13.0-linux-x86_64.tar.gz` 1cbe4dbfff1c5ec5…; `aceapex-2.13.0-linux-x86_64.tar.gz.sha256` 7b43cf0a8744b449… | Level 27 writes header version 9. No release up to 2.12 reads it, nor do the C99 decoder, the Python package and the GPU library: each refuses such an archive with an err… |
| v2.12.0 | 2026-12-22 | `f21532a8ba` | нет в CITATION.cff | [v2.12.0](https://github.com/yasha1971-coder/aceapex/releases/tag/v2.12.0): `aceapex-2.12.0-linux-x86_64.tar.gz` 60978c0a6b5fe86d…; `aceapex-2.12.0-linux-x86_64.tar.gz.sha256` 24c9e97217aca7ef… | Level 22 on a tar archive now writes header version 7. No release up to 2.11 reads it, nor do the C99 decoder, the Python package and the GPU library. Level 22 on any oth… |
| v2.11.0 | 2026-12-20 | `ed8b514f51` | [10.5281/zenodo.25442954](https://doi.org/10.5281/zenodo.25442954) | [v2.11.0](https://github.com/yasha1971-coder/aceapex/releases/tag/v2.11.0): `aceapex-2.11.0-linux-x86_64.tar.gz` 7ace3a9f7c046095…; `aceapex-2.11.0-linux-x86_64.tar.gz.sha256` 74dd0f4698bc2a23… | New: `c --profile fastq` (`aceapex_compress_fastq`) writes version 6; the C++ library and CLI and the C99 decoder (Python) read it, whole and by region. |
| v2.10.0 | 2026-12-19 | `9681b80ba4` | [10.5281/zenodo.25412701](https://doi.org/10.5281/zenodo.25412701) | [v2.10.0](https://github.com/yasha1971-coder/aceapex/releases/tag/v2.10.0): `aceapex-2.10.0-linux-x86_64.tar.gz` 85e8b8aebea0830d…; `aceapex-2.10.0-linux-x86_64.tar.gz.sha256` e5b55728d2fbbc4d… | New: two writer options, `--ra` (CPU region reads) and `--ra-gpu` (GPU region reads); zstd frames carry their content checksum; the GPU library does not hang and does not… |
| v2.9.3 | 2026-12-17 | `be80613352` | нет в CITATION.cff | [v2.9.3](https://github.com/yasha1971-coder/aceapex/releases/tag/v2.9.3): `aceapex-2.9.3-linux-x86_64.tar.gz` 797be6ff5cdbe494…; `aceapex-2.9.3-linux-x86_64.tar.gz.sha256` 14fa7e7322c47181… | The XXH3 check costs less (CHK293 path (a), XXHD-293): on x86-64 (GCC, Clang) the AVX2 kernel of XXH3 is chosen at run time beside the SSE2 one the x86-64-v2 builds compi… |
| v2.9.2 | 2026-12-16 | `e2cb0463c3` | [10.5281/zenodo.25316397](https://doi.org/10.5281/zenodo.25316397) | [v2.9.2](https://github.com/yasha1971-coder/aceapex/releases/tag/v2.9.2): `aceapex-2.9.2-linux-x86_64.tar.gz` 63ac8216f84bf388…; `aceapex-2.9.2-linux-x86_64.tar.gz.sha256` d67390d87c5270ed… | Faster compression, same bytes (code readings GEMINI-CODEREAD-1A/1B/1C checked one by one; TRINITY-WASTE-1): - levels 2-4: the lazy probe's match at `pos + 1` is reused w… |
| v2.9.1 | 2026-12-14 | `b61238deab` | [10.5281/zenodo.25181343](https://doi.org/10.5281/zenodo.25181343) | [v2.9.1](https://github.com/yasha1971-coder/aceapex/releases/tag/v2.9.1): `aceapex-2.9.1-linux-x86_64.tar.gz` 1c15417d3187bc5c…; `aceapex-2.9.1-linux-x86_64.tar.gz.sha256` 3c403095d48cea7a… | Levels 21 and 23: a stride-4 record candidate (A4, TRINITY-CMSIL-2 / A4-EMBED-1): the encoder also tries one record region with stride 4 over the whole block (32-bit word… |
| v2.9.0 | 2026-12-12 | `9b5999cf2a` | [10.5281/zenodo.25133923](https://doi.org/10.5281/zenodo.25133923) | [v2.9.0](https://github.com/yasha1971-coder/aceapex/releases/tag/v2.9.0): `aceapex-2.9.0-linux-x86_64.tar.gz` 3d29fbb45f0c10eb…; `aceapex-2.9.0-linux-x86_64.tar.gz.sha256` 9a12a9fbaa06195c… | Fast level 10 (PARSE-1): level 1 re-parsed - per 1 MiB block the longest earlier match at every position, found from the block's suffix array (libsais, the nearest earlie… |
| v2.8.0 | 2026-12-10 | `d70c5a08ce` | [10.5281/zenodo.25082341](https://doi.org/10.5281/zenodo.25082341) | [v2.8.0](https://github.com/yasha1971-coder/aceapex/releases/tag/v2.8.0): `aceapex-2.8.0-linux-x86_64.tar.gz` 6fd894b59528a23b…; `aceapex-2.8.0-linux-x86_64.tar.gz.sha256` 4c31cc10809f88cd… | Fix (CLI-WRITE-1, since 2.4.0): `aceapex d --out FILE` on a fast-profile archive ignored a failed open, write or close of the output: exit 0 and, when the disk filled up,… |
| v2.7.1 | 2026-12-04 | `c3877ae711` | [10.5281/zenodo.24837040](https://doi.org/10.5281/zenodo.24837040) | [v2.7.1](https://github.com/yasha1971-coder/aceapex/releases/tag/v2.7.1): `aceapex-2.7.1-linux-x86_64.tar.gz` 00094c79b2dcd642…; `aceapex-2.7.1-linux-x86_64.tar.gz.sha256` 57deed76b0a461b3… | LZ-TINY-1: a small damaged archive could make the version-2 decoders (C++ library and CLI, C99, Python) allocate far more memory than its bytes justify, before decoding. … |
| v2.7.0 | 2026-12-01 | `580a4e5f73` | [10.5281/zenodo.24733126](https://doi.org/10.5281/zenodo.24733126) | [v2.7.0](https://github.com/yasha1971-coder/aceapex/releases/tag/v2.7.0): `aceapex-2.7.0-linux-x86_64.tar.gz` 82ee6bc758edfb81…; `aceapex-2.7.0-linux-x86_64.tar.gz.sha256` d3958cd2821d3e8a… | CM profile, header version 4 (CM-1, docs/CM-1.md, docs/FORMAT_CM.md): library level 21, CLI `--profile cm`. A context-mixing model per 8 MiB block (blocks independent: re… |
| v2.6.7 | 2026-12-01 | `1854de224a` | [10.5281/zenodo.24713010](https://doi.org/10.5281/zenodo.24713010) | [v2.6.7](https://github.com/yasha1971-coder/aceapex/releases/tag/v2.6.7): `aceapex-2.6.7-linux-x86_64.tar.gz` 34a07e1f3308d1ac…; `aceapex-2.6.7-linux-x86_64.tar.gz.sha256` 4d5c42cd52734a69… | SPEC-VAL-1: the refusal rules of readers are one list, FORMAT_ACEPX2 8, and the C++ library, the C99 decoder (Python) and the GPU host plan follow it. Changed: an empty a… |
| v2.6.6 | 2026-11-28 | `7556cf341f` | [10.5281/zenodo.24624720](https://doi.org/10.5281/zenodo.24624720) | [v2.6.6](https://github.com/yasha1971-coder/aceapex/releases/tag/v2.6.6): `aceapex-2.6.6-linux-x86_64.tar.gz` cbfb5e730ebae3b8…; `aceapex-2.6.6-linux-x86_64.tar.gz.sha256` 55cfb2e8284e4da2… | CLI streaming: `aceapex d --out -` checks the archive's XXH3 at the end of the stream - by then the bytes have been handed out; a mismatch gives exit code 1 after the out… |
| v2.6.5 | 2026-11-26 | `ce6b6740c7` | [10.5281/zenodo.24554186](https://doi.org/10.5281/zenodo.24554186) | [v2.6.5](https://github.com/yasha1971-coder/aceapex/releases/tag/v2.6.5): `aceapex-2.6.5-linux-x86_64.tar.gz` 5899edaac3ed0615…; `aceapex-2.6.5-linux-x86_64.tar.gz.sha256` f031fe1c28dcfbac… | Regression `verify/repro/zstd_legacy` (claim `head_zstd_legacy_reject`): a v0.7 frame, a v1 + v0.7 frame, a skippable + v1 frame and a valid v1 frame through every C++, C… |
| v2.6.4 | 2026-11-22 | `ef9e6731a3` | [10.5281/zenodo.24444574](https://doi.org/10.5281/zenodo.24444574) | [v2.6.4](https://github.com/yasha1971-coder/aceapex/releases/tag/v2.6.4): `aceapex-2.6.4-linux-x86_64.tar.gz` 787b7cb0d61335b2…; `aceapex-2.6.4-linux-x86_64.tar.gz.sha256` c8eec6cd58032181…; `aceapex-2.6.4-ltcb-decompressor-src.zip` 3729dbaff2440b67…; `aceapex-2.6.4-ltcb-decompressor-src.zip.sha256` dc028f534b707ced… | Block size bound: a version-2 archive with `block_size` above 64 MiB is refused (`ACEAPEX_ERR_DATA`) by the C99 and C++ decoders; encoders never write such blocks (`ACEAP… |
| v2.6.3 | 2026-11-20 | `c3485e98b4` | [10.5281/zenodo.24404788](https://doi.org/10.5281/zenodo.24404788) | [v2.6.3](https://github.com/yasha1971-coder/aceapex/releases/tag/v2.6.3): `aceapex-2.6.3-linux-x86_64.tar.gz` 8e5e33dd7c829a58…; `aceapex-2.6.3-linux-x86_64.tar.gz.sha256` ec9cb08e14e2ea37… | Out of memory: every public function returns `ACEAPEX_ERR_MEMORY` when an allocation fails - `malloc` or `operator new`, on the caller's thread or on a thread the call st… |
| v2.6.2 | 2026-11-14 | `261d996052` | [10.5281/zenodo.24323622](https://doi.org/10.5281/zenodo.24323622) | [v2.6.2](https://github.com/yasha1971-coder/aceapex/releases/tag/v2.6.2): `aceapex-2.6.2-linux-x86_64.tar.gz` c011d1f659c1e73e…; `aceapex-2.6.2-linux-x86_64.tar.gz.sha256` f57d047b7b7670b5… | Platforms: the CLI builds on Linux and macOS only (`aceapex faidx` maps the archive with `mmap`, since 02.10.2026, so 2.6.1 is the same - not a regression). On Windows th… |
| v2.6.1 | 2026-11-03 | `d8debc0884` | [10.5281/zenodo.23930083](https://doi.org/10.5281/zenodo.23930083) | [v2.6.1](https://github.com/yasha1971-coder/aceapex/releases/tag/v2.6.1): `aceapex-2.6.1-linux-x86_64.tar.gz` 34705ace3f5b3e74…; `aceapex-2.6.1-linux-x86_64.tar.gz.sha256` aea15af2dbd80069… | Decoder thread budget: `aceapex_decompress_mt(threads)` has at most `threads` threads alive at once. The match phase spawned `threads` workers while the caller waited, an… |
| v2.6.0 | 2026-10-30 | `e104741894` | [10.5281/zenodo.23804297](https://doi.org/10.5281/zenodo.23804297) | [v2.6.0](https://github.com/yasha1971-coder/aceapex/releases/tag/v2.6.0): `aceapex-2.6.0-linux-x86_64.tar.gz` 1305f91098b4c7e3…; `aceapex-2.6.0-linux-x86_64.tar.gz.sha256` 59882b681f460dd8… | Level 11 with one thread (how lzbench and TurboBench call it) encodes blocks straight into the output buffer; table inserts without branches through a spare slot; the bac… |
| v2.5.0 | 2026-10-28 | `5194bc34e6` | [10.5281/zenodo.23748572](https://doi.org/10.5281/zenodo.23748572) | [v2.5.0](https://github.com/yasha1971-coder/aceapex/releases/tag/v2.5.0): `aceapex-2.5.0-linux-x86_64.tar.gz` 6823b3f2893bfb9d…; `aceapex-2.5.0-linux-x86_64.tar.gz.sha256` 2d24ae19472ebd0c… | The sparse-probe parse (`enc_sparse` in `src/ax_fast_enc.h`): an 8-byte hash key, one slot per hash; probes every 3 bytes and every 2nd position in the table (coprime str… |
| v2.4.2 | 2026-10-28 | `9acba691ad` | [10.5281/zenodo.23725818](https://doi.org/10.5281/zenodo.23725818) | [v2.4.2](https://github.com/yasha1971-coder/aceapex/releases/tag/v2.4.2): `aceapex-2.4.2-linux-x86_64.tar.gz` 14c08159d7a9d60b…; `aceapex-2.4.2-linux-x86_64.tar.gz.sha256` 4848208909c14f34… | gcc 9 and 10 (lzbench #355; also MinGW-w64 built on gcc 10): `ax_rans.h` used `_mm256_cvtsi256_si32`, an intrinsic those compilers do not have; now `_mm_cvtsi128_si32(_mm… |
| v2.4.1 | 2026-10-28 | `8f73a104b3` | нет в CITATION.cff | нет Release | The CLI's streaming paths (`d --out -`, `faidx` index build) read the archive with `pread`, which MinGW does not have; since 2.3.0 the library did not compile there, also… |
| v2.4.0 | 2026-10-28 | `d6c504e993` | [10.5281/zenodo.23717659](https://doi.org/10.5281/zenodo.23717659) | [v2.4.0](https://github.com/yasha1971-coder/aceapex/releases/tag/v2.4.0): `aceapex-2.4.0-linux-x86_64.tar.gz` f2e6810612dd6dcc…; `aceapex-2.4.0-linux-x86_64.tar.gz.sha256` 86783aad86fc12c1… | Levels 11..18 of `aceapex_compress` (CLI `--level 11..18` or `--profile fast --level 1..8`): minimum match 16 / 12 / 8 / 5 with a greedy-lazy parse (11-14), the same four… |
| v2.3.1 | 2026-10-27 | `30b68833a7` | [10.5281/zenodo.23696587](https://doi.org/10.5281/zenodo.23696587) | [v2.3.1](https://github.com/yasha1971-coder/aceapex/releases/tag/v2.3.1): `aceapex-2.3.1-linux-x86_64.tar.gz` 0afc6d6d977b4f86…; `aceapex-2.3.1-linux-x86_64.tar.gz.sha256` a4cd04dc10703a5b… | CLI as a pipe: `c --in -` / `d --in -` (or `/dev/stdin` from a pipe) read the whole of stdin into an in-memory file and take the usual path; `c --out -` writes the archiv… |
| v2.3.0 | 2026-10-27 | `b948923412` | нет в CITATION.cff | нет Release | GPU library with a C ABI (`src/aceapex_gpu.h`, `libaceapex_gpu.so.1`, `docs/GPU_API.md`): host plan + async decode without allocation or synchronisation, range decode by … |
| v2.2.2 | 2026-10-01 | `911bbdfe63` | [10.5281/zenodo.23090998](https://doi.org/10.5281/zenodo.23090998) | [v2.2.2](https://github.com/yasha1971-coder/aceapex/releases/tag/v2.2.2): Release без файлов | The library no longer reads the environment (lzbench #336, Przemysław Skibiński). The 16 tuning variables (`ACEAPEX_BS`, `ACEAPEX_DUMP`, `AX_ATT`, `AX_ENC`, `AX_HLOG`, `A… |
| v2.2.1 | 2026-09-30 | `07e2ecc5ce` | [10.5281/zenodo.23070077](https://doi.org/10.5281/zenodo.23070077) | [v2.2.1](https://github.com/yasha1971-coder/aceapex/releases/tag/v2.2.1): Release без файлов | fixed: the encoder did not keep to its thread budget. With threads=1 its entropy stage still ran the three token streams on three threads and the literal lanes on up to t… |
| v2.2.0 | 2026-09-30 | `0a143cd64b` | [10.5281/zenodo.23061934](https://doi.org/10.5281/zenodo.23061934) | [v2.2.0](https://github.com/yasha1971-coder/aceapex/releases/tag/v2.2.0): Release без файлов | fixed: concurrent API calls could return wrong output; affected 2.1.0 (the aceapex copy in lzbench 2.4, "1.0.1", is not affected). The block size, the decode error flag a… |
| v2.1.0 | 2026-09-29 | `50723533be` | нет в CITATION.cff | [v2.1.0](https://github.com/yasha1971-coder/aceapex/releases/tag/v2.1.0): Release без файлов | Normative specification v1 of the container, block tokens, the four streams, the literal layouts (legacy 4-part, chunked, tagged: zstd or DNA pack), regions, fail-closed … |
| v1.0.0-beta | 2026-04-03 | `8cb175b974` | нет в CITATION.cff | [v1.0.0-beta](https://github.com/yasha1971-coder/aceapex/releases/tag/v1.0.0-beta): `aceapex-linux-x64` 640437781d96767a…; `aceapex-windows-x64.exe` 94528e51e0a93b10… | нет раздела в CHANGELOG |
| v1.0.0 | 2026-04-24 | `4f7cc0b115` | нет в CITATION.cff | [v1.0.0](https://github.com/yasha1971-coder/aceapex/releases/tag/v1.0.0): `aceapex-linux-x64` b00e1150a3ebf292… | нет раздела в CHANGELOG |

### Теги статей и публикаций (ADR-013: `vN.0`, `paperN-v1` — заморожены, это не выпуски программы)

| тег | дата | коммит | GitHub Release |
|---|---|---|---|
| v1.0-defensive-pub | 2026-05-29 | `10477b136e` | [v1.0-defensive-pub](https://github.com/yasha1971-coder/aceapex/releases/tag/v1.0-defensive-pub) |
| v2.0 | 2026-06-17 | `b8579e4ecf` | [v2.0](https://github.com/yasha1971-coder/aceapex/releases/tag/v2.0) |
| v3.0 | 2026-06-23 | `2b6b058dd2` | [v3.0](https://github.com/yasha1971-coder/aceapex/releases/tag/v3.0) |
| v4.0 | 2026-07-12 | `fb27234b3b` | [v4.0](https://github.com/yasha1971-coder/aceapex/releases/tag/v4.0) |
| paper5-v1 | 2026-08-10 | `22de9dc691` | [paper5-v1](https://github.com/yasha1971-coder/aceapex/releases/tag/paper5-v1) |
| paper6-v1 | 2026-09-14 | `b9e2910247` | [paper6-v1](https://github.com/yasha1971-coder/aceapex/releases/tag/paper6-v1) |
| paper7-v1 | 2026-10-03 | `af5f56b3d4` | [paper7-v1](https://github.com/yasha1971-coder/aceapex/releases/tag/paper7-v1) |

## 2. Профили формата и декодеры по выпускам

По файлам в дереве тега (наличие кода, не замер). v2 (профиль по умолчанию) пишут и читают все выпуски. Кто какую версию заголовка читает — матрица FORMAT_ACEPX2 §6.1; уровни — LEVELMAP-1.

| тег | v3 fast | v4 CM | v5 BWT | C99 | Python | GPU-библиотека | FPGA-хост |
|---|---|---|---|---|---|---|---|
| v2.14.0 | да | да | да | да | да | да | — |
| v2.13.0 | да | да | да | да | да | да | — |
| v2.12.0 | да | да | да | да | да | да | — |
| v2.11.0 | да | да | да | да | да | да | — |
| v2.10.0 | да | да | да | да | да | да | — |
| v2.9.3 | да | да | да | да | да | да | — |
| v2.9.2 | да | да | да | да | да | да | — |
| v2.9.1 | да | да | да | да | да | да | — |
| v2.9.0 | да | да | да | да | да | да | — |
| v2.8.0 | да | да | да | да | да | да | — |
| v2.7.1 | да | да | — | да | да | да | — |
| v2.7.0 | да | да | — | да | да | да | — |
| v2.6.7 | да | — | — | да | да | да | — |
| v2.6.6 | да | — | — | да | да | да | — |
| v2.6.5 | да | — | — | да | да | да | — |
| v2.6.4 | да | — | — | да | да | да | — |
| v2.6.3 | да | — | — | да | да | да | — |
| v2.6.2 | да | — | — | да | да | да | — |
| v2.6.1 | да | — | — | да | да | да | — |
| v2.6.0 | да | — | — | да | да | да | — |
| v2.5.0 | да | — | — | да | да | да | — |
| v2.4.2 | да | — | — | да | да | да | — |
| v2.4.1 | да | — | — | да | да | да | — |
| v2.4.0 | да | — | — | да | да | да | — |
| v2.3.1 | — | — | — | да | да | да | — |
| v2.3.0 | — | — | — | да | да | да | — |
| v2.2.2 | — | — | — | да | да | — | — |
| v2.2.1 | — | — | — | да | да | — | — |
| v2.2.0 | — | — | — | да | да | — | — |
| v2.1.0 | — | — | — | да | да | — | — |
| v1.0.0-beta | — | — | — | — | — | — | — |
| v1.0.0 | — | — | — | — | — | — | — |

## 3. Совместимость назад

- dev читает архивы выпусков по фикстурам `verify/fixtures` (судья: `head_fixture_decode_*`, `head_cm_*`, `head_bwt_*`, conformance-набор `verify/fixtures/conf`): самые старые — фикстуры chr1 libzstd 1.4.8 / 1.5.5 (сентябрь 2026).
- 2.9.3 читает новые архивы 2.10: суммы zstd-кадров, `--ra`, `--ra-gpu` — проверено (C++ verify и C99 axdec, отчёты ZCHKD-210, ARCH-GPU-1). Профиля FASTQ в dev нет.

## 4. Архитектуры и сборки

- Готовые бинарники — файлы GitHub Release (раздел 1). Всё остальное — из исходников.
- Что проверяет CI (`.github/workflows/ci.yml` на ref):

  - `push`
  - `pull_request`
  - `schedule`
  - `workflow_dispatch`
  - `build-and-test`
  - `clang`: clang (ubuntu) - make test + archive bytes equal to gcc
  - `macos`: macos-15 (arm64, Apple clang) - make test
  - `clang-sanitizers`: corrupted archives through the C API with clang (ASan+UBSan, 60 s) + negative control
  - `fuzz`: corrupted archives through the C API (all profiles, ASan+UBSan, 60 s) + negative control
  - `decoder-source`: ax_fast.h == the decoder of aceapex-fast (pinned commit, scripts/axfast.lock)
  - `arm`
  - `portability`
  - `windows-msys2`
  - `turbobench`
  - `verify-tags`

## 5. Ветки

Замороженные эталоны вне этого репозитория: xqbpb `rafastq1` 5901b6b, `fpga1` f8651b7, `paper8` fc23682 - репозиторий xqbpb (TRINITY); опись веток - yasha-context `BUS/reports/TRINITY/TRINITY-FREEZE-1/BRANCHES.md`.

Каждая ветка aceapex против dev: впереди / позади на N коммитов, последний коммит. «влита» = впереди 0.

| ветка | впереди / позади dev | последний коммит |
|---|---|---|
| `a4-embed` | влита | 2026-12-13 Merge branch 'dev' into a4-embed |
| `a4cost-c` | влита | 2026-12-13 A4-COST-1: the A4 trial also stops after 1 MiB above 0.995 x the current choice's curve |
| `a4cost-x` | 2 / 184 | 2026-12-13 A4-COST-1 experiment: log the per-MiB curves of the A4 trial and of the current choice |
| `api-chk-1` | влита | 2026-11-29 Merge remote-tracking branch 'origin/dev' into api-chk-1 |
| `armsan` | влита | 2026-12-22 ARMSAN-1: xxhash.h - the AArch64 GCC NEON load goes through an unaligned type (Cyan4973/xxHash#1199); UBSan st |
| `badge-site` | влита | 2026-11-05 site: OpenSSF Best Practices badge in the header (project 16356) |
| `badge-site2` | влита | 2026-11-05 site: the OpenSSF badge link gets class nav-key, so the <=720px rule does not hide it (375 px: header 92 px, b |
| `blocksum` | 7 / 8 | 2026-12-24 Merge dev (2.13.0, #167) into blocksum |
| `branch-1-rules` | влита | 2026-11-24 CLAUDE.md, ROADMAP: branch scheme dev / release / v2.2 (Yakiv, 24.11) |
| `branch-1-workflows` | влита | 2026-11-24 workflows: main -> dev (and release) for the zstd/lz4 branch scheme |
| `bwt-1` | влита | 2026-12-07 Merge remote-tracking branch 'origin/dev' into bwt-1 |
| `bwt-arm-1` | влита | 2026-12-22 Merge dev (BWT-TAR-1, level 26) into bwt-arm-1 |
| `bwt-embed` | влита | 2026-12-13 TB22MAC-1: src/aceapex_api.cpp built alone (TurboBench) compiles the BWT codec and libsais into its unit on 64 |
| `bwt-tar-1` | влита | 2026-12-22 Merge dev (level 26, header version 8) into bwt-tar-1 |
| `bwt161-entropy` | 1 / 8 | 2026-12-24 Level 22: the entropy rule of BWTENC-2 (b) alone, CLD2 probe kept at 110 % (CLD2ENC-1, step 0) |
| `bwt161-probe` | 3 / 32 | 2026-12-23 BWT161-PROBE-1: CLD2 probe threshold 100 % (tuning builds: ACEAPEX_BWT7_PROBE) |
| `bwt161-probe102-robot` | 6 / 22 | 2026-12-23 BWT161-PROBE-1: probe threshold 102 % (working branch for the robot measurement, not for merge) |
| `bwt161-probe2` | 3 / 32 | 2026-12-23 BWT161-PROBE-2: two-stage CLD2 probe - 3 slices decide outside (95, 102] %, else 8 slices decide at 100 % |
| `bwt161-probe3` | 4 / 32 | 2026-12-24 BWT161-PROBE-3: second probe stage at 101 % (the final CLD2 rule applied to the sample) |
| `bwt161-robot` | 2 / 22 | 2026-12-23 Merge bwtenc-2b (#161) into dev a840fa3 for the robot measurement (TRINITY-BWT161-ROBOT-1; working branch, not |
| `bwtenc-2` | влита | 2026-12-22 BWTENC-2 (a): level 22 encodes faster with the same archive bytes |
| `bwtenc-2b` | 2 / 32 | 2026-12-23 BWTENC-2 (b): CHANGELOG - the price on a tar of programs (HW-BWT161-HOLD-1: elf.tar D -38 %) |
| `c99-ranges-stale` | влита | 2026-12-21 C99 aceapex_decompress_ranges: drop the cached block before decoding the next one (2.1.0 to 2.11.0 affected) |
| `c99-region-table` | влита | 2026-10-03 results/region-c99-2026-10-03.log, CHANGELOG, ROADMAP (03.10-B) |
| `c99xxh-1` | влита | 2026-12-16 axdec checks the archive's XXH3 by default (rule 16 p.4); --no-check skips it with a warning; a refused decode |
| `cfg-calib` | влита | 2026-11-18 CLAUDE.md 0.4: adopt calibration rule verbatim (prediction + probability, support/ceiling, score+Brier every 2 |
| `cfg-claude-md` | влита | 2026-11-17 CLAUDE.md: merge session-config (new sections 0-8) with current rules; no code change |
| `cfg-obrazec` | влита | 2026-11-17 CLAUDE.md 0.3: cite zxc primary sources (github.com/hellobertrand/zxc, ClickHouse codec docs) instead of the o |
| `changelog-263-32bit` | влита | 2026-11-20 CHANGELOG 2.6.3: the 32-bit limit of levels 1-4 is the encoder's address reservation (~28.5 MiB per 1 MiB bloc |
| `ci-apt` | влита | 2026-12-14 CIAPT-1: CI apt steps drop the packages.microsoft.com source (not needed; its 403s failed portability and the  |
| `ci-clang-march` | влита | 2026-12-19 CLANG-MARCH-1: MARCH variable (default native) for every -march in the Makefile and clang_gcc_bytes.sh; the cl |
| `ci-clang-slice` | влита | 2026-12-19 CLANG-SLICE-1: clang_gcc_bytes.sh compares levels 5-8 on the first 16 MiB of chr1 (about 206 s per level on th |
| `ci-fix` | влита | 2026-10-27 CI0: head_faidx compares with samtools faidx -n 60: samtools 1.17 (PR #1738) made the default line length the  |
| `ci-scorecard-v2.5.0` | влита | 2026-10-26 ci: scorecard-action v2.5.0 (v2.4.0 image on gcr.io is no longer pullable) |
| `ci-sec` | влита | 2026-10-26 ci: CodeQL and OpenSSF Scorecard workflows (standard templates) |
| `citation-264` | влита | 2026-11-22 CITATION: 2.6.4 release DOI 10.5281/zenodo.24444574; ROADMAP: 2.6.4 released |
| `cite-265` | влита | 2026-11-26 2.6.5: CITATION.cff (version 2.6.5, 2026-11-26, DOI 10.5281/zenodo.24554186), README citation, ROADMAP now |
| `cite-266` | влита | 2026-11-28 ROADMAP: 2.6.7 - XXH3 check through the API (API-CHK-1) and SPEC-VAL-1, date after the forecast (word of Yakiv |
| `cite-267` | влита | 2026-12-01 Merge branch 'dev' (1ad05c4) into cite-267 |
| `cite-270` | влита | 2026-12-01 Merge branch 'dev' (1178778) into cite-270 |
| `cite-271` | влита | 2026-12-04 Merge branch 'dev' (16250de) into cite-271 |
| `clang-ci-1` | влита | 2026-11-29 run_template_pg_test.sh: the comment of 91170da had swallowed the rest of the line (syntax error) - moved to t |
| `classic` | влита | 2026-10-02 results/classic-2026-10-02.tsv: lzbench 2.4.1 (built once, 7bb790f: its aceapex object == 946591a's) silesia / |
| `claude-md-tbdev` | влита | 2026-12-23 CLAUDE.md: dev = what TurboBench measures tomorrow; level bytes/speed PRs by Yakiv's word (TRINITY-PERFGUARD22 |
| `claude-md-tools` | влита | 2026-12-07 CLAUDE.md 5: gh read-only in foreign repositories; in ours (aceapex, hw-apex-bench, yasha-context) PRs are ope |
| `claude-silesia-ref` | влита | 2026-11-27 CLAUDE.md section 1: the silesia reference on ace-core is ~/golden/mixed/silesia.ref.tar (a667bac8, copied by  |
| `cld2enc-probe8` | 2 / 8 | 2026-12-24 Level 22: CLD2 probe of 8 even slices at 101 % (CLD2ENC-1, step 4) |
| `cleanup-root` | влита | 2026-10-27 Merge remote-tracking branch 'origin/main' into cleanup-root |
| `cli-mt-1` | влита | 2026-12-12 Merge dev (#93 v3/level 23, #96 level 10, #97 SWIFT-22) into cli-mt-1 (CHANGELOG: CLI-MT-1 entry kept in Unrel |
| `cli-stdin` | влита | 2026-10-27 ROADMAP: 27.10 CI0, v2.3.0 tag and release merge, cli-stdin, D1 (axf vs zxc/misa77, safe decoder, prior art),  |
| `cm-1` | влита | 2026-12-01 Merge branch 'dev' (9806719) into cm-1 |
| `cm-2` | влита | 2026-12-04 head_lz_tiny_python: the control writes incompressible bytes (macOS's memory compressor can keep zero pages ou |
| `cm-slot` | влита | 2026-12-03 Merge branch 'dev' (7028201) into cm-slot |
| `cm1-docs` | влита | 2026-12-01 Merge branch 'dev' (0c0d593) into cm1-docs |
| `codeql-main` | влита | 2026-11-28 codeql.yml: run on push to main and on pull requests into main (main's protection requires the Analyze checks; |
| `codex/hw-perfguard-1` | влита | 2026-12-13 Merge commit '9abcd8aba8890be77bbe642d5906b04560773873' into codex/hw-perfguard-1 |
| `codex/hw-perfguard-3` | влита | 2026-12-13 ci: gate labeled archive changes on size and release compatibility |
| `colab-fix` | влита | 2026-09-30 Colab: reuse an archive in the work dir only at its pinned size (the 30.09 run decoded stale pre-ADR-020 archi |
| `colab-logs` | влита | 2026-10-02 Colab RTX PRO 6000 Blackwell run of b024296 (HTESTS=1, verdict PASSED, T-H5 9/9 ok): the run log (the log base |
| `cpu-prefetch` | 1 / 821 | 2026-09-30 cpu-prefetch: match-source prefetch ring (AX_PF=1, depth AX_PFD), measured slower at every depth (silesia lz77 |
| `cpu-rans-simd` | влита | 2026-10-01 ax_rans.h in c/ and python/csrc/ in sync with src/ (the AVX2 path is C++ only; C builds keep the scalar decode |
| `cpu-tile-nt` | влита | 2026-10-01 CPU decode without the intermediate literal stream: AX_LIT_TILE (default) decodes the literal chunks of a grou |
| `cpu-two-pass` | 1 / 836 | 2026-09-29 cpu-two-pass: two-pass block decode (AX_DEC1=1 for one-pass), measured slower 20-28 % t1 on silesia/enwik8/chr |
| `crash-1` | 3 / 523 | 2026-11-06 research/crash1/crash2: memory hypothesis - enwik9 aceapex 3 t1 Max RSS 7.21 GiB, oom_kill under MemoryMax 7G  |
| `crash-3` | 17 / 521 | 2026-11-07 research/crash1/crash3 README: run ids |
| `crown27` | 1 / 5 | 2026-12-27 Level 27 compresses 1.3 times faster; new archive bytes, the same format (CROWN27-1) |
| `dataloader` | влита | 2026-10-02 dataloader log: no H2D column without a card; ROADMAP: T-H5 |
| `dense-dec` | влита | 2026-12-23 DENSE-L decoder (level 22, block method 2): inverse filters 16 bytes at a time, Huffman without a per-symbol b |
| `dense-oob-1` | влита | 2026-12-22 DENSE-OOB-1: the DENSE-L parse no longer reads past the match finder's vectors |
| `dense-open-gpu` | влита | 2026-09-29 dense-open GPU measurement: aceapex_gpu --dense-lit=<AR1L> decodes the literal stream coded by components/rans |
| `dense-open-v2` | влита | 2026-09-29 dense-open v2 measurement: components/rans1_seg.c (order-1 rANS, 32 segments per 64 KiB chunk, context reset p |
| `dense-open-v2b` | влита | 2026-09-29 dense-open v2b: k_r2 K > 16 chunks by binary search in a second launch (T2T: 25 chunks up to K 35 made aceapex |
| `dense-v9` | влита | 2026-12-23 head_unknown_version: the C99 decoder refuses version 9 as such, like versions 4, 5 and 7 |
| `densel-bench` | ? | не сравнить с dev: gh api repos/yasha1971-coder/aceapex/compare/dev...densel-be |
| `densel-embed` | 5 / 208 | 2026-12-12 Merge dev (#99 FASTOPT-EMBED-1, level 10 from the suffix array) into densel-embed (CHANGELOG: the DENSE entry  |
| `densel-level` | ? | не сравнить с dev: gh api repos/yasha1971-coder/aceapex/compare/dev...densel-le |
| `dep-range` | влита | 2026-10-01 Reach of the matches: scripts/dep_range.cpp (match bytes by block and byte distance) - 100 % inside their own  |
| `dependabot/github_actions/dev/github-actions-cb15c1e2fc` | 1 / 70 | 2026-12-21 ci: bump the github-actions group across 1 directory with 5 updates |
| `dev` | влита | 2026-12-27 Merge pull request #171 from yasha1971-coder/release-2.14.0 |
| `dna-align` | влита | 2026-12-13 Merge remote-tracking branch 'origin/dev' into dna-align |
| `docs-263-doi` | влита | 2026-11-20 CITATION: doi 10.5281/zenodo.24404788 (Zenodo record of v2.6.3), v2.6.3 and v2.6.2 under identifiers; ROADMAP: |
| `doi-2100` | влита | 2026-12-19 docs/VERSIONS.md: regenerated by scripts/versions.py after v2.10.0 (tag, Release files and sha256, DOI 10.5281 |
| `doi-2110` | влита | 2026-12-20 docs/VERSIONS.md: regenerated by scripts/versions.py after v2.11.0 (tag, Release files and sha256, DOI 10.5281 |
| `doi-280` | влита | 2026-12-11 CITATION.cff and README: release v2.8.0 (2026-12-11), DOI 10.5281/zenodo.25082341 |
| `doi-290` | влита | 2026-12-12 Merge branch 'dev' into doi-290 |
| `doi-291` | влита | 2026-12-14 CITATION.cff and README: release v2.9.1 (2026-12-14), DOI 10.5281/zenodo.25181343 |
| `doi-292` | влита | 2026-12-17 CITATION.cff and README: Zenodo DOI of v2.9.2 (10.5281/zenodo.25316397) |
| `door2a-example` | влита | 2026-12-15 Merge dev (#120, #121) into door2a-example: CHANGELOG Unreleased (2.9.2) keeps both entries |
| `door2a-readme` | 1 / 145 | 2026-12-15 README: conda-forge install line (draft until conda-forge/staged-recipes#36106 is merged and the package is on |
| `drafts-336` | влита | 2026-10-01 Draft reply for lzbench #336 (not posted); ROADMAP: 2.2.2 and the PR update prepared, waiting for the word |
| `drop-merge` | влита | 2026-10-01 AX_MATCH_MERGE removed (Blackwell 5c6df23 chr1 match 0.495 -> 0.492 ms: memory-bound, no gain): kernel, tool,  |
| `e2-enc` | 12 / 506 | 2026-11-11 E2-ENC: enwik9 tail test and lzbench (base 2.6.1 vs branch) script |
| `enc-l1` | влита | 2026-09-29 enc-l1: AX_ENC=l1 encoder mode (8K head, no chain, matches >= 32, literal skip), opt-in; ax_ext 8-byte match l |
| `env-tuning-main` | влита | 2026-10-01 cdec_test: the python block once (the env claim was inserted with a copy of it) |
| `faidx` | влита | 2026-10-02 faidx timing rerun on a quiet machine (an orphaned timing loop ran samtools beside the first one) |
| `faidx-batch` | влита | 2026-10-02 results: faidx-2026-10-03 final rows and gate note |
| `fast-enc2` | влита | 2026-10-28 results: Zen 5 lzbench run 2 (AVX2 clone): aceapex_fast -1 median 15950 MB/s at 61.38 % vs zxc -1 11027 at 61. |
| `fast-p4` | влита | 2026-12-09 FASTP4-1: fast level 9 (level-8 parse re-solved with distance tiers, matches <= 32 B) + decoder A (AVX2, min m |
| `fast-p7` | влита | 2026-12-21 ax_fast.h from aceapex-fast 73c1611: comment only (GCC 11.4 is the version checked) |
| `fast-pareto-1` | 1 / 387 | 2026-11-26 FAST-PARETO-1 prototype (not for dev): optimal-parse knobs as macros (AXF_P_LAMBDA, AXF_P_DEPTH, AXF_P_NICE, A |
| `fast-probe` | 14 / 627 | 2026-10-27 D1 part 2: axf safe decoder (exact-size buffers) + ASan/UBSan fuzzer (27.3 M mutants, 0 reports, negative cont |
| `fast-profile` | влита | 2026-10-28 Merge remote-tracking branch 'origin/main' into HEAD |
| `fastopt-embed` | влита | 2026-12-12 Merge branch 'dev' into fastopt-embed |
| `fix-242` | влита | 2026-10-28 portability gate (scripts/portability_test.sh, claim head_portability, CI job portability, HEAD judge): the li |
| `fix-263` | влита | 2026-11-20 alloc_fail_test: claims head_alloc_encode_leak, head_alloc_lit_ctx, head_alloc_ranges_span, head_dec_err_call; |
| `fix-264` | влита | 2026-11-22 ROADMAP: 2.6.4 step 1 G5 (b) done (d30fb08, chr1 -5..-10 %), ready to merge by word |
| `fix-264-2` | влита | 2026-11-22 ROADMAP: 2.6.4 step 2 state (judge 94/0, CI and CFL green, bytes 12/12, A/B within 1.4 %), step 1 merged |
| `fix-cli-write` | влита | 2026-12-09 Merge origin/dev (ee2eb1a, #87 FASTP4-1) into fix-cli-write: CHANGELOG Unreleased keeps both entries |
| `fix-mingw` | 3 / 588 | 2026-10-28 portability_test.sh: without ZSTD_INC copy zstd.h / zstd_errors.h into a private include dir instead of -I/usr |
| `fix-reproduce-7x` | влита | 2026-11-11 research: encode-scaling REPRODUCE.md 11.5x -> 7.3x (42 -> 307 MB/s); results: perf gate log of e902934 (2026- |
| `format-matrix` | влита | 2026-12-17 FORMAT_ACEPX2 6.1: the default format (version 2) is one file on the CPU and the GPU; the other profiles by th |
| `fq-cli-d` | влита | 2026-12-19 head_fastq_cli: c --profile fastq is checked by c then d, not by the bytes of reads.aet - zstd frames differ b |
| `fqprof-reserve` | влита | 2026-12-18 FORMAT_ACEPX2: reserve header version 6 for the FASTQ record-block profile (FQPROF-1) |
| `frame-2` | 6 / 208 | 2026-12-13 FRAME-2 experiment (not for merge): two-pass token loop of decode_frame - D level 19 -9.9 % on ace-core, refut |
| `freeze2` | влита | 2026-11-05 FREEZE-2: api_fuzz (corrupted archives through the C API, levels 1-3 and 11-18, ASan+UBSan, 60 s per push + ne |
| `freeze3` | влита | 2026-11-05 FREEZE-3: the streaming decoder reads the 4-chunk literal layout (default profile on non-DNA data; refused unt |
| `freeze4` | влита | 2026-11-05 ROADMAP: FREEZE-4 (CLI atomic --out, ClusterFuzzLite, OpenSSF answers) |
| `freeze5` | влита | 2026-11-05 SECURITY.md and CONTRIBUTING.md (FREEZE-5): private vulnerability reporting only, first reply within 7 days, w |
| `fuzz-266` | 10 / 389 | 2026-11-27 J4 on 2.6.6 candidate 4 (84e92b4) |
| `fuzzfix` | влита | 2026-11-05 stream decoder: bound the worker tile by the literal stream and require the archive to reach the end its heade |
| `fuzzfix2` | влита | 2026-11-05 CHANGELOG Unreleased: streaming decoder allocation bound (FUZZFIX); api_fuzz: levels 15-18 compress at most 25 |
| `gate-docs` | влита | 2026-09-30 gate docs: lzbench matrix results in the PR draft, ROADMAP |
| `gate-macos-213` | ? | не сравнить с dev: gh api repos/yasha1971-coder/aceapex/compare/dev...gate-maco |
| `gate-macos-214` | ? | не сравнить с dev: gh api repos/yasha1971-coder/aceapex/compare/dev...gate-maco |
| `gate-phase` | 1 / 5 | 2026-12-26 Timing tools: record the buffer phases, decode at given phases on request (GATE-PHASE-1) |
| `gemfix-1` | влита | 2026-12-13 Merge remote-tracking branch 'origin/dev' into gemfix-1 |
| `gemfix-a` | влита | 2026-12-14 GEMFIX-1 A1: level 22 builds the RAW container of a BWT block only when it is not larger than the coded payloa |
| `gemfix-b` | влита | 2026-12-14 GEMFIX-1 B1 + B2: default profile - the 4-byte branch of find_matches is skipped where 8 bytes were compared a |
| `gemfix-c` | влита | 2026-12-14 GEMFIX-1 C1: levels 2-4 reuse the lazy probe's match at pos + 1 when inserting pos cannot change it (different |
| `governance-security-270` | влита | 2026-12-03 Merge branch 'dev' into governance-security-270 |
| `gpu-a1` | 18 / 378 | 2026-11-27 pod 2: section E - token chunk FSE_CHUNK 16384 / 8192 / 4096 at block 16 KiB on T2T, HG00438.1, HG00621.1 (a l |
| `gpu-abi-freeze` | влита | 2026-10-01 ROADMAP: GPU ABI frozen |
| `gpu-batch` | влита | 2026-10-01 GPU outputs larger than the card: block-range plans (agp::build with [b0,b1): streams restricted to the chunks |
| `gpu-bounds-cpu-copy` | влита | 2026-10-01 GPU_API: bounds and the flip claim; ROADMAP: bounds, CPU copies, uint4 stores |
| `gpu-capi` | влита | 2026-09-30 ROADMAP: gate 5 library on branch gpu-capi, awaiting the Colab run |
| `gpu-case` | влита | 2026-09-29 GPU open pack: case runs and exception gaps parsed by one block per chunk (256-byte rounds, block scan), case  |
| `gpu-case-fix` | влита | 2026-09-29 GPU open pack: warp 0 converged before the block scan (tail check after the round loop, __syncwarp at the scan |
| `gpu-empty` | влита | 2026-12-15 GPU library accepts the empty archive on the CPU decoders' rule (rule 16: one format); decode writes nothing,  |
| `gpu-flip-locate` | влита | 2026-10-01 ROADMAP: T2T flip repro |
| `gpu-hang` | влита | 2026-10-02 ROADMAP: T-H4 hang fixed, T-H3 phases |
| `gpu-multi` | влита | 2026-09-29 Colab 2026-09-29 open profile on T4 / A100 / RTX PRO 6000 Blackwell: chr1 on-device 20.51 / 6.17 / 3.72 ms, al |
| `gpu-onecall` | влита | 2026-12-18 ARCH-GPU-1C P2: CHANGELOG - one nvCOMP call per region, measured on T4 and L4 |
| `gpu-pipeline` | влита | 2026-09-29 Stream pipeline on A100-80GB: T2T open 125.9 -> 78.6 ms (floor pinned H2D 70.7 ms, 12.4 GB/s), zstd/rans +26.5 |
| `gpu-rans` | влита | 2026-09-29 E3: zstd on the DNA-pack sub-frames of chr1 vs raw/rANS order-0 (+4.37 % of the archive) and vs run/LEB layout |
| `gpu-run` | влита | 2026-10-01 scripts/gpu_run.sh: the GPU run on RunPod (/workspace store), Colab (Drive) or any CUDA host - QUICK by defaul |
| `gpu-t2t-hang` | влита | 2026-10-01 ROADMAP: GPU hang fix, next Colab run |
| `gpu-tile` | влита | 2026-10-01 AX_GPU_TILE (library and tool; off by default until measured): k_decode_t builds each block's literal slice in |
| `gpu-xxh3` | влита | 2026-10-01 ROADMAP: XXH3 check on the GPU, awaiting the run |
| `gpu-zstd-validate` | влита | 2026-10-01 ROADMAP: VALIDATE_ZSTD |
| `gpusafe` | влита | 2026-12-17 GPUSAFE-2: head_gpu_isolate and its controls are Linux-only (memfd_create) - platform list |
| `guard-1` | влита | 2026-11-23 GUARD-1: run_template.sh starts a run only with a committed CALIBRATION line carrying the prediction, the kill |
| `guard-test` | 1 / 405 | 2026-11-23 GUARD-1 test (do not merge): one trailing space in src/ax_fast.h makes the required check 'ax_fast.h == the de |
| `h100-fixes` | влита | 2026-10-02 ROADMAP: H100 834d5d1 fixes |
| `h100-tests` | влита | 2026-10-02 T-H2: the archive in file-order pieces of 4 / 8 MB with the tables and token streams first (a batch's plan win |
| `h5-summary` | влита | 2026-10-02 SUMMARY T-H5: x = GPU over CPU 16 threads + H2D (was the CPU+H2D column), GB/s with 2 decimals, host time per  |
| `hybrid-2` | 3 / 378 | 2026-11-27 HYBRID-2: claim head_region_mt (region_mt on every conformance fixture, 1 and 4 threads, == decompress_mt and  |
| `l1-dna-default` | влита | 2026-09-30 level 3 = l1 encoder on any input (API/CLI, lzbench level); lzbench_sync copies ax_rans.h/ax_lit_open.h; CHANG |
| `l10fix` | 3 / 8 | 2026-12-24 CHANGELOG: level 10 at the speed of 2.12.0 again |
| `l22-fast` | 1 / 2 | 2026-12-27 Level 22, experimental fast mode: one filter, one coder, no CLD2 (L22-CSPEED-1 part 2) |
| `l22-fast-robot` | 2 / 2 | 2026-12-27 Robot working branch: level 22 = the fast mode by default (L22-CSPEED-1 part 2; not for merging) |
| `l22-fastcdf` | 2 / 2 | 2026-12-27 Level 22, experimental fast mode: QFCdf instead of QF (L22-FASTCDF-1) |
| `l22-fastcdf-robot` | 3 / 2 | 2026-12-27 Robot working branch: level 22 = the fast mode (QFCdf) by default (L22-FASTCDF-1; not for merging) |
| `l22-keepv3` | 1 / 8 | 2026-12-25 Level 22: QF4 and QF6 no longer coded, V3 kept (L22-KEEPV3-2) |
| `l23-enc` | 2 / 185 | 2026-12-13 NEXT-2: the new trials for model 4 (level 23) only; level 21 writes its bytes as before (its C is A4-COST-1's  |
| `l23-enc2` | влита | 2026-12-13 Merge remote-tracking branch 'origin/dev' into l23-enc2 |
| `l23-enc2-ref` | влита | 2026-12-13 NEXT-2: level 23 (model 4) tries record regions of any stride 2..64 and whole-block strides, flags sh / sk / e |
| `l23-x` | 1 / 203 | 2026-12-13 NEXT-2 experiment (not for merge): encoder switches ACE_L23X for level 23 candidates - strict thresholds, flag |
| `l23cost-va` | 1 / 178 | 2026-12-13 L23-COST-1 variant Va (not for merge): no regions over strides 2..64 |
| `l23cost-vc` | 2 / 178 | 2026-12-13 L23-COST-1 variant Vc (not for merge): only the whole-block strides (no regions 2..64, sh as before) |
| `l23cost-x` | 1 / 179 | 2026-12-13 L23-COST-1 experiment (not for merge): ACE_L23LOG per-trial log with 1 MiB curves (regions 2..64, whole-block  |
| `l27-fast-a` | влита | 2026-12-27 Level 27 compresses faster, the same archive bytes (CROWN27-2, variant A) |
| `linemodel` | влита | 2026-10-02 Superblock block table prototype (scripts/superblock.cpp; format unchanged): T2T 16 KiB blocks 12.3 MB of tabl |
| `litcap` | влита | 2026-10-02 Literal chunk cap lifted - records: CHANGELOG 2.3 entry, release draft caveat replaced, V3 notes R4 done, pack |
| `loader-reality` | 3 / 628 | 2026-10-03 research/loader_reality RESULTS: getting the batch <= 0.20 % of a 98M-model step at ctx 8192 (raw / ACEAPEX in |
| `lvl-swap` | влита | 2026-12-04 LVL-SWAP-1: ax_level_internal defined before its first use in aceapex_main.cpp (CLI builds); tiny-claim build  |
| `lvl18` | влита | 2026-11-05 fast profile levels 15-18: the optimal parse's chain walk stops at a 256-byte match (lzbench#357 review note 8 |
| `lvl18-2` | влита | 2026-11-05 CHANGELOG Unreleased: levels 15-18 entry worded for the release (readable by any 2.4+ reader) |
| `lz-malloc-1` | влита | 2026-12-03 LZ-TINY-1: macOS - head_lz_tiny_alloc on the platform list (Apple ld has no --wrap, no glibc __libc_*), ru_max |
| `mac-stdin-1` | влита | 2026-11-29 Merge remote-tracking branch 'origin/dev' into mac-stdin-1 |
| `main` | 8 / 0 | 2026-12-28 Merge pull request #173 from yasha1971-coder/dev |
| `main-guard` | влита | 2026-12-25 CLAUDE.md 4: main is the default branch and the last release, TurboBench takes main |
| `match-merge` | влита | 2026-10-01 AX_MATCH_MERGE=1 (tool, measurement): k_decode_g<G,1> extends a literal run by the literal tokens that follow  |
| `mem-264` | влита | 2026-11-22 ROADMAP: no block-limit API parameter in 2.6.4 (build-time ACEAPEX_MAX_BLOCK only; on request a per-call param |
| `memfd-syscall` | влита | 2026-12-14 Merge remote-tracking branch 'refs/remotes/origin/dev' into memfd-syscall |
| `merge-280-dev` | влита | 2026-12-11 Merge tag v2.8.0 into dev (CHANGELOG: Unreleased keeps fast level 9 and decoder A; v2.8.0 section with its rel |
| `mingw-fix` | влита | 2026-09-30 drafts/lzbench_pr.md: mk/aceapex.mk include path |
| `ncu-split` | влита | 2026-10-27 colab_hash_ab.sh: ncu times of kg_xxh_blocks and kg_xxh_chain apart (from the --set full report, then a durati |
| `nvcomp-crc` | влита | 2026-10-27 Merge remote-tracking branch 'origin/main' into nvcomp-crc |
| `nz6-zstd-hang` | 2 / 623 | 2026-10-26 NZ6 result: nvCOMP 6.0.0.12 (cu13), NVIDIA L4: good.zst status 0 in 8.883 ms; bad.zst (offset 291, 0x3f -> 0xc |
| `open-bases-shared` | влита | 2026-10-01 AX_OPEN_SHB=1 (tool, measurement): k_open_bases_s - the block's slices of run ends and exception positions cop |
| `open-exc-summary` | влита | 2026-10-01 AX_OPEN_EXC=1 by default in the tool and the library (k_open_cg: case runs + exception positions into the plan |
| `open-lit` | влита | 2026-09-29 T4 2026-09-29 open profile: chr1 on-device 29.35 -> 22.56 ms without nvCOMP, lit 11.68 -> 4.38 ms, 3/3 + 5 fix |
| `open-pipeline` | влита | 2026-10-01 ROADMAP: open variants |
| `open-seq-quick` | влита | 2026-10-01 ROADMAP: SEQ default, QUICK mode |
| `open-tok16` | влита | 2026-10-02 ROADMAP: open token chunk 16 KiB |
| `open-unpack-l1gpu` | влита | 2026-09-30 python/csrc: ax_lit_open.h in sync with c/ and src/ |
| `ossfix` | влита | 2026-11-05 OpenSSF fix: workflow token read-only (ci.yml, codeql.yml: top-level permissions contents: read); CLI checks e |
| `ossfix2` | влита | 2026-11-05 SECURITY.md: direct link to the private advisory form; README: OpenSSF Best Practices badge (project 16356, pa |
| `parse-embed` | влита | 2026-12-11 PARSE-EMBED-1: only level 10 (word of Yakiv 11.12, card ACEAPEX-SWIFT22-1) - the level-3 counterpart (public 2 |
| `perf-baseline-update` | влита | 2026-10-01 Speed baseline ace-core: 10 of 12 rows faster after the literal tiles + NT output (t2t.open all threads 0.607  |
| `perf-gate` | влита | 2026-10-01 Speed gates: results/baseline_ace-core.tsv (CPU decode medians of 5, chr1/t2t/silesia x default/open x 1 threa |
| `perfguard-pair` | 1 / 0 | 2026-12-28 Performance guard: every decode figure from a new process, alternating order, A/A by the change's own statisti |
| `perfguard-region` | 2 / 0 | 2026-12-28 Performance guard: region reads of 4, 16 and 64 KiB from a --ra archive (REGION-REGR-1) |
| `perfguard-size-1` | влита | 2026-12-23 PERFGUARD-SIZE-1: a declared archive growth, like the declared decode slowdown |
| `perfguard-speed` | влита | 2026-12-17 ZCHKD-SPEED-1: performance guard accepts a declared decode slowdown up to its declared percent |
| `perfguard22-1` | влита | 2026-12-23 PERFGUARD22-1: no header-version exception after 2.12.0 - level 22 to the released decoder |
| `port-266` | влита | 2026-11-28 PORT-266 GPU: the host plan (agp::build) refuses block slices out of order (E_TABLE), bit 63 of a token stream |
| `post-2130` | 2 / 8 | 2026-12-24 docs/VERSIONS.md regenerated: v2.12.0 and v2.13.0 |
| `profile-fastq` | влита | 2026-12-19 FQPROF-1: CHANGELOG Unreleased (2.11.0) entry for the FASTQ profile; FORMAT_ACEPX2 section 6 and 6.1 - version |
| `qlfc-1` | 3 / 257 | 2026-12-09 TRINITY-QLFC-3: QF_B branchless categorical decode (predicated bit / uniform steps, no single-length fast path |
| `ra-gpu` | влита | 2026-12-18 ARCH-GPU-1D: GPU region mode - aceapex_compress_ra_gpu and CLI --ra-gpu (open profile + 64 KiB blocks) |
| `ra-profile` | влита | 2026-12-18 ARCH-GPU-1C: region-access mode - aceapex_compress_ra and CLI --ra (64 KiB blocks, same format) |
| `readme-brew` | влита | 2026-11-22 README Build: Homebrew install line (tap yasha1971-coder/homebrew-aceapex) |
| `readme-known-issues` | влита | 2026-11-21 README: Integrity wording (lzbench calls decompress/_mt; stream fuzzed too), random-access provenance without  |
| `readme-top` | влита | 2026-12-18 README-TOP-1: measured strengths first - stored size against BGZF / zstd-seekable / nvCOMP zstd, one archive o |
| `reality` | влита | 2026-10-02 Reality checks and pangenome (measurements; format and default bytes unchanged): bits by region class (scripts |
| `refrel` | 14 / 628 | 2026-10-04 ROADMAP: back to 5b6d5ce (a line about local work not for this repository) |
| `region-sum` | 9 / 0 | 2026-12-28 Region reads with a block digest trailer leave the zstd frame checksums unchecked (REGION-REGR-1) |
| `regiontail-bench` | 2 / 383 | 2026-11-26 dnasplit: _POSIX_C_SOURCE for clock_gettime under -std=c99 |
| `rel-242` | влита | 2026-10-28 portability gate (scripts/portability_test.sh, claim head_portability, CI job portability, HEAD judge): the li |
| `rel-265` | влита | 2026-11-26 2.6.5: CHANGELOG date, CLAUDE.md (release zstd 1.6.0, two-week rhythm with a news search), ROADMAP |
| `rel261` | влита | 2026-11-03 release 2.6.1: CHANGELOG, release/v2.6.1.md, gate logs (x86 bytes == 2.6.0 66/66, s390x fast levels 56/56 with |
| `release` | 27 / 560 | 2026-12-27 release: 2.14.0 (tree == v2.14.0) |
| `release-2.10.0` | влита | 2026-12-19 2.10.0: version 2.10.0 (library, C99 decoder, Python package); CHANGELOG v2.10.0 - 2026-12-19 (new / unchanged |
| `release-2.11.0` | влита | 2026-12-20 2.11.0: CHANGELOG date 2026-12-20; level 4 decompression 2.5-4.5 % slower than 2.10.0 (binary layout, decoder  |
| `release-2.12.0` | влита | 2026-12-22 2.12.0: CHANGELOG - level 22 compresses a tar about four times slower (5.7 -> 1.5 MB/s, silesia.tar, EPYC 4344 |
| `release-2.13.0` | влита | 2026-12-24 CHANGELOG v2.13.0: speed figures of the final package, level 10 compresses 3.4 % slower |
| `release-2.14.0` | влита | 2026-12-27 2.14.0: measured speed in CHANGELOG, the AX_BWT=0 comment names level 27 |
| `release-2.2.0` | влита | 2026-09-30 ROADMAP: concurrency fix before v2.2.0 |
| `release-2.2.2-docs` | влита | 2026-10-01 ROADMAP: 2.2.2 released |
| `release-2.3-draft` | влита | 2026-10-01 Release draft: the 'before' column is 374e4f0 (2.2.1 + AVX2 rANS) |
| `release-2.3.1` | влита | 2026-10-27 release 2.3.1: CLI streams stdin/stdout (--in -, --out -); empty or failed pipe input is an error, never an em |
| `release-2.6.7` | влита | 2026-12-01 Merge branch 'dev' (d4e4e0a) into release-2.6.7 |
| `release-2.6.x` | 10 / 389 | 2026-11-28 CHANGELOG / README 2.6.6 Known issues corrected: the GPU decoder already refuses a header version other than 2 |
| `release-2.7.0` | влита | 2026-12-01 CHANGELOG 2.7.0: date 2026-12-01, the CM measurement (release package CLI, EPYC 4344P, 2 runs) and the J5 / J6 |
| `release-2.7.1` | влита | 2026-12-04 CHANGELOG 2.7.1: date 2026-12-04, the fix without attack details (SECURITY 4.5), J5 and the merge exception of |
| `release-2.8.0` | влита | 2026-12-10 2.8.0: CHANGELOG - release date 2026-12-11 (word of Yakiv 11.12: release right after the gates, not on 18.12) |
| `release-2.9.0` | влита | 2026-12-12 Merge branch 'dev' into release-2.9.0 |
| `release-2.9.1` | влита | 2026-12-14 2.9.1: version 2.9.1 (library, C99 decoder, Python package); CHANGELOG v2.9.1 - 2026-12-14 (the A4 and NEXT-2  |
| `release-2.9.2` | влита | 2026-12-16 Merge dev (#125 C99XXH-1: axdec checks XXH3 by default) into release-2.9.2; CHANGELOG v2.9.2 keeps every entry |
| `release-2.9.3` | влита | 2026-12-17 2.9.3: version 2.9.3 (library, C99 decoder, Python package); CHANGELOG v2.9.3 - 2026-12-17; README install V=2 |
| `research` | влита | 2026-10-02 ROADMAP: H100 run, gpu_run.sh log fix, research I1-I3 |
| `research-crown2-bwt-v2` | 21 / 362 | 2026-11-29 research(crown2): report audited H24 bytes and preserved QF gain |
| `research2` | влита | 2026-10-02 ROADMAP: research step 2; results text |
| `roadmap-263` | влита | 2026-11-20 ROADMAP: status 20.11 (2.6.2 released, lzbench branch in fork) and 2.6.3 list — OOM as error code not exceptio |
| `roadmap-263-status` | влита | 2026-11-20 ROADMAP: v2.6.3 tagged (c3485e9) and merged into main (734c3a9) |
| `roadmap-blosc2` | влита | 2026-11-22 ROADMAP: Blosc2 direction closed until a consumer; repeat only on request (best filters, compression >= 200 MB |
| `roadmap-fastv2` | влита | 2026-11-26 ROADMAP: candidate fast format v2 (1-byte command + 1/2/3-byte offset, repeat distance, small inputs stored as |
| `roadmap-vcpkg` | влита | 2026-11-22 ROADMAP: vcpkg - submit once the project is found by name or listed in Repology; before that, MSVC (x64-window |
| `rt-race-probe` | ? | не сравнить с dev: gh api repos/yasha1971-coder/aceapex/compare/dev...rt-race-p |
| `rt-watchdog-race` | 1 / 0 | 2026-12-27 run_template.sh: the watchdog no longer outlives its run (one TERM could land before its wait); the claim name |
| `run-template` | влита | 2026-11-18 scripts/run_template.sh: long-run template (CLAUDE.md 2) + 0.4 CALIBRATION gate (опора/потолок/вероятность); S |
| `run-template-pg` | влита | 2026-11-28 run_template.sh: the watchdog ends the command's whole process group (setsid at start, kill -- -PGID: TERM, KI |
| `run-template-silesia` | влита | 2026-11-18 run_template.sh: add silesia reference gate — if SILESIA set, require sha a667bac8 (211947520 B), STOP on gold |
| `run-template-status` | влита | 2026-11-20 run_template.sh: the watchdog's sleep dies with the watchdog and the watchdog writes only to STATUS |
| `runpod-trap` | влита | 2026-10-02 gpu_run.sh: the run log is written on the local disk (/tmp) and copied to results/ and the store at the end -  |
| `rv-align-3` | влита | 2026-11-24 ax_fast.h: RISC-V axf_cp32 loads four 8-byte words into locals, then stores them (aceapex-fast 039b037) |
| `rv-memcpy` | влита | 2026-11-26 ax_fast.h: axf_cp32 on RISC-V - four 8-byte copies only with __riscv_misaligned_fast, otherwise memcpy(d, s, 3 |
| `rv27-words` | 1 / 5 | 2026-12-27 RISC-V (rv64gc): word reads in level 27's Huffman refill and in XXH3 of the output (RV27-2) |
| `san-multiblock-1` | влита | 2026-12-22 SANCLAIM-1: -g1 for the ASan builds (line tables only): the claim within 3 min on CI |
| `scorecard-1` | влита | 2026-12-02 SCORECARD-1: pin every GitHub Action by full commit SHA (version in a comment; 29 uses in 6 workflows; same ma |
| `sec-dec-2` | влита | 2026-11-27 SEC-DEC-2: a block whose tokens end before its size is an error on every C++ entry point (decompress_streams r |
| `sec-zstd-1` | влита | 2026-11-26 verify/repro/zstd_legacy/magicless_probe.c: why the frame walk, not magicless decoding |
| `shb-default` | влита | 2026-10-01 AX_OPEN_SHB by default in the tool and the library (k_open_bases_s; Blackwell a7d161d T2T unpack 8.948 -> 7.45 |
| `site-fix-3-claims` | влита | 2026-11-22 site: three claims made consistent with README and sources |
| `site-map` | влита | 2026-12-15 SITEMAP-1B part 1: map wording to the letter of the sources - bsc default denser than level 22 (loses row), 1. |
| `sover-1` | влита | 2026-12-11 281-1: README first screen (what the codec does, release install, region read with aceapex r, hw-apex-bench),  |
| `sover-1-dev` | влита | 2026-12-12 Merge branch 'dev' into sover-1-dev |
| `spec-v1.0.1` | 2 / 628 | 2026-10-10 cleanroom/v2: REPORT_V2.md with the local host path of the package redacted |
| `spec-val-1` | влита | 2026-11-29 Merge remote-tracking branch 'origin/dev' into spec-val-1 |
| `stream-264` | влита | 2026-11-22 2.6.4: CHANGELOG date and summary, CITATION version and date (the release DOI after Zenodo) |
| `stream-decode` | влита | 2026-10-01 Streaming decoder: aceapex_decompress_stream(read cb, write cb, threads, flags) on the tile path - block table |
| `swift22` | влита | 2026-12-12 Merge dev (fast level 10) into swift22 (CHANGELOG: both entries) |
| `tb-1` | 2 / 521 | 2026-11-07 research/tb1: TurboBench Windows has no aceapex because of the makefile guard (lines 186/198); without it v165 |
| `tb-22-27` | ? | не сравнить с dev: gh api repos/yasha1971-coder/aceapex/compare/dev...tb-22-27: |
| `tb-pr22-ci` | 3 / 257 | 2026-12-08 tb-pr22 check: FIRETRAIL=0 (no zig on the runner; upstream 25c2c19 has firetrail, our pinned TB 8a0ec42 had no |
| `train1-kit` | 70 / 628 | 2026-11-16 pvloader: GPU VM orchestrator + driver (S1-panvram + S2 synthetic ceiling, one session, no S4) |
| `turbo-1` | влита | 2026-11-06 research/turbo: TURBO-4 - five pinned runs (median, min-max), TURBO-1 README: single-threaded configuration (n |
| `turbo-official` | влита | 2026-11-06 research/turbo/official: TurboBench benchmark.md v2026.11.06.164 (macos-aarch64 only): aceapex_fast 1 in FAST, |
| `turbo-official-2` | влита | 2026-11-06 research/turbo/official: TurboBench benchmark.md v2026.11.06.165 - aceapex-fast 1 fastest decode on macos-aarc |
| `turbo-official-3` | 1 / 521 | 2026-11-07 research/turbo/official: TurboBench benchmark.md v2026.11.07 - aceapex-fast 1 fastest decode on windows-x86_64 |
| `ultra` | влита | 2026-05-21 parallel FSE chunked decomp — +3.5% I=1, BIT-PERFECT |
| `v2.2` | 3 / 786 | 2026-10-01 Tools built with ACEAPEX_ENV_TUNING where they pass knobs through the environment: the C99 decoder test CLI (L |
| `v3-embed` | влита | 2026-12-11 V3EMBED-1: model_mem_kib of models 3 and 4 is a constant of the model on every host (heap + ModelX as on x86-6 |
| `v3copy` | влита | 2026-12-22 V3COPY-1: the version-3 block decoder copies 32 bytes with one 256-bit move on GCC 11 and 12 (ax_fast.h from a |
| `v48-dec` | влита | 2026-11-26 ax_fast.h: V48 fast path of the fast-profile block decoder (min match 16 and 12): 48 literal + 64 match bytes, |
| `vercheck` | влита | 2026-12-22 VERCHECK-1: claim head_unknown_version - an unknown header version is refused by every entry point, on an arch |
| `version-2.6.2-dev` | влита | 2026-11-07 ACEAPEX_VERSION_STRING 2.6.1 -> 2.6.2-dev: main already differs from 2.6.1 (levels 15-18) and TurboBench label |
| `version-map` | влита | 2026-12-22 docs: map of header version and profile numbers (9 and 6 are next, 99 is never assigned); DENSE is a draft wit |
| `versions-tree` | влита | 2026-12-18 Merge remote-tracking branch 'origin/dev' into versions-tree |
| `w5` | 1 / 504 | 2026-11-11 W5: literals of non-DNA input in 1 MiB chunks (lit_chunk_size), the chunked layout of FORMAT_ACEPX2 3.2.2 that |
| `w5-l12` | влита | 2026-11-14 ROADMAP: 2.6.2 candidate 261d996 - all gates and CI green; tag by word, not before 17.11 |
| `waste-1` | влита | 2026-12-14 WASTE-1: level 10 (enc_parse1) PSV and NSV over the suffix array in one stack pass, no fill of c1 / c2; same b |
| `watch-2` | влита | 2026-11-30 Merge branch 'dev' (34507bf) into watch-2 |
| `watch-ext-hn` | влита | 2026-11-20 Merge main into watch-ext-hn |
| `watch-issue-en` | влита | 2026-11-22 watch-judges: issue title 'Automated: daily watch of TurboBench, lzbench and mentions (maintainer notification |
| `watch-judges` | влита | 2026-11-07 watch-judges: change-key includes the last successful check time, so repeated pulses and identical notices in  |
| `watch-judges-indent` | влита | 2026-11-07 watch-judges: fix the indentation broken in #10 (IndentationError in run 42378266403); embedded script checked |
| `watch-judges-log` | влита | 2026-11-07 watch-judges: print the report and the would-be comment to the job log too (job summaries are not readable thr |
| `watch-judges-v2.2` | влита | 2026-11-08 watch-judges v2.2: name form guard - after normalization every table name is '<codec>' or '<codec> <level>' (o |
| `xxh-ns` | влита | 2026-11-08 xxHash private to the library: XXH_INLINE_ALL instead of XXH_IMPLEMENTATION, no global XXH* (lzbench #366); ar |
| `xxh-overlap` | 3 / 105 | 2026-12-18 ARCH-GPU-2 p.2: the in-kernel XXH3 chain without the reference-capturing lambda (one flag check per 32 steps) |
| `xxh3-fast` | влита | 2026-10-01 XXH3 check on the GPU, faster: secret key table (64-bit words), aligned 64-bit loads for the block terms, scra |
| `xxhd-293` | влита | 2026-12-17 XXH3 with the AVX2 kernel chosen at run time (ax_xxh_dispatch.h); C99 verified decode hashes each block in cac |
| `xxhgpu-proto` | 1 / 70 | 2026-12-21 research/xxhgpu: XXHGPU-1 prototype - the integrity check of a GPU decode without one serial chain (accumulato |
| `zchk-default` | влита | 2026-12-18 Merge dev (perfguard speed declarations #132) into zchk-default |

## 6. Как откатиться к выпуску

```sh
# 1) GitHub Release по тегу и сверка sha256 (vX.Y.Z = нужный тег)
curl -LO https://github.com/yasha1971-coder/aceapex/releases/download/vX.Y.Z/aceapex-X.Y.Z-linux-x86_64.tar.gz
curl -LO https://github.com/yasha1971-coder/aceapex/releases/download/vX.Y.Z/aceapex-X.Y.Z-linux-x86_64.tar.gz.sha256
sha256sum -c aceapex-X.Y.Z-linux-x86_64.tar.gz.sha256
# 2) исходники того же выпуска из Zenodo: страница DOI версии (раздел 1) -> архив исходников; или из git:
git clone https://github.com/yasha1971-coder/aceapex && cd aceapex && git checkout vX.Y.Z && make
```

Проверено 18.12.2026 на v2.6.7: Release скачан, `sha256sum -c` OK, `aceapex d` распаковал фикстуру `verify/fixtures/chr1_4MiB.zstd-1.4.8.aet` в sha256 be1059b6… (= `verify/fixtures/chr1_4MiB.sha256`).

