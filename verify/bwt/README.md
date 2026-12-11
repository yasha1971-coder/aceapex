# verify/bwt - the BWT level (2.8.0, BWT-1)

`source.sha256` freezes what the level is ported from: H2.32 of hw-apex-bench (tag `crown2-h232-freeze` -> 423acef, PR #102,
research/crown2-bwt, MIT, Yakiv Shavidze) and libsais b1aa1fde (Apache-2.0, a product dependency with its LICENSE and NOTICE in
the packages). Not ported: `baseline_archive.*` (the libbsc wrapper of the research comparator), `phase_hooks.hpp` (includes it),
`h232_silesia.cpp` (benchmark driver). libbsc is not in the product (claim `head_bwt_no_libbsc`, planned).

What the port has to change (facts of 05.12, read from the tag):
- C++20 -> C++17 (aceapex, TurboBench and lzbench build with -std=c++17): `std::span` (library_bwt), `<bit>` - `std::endian`,
  `std::popcount` (entropy_qf);
- x86-only code: CRC32C through `_mm_crc32_*` (SSE4.2, archive_h23), SSE2/SSSE3 in entropy_qf -> a CPU check with a byte-identical
  portable path (ARM, macOS arm64, generic x86-64); `sys/mman.h` in library_bwt -> Windows;
- the research build is -O3 -march=x86-64-v3; the release package is x86-64-v2;
- `throw` inside -> every entry from the C API catches (std::bad_alloc -> ACEAPEX_ERR_MEMORY, anything else -> ACEAPEX_ERR_DATA).
The level is compiled only with AX_BWT=1 (the project's Makefile, CMake and package); a library built without it refuses level 22
and header version 5 with an error code (TurboBench and lzbench build only aceapex_api.cpp).
