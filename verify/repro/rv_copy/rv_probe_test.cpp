// rv_probe_test.cpp - claim head_rv_probe (RV27-5): the choice between ld / sd and the call to memcpy on RISC-V (src/ax_rv_copy.h), here on any host with 8-byte
// memcpy as ld / sd. Accesses that take 1 us each, as where the kernel emulates misaligned ones: the calls are chosen, and the probe is over in 100 ms.
// Calls that take 1 us (memcpy redefined below): ld / sd are chosen. Both answers are asked for, so neither can be a constant.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <time.h>
static uint64_t ns() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec; }
static void wait_us() { const uint64_t e = ns() + 1000; while (ns() < e) {} }
static int slow_words, slow_calls;
static void* call(void* d, const void* s, size_t n) { if (slow_calls) wait_us(); return __builtin_memcpy(d, s, n); }
#define AX_RV_COPY_TEST
#define AX_RV_COPY_TRAP() (slow_words ? wait_us() : (void)0)
#define memcpy(d, s, n) call(d, s, n)
#include "ax_rv_copy.h"
#undef memcpy
int main() {
    slow_words = 1; uint64_t t = ns(); const bool a = axrv::measure(); const double ta = (double)(ns() - t) / 1e6;
    slow_words = 0; slow_calls = 1; t = ns(); const bool b = axrv::measure(); const double tb = (double)(ns() - t) / 1e6;
    const bool ok = !a && b && ta < 100 && tb < 100;
    printf("head_rv_probe\t%s\tmisaligned accesses of 1 us each: %s chosen, probe %.1f ms; calls of 1 us: %s chosen, probe %.1f ms\n", ok ? "pass" : "fail", a ? "ld / sd" : "the call", ta, b ? "ld / sd" : "the call", tb); return !ok; }
