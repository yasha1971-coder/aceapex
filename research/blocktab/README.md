# research/blocktab — a prototype for reads of a few KiB (BLOCKTAB-2)

Not a released format. Nothing in `src/`, `c/`, `python/` uses it, no release reads it (2.14.0 refuses it without output), and it may change or go.

- `ax_bt.h` — the layout and a C99 reader: a packed block table with a digest per block, literal chunks from 4 KiB, one zstd dictionary per kind of chunk, no frame checksums.
- `bt_write.h` — the writer: takes a version-2 archive with small blocks and the original; every part has a switch.
- `bt_test.c`, `run_tests.sh` — round trips under ASan and UBSan, damage, the control without digests, the refusal of 2.14.0.
- `bt_bench.c`, `build_bench.sh` — whole requests beside `--ra` and zstd's seekable format.
