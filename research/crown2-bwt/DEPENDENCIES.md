[written by ChatGPT (AI) at the author's request; checked by the author]

# CROWN-2 phase-build dependencies

This directory is a standalone research build. It neither includes the production
ACEAPEX CMake project nor changes any production codec or archive format.

| Dependency | Exact commit | License | Role |
|---|---|---|---|
| [libbsc](https://github.com/IlyaGrebnov/libbsc/tree/6542faafd0c235975e77e219c77f8227f770fe91) | `6542faafd0c235975e77e219c77f8227f770fe91` | Apache-2.0 | Unmodified BWT and QLFC_FAST API references, including its embedded libsais |
| [libsais 2.12.2](https://github.com/IlyaGrebnov/libsais/tree/b1aa1fde090e00a4e2030b9fb54198698b84e463) | `b1aa1fde090e00a4e2030b9fb54198698b84e463` | Apache-2.0 | Standalone single-thread forward construction for our implementation |

FetchContent downloads those exact commits. No libbsc implementation is copied
into our source: `baseline.cpp` and `baseline_entropy.cpp` call declarations from
the pinned `libbsc/bwt/bwt.h`, `libbsc/coder/coder.h` and `libbsc/libbsc.h`
headers. Dependency licenses remain in
their fetched source trees. No source patch, algorithm replacement, feature
macro renaming or new embedded dependency is applied to libbsc.

The build accepts CMake 3.22 on Ubuntu 22.04. The pinned libbsc upstream CMake
file requires 3.24, so our build lists the same twelve unchanged CPU sources
directly instead of editing that upstream file. OpenMP/CUDA sources and feature
definitions are absent. Standalone libsais uses its own upstream CMake target.

Build on the authorized C4 SPOT correctness/probe machine after the calibration
commit; do not treat cloud timings as ace-core performance:

```sh
cmake -S research/crown2-bwt -B /work/crown2-build \
  -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++
cmake --build /work/crown2-build --target crown2_probe -j 4
```

Both implementations and their dependency code use `Release`, `-O3`, `NDEBUG`
and `-march=x86-64-v3`; OpenMP, CUDA, `-march=native` and LTO are disabled. The
baseline calls use `LIBBSC_FEATURE_NONE`, with no multithreading or large pages.
Preserve the configure/build logs, compiler version, `compile_commands.json`,
source pins, binary hashes and all linked shared-library versions in evidence.

The retained TB-LVL-0 adapter maps `bsc 0e0` to coder 3 (`QLFC_FAST`), BWT and
LZP defaults hash=15/minimum=72, with feature `FASTMODE` (1). In the pinned
[coder dispatcher](https://github.com/IlyaGrebnov/libbsc/blob/6542faafd0c235975e77e219c77f8227f770fe91/libbsc/coder/coder.cpp)
and [inverse BWT](https://github.com/IlyaGrebnov/libbsc/blob/6542faafd0c235975e77e219c77f8227f770fe91/libbsc/bwt/bwt.cpp),
that bit does not change these CPU decoding branches: the relevant optional
branches use CUDA/multithreading, both absent from this build. It is not the
`QLFC_FAST` coder identifier. H2.1/H2.2 deliberately isolate raw-piece BWT and
entropy, without the full archive's LZP/filter pipeline. Their results therefore
cannot be converted directly into full bsc archive bytes or throughput.

## Keep the two libsais implementations isolated

libbsc embeds a libsais implementation. Linking it into the same static symbol
namespace as standalone libsais can silently substitute one implementation for
the other. To prevent that, the unchanged libbsc static archive is linked only
inside `libcrown2_baseline.so`. Hidden visibility, `-Bsymbolic`, `--exclude-libs`
and an export map expose only our `baseline_encode`, `baseline_decode`,
`baseline_decode_inplace`, `baseline_entropy_encode` and `baseline_entropy_decode`
wrappers. The own core links standalone libsais separately. This research probe
does not require a fully static executable; the historical static TurboBench
binary remains the independent full-codec known-answer control.

The cloud build must validate that `nm -D --defined-only libcrown2_baseline.so`
exports those five wrappers (and its version node), with no `libsais*` or `bsc_*`
API exports. Check `readelf -d crown2_probe`: its RPATH/RUNPATH must contain
`$ORIGIN`. Transfer `crown2_probe` and `libcrown2_baseline.so` together and verify
both SHA-256 values on ace-core before timings. Do not install or replace a
system library.

## Phase scope

`BaselineImage` contains BWT bytes, the primary index and the optional secondary
indexes returned directly by the public bsc API. It is not a bsc archive and
contains no entropy-coded payload. Both wrappers return explicit success/error.
The empty-input identity control bypasses the library and is never a timed BWT
data point.

The public inverse API is in-place. The convenience correctness wrapper
`baseline_decode(image, out, error)` copies the retained BWT into mutable `out`.
Do not time that preparation copy as part of the inverse phase: the actual codec
receives mutable QLFC output without such a copy.

For phase timing, allocate/fill `working = image.bwt` outside the timer and call
`baseline_decode_inplace(image, working, error)`. The function checks the working
length, copies the small secondary-index array, then calls `bsc_bwt_decode`.
All library inverse work and its workspace allocation/release stay inside the
timer. Give the own inverse the same preallocated output-buffer contract while
keeping its histogram/pointer workspace construction and allocation inside its
full-phase timer. Check input/output bytes outside both timers; never compare an
own traversal-only timer against the complete baseline phase. Library
initialization is performed once by preparation/correctness calls before warmed
measurements. Preserve these boundaries in the log.

The phase API by itself is not an integrity-protected archive decoder: malformed
metadata is rejected, but an arbitrary BWT-byte mutation can encode another
valid message. The research archive/probe must supply and verify its independent
checksum when implementing the corrupt-archive negative control.

## H2.2 entropy scope

Build the distinct `crown2_entropy_probe` target only after the H2.2 registration.
Its own implementation is `entropy.cpp`: four interleaved adaptive rANS lanes
over MTF/RUNA/RUNB. Neither that code nor the own inverse calls libbsc. The
reference wrapper calls the pinned coder API with `QLFC_FAST` and
`LIBBSC_FEATURE_NONE`; at these input sizes the reference itself has eight
subblocks, decoded serially with OpenMP disabled.

The reference API has no input/output length arguments. It is used only for
trusted packets produced by this encoder and bound to the C4 SHA manifest.
An outer CRC is not a claim that the reference API is safe for malicious input.
Negative controls mutate the common outer frame without calling QLFC, and
separately exercise the own decoder with malformed inner data.

The common entropy frame is exactly 32 bytes plus payload on both sides. Its
mode and n fields already cover reference side information; no extra five-byte
wrapper is added. Own RAW fallback is selected by complete serialized payload
size before measurements, with RAW winning exact ties. Report RAW separately
from rANS. These frames exclude common inverse-BWT indices, which are retained
in `bwt-metadata.json`; they are entropy representations, not final archives.

Both entropy timers include parsing/models/lookup construction, decoding and
workspace release inside the complete decoder call. Output allocation and
outer CRC/byte comparison are outside both phase timers. C4 counts user-space
instructions around the same calls, with no wall-clock throughput claim.
No previously measured H2.1 ELF or DSO is overwritten by the H2.2 build.

## H23 library/provenance clarification

The pinned libsais b1aa1fde090e00a4e2030b9fb54198698b84e463 header and LICENSE
state SPDX Apache-2.0 WITH LLVM-exception. H23 uses its public bwt_aux and
unbwt_aux APIs for both directions. The H23 target does not link crown2_core;
H21 source remains historical evidence, with its MISS unchanged.

The dictionary/E8-E9 adaptation is from our MIT-licensed xqbpb fast/ code;
see PREPROCESS_SOURCES.md and LICENSE_XQBPB. Its adaptive in-band dictionary
is fully charged; no trained fixed dictionary is introduced.

H23 QF provenance: Florin Ghido, “QLFC - A Compression Algorithm Using the
Burrows-Wheeler Transform”, DCC2005, p.459, DOI10.1109/DCC.2005.75
(https://ieeexplore.ieee.org/document/1402216). Our implementation derives a
future-rank transform and current-symbol mean frequency classes, using our
binary-rANS primitive. No libbsc entropy implementation was inspected or copied
for this own model. The pinned full libbsc remains a separately isolated public
API reference and is not an own entropy fallback.
