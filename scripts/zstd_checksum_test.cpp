// zstd_checksum_test.cpp - claim head_zstd_checksum (2.10, ZCHKD-210): the writer's zstd frames carry their content checksum,
// so a byte damaged inside a frame of the literal or offset stream is refused by the whole decode WITHOUT the XXH3 check
// (aceapex_decompress) - no silent wrong output - at levels 11-14, on text-like and DNA inputs (1 MiB each, fixed).
// 40 one-byte mutants per archive (20 in the middle half of the literal stream, 20 in the offset stream).
// Control (-DAX_ZSTD_NO_CHECKSUM, the frames of 2.9): silent wrong outputs appear - the claim must catch that.
// AX_ZSTD_CHECKSUM=0 is set: the library built without ACEAPEX_ENV_TUNING must ignore it (lzbench #336).
// Build: g++ -std=c++17 -O2 -Isrc scripts/zstd_checksum_test.cpp src/aceapex_api.cpp -lzstd -lpthread [-DAX_ZSTD_NO_CHECKSUM]
#include "aceapex.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
static uint64_t r64(const unsigned char* p) { uint64_t v; memcpy(&v, p, 8); return v; }
static uint32_t r32(const unsigned char* p) { uint32_t v; memcpy(&v, p, 4); return v; }
int main() {
    setenv("AX_ZSTD_CHECKSUM", "0", 1);
    const size_t n = 1u << 20; std::vector<unsigned char> in[2]; uint32_t s = 20261217;
    in[0].resize(n); in[1].resize(n);
    static const char* w[] = {"the ", "archive ", "block ", "decoder ", "checksum ", "of ", "and ", "region ", "ACGT", "\n"};
    for (size_t i = 0; i < n;) { s = s * 1103515245u + 12345u; const char* t = w[(s >> 16) % 10]; for (; *t && i < n; t++) in[0][i++] = (unsigned char)*t;
        if ((s >> 8) % 7 == 0 && i < n) in[0][i++] = (unsigned char)(s >> 24); }
    for (size_t i = 0; i < n; i++) { s = s * 1103515245u + 12345u; in[1][i] = (i % 61 == 60) ? '\n' : "ACGT"[(s >> 16) & 3]; }
    int total = 0, silent = 0, refused = 0, levels_refusing = 0; std::vector<unsigned char> o(n + 64);
    for (int lv = 11; lv <= 14; lv++) { int lv_ref = 0;
        for (int k = 0; k < 2; k++) {
            std::vector<unsigned char> a(aceapex_compress_bound(n)); const int64_t z = aceapex_compress(in[k].data(), n, a.data(), a.size(), lv, 2);
            if (z <= 0) { printf("head_zstd_checksum%s\tfail\tcompress level %d failed\n", "", lv); return 1; } a.resize((size_t)z);
            if (r32(&a[8]) != 2) continue;   // not the default profile
            const uint32_t nb = r32(&a[24]); const uint64_t zl = r64(&a[36]), zo = r64(&a[44]); const size_t s0 = 68 + 64 * (size_t)nb;
            for (int j = 0; j < 40; j++) { std::vector<unsigned char> m = a;
                const size_t pos = j < 20 ? s0 + zl / 4 + (size_t)j * (zl / 2) / 20 : s0 + zl + zo / 4 + (size_t)(j - 20) * (zo / 2) / 20;
                if (pos >= m.size()) continue; m[pos] ^= 0x01; total++;
                const int64_t r = aceapex_decompress(m.data(), m.size(), o.data(), n);
                if (r < 0) { refused++; lv_ref++; } else if (r != (int64_t)n || memcmp(o.data(), in[k].data(), n)) silent++; } }
        if (lv_ref) levels_refusing++; }
#ifdef AX_ZSTD_NO_CHECKSUM
    printf("head_zstd_checksum_control\t%s\tthe 2.9 frames (no checksum): %d of %d mutants decode with success to wrong bytes\n", silent ? "pass" : "fail", silent, total);
    return 0;
#else
    const bool ok = silent == 0 && levels_refusing == 4 && total >= 300;
    printf("head_zstd_checksum\t%s\t%d one-byte mutants in the literal and offset zstd frames (levels 11-14, text and DNA, 1 MiB): AX_ZSTD_CHECKSUM=0 set and ignored; aceapex_decompress without XXH3 - silent wrong outputs %d, refused %d, decoded right %d\n",
           ok ? "pass" : "fail", total, silent, refused, total - silent - refused);
    return ok ? 0 : 1;
#endif
}
