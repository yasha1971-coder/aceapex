// model_owner_test.cpp - regression of the 01.12 api_fuzz finding (claim head_cm_model_owner_asan): the contract section held
// a ModelX in a std::unique_ptr<Model> (Model has no virtual destructor): delete of the wrong type, the 8th-order table
// leaked on every x86 / SQLite block. Deterministic inputs: blocks whose mode makes the decoder allocate a ModelX (bit 5
// SQLite context, bit 4 x86 context with bit 1) and a Model (mode 0), bodies of fixed pseudo-random bytes, and one encode of
// each kind of block. Built with -fsanitize=address,undefined: any wrong delete or leak aborts or is reported (LSan).
// Build: g++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc verify/repro/cm/model_owner_test.cpp
#include "ax_cm_model.h"
#include <cstdio>
int main() {
    const unsigned modes[] = {0x20, 0x12, 0x00, 0x02}; int calls = 0;
    for (unsigned md : modes) {
        std::vector<uint8_t> blk(1 + 4096); blk[0] = (uint8_t)md; uint32_t s = 12345 + md;
        for (size_t i = 1; i < blk.size(); i++) { s = s * 1103515245u + 12345u; blk[i] = (uint8_t)(s >> 16); }
        std::vector<uint8_t> out(3000);
        const int r = axcm::axcm_decode_block(blk.data(), blk.size(), out.data(), out.size(), SIZE_MAX / 4); ++calls;
        if (r != 0 && r != -2) { printf("head_cm_model_owner_asan\tfail\tmode 0x%02x rc %d\n", md, r); return 1; }
    }
    std::vector<uint8_t> in(20000); for (size_t i = 0; i < in.size(); i++) in[i] = (uint8_t)("INSERT INTO t VALUES(1,'x');\n"[i % 29]);
    std::vector<uint8_t> blk; size_t need = 0; const size_t z = axcm::axcm_encode_block(in.data(), in.size(), blk, need); ++calls;
    if (!z) { printf("head_cm_model_owner_asan\tfail\tencode failed\n"); return 1; }
    printf("head_cm_model_owner_asan\tpass\t%d calls (decode of ModelX blocks: SQLite 0x20, x86 0x12; Model blocks 0x00, 0x02; one encode, mode 0x%02x) under ASan+UBSan+LSan: no wrong delete, no leak\n", calls, blk[0]);
    return 0;
}
