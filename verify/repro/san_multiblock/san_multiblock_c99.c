/* san_multiblock_c99.c - the C99 half of head_san_multiblock: the C99 decoder (c/aceapex_decode.c) under ASan+UBSan on the archives
 * san_multiblock_test wrote (<dir>/<name>.aet with <name>.raw), exact-size buffers: whole, VERIFY, regions every 32 KiB across the
 * file and the tail, the handle's ranges. Versions it does not read (4 CM, 5 and 7 BWT, 9 DENSE) must be refused with a negative code.
 * Usage: san_multiblock_c99 <dir> <name>... */
#include "aceapex_decode.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned char* load(const char* p, size_t* n) { FILE* f = fopen(p, "rb"); unsigned char* b; if (!f) return NULL; fseek(f, 0, SEEK_END); *n = (size_t)ftell(f); fseek(f, 0, SEEK_SET);
    b = (unsigned char*)malloc(*n ? *n : 1); if (*n && fread(b, 1, *n, f) != *n) { fclose(f); free(b); return NULL; } fclose(f); return b; }
int main(int argc, char** argv) {
    int a, bad = 0, k = 0, refused = 0;
    for (a = 2; a < argc; a++) {
        char p[1024]; size_t zn, n, i, nr = 0; unsigned char *z, *in, *d; unsigned ver; int64_t x; int fb = 0;
        unsigned long long ro[256], rl[256], o;
        snprintf(p, sizeof p, "%s/%s.aet", argv[1], argv[a]); z = load(p, &zn); snprintf(p, sizeof p, "%s/%s.raw", argv[1], argv[a]); in = load(p, &n);
        k++; if (!z || !in) { printf("%s: missing\n", argv[a]); bad++; continue; }
        memcpy(&ver, z + 8, 4); d = (unsigned char*)malloc(n); x = aceapex_decompress(z, zn, d, n);
        if (ver == 4 || ver == 5 || ver == 7 || ver == 9) { printf("%s: version %u refused, rc %lld\n", argv[a], ver, (long long)x); if (x >= 0) bad++; else refused++; free(d); free(z); free(in); continue; }
        if (!(x == (int64_t)n && !memcmp(d, in, n))) fb |= 1;
        x = aceapex_decompress_ex(z, zn, d, n, 1, ACEAPEX_VERIFY_XXH3); if (!(x == (int64_t)n && !memcmp(d, in, n))) fb |= 2; free(d);
        for (o = 32768; o < n && nr < 250; o += 32768) { ro[nr] = o - 1500; rl[nr] = n - ro[nr] < 3000 ? n - ro[nr] : 3000; nr++; }
        ro[nr] = n - (n < 777 ? n : 777); rl[nr] = n < 777 ? n : 777; nr++; ro[nr] = n - 1; rl[nr] = 1; nr++;
        for (i = 0; i < nr; i++) { unsigned char* r = (unsigned char*)malloc(rl[i]); x = aceapex_decompress_region(z, zn, r, rl[i], ro[i], rl[i]); if (!(x == (int64_t)rl[i] && !memcmp(r, in + ro[i], rl[i]))) fb |= 4; free(r); }
        { aceapex_dec_t* h = aceapex_dec_open(z, zn); aceapex_range_t* R = (aceapex_range_t*)calloc(nr, sizeof *R);
          if (!h) fb |= 8; else { for (i = 0; i < nr; i++) { R[i].offset = ro[i]; R[i].length = rl[i]; R[i].dst = malloc(rl[i]); }
            aceapex_dec_ranges(h, R, nr); for (i = 0; i < nr; i++) { if (!(R[i].written == (int64_t)R[i].length && !memcmp(R[i].dst, in + R[i].offset, R[i].length))) fb |= 8; free(R[i].dst); }
            aceapex_dec_close(h); } free(R); }
        printf("%s: version %u, %zu regions: %s (flags %d)\n", argv[a], ver, nr, fb ? "FAIL" : "ok", fb); if (fb) bad++; free(z); free(in); }
    printf("head_san_multiblock_c99\t%s\t%d/%d archives through the C99 decoder under ASan+UBSan (%d of versions 4, 5, 7, 9 refused with an error code): whole, verify, regions, the handle's ranges\n",
           bad ? "fail" : "pass", k - bad, k, refused);
    return bad ? 1 : 0; }
