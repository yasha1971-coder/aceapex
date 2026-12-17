// xxh_step_k32_test.cpp - claim head_xxh_step_k32 (GPUSAFE-2): axh_step_k32 (the GPU chain step on 32-bit halves,
// src/ax_xxh3.h) gives axh_step_k's value on 4M random inputs and on the edge values (0, all ones, the bit 47 boundary);
// -DAX_STEP_K32_BAD (shift 16 for 15) is the negative control: it must differ.
#include "ax_xxh3.h"
#include <cstdio>
int main() {
    uint64_t x = 0x9E3779B97F4A7C15ull; long diff = 0, n = 0;
    auto rnd = [&] { x ^= x << 13; x ^= x >> 7; x ^= x << 17; return x; };
    const uint64_t edge[] = {0, ~0ull, 1ull << 47, (1ull << 47) - 1, 1ull << 63, 0xFFFFFFFFull, 0x100000000ull};
    for (uint64_t a : edge) for (uint64_t b : edge) for (uint64_t k : edge) { n++; diff += axh_step_k32(a, b, k) != axh_step_k(a, b, k); }
    for (long i = 0; i < 4000000; i++) { const uint64_t a = rnd(), b = rnd(), k = rnd(); n++; diff += axh_step_k32(a, b, k) != axh_step_k(a, b, k); }
#ifdef AX_STEP_K32_BAD
    printf("head_xxh_step_k32_control\t%s\tshift 16 instead of 15: %ld of %ld steps differ\n", diff ? "pass" : "fail", diff, n);
    return 0;
#else
    printf("head_xxh_step_k32\t%s\taxh_step_k32 == axh_step_k on %ld inputs (4M random + edges): %ld differ\n", diff ? "fail" : "pass", n, diff);
    return diff ? 1 : 0;
#endif
}
