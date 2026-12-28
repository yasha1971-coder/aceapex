/* bt_bench.c - BLOCKTAB-2 item 4: one request of LEN bytes (default 4096) at 256 random places through a kept handle. One arm per process.
 *   bt_bench <ra|bt|seek> time  <raw> <archive>    5 passes after 250 ms of warm-up: "p50 p99" in ns; every answer compared
 *   bt_bench <ra|bt|seek> open  <raw> <archive>    median of 200 opens and closes, ns; then median of open + one read + close
 *   bt_bench <ra|bt|seek> bytes <raw> <archive>    per request: stored bytes of the zstd frames and raw chunks taken in (tables and directories not counted)
 *   bt_bench seekable <raw> <out> <frame bytes> <level>    writes a zstd seekable archive with frame checksums; prints its size and the time
 * ra: the C99 reader of this tree on --ra archives (block digest trailer); bt: ax_bt.h; seek: zstd contrib/seekable_format. */
#include <zstd.h>
static unsigned long long g_in; static int g_cnt;
static size_t b_dctx(ZSTD_DCtx* x, void* d, size_t c, const void* s, size_t n) { if (g_cnt) g_in += n; return ZSTD_decompressDCtx(x, d, c, s, n); }
#define ZSTD_decompressDCtx b_dctx
#include "../../c/aceapex_decode.c"
#undef ZSTD_decompressDCtx
#include "ax_bt.h"
#include "zstd_seekable.h"
#include <stdio.h>
#include <time.h>
static uint8_t* load(const char* p, size_t* n) { FILE* f = fopen(p, "rb"); uint8_t* b; if (!f) { perror(p); exit(2); } fseek(f, 0, SEEK_END); *n = (size_t)ftell(f); rewind(f); b = (uint8_t*)malloc(*n + 1); if (fread(b, 1, *n, f) != *n) exit(2); fclose(f); return b; }
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return 1e9 * (double)t.tv_sec + (double)t.tv_nsec; }
static int cmp(const void* a, const void* b) { const double x = *(const double*)a, y = *(const double*)b; return (x > y) - (x < y); }
static int arm; static void* op(const uint8_t* a, size_t n) { int e; if (arm == 0) return aceapex_dec_open(a, n); if (arm == 1) return bt_open(a, n, &e); { ZSTD_seekable* s = ZSTD_seekable_create(); if (ZSTD_isError(ZSTD_seekable_initBuff(s, a, n))) return 0; return s; } }
static int64_t rd(void* h, uint8_t* o, uint64_t f, size_t l) { if (arm == 0) return aceapex_dec_region((aceapex_dec_t*)h, o, l, f, l); if (arm == 1) return bt_region((Bt*)h, o, f, l); { const size_t r = ZSTD_seekable_decompress((ZSTD_seekable*)h, o, l, f); return ZSTD_isError(r) ? -1 : (int64_t)r; } }
static void cl(void* h) { if (arm == 0) aceapex_dec_close((aceapex_dec_t*)h); else if (arm == 1) bt_close((Bt*)h); else ZSTD_seekable_free((ZSTD_seekable*)h); }
int main(int c, char** v) {
    const size_t LEN = getenv("LEN") ? (size_t)atol(getenv("LEN")) : 4096; size_t xn, n, off[256]; uint8_t *x, *a, *o; int i, p; double t[256]; if (c < 5) return 2;
    if (!strcmp(v[1], "seekable")) { ZSTD_seekable_CStream* z = ZSTD_seekable_createCStream(); ZSTD_inBuffer in; ZSTD_outBuffer ou; FILE* f = fopen(v[3], "wb"); double t0; size_t r, m = 0; x = load(v[2], &xn); o = (uint8_t*)malloc(1 << 20); t0 = now(); if (ZSTD_isError(ZSTD_seekable_initCStream(z, atoi(v[5]), 1, (unsigned)atoi(v[4])))) return 1; in.src = x; in.size = xn; in.pos = 0;
        while (in.pos < in.size) { ou.dst = o; ou.size = 1 << 20; ou.pos = 0; r = ZSTD_seekable_compressStream(z, &ou, &in); if (ZSTD_isError(r)) return 1; m += fwrite(o, 1, ou.pos, f); } do { ou.dst = o; ou.size = 1 << 20; ou.pos = 0; r = ZSTD_seekable_endStream(z, &ou); if (ZSTD_isError(r)) return 1; m += fwrite(o, 1, ou.pos, f); } while (r); fclose(f); printf("%zu B, %.2f s on one thread\n", m, (now() - t0) / 1e9); return 0; }
    arm = !strcmp(v[1], "ra") ? 0 : !strcmp(v[1], "bt") ? 1 : 2; x = load(v[3], &xn); a = load(v[4], &n); o = (uint8_t*)malloc(LEN + 64); { uint64_t s = 702; for (i = 0; i < 256; i++) { s = s * 6364136223846793005ull + 1442695040888963407ull; off[i] = (size_t)((s >> 20) % (xn - LEN + 1)); } }
    if (!strcmp(v[2], "open")) { double q[200]; for (p = 0; p < 2; p++) { for (i = 0; i < 200; i++) { const double t0 = now(); void* h = op(a, n); if (!h) return 1; if (p && rd(h, o, off[i], LEN) != (int64_t)LEN) return 1; cl(h); q[i] = now() - t0; } qsort(q, 200, sizeof q[0], cmp); printf("%.0f%s", q[100], p ? "\n" : " "); } return 0; }
    { void* h = op(a, n); if (!h) return 1;
      if (!strcmp(v[2], "bytes")) { double s = 0; if (arm == 2) { double e = 0; for (i = 0; i < 256; i++) { unsigned k = ZSTD_seekable_offsetToFrameIndex((ZSTD_seekable*)h, off[i]), l = ZSTD_seekable_offsetToFrameIndex((ZSTD_seekable*)h, off[i] + LEN - 1); for (; k <= l; k++) e += (double)ZSTD_seekable_getFrameCompressedSize((ZSTD_seekable*)h, k); } printf("%.0f\n", e / 256); return 0; }
          g_cnt = 1; for (i = 0; i < 256; i++) { void* q = op(a, n); g_in = 0; if (rd(q, o, off[i], LEN) != (int64_t)LEN) return 1; s += arm == 1 ? (double)((Bt*)q)->stat_stored : (double)g_in; cl(q); } printf("%.0f\n", s / 256); return 0; }
      { const double end = now() + 250e6; do for (i = 0; i < 256; i++) if (rd(h, o, off[i], LEN) != (int64_t)LEN) return 1; while (now() < end); }
      for (p = 0; p < 5; p++) { for (i = 0; i < 256; i++) { const double t0 = now(); const int64_t r = rd(h, o, off[i], LEN); t[i] = now() - t0; if (r != (int64_t)LEN || memcmp(o, x + off[i], LEN)) return 1; } qsort(t, 256, sizeof t[0], cmp); printf("%.0f %.0f\n", t[128], t[253]); } cl(h); }
    return 0; }
