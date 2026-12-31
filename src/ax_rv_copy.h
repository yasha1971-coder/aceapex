// ax_rv_copy.h - RISC-V: short copies by ld / sd at any address instead of calls to memcpy (RV27-4, RV27-5).
//
// With -march=rv64gc (TurboBench, distributions) the compiler must not assume that misaligned accesses are fast: memcpy(d, s, 32) at an unknown
// alignment becomes a call to the C library, twice per command of a decoder. The base ISA allows a misaligned ld and sd, but who completes them differs:
// a TH1520 (C910) does it in hardware, 2.3 times faster decoding of level 27; on other cores (SiFive U74) the kernel or the firmware emulates every
// access, far slower than the call. Neither the ISA string nor, on the measured machine, riscv_hwprobe (-1) tells. So the two copies are timed once per
// process, on the first decode, and every decoder is compiled in both forms; which one runs is decided once per frame or block, never per command.
// The probe takes some 0.3 ms where ld / sd are fast and a few ms where they are emulated (calculated).
// AX_RV_COPY is defined only for 64-bit RISC-V without __riscv_misaligned_fast: everywhere else this file is empty and the decoders are as before.
// AX_RV_COPY_FORCE=0 / 1: tests only, no probe. AX_RV_COPY_TEST: tests only, the RISC-V code on any host, ld / sd as 8-byte memcpy (sanitizers).
// AX_NO_RV_COPY: the calls to memcpy, as until 2.14.0.
#pragma once
#if (defined(__riscv) && __riscv_xlen == 64 && !defined(__riscv_misaligned_fast) && defined(__GNUC__) && !defined(AX_NO_RV_COPY)) || defined(AX_RV_COPY_TEST)
#define AX_RV_COPY 1
#include <cstdint>
#include <cstring>
#include <time.h>
namespace axrv {
#define AXRV_INL static inline __attribute__((always_inline))
#ifndef AX_RV_COPY_TEST
typedef unsigned char B4[4]; typedef unsigned char B8[8];   // the operands tell the compiler which bytes are read and written
AXRV_INL uint32_t lw(const void* p) { uint32_t v; __asm__("lw %0, %1" : "=r"(v) : "m"(*(const B4*)p)); return v; }
AXRV_INL uint64_t ld(const void* p) { uint64_t v; __asm__("ld %0, %1" : "=r"(v) : "m"(*(const B8*)p)); return v; }
AXRV_INL void sd(void* p, uint64_t v) { __asm__("sd %1, %0" : "=m"(*(B8*)p) : "r"(v)); }
#else
#ifndef AX_RV_COPY_TRAP
#define AX_RV_COPY_TRAP() ((void)0)   // the probe's test puts the time of an emulated access here
#endif
AXRV_INL uint32_t lw(const void* p) { uint32_t v; __builtin_memcpy(&v, p, 4); return v; }
AXRV_INL uint64_t ld(const void* p) { AX_RV_COPY_TRAP(); uint64_t v; __builtin_memcpy(&v, p, 8); return v; }
AXRV_INL void sd(void* p, uint64_t v) { AX_RV_COPY_TRAP(); __builtin_memcpy(p, &v, 8); }
#endif
// all words are read before one is written, as with a vector register: the source may end where the destination starts
AXRV_INL void cp16(uint8_t* d, const uint8_t* s) { const uint64_t a = ld(s), b = ld(s + 8); sd(d, a); sd(d + 8, b); }
AXRV_INL void cp32(uint8_t* d, const uint8_t* s) { const uint64_t a = ld(s), b = ld(s + 8), c = ld(s + 16), e = ld(s + 24); sd(d, a); sd(d + 8, b); sd(d + 16, c); sd(d + 24, e); }
// memcpy for a decoder compiled a second time (#define memcpy axrv::copy): 32 and 16 bytes by ld / sd; 4 and 8 bytes, the loads into a variable, by lw / ld
AXRV_INL void* copy(void* d, const void* s, size_t n) {
    if (__builtin_constant_p(n)) {
        if (n == 32) { cp32((uint8_t*)d, (const uint8_t*)s); return d; }
        if (n == 16) { cp16((uint8_t*)d, (const uint8_t*)s); return d; }
        if (n == 8) { const uint64_t v = ld(s); return __builtin_memcpy(d, &v, 8); }
        if (n == 4) { const uint32_t v = lw(s); return __builtin_memcpy(d, &v, 4); } }
    return __builtin_memcpy(d, s, n); }
#ifndef AX_RV_COPY_FORCE
inline uint64_t now_ns() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec; }
// true: 32 bytes by ld / sd at misaligned addresses take no longer than the call. Rounds grow until the clock (3 MHz on a TH1520) resolves them; the best of
// three, so that one interruption does not decide. The first round already ends it where the accesses are emulated.
__attribute__((noinline)) inline bool measure() {
    alignas(64) uint8_t a[2048 + 64], b[2048 + 64]; memset(a, 1, sizeof a); memset(b, 2, sizeof b);
    for (uint32_t n = 64;; n *= 4) { uint64_t best[2] = {~0ull, ~0ull};
        for (int r = 0; r < 3; ++r) for (int k = 0; k < 2; ++k) { const uint64_t t0 = now_ns();
            for (uint32_t i = 0; i < n; ++i) { uint8_t* const d = b + 1 + (i * 37 & 2047); const uint8_t* const s = a + 3 + (i * 53 & 2047) / 8 * 8;
                if (k) memcpy(d, s, 32); else cp32(d, s);
                __asm__ volatile("" : : "r"(d), "r"(s) : "memory"); }
            const uint64_t t = now_ns() - t0; if (t < best[k]) best[k] = t; }
        if (best[0] + best[1] >= 60000 || n >= 65536) return best[0] <= best[1]; } }
#endif
inline bool fast() {
#ifdef AX_RV_COPY_FORCE
    return AX_RV_COPY_FORCE;
#else
    static const bool v = measure(); return v;
#endif
}
}   // namespace axrv
#endif
