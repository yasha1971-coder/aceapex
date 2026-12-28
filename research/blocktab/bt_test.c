/* bt_test.c - BLOCKTAB-2: the prototype of ax_bt.h written and read.
 *   write <raw> <v2 archive> <out> <packed 0|1> <literal chunk> <dictionary bytes> <level>     writes, prints the sizes of the parts
 *   check <raw> <archive>          every block and 2000 random reads equal the original; the whole against the header's hash
 *   damage <raw> <archive> <n>     every bit of the header; every bit of the first group of the table and of the first directory group (at most 4096 bytes each);
 *                                  n one-bit changes over the whole file and n/4 in the dictionaries; 200 cuts: never a read that succeeds with other bytes.
 *                                  Built with -DBT_NO_DIGEST (control) such reads must appear. */
#include "../../c/aceapex_decode.c"
#include "ax_bt.h"
#include "bt_write.h"
#include <stdio.h>
#include <time.h>
static uint8_t* load(const char* p, size_t* n) { FILE* f = fopen(p, "rb"); uint8_t* b; if (!f) { perror(p); exit(2); } fseek(f, 0, SEEK_END); *n = (size_t)ftell(f); rewind(f); b = (uint8_t*)malloc(*n + 1); if (fread(b, 1, *n, f) != *n) exit(2); fclose(f); return b; }
static uint64_t rs = 28122026; static uint64_t rnd(void) { rs = rs * 6364136223846793005ull + 1442695040888963407ull; return rs >> 20; }
/* 0 error, 1 right, 2 success with other bytes */
static int rd1(const uint8_t* a, size_t n, const uint8_t* x, uint64_t off, uint64_t len, uint8_t* o) { int e, r; Bt* h = bt_open(a, n, &e); int64_t z; if (!h) return 0; z = bt_region(h, o, off, len); r = z < 0 ? 0 : z == (int64_t)len && !memcmp(o, x + off, (size_t)len) ? 1 : 2; bt_close(h); return r; }
int main(int c, char** v) {
    size_t xn, n; uint8_t *x, *a; if (c < 4) return 2; x = load(v[2], &xn); a = load(v[3], &n);
    if (!strcmp(v[1], "write")) { BtOpt op; uint8_t* o; size_t on; int e; struct timespec t0, t1; FILE* f; op.packed = atoi(v[5]); op.chunk = (uint32_t)atoi(v[6]); op.dict = (uint32_t)atoi(v[7]); op.level = atoi(v[8]); clock_gettime(CLOCK_MONOTONIC, &t0); e = bt_write(a, n, x, xn, op, &o, &on); clock_gettime(CLOCK_MONOTONIC, &t1); if (e) { printf("write: error %d\n", e); return 1; }
        f = fopen(v[4], "wb"); if (!f || fwrite(o, 1, on, f) != on || fclose(f)) return 2; { uint64_t tab = bt_rd(o + 120, 8), dirs = 0; int k; for (k = 0; k < 4; k++) dirs += BT_DIR((bt_rd(o + 56 + 8 * k, 8) + bt_rd(o + (k ? 44 : 40), 4) - 1) / bt_rd(o + (k ? 44 : 40), 4));
            printf("%zu B: table with digests %llu, directories %llu, dictionaries %llu + %llu, literals %llu, tokens %llu; %.2f s on one thread\n", on, (unsigned long long)tab, (unsigned long long)dirs, (unsigned long long)bt_rd(o + 48, 4), (unsigned long long)bt_rd(o + 52, 4), (unsigned long long)bt_rd(o + 88, 8), (unsigned long long)(bt_rd(o + 96, 8) + bt_rd(o + 104, 8) + bt_rd(o + 112, 8)), (double)(t1.tv_sec - t0.tv_sec) + 1e-9 * (double)(t1.tv_nsec - t0.tv_nsec)); } free(o); free(x); free(a); return 0; }
    if (!strcmp(v[1], "check")) { int e, bad = 0, i; uint32_t b; uint8_t* o = (uint8_t*)malloc(xn + 1); Bt* h = bt_open(a, n, &e); if (!h) { printf("check: refused %d\n", e); return 1; } if (h->orig != xn) return 1;
        for (b = 0; b < h->nb && !bad; b++) { const uint64_t f = (uint64_t)b * h->bs; const size_t l = bt_len(h, b); if (bt_region(h, o + f, f, l) != (int64_t)l) bad = 1; } if (bad || memcmp(o, x, xn) || ax_xxh3_64(o, xn) != h->xxh) bad = 1;
        for (i = 0; i < 2000 && !bad; i++) { const uint64_t l = 1 + rnd() % (xn < 200000 ? xn : 200000), f = rnd() % (xn - l + 1); if (bt_region(h, o, f, l) != (int64_t)l || memcmp(o, x + f, (size_t)l)) bad = 1; }
        printf("check: %u blocks and 2000 reads %s\n", h->nb, bad ? "FAIL" : "right"); bt_close(h); free(o); free(x); free(a); return bad; }
    { const int N = atoi(v[4]); long hd = 0, tb = 0, da = 0, di = 0, cut = 0, silent = 0, ref = 0, right = 0; uint8_t* o = (uint8_t*)malloc(1 << 20); uint64_t i, tab = bt_rd(a + 120, 8), dirs = 0, d0; const uint32_t bs = (uint32_t)bt_rd(a + 20, 4), dl = (uint32_t)bt_rd(a + 48, 4) + (uint32_t)bt_rd(a + 52, 4); int k;
      for (k = 0; k < 4; k++) dirs += BT_DIR((bt_rd(a + 56 + 8 * k, 8) + bt_rd(a + (k ? 44 : 40), 4) - 1) / bt_rd(a + (k ? 44 : 40), 4)); d0 = BT_HEAD + tab;
#define ONE(at, bit, off, len, cnt) do { int r; a[at] ^= (uint8_t)(1u << (bit)); r = rd1(a, n, x, off, len, o); a[at] ^= (uint8_t)(1u << (bit)); cnt++; if (r == 2) silent++; else if (r) right++; else ref++; } while (0)
      for (i = 0; i < 8 * BT_HEAD; i++) ONE(i / 8, i & 7, rnd() % (xn - 5000), 5000, hd);
      for (i = 0; i < 8 * (tab < 4096 ? tab : 4096); i++) ONE(BT_HEAD + i / 8, i & 7, rnd() % ((uint64_t)bs * 64 < xn - 5000 ? (uint64_t)bs * 64 : xn - 5000), 5000, tb);   /* the group directory */
      for (i = 0; i < 8 * 1024; i++) ONE(BT_HEAD + tab - 1 - (i / 8 < tab ? i / 8 : 0), i & 7, xn - 5000 - rnd() % 60000, 5000, tb);                               /* the last group: rows and digests */
      for (i = 0; i < 8 * (dirs < 1024 ? dirs : 1024); i++) ONE(d0 + i / 8, i & 7, rnd() % 60000, 5000, tb);
      for (i = 0; i < (uint64_t)N; i++) { const uint64_t at = rnd() % n, l = 1 + rnd() % 9000; ONE(at, rnd() & 7, rnd() % (xn - l), l, da); }
      if (dl) for (i = 0; i < (uint64_t)N / 4; i++) ONE(d0 + dirs + rnd() % dl, rnd() & 7, rnd() % (xn - 5000), 5000, di);
      for (i = 0; i < 200; i++) { const size_t m = (size_t)(rnd() % n); int r = rd1(a, m, x, rnd() % (xn - 5000), 5000, o); cut++; if (r == 2) silent++; else if (r) right++; else ref++; }
      printf("damage: header bits %ld, table and directory bits %ld, data %ld, dictionary %ld, cuts %ld: refused %ld, right %ld, other bytes with success %ld\n", hd, tb, da, di, cut, ref, right, silent);
      free(o); free(x); free(a);
#ifdef BT_NO_DIGEST
      printf("control (digests not compared): %s\n", silent ? "caught" : "NOT caught"); return silent == 0;
#else
      return silent != 0;
#endif
    } }
