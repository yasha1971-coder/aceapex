# FASTQ archive the CLI refused (2.11 candidate gate, REL211-1, 19.12.2026)

`reads.fq` - 160 FASTQ records, 46 005 B (sha256 1643dae1…), from `gen.py`. `reads.aet` - `aceapex c --profile fastq` of it:
header version 6, 2 blocks, 21 496 B, written with libzstd 1.4.8 (the bytes of the zstd frames depend on the libzstd version, so the judge re-encodes and decodes instead of comparing archive bytes).

Found on the 2.11.0 measurement package (dev ea672cd + version): `aceapex d --in <version-6 archive> --out <file>` stopped with
"Unsupported format version 6 (this build reads 2, 3, 4 and 5)" - the file decode of the CLI checked the header version itself
and had no branch for version 6, while the library, `r` (region) and `d --out -` (stream) read it. A refusal, not wrong bytes;
no release wrote version 6. Fixed in `src/aceapex_main.cpp` (a version-6 branch: whole archive in memory, blocks on the pool,
XXH3 of the original checked before the output file is written).

Judge: `head_fastq_cli` (scripts/cdec_test.sh) decodes this archive and the archives of `head_fastq_roundtrip` with the CLI;
`head_fastq_cli_control` flips one byte of the last frame - the CLI must refuse and leave no output file.
