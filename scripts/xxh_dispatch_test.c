/* xxh_dispatch_test.c - claim head_xxh_dispatch (2.9.3, XXHD-293): ax_xxh3_64 / ax_xxh3_update (src/ax_xxh_dispatch.h, the
 * AVX2 kernel chosen at run time) give the values of xxHash's default XXH3_64bits / XXH3_64bits_update in the same build,
 * one-shot and streamed, on 600 buffers: lengths 0..300 one by one and random up to 4 MiB, at offsets 0..63, streamed in
 * random pieces; plus XXH3 of zero bytes = 0x2d06800538d394c2 (the empty archive's header value). The line says whether
 * this CPU took the AVX2 path (if not, only the default path is compared with itself and the claim says so).
 * Build: cc -std=c99 -O2 -Isrc scripts/xxh_dispatch_test.c   (-DAX_XXH_BAD_AVX2: the negative control, must fail)
 * -DAX_XXH_RV_TEST (claim head_xxh_rv, RV27-5; built with ASan and UBSan): the RISC-V kernel, aligned words only, on this host - every input in a buffer that
 * ends with it and begins 0 to 7 bytes before it, so that a word read outside is reported.
 * Prints one judge line: head_xxh_dispatch, or head_xxh_dispatch_control with -DAX_XXH_BAD_AVX2 (pass = the bad path caught). */
#define XXH_INLINE_ALL
#include "ax_xxh_dispatch.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint64_t rng = 20261217;
static uint64_t nx(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return rng; }
int main(void) {
    const size_t MAX = (4u << 20) + 64; unsigned char* buf = (unsigned char*)malloc(MAX); if (!buf) return 1;
    for (size_t i = 0; i < MAX; i++) buf[i] = (unsigned char)nx();
    int bad = 0, n = 0; size_t maxlen = 0;
    if (ax_xxh3_64(buf, 0) != 0x2d06800538d394c2ull) bad++;
    for (int k = 0; k < 600; k++) {
        const size_t len = k <= 300 ? (size_t)k : (size_t)(nx() % (4u << 20)), off = (size_t)(nx() % 64);
        const unsigned char* p = buf + off; const XXH64_hash_t want = XXH3_64bits(p, len);
        if (ax_xxh3_64(p, len) != want) bad++;
#ifdef AX_XXH_RV_TEST
        for (size_t o = 0; o < (len < 5000 ? 8u : 2u); o++) { const size_t l = len > 65536 ? 65536 + len % 1024 : len, h = len < 5000 ? o : off & 7; unsigned char* e = (unsigned char*)malloc(h + l + !(h + l)); if (!e) return 1;
            memcpy(e + h, p, l); if (ax_xxh3_64(e + h, l) != XXH3_64bits(p, l)) bad++; free(e); }
#endif
        XXH3_state_t st; XXH3_64bits_reset(&st); size_t pos = 0;
        while (pos < len) { size_t piece = (size_t)(nx() % (k & 1 ? 300 : (1u << 20))) + 1; if (piece > len - pos) piece = len - pos;
            ax_xxh3_update(&st, p + pos, piece); pos += piece; }
        if (XXH3_64bits_digest(&st) != want) bad++;
        n++; if (len > maxlen) maxlen = len; }
    free(buf);
#ifdef AX_XXH_BAD_AVX2
    if (!ax_xxh3_path_avx2()) printf("head_xxh_dispatch_control\tdeclared\tno AVX2 path in this build or on this CPU (aarch64, MSVC, no AVX2): nothing to break\n");
    else if (bad) printf("head_xxh_dispatch_control\tpass\tthe broken AVX2 path caught: %d of %d values differ\n", bad, 2 * n + 1);
    else printf("head_xxh_dispatch_control\tfail\tthe broken AVX2 path was not caught\n");
    return 0;
#else
#ifdef AX_XXH_RV_TEST
    printf("head_xxh_rv\t%s\tthe RISC-V kernel of XXH3 on this host: %d buffers, each also in one of its own size at offsets 0 to 7: %d values differ from XXH3_64bits\n", bad ? "fail" : "pass", n, bad); return bad != 0;
#endif
    if (bad) printf("head_xxh_dispatch\tfail\t%d of %d values differ from XXH3_64bits (AVX2 path %s)\n", bad, 2 * n + 1, ax_xxh3_path_avx2() ? "taken" : "not taken");
    else printf("head_xxh_dispatch\tpass\t%d buffers (lengths 0..300 and random up to %zu B, offsets 0..63), one-shot and streamed in random pieces: ax_xxh3 = XXH3_64bits; XXH3 of 0 bytes = 0x2d06800538d394c2; AVX2 path %s on this CPU\n",
                n, maxlen, ax_xxh3_path_avx2() ? "taken" : "NOT taken (default kernel only)");
    return bad ? 1 : 0;
#endif
}
