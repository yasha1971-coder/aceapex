# Security policy

## Supported versions

Only the latest release (2.13.x). Older releases get no fixes; upgrade.

## Reporting

Use GitHub private vulnerability reporting only: the **Security** tab of this repository -> **Report a vulnerability**.
Direct link: https://github.com/yasha1971-coder/aceapex/security/advisories/new
Do not open a public issue for a vulnerability.

First reply within 7 days. No fix date is promised; a fix ships in the next release and is named in CHANGELOG.md.

Include: version or commit, the archive or input that triggers it (or how to make it), the call or command, what
happened.

## What counts

- a read or write outside the buffers given to the library (any API, any input);
- a crash or an abort on any input;
- a hang: a decode that does not return on a finite input;
- on a checked path (`aceapex d`, `aceapex_decompress_stream` with `ACEAPEX_STREAM_VERIFY`): success with bytes that
  differ from the original.

## What does not

- other bytes from the raw API (`aceapex_decompress`, `aceapex_decompress_mt`, `aceapex_decompress_region`) on a
  damaged archive: it does not hash its output by design, see README, section Integrity. Use a checked path;
- slow compression or high memory use within the documented bounds;
- the research code outside `src/` and `c/` (GPU prototypes, scripts).

## Fixed in earlier releases

Moved from the README in 2.8.1 (the first screen of the README is for new users); the text as it stood there.
Each fix is also in CHANGELOG.md under its release.

Open in 2.6.5, fixed in 2.6.6 — security: the C++ library could return success with part of a block not written when it
decoded a damaged or crafted archive. Affected: the C++ library and what embeds it (lzbench, TurboBench), the CLI when it
writes to stdout (`d --out -`). Not affected: the CLI writing a file (checked by the archive's XXH3), the C99 decoder, the
Python package, the GPU library, the fast profile. Also fixed in 2.6.6: the C++ library read an archive with an unknown header
version as the current one (the CLI and the C99 decoder refused it); a DNA pack declaring exceptions without their frames
decoded to wrong bytes in the C++ library, the C99 decoder and the Python package (the CLI writing a file and the GPU
library refused it); the C99 decoder and the Python package accepted stream headers that the C++ library refuses; a
damaged block table could make a block decode another block's literals with success (all CPU decoders; the CLI writing a
file refused it by XXH3). Open in 2.6.6, fixed in 2.6.7: the GPU decoder did not check that block slices follow each
other or two stream-header rules (it refused an unknown header version; until 2.6.7: `ACEAPEX_GPU_VERIFY_XXH3`).

Open in 2.6.6, fixed in 2.6.7: on macOS the CLI reading an archive from a pipe (`d --in -`) failed with an error on
archives whose literal stream is not chunked; Linux was not affected, no wrong bytes.

Open in 2.6.4, fixed in 2.6.5 — security: a decoder built against a libzstd that has legacy-format support (the system
libzstd of Debian and Ubuntu, likely Homebrew's) handed the bytes of a crafted archive to that library's legacy (v0.x)
decoders. Affected: the C99 decoder, the Python package and the CLI or library built with `make` on such a libzstd. Not
affected: the released static binaries (zstd built without legacy support), lzbench and TurboBench builds.

Open in 2.6.3, fixed in 2.6.4 — **do not open untrusted archives through the C99 or Python decoders, region / ranges,
the CLI or `aceapex faidx` until 2.6.4**:

- The C99 and Python decoders (`c/`, `python/`), `aceapex_decompress_region` / `aceapex_decompress_ranges`, the CLI
  and `aceapex faidx` do not bound memory allocation by the archive fields, and the header checks of the C99 decoder
  are incomplete.
- The streaming decoder (`aceapex_decompress_stream`) does not cap its token buffers by the original size.
- The C99 decoder has undefined behaviour in one size check on 32-bit builds.
- `CMakeLists.txt` does not build (the CLI needs the library sources); use `make` or the build command in the README.
- Not changed in 2.6.4: the streaming decoder (`aceapex_decompress_stream`, `aceapex d --out -`) on levels 3-4 of
  non-DNA input (the 4-part literal layout) holds about half of the literal stream in memory; for untrusted archives,
  limit the memory of the process.

What is checked is listed under [Integrity](README.md#integrity): the raw API `aceapex_decompress` / `_mt` / `_stream` is fuzzed
under ASan and UBSan; the paths above are not fuzzed yet.
