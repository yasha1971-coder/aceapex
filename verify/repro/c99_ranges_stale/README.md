# C99 `aceapex_decompress_ranges` after a block that fails to decode (21.12.2026)

Defect, C99 decoder only (`c/aceapex_decode.c`, one-shot batch): the function keeps the last decoded block and serves
consecutive ranges from it. When the next block failed to decode, its partial output had already overwritten that buffer, but
the buffer still counted as the earlier block. A later range of the earlier block, in the same call, was then served from the
overwritten bytes: `written == length`, other bytes. The failing range itself was reported as an error and the call returned
fewer ranges than asked.

- Needs a damaged archive and, in one call, a range that reaches into the damaged block followed (in offset order) by a range
  that lies wholly in the block before it.
- Affected releases: every release with the C99 decoder, 2.1.0 to 2.11.0. Fixed in the next release.
- Not affected: the C++ library and CLI, the GPU library, the persistent handle (`aceapex_dec_ranges`, it drops the block first)
  and so the Python package, `aceapex_decompress_region`, whole decodes. `axdec -r` removes its output and exits with an error
  when any range fails.

Files: three archives written by `aceapex` 2.11.0 from generated text, intact; the test damages one byte itself.

| file | header version | written with | block | damaged byte |
|---|---|---|---|---|
| `v2_open.aet` | 2 | `--ra-gpu --level 12` (open profile: no zstd frame, so the result does not depend on libzstd) | 64 KiB | 28491 ^ 0x01 |
| `v3_fast.aet` | 3 | `--level 4` | 1 MiB | 37841 ^ 0x55 |
| `v6_raw.aet` | 6 | `--profile fastq` on text (raw blocks) | 32 KiB | 4432 ^ 0x55 |

Judge (scripts/cdec_test.sh): `head_c99_ranges_stale` - the C99 decoder (one-shot and handle) and the C++ library;
`head_c99_ranges_stale_control` - the old order (`-DAX_C99_STALE_BLOCK`) gives the wrong bytes on all three.
