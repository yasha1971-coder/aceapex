#!/bin/bash -eu
# ClusterFuzzLite build (FREEZE-4): zstd 1.5.6 from source with the sanitizer flags (static), the C API, fuzz/fuzz_api.cpp
# linked with libFuzzer, and a seed corpus from fuzz/make_seeds.cpp. 2.6.4: fuzz_c99 - the C99 decoder (c/, = python/csrc)
# through fuzz/fuzz_c99.c; its seeds are the raw-path seeds without the selector byte plus verify/repro/c99_alloc.
# 2.6.4 step 2: fuzz_region - the C++ region / ranges / decode_streams paths (fuzz/fuzz_region.cpp), the same seeds plus
# verify/repro/cpp_alloc.
make -C "$SRC/zstd/lib" -j"$(nproc)" libzstd.a CC="$CC" CFLAGS="$CFLAGS" ZSTD_LEGACY_SUPPORT=0 > /dev/null
# 2.8.0 (BWT-1): the BWT profile (level 22, version 5) is built in - src/bwt and libsais - with its per-thread limit at 48 MiB,
# so a legitimate decode stays under the 64 MiB allocation cap of the release rule (CLAUDE.md 4.4)
BWT="-DAX_BWT -DACEAPEX_BWT_MEM_LIMIT=(48ull<<20) -DACEAPEX_BWT7_MEM_LIMIT=(48ull<<20) -Ithird_party/libsais/include"
$CC $CFLAGS -Ithird_party/libsais/include -c third_party/libsais/src/libsais.c -o libsais.o
for f in archive_h23 entropy_qf entropy_v3 library_bwt preprocess; do $CXX $CXXFLAGS -std=c++17 -Ithird_party/libsais/include -c src/bwt/$f.cpp -o bwt_$f.o; done
$CXX $CXXFLAGS -std=c++17 $BWT -I"$SRC/zstd/lib" -Isrc -c src/aceapex_api.cpp -o aceapex_api.o
ld -r -o aceapex_bwt.o bwt_*.o libsais.o
$CXX $CXXFLAGS -std=c++17 $BWT -Isrc fuzz/fuzz_api.cpp aceapex_api.o aceapex_bwt.o $LIB_FUZZING_ENGINE "$SRC/zstd/lib/libzstd.a" -lpthread -o "$OUT/fuzz_api"
$CXX $CXXFLAGS -std=c++17 $BWT -Isrc fuzz/make_seeds.cpp aceapex_api.o aceapex_bwt.o "$SRC/zstd/lib/libzstd.a" -lpthread -o make_seeds
mkdir -p seeds && ./make_seeds seeds && (cd seeds && zip -q "$OUT/fuzz_api_seed_corpus.zip" ./*)
printf '[libfuzzer]\nmax_len = 300000\nrss_limit_mb = 2560\n' > "$OUT/fuzz_api.options"
$CC $CFLAGS -std=c99 -I"$SRC/zstd/lib" -Ic -c c/aceapex_decode.c -o aceapex_decode.o
$CC $CFLAGS -std=c99 -Ic -c fuzz/fuzz_c99.c -o fuzz_c99.o
$CXX $CXXFLAGS fuzz_c99.o aceapex_decode.o $LIB_FUZZING_ENGINE "$SRC/zstd/lib/libzstd.a" -lm -o "$OUT/fuzz_c99"
mkdir -p seeds_c99 && for f in seeds/raw*; do tail -c +2 "$f" > "seeds_c99/${f##*/}"; done && cp verify/repro/c99_alloc/*.aet verify/repro/tiny_alloc/*.aet verify/repro/fast8/*.aet seeds_c99/
(cd seeds_c99 && zip -q "$OUT/fuzz_c99_seed_corpus.zip" ./*)
printf '[libfuzzer]\nmax_len = 300000\nrss_limit_mb = 2560\nmalloc_limit_mb = 128\n' > "$OUT/fuzz_c99.options"
$CXX $CXXFLAGS -std=c++17 $BWT -Isrc fuzz/fuzz_region.cpp aceapex_api.o aceapex_bwt.o $LIB_FUZZING_ENGINE "$SRC/zstd/lib/libzstd.a" -lpthread -o "$OUT/fuzz_region"
mkdir -p seeds_region && cp seeds_c99/* seeds_region/ && cp verify/repro/cpp_alloc/*.aet seeds_region/
(cd seeds_region && zip -q "$OUT/fuzz_region_seed_corpus.zip" ./*)
printf '[libfuzzer]\nmax_len = 300000\nrss_limit_mb = 2560\nmalloc_limit_mb = 128\n' > "$OUT/fuzz_region.options"
# DENSEL-LEVEL-1: fuzz_dense - the DENSE frame decoder alone (fuzz/fuzz_dense.cpp), seeds = the frames of the version-9 fixtures (block
# kind 1 of verify/fixtures/dense/v9/*.aet, behind the 8-byte digest)
$CXX $CXXFLAGS -std=c++17 -Isrc -Ithird_party/libsais/include fuzz/fuzz_dense.cpp libsais.o $LIB_FUZZING_ENGINE -o "$OUT/fuzz_dense"
mkdir -p seeds_dense && python3 - verify/fixtures/dense/v9 seeds_dense <<'PY'
import sys, os, struct, glob
for f in glob.glob(os.path.join(sys.argv[1], "*.aet")):
    a = open(f, "rb").read(); nb, = struct.unpack_from("<I", a, 24); h = 68 + 8 * (nb + 1)
    for b in range(nb):
        o0, o1 = struct.unpack_from("<QQ", a, 68 + 8 * b)
        if a[h + o0] == 1: open(os.path.join(sys.argv[2], "%s.%d" % (os.path.basename(f), b)), "wb").write(a[h + o0 + 9:h + o1])
PY
(cd seeds_dense && zip -q "$OUT/fuzz_dense_seed_corpus.zip" ./*)
printf '[libfuzzer]\nmax_len = 300000\nrss_limit_mb = 2560\nmalloc_limit_mb = 64\n' > "$OUT/fuzz_dense.options"
