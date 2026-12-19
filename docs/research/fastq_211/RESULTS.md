# FASTQ profile (header version 6) — numbers of the 2.11.0 package

The numbers in the 2.11.0 CHANGELOG, Release notes and README come from this run (`fq211.log`).

## Results

ace-core, AMD EPYC 4344P. 1 000 random 4 KiB reads, 1 thread, pinned to CPU 2; every read compared with the original.

| input | ACEAPEX `--profile fastq` | ACEAPEX level 12 | zstd-seekable/3, 64 KiB frames | zstd-seekable/3, 32 KiB frames |
|---|---:|---:|---:|---:|
| ERR194147, 1 GB: stored, % of input | 21.40 | 24.83 | 25.81 | 26.46 |
| ERR194147: 4 KiB read p50 / p99, µs | 24.19 / 51.16 | — | 33.95 / 68.92 | 18.48 / 39.14 |
| SRR19746232, 1 GiB: stored, % of input | 47.31 | 50.99 | 51.13 | 51.39 |
| SRR19746232: 4 KiB read p50 / p99, µs | 32.12 / 70.05 | — | 43.28 / 88.23 | 24.46 / 50.45 |

Sizes against level 12 of the same package: ERR194147 −13.81 %, SRR19746232 −7.22 %.

At equal blocks of 32 KiB, zstd-seekable/3 reads a 4 KiB region in less time (p50), and the FASTQ profile stores fewer bytes.

The GPU library does not read version 6: it refuses it with `ACEAPEX_GPU_E_ARCHIVE`.

## Passport

**Machine.** ace-core, AMD EPYC 4344P (8 cores, 16 threads). The run took the bench lock: no other timing or heavy job ran during it.

**Code.**
- ACEAPEX 2.11.0, candidate tree ea98fa9 (dev ea672cd + version). The FASTQ code is the same as in the release commit.
- Package built with `RELEASE=1 scripts/package_linux.sh`: static, `-march=x86-64-v2`, zstd 1.6.0 linked in.
- Sizes come from the package CLI, 16 threads: `c --profile fastq` and `c --level 12`. Each archive was decoded and compared with the input.
- `fqbench.cpp` measures the region reads. It is compiled with the same zstd 1.6.0 objects and `-O3 -march=x86-64-v2` from the same tree:
  - the archive is opened once (a persistent handle);
  - per read: find the blocks, decode them, copy the slice;
  - one persistent zstd decoding context.
- `seekbench.c` measures zstd-seekable:
  - zstd 1.6.0 `contrib/seekable_format`, level 3, frames of 64 or 32 KiB, frame checksums on;
  - compression on 1 thread;
  - the archive is opened once with `ZSTD_seekable_initBuff`;
  - reads use the same generator: seed 20261218, offset = (s >> 11) mod (n − 4096).
- Both benches: 100 warm-up reads, then 1 000 timed reads. A negative control (`FQ_CONTROL=1`, `SEEK_CONTROL=1`) compares each read against the original shifted by one byte; it was checked on a 20 MB slice, where every read was reported bad.

**Inputs.**
- ERR194147, 1 073 741 620 B, sha256 61bc094ae1b5274b39d86a022d6588a2586523c95d8376cce3275feda00e455d. The first 1 GB of ENA run ERR194147 (Illumina), cut to whole records.
- SRR19746232, 1 073 739 645 B, sha256 975938366085477462ba934e54a3db7b341cbd6c1f96b0853717364f341030e0. The first 1 GiB of ENA SRR19746232_1.fastq.gz (MinION, variable read length), cut back to its last whole record.

**What the run also checked.**
- 2.10.0 refuses both version-6 archives: exit 1, no output file.
- The 2.11 CLI `d` failed on version 6 in this run. That bug was fixed by #143 before the candidate, and the judge now has claim `head_fastq_cli`.
- The library decode (fqbench "verified decode ok") and every region read were byte for byte.

Paths in `fq211.log` and `fq211.sh` are replaced by `<golden>`, `<trinity>` and `<work>`.
