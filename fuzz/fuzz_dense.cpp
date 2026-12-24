// fuzz_dense.cpp - libFuzzer harness of the DENSE frame decoder (src/dense/dense_codec.h, docs/FORMAT_DENSE.md 3-4;
// TRINITY-DENSEL-EMBED-1, DENSEL-LEVEL-1). Inside an archive the frames sit behind the header and table CRC32Cs, which a mutator rarely passes;
// here any input is a frame: decoded into a heap buffer of exactly the n its header claims (<= 4 MiB), so ASan sees any write past
// it, with the scratch limit of a release reader. Seeds: the frames of verify/fixtures/dense/v9 (.clusterfuzzlite/build.sh).
#include "dense/dense_codec.h"
#include <cstdint>
#include <cstdlib>
extern "C" int LLVMFuzzerTestOneInput(const uint8_t* d, size_t sz) {
    if (sz < 9) { (void)axdl::decode_frame(d, sz, nullptr, 0, 0); return 0; }
    uint64_t n = 0; for (int i = 0; i < 7; ++i) n |= (uint64_t)d[1 + i] << (8 * i);
    if (n > (4u << 20)) return 0;
    uint8_t* o = (uint8_t*)malloc(n ? (size_t)n : 1);
    (void)axdl::decode_frame(d, sz, o, n, 16u << 20);
    free(o);
    return 0;
}
