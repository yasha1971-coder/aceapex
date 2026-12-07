# src/bwt - the BWT level's block codec (2.8.0, BWT-1)

H2.32 of hw-apex-bench, tag `crown2-h232-freeze` -> 423acef, research/crown2-bwt (MIT, Yakiv Shavidze; sha256 of the sources in
`verify/bwt/source.sha256`), ported to C++17 for aceapex. Compiled only with AX_BWT=1. Changes against the tag, nothing else:
- `library_bwt.hpp/.cpp`: `std::span` -> `axbwt::span` (bwt_compat.hpp), `<span>` -> "bwt_compat.hpp";
- `entropy_qf.cpp`: `<bit>` -> "bwt_compat.hpp", `std::popcount` / `std::bit_width` -> `axbwt::popcount32` / `bit_width32`, the
  `static_assert(std::endian::native == little)` removed (little-endian is checked by the container at run time); the SSE2/SSSE3
  headers only where SSSE3 is available and AX_BWT_SCALAR is not defined, otherwise `bwt_sse_emul.hpp` (the 15 intrinsics on
  plain lanes, Intel's definitions);
- `archive_h23.cpp`: the SSE4.2 CRC32C (and its combine tables) only with __SSE4_2__ and without AX_BWT_SCALAR, otherwise a
  bytewise CRC-32C table (the same values);
- new: `bwt_compat.hpp`, `bwt_sse_emul.hpp`, this file; `LICENSE_XQBPB` copied from the tag (transforms taken from xqbpb).
Not ported: baseline_archive.* (libbsc), phase_hooks.hpp, h232_silesia.cpp.
Checked 05.12 (BWT-1 step 2a, yasha-context ACEAPEX/bwt1/PORT.log): the 24 reference frames of verify/fixtures/bwt encoded byte for
byte and the 14 stored frames decoded, in three builds - x86-64-v2 (SSE), AX_BWT_SCALAR, baseline x86-64 (scalar, table CRC).
