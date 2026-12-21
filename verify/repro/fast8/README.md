# Header version 8 (level 26): archives and one-rule mutants (FASTP7-EMBED-1, 21.12.2026)

Format: `docs/FORMAT_FAST.md` 7. Everything here is written by `scripts/fast8_test.cpp <dir>` (generated inputs, fixed seed).

- `f8_n<size>k<kind>.aet` - what level 26 writes for five generated inputs (kind 0 text-like, 1 DNA-like with repeats,
  2 random, 3 zeros): 1 B, 129 B, 65 537 B, 1 MiB + 1 (two blocks), 2 MiB + 123 (three blocks). `originals.sha256` - the
  sha256 of each original. The judge (`head_fast8_fixture`) encodes the inputs again and compares byte for byte; both CLIs
  decode each archive to its sha256 (`head_fast8_cli`).
- `hb_base.aet` / `hb_base.raw` - one hand-built block of 244 bytes with every command form: an escape with a long literal
  run, a normal command, an escape with a match extension whose match overlaps its own output, an escape with a literal
  extension, a normal command whose source is exactly 32 bytes behind.
- `hb_<rule>.aet` - `hb_base.aet` with one rule of 7.1-7.3 broken: the pad (`pad`, `pad_last`), the source rule
  (`source_31_behind`, `source_inside_literals`, `source_first`, `source_above_block`), the match extension
  (`varint_not_shortest`, `varint_4_bytes`), the extension stream (`ext_not_consumed`, `ext_short`), the tail and the literals
  (`tail_plus_1`, `tail_minus_1`, `literals_short`, `literals_long`, `literals_past_block`), the commands (`command_missing`,
  `command_extra`, `match_past_output`), the sizes (`orig_minus_1`, `orig_plus_1`), the header and the table (`profile`,
  `min_dist`, `reserved`, `reserved_last`, `block_size_0`, `block_size_above_max`, `num_blocks`, `boff0`, `boff1`, `payload`).
  Every one must be refused without any checksum: by `aceapex_decompress`, `aceapex d`, `axdec` and `axdec --no-check`
  (`head_fast8_reject`, `head_fast8_cli`). They are also seeds of the ClusterFuzzLite C99 and region targets.

Found while writing these claims:
- C99 decoder, one-shot `aceapex_decompress_ranges` (every version, present since the batch call exists): after a block
  failed to decode, a later range of the block decoded before it was served from the buffer the failed decode had
  overwritten - success with other bytes for that range. The persistent handle and the C++ library dropped the cached
  block first. Fixed in `c/aceapex_decode.c` (`serve`); claim `head_fast8_c99` (three ranges around a block that fails its
  digest), control `head_fast8_c99_stale_control`.
- The level-26 encoder passed a null pointer to `memcpy` for a block without commands (length 0; undefined behaviour,
  no wrong byte): found by `scripts/fast8_fuzz.cpp` under UBSan on its first run; that input is now its first seed.
