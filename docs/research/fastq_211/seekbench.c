/* seekbench.c - REL211-1 (FASTQ numbers for 2.11): zstd-seekable (zstd 1.6.0 contrib/seekable_format) on one input, the same
 * read pattern as fqbench.cpp: the whole input compressed at level L with frames of F bytes and frame checksums (1 thread),
 * the archive opened once (ZSTD_seekable_initBuff, a persistent handle), then 100 warm-up + N random reads of R bytes
 * (LCG seed 20261218, offset = (s >> 11) % (n - R), as fqbench), each compared with the original: p50 / p99 in microseconds.
 * SEEK_CONTROL=1: compare with the original shifted by one byte - every read must be bad (negative control).
 * Build: gcc -O3 -march=x86-64-v2 -I<zstd>/lib -I<zstd>/lib/common -I<zstd>/contrib/seekable_format seekbench.c
 *        <zstd>/contrib/seekable_format/zstdseek_compress.c <zstd>/contrib/seekable_format/zstdseek_decompress.c <libzstd.a>
 * Usage: seekbench <file> <level> <frame bytes> <N> <R> */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "zstd.h"
#include "zstd_seekable.h"
static double us_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e6 + t.tv_nsec / 1e3; }
static int cmpd(const void* a, const void* b) { double x = *(const double*)a, y = *(const double*)b; return x < y ? -1 : x > y; }
int main(int c, char** v) {
    if (c != 6) return 2;
    FILE* f = fopen(v[1], "rb"); if (!f) return 3; fseek(f, 0, SEEK_END); const size_t n = (size_t)ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char* in = malloc(n); if (!in || fread(in, 1, n, f) != n) return 3; fclose(f);
    const int lv = atoi(v[2]); const unsigned fr = (unsigned)atoi(v[3]); const int N = atoi(v[4]); const size_t R = strtoull(v[5], 0, 10);
    const size_t cap = ZSTD_compressBound(n) + n / fr * 32 + 4096; unsigned char* a = malloc(cap);
    ZSTD_seekable_CStream* cs = ZSTD_seekable_createCStream();
    if (ZSTD_isError(ZSTD_seekable_initCStream(cs, lv, 1, fr))) return 4;
    ZSTD_inBuffer ib = { in, n, 0 }; ZSTD_outBuffer ob = { a, cap, 0 }; const double t0 = us_now();
    while (ib.pos < ib.size) { size_t r = ZSTD_seekable_compressStream(cs, &ob, &ib); if (ZSTD_isError(r)) { printf("compress: %s\n", ZSTD_getErrorName(r)); return 4; } }
    size_t r; while ((r = ZSTD_seekable_endStream(cs, &ob)) != 0) if (ZSTD_isError(r)) { printf("end: %s\n", ZSTD_getErrorName(r)); return 4; }
    const double te = (us_now() - t0) / 1e6; const size_t z = ob.pos; ZSTD_seekable_freeCStream(cs);
    ZSTD_seekable* zs = ZSTD_seekable_create(); if (ZSTD_isError(ZSTD_seekable_initBuff(zs, a, z))) return 5;
    unsigned char* o = malloc(n); const size_t got = ZSTD_seekable_decompress(zs, o, n, 0);
    const int full = !ZSTD_isError(got) && got == n && !memcmp(o, in, n); free(o);
    unsigned char* w = malloc(R); double* t = malloc(sizeof(double) * N); int bad = 0; unsigned long long s = 20261218ull;
    const int ctl = getenv("SEEK_CONTROL") != NULL;
    for (int i = -100; i < N; i++) {
        s = s * 6364136223846793005ull + 1442695040888963407ull; const unsigned long long off = (s >> 11) % (n - R);
        const double u0 = us_now(); const size_t g = ZSTD_seekable_decompress(zs, w, R, off); const double u = us_now() - u0;
        if (ZSTD_isError(g) || g != R || memcmp(w, in + off + (ctl ? 1 : 0), R)) bad++;
        if (i >= 0) t[i] = u; }
    qsort(t, N, sizeof(double), cmpd);
    printf("SEEK %s n %zu level %d frame %u frames %u | archive %zu (%.4f) | compress %.1f MB/s 1 thr | whole decode %s | region %zu B x %d: p50 %.2f p99 %.2f us, bad %d\n",
           v[1], n, lv, fr, ZSTD_seekable_getNumFrames(zs), z, (double)z / n, n / te / 1e6, full ? "ok" : "FAIL", R, N, t[N / 2], t[(size_t)(N * 0.99)], bad);
    ZSTD_seekable_free(zs); return full && (ctl ? bad == N : bad == 0) ? 0 : 1; }
