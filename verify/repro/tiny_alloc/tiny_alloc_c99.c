/* tiny_alloc_c99.c - claim head_lz_tiny_alloc, C99 part (2.7.1, LZ-TINY-1): the C99 decoder (c/aceapex_decode.c = the
 * Python package's csrc/) sizes no buffer from a chunk or slice its bytes cannot back. Inputs: verify/repro/tiny_alloc
 * (gen.py), 284 B - 6.5 KB archives whose orig grows through 100 blocks of 64 MiB; v2.7.0 asked for 268 MiB - 6.7 GB.
 * malloc / calloc / realloc are wrapped (-Wl,--wrap): every request is recorded, one above the limit is refused (NULL).
 *   mode check: t_lit4p, t_litch, t_littag, t_tokwin, t_claim through aceapex_decompress (dst = the claim, at most
 *     64 MiB), _region, _ranges, aceapex_dec_open + aceapex_dec_region. Pass: every call fails, no request above 65 MiB
 *     (t_claim: its 64 MiB + 64 B block buffer is the one legal large buffer).
 *   mode limit16 (run with ACEAPEX_LZ_MEM_LIMIT=16M): t_claim - its 64 MiB block buffer refused: every call fails with
 *     ACEAPEX_ERR_DATA (or no handle), no request above 16 MiB.
 *   mode limit65 (ACEAPEX_LZ_MEM_LIMIT=65M): t_litrans (a mode-3 chunk: no bound by bytes exists) - the 64 MiB block
 *     buffer passes, the 6.7 GB chunk is refused by the limit: ACEAPEX_ERR_DATA, no request above 65 MiB.
 * Prints one line: <claim> <pass|fail> <detail>. Usage: tiny_alloc_c99 <check|limit16|limit65> <dir> <claim name>
 */
#include "aceapex_decode.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static size_t g_max = 0, g_lim = (size_t)65 << 20;
void* __real_malloc(size_t); void* __real_calloc(size_t, size_t); void* __real_realloc(void*, size_t);
static int over(size_t n) { if (n > g_max) g_max = n; return n > g_lim; }
void* __wrap_malloc(size_t n) { return over(n) ? NULL : __real_malloc(n); }
void* __wrap_calloc(size_t a, size_t b) { size_t n = (b && a > SIZE_MAX / b) ? SIZE_MAX : a * b; return over(n) ? NULL : __real_calloc(a, b); }
void* __wrap_realloc(void* p, size_t n) { return over(n) ? NULL : __real_realloc(p, n); }

static unsigned char* slurp(const char* path, size_t* n) {
    FILE* f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long k = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char* b = (unsigned char*)__real_malloc((size_t)k ? (size_t)k : 1);
    if (b && fread(b, 1, (size_t)k, f) != (size_t)k) { free(b); b = NULL; }
    fclose(f); *n = (size_t)k; return b;
}

int main(int argc, char** argv) {
    if (argc < 4) { fprintf(stderr, "usage: %s <check|limit16|limit65> <dir> <claim>\n", argv[0]); return 2; }
    const int lim = !strcmp(argv[1], "limit16") ? 1 : !strcmp(argv[1], "limit65") ? 2 : 0; const char* dir = argv[2]; const char* id = argv[3];
    static const char* chk[] = {"t_lit4p", "t_litch", "t_littag", "t_tokwin", "t_claim"};
    static const char* l16[] = {"t_claim"}; static const char* l65[] = {"t_litrans"};
    const char** names = lim == 1 ? l16 : lim == 2 ? l65 : chk; const size_t nn = lim ? 1 : 5;
    if (lim == 1) g_lim = (size_t)16 << 20;
    const size_t cap_max = (size_t)64 << 20;
    char detail[2048] = ""; int bad = 0;
    for (size_t i = 0; i < nn; i++) {
        char path[1024]; snprintf(path, sizeof path, "%s/%s.aet", dir, names[i]);
        size_t n = 0; unsigned char* a = slurp(path, &n);
        if (!a) { printf("%s\tfail\tcannot read %s\n", id, path); return 1; }
        g_max = 0;
        const int64_t claimed = aceapex_decoded_size(a, n);
        const size_t cap = claimed > 0 ? ((uint64_t)claimed < cap_max ? (size_t)claimed : cap_max) : 0;
        unsigned char* dst = (unsigned char*)__real_malloc(cap + 64);
        const int64_t r_full = aceapex_decompress(a, n, dst, cap);
        const int64_t r_reg = aceapex_decompress_region(a, n, dst, cap ? cap : 1, 0, 1);
        aceapex_range_t rg = {0, 1, dst, 0};
        const int64_t r_rgs = aceapex_decompress_ranges(a, n, &rg, 1, 1);
        aceapex_dec_t* h = aceapex_dec_open(a, n); int64_t r_h = -100;
        if (h) { r_h = aceapex_dec_region(h, dst, cap ? cap : 1, 0, 1); aceapex_dec_close(h); }
        int ok = r_full < 0 && r_reg < 0 && (r_rgs < 0 || (r_rgs == 0 && rg.written < 0)) && (!h || r_h < 0) && g_max <= g_lim;
        /* limit mode: refused as corrupt / unsupported (ACEAPEX_ERR_DATA = -2, as the CM memory limit), no large request */
        if (lim) ok = ok && r_reg == -2 && (rg.written == -2 || r_rgs == -2) && (!h || r_h == -2);
        if (!ok) bad++;
        char line[300];
        snprintf(line, sizeof line, "%s%s %zu B: full %lld, region %lld, ranges %lld/%lld, handle %s %lld, largest request %zu B%s",
                 i ? "; " : "", names[i], n, (long long)r_full, (long long)r_reg, (long long)r_rgs, (long long)rg.written,
                 h ? "yes" : "no", (long long)(h ? r_h : 0), g_max, ok ? "" : " (FAIL)");
        strncat(detail, line, sizeof detail - strlen(detail) - 1);
        free(dst); free(a);
    }
    printf("%s\t%s\t%s (limit %zu B)\n", id, bad ? "fail" : "pass", detail, g_lim);
    return bad ? 1 : 0;
}
