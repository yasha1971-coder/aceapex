// c99_xxh_tool.cpp - helper of scripts/c99_xxh_test.sh (claim head_c99_xxh, 2.9.2, C99XXH-1): the C++ library side.
//   gen <raw> <a1.aet> <a12.aet>    1 MiB of text-like bytes (fixed), level 1 (FAST, header version 3) and level 12 (version 2)
//   muts <a.aet> <dir>              one-byte mutants by part: header, literal, distance, length (and the block / stream
//                                   tables); prints "<file>\t<part>" per mutant
//   dec <a.aet> <raw>               the C++ library's verified whole decode (aceapex_decompress_ex + ACEAPEX_VERIFY_XXH3, what
//                                   the CLI's `d` checks): prints "<rc> <equal>" (equal = output == raw, 1/0; -1 on error)
// Version 3 (FORMAT_FAST.md): payload at 68 + 8 (nb + 1); block = u32 ntok, next, tail, u32 tok[ntok] (ll bits 0..5,
// mc bits 6..11, d bits 12..31), ext[next], lit[]. Version 2: four streams after the BlockOffsets table (64 B per block):
// literals, offsets (distances), lengths, commands.
#include "aceapex.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
static std::vector<unsigned char> rd(const char* f) { std::vector<unsigned char> v; FILE* p = fopen(f, "rb"); if (!p) return v;
    fseek(p, 0, SEEK_END); long n = ftell(p); fseek(p, 0, SEEK_SET); v.resize(n); if (n && fread(v.data(), 1, n, p) != (size_t)n) v.clear(); fclose(p); return v; }
static void wr(const std::string& f, const unsigned char* b, size_t n) { FILE* p = fopen(f.c_str(), "wb"); if (n) fwrite(b, 1, n, p); fclose(p); }
static uint32_t r32(const unsigned char* p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint64_t r64(const unsigned char* p) { uint64_t v; memcpy(&v, p, 8); return v; }
int main(int argc, char** argv) {
    if (argc == 5 && !strcmp(argv[1], "gen")) {
        const size_t n = 1u << 20; std::vector<unsigned char> in(n); uint32_t s = 20261216;
        static const char* w[] = {"the ", "archive ", "block ", "decoder ", "checksum ", "of ", "and ", "region ", "ACGT", "\n"};
        for (size_t i = 0; i < n;) { s = s * 1103515245u + 12345u; const char* t = w[(s >> 16) % 10]; for (; *t && i < n; t++) in[i++] = (unsigned char)*t;
            if ((s >> 8) % 7 == 0 && i < n) in[i++] = (unsigned char)(s >> 24); }   // some noise so literals stay
        wr(argv[2], in.data(), n);
        for (int k = 0; k < 2; k++) { const int lv = k ? 12 : 1; std::vector<unsigned char> a(aceapex_compress_bound(n));
            const int64_t z = aceapex_compress(in.data(), n, a.data(), a.size(), lv, 1); if (z <= 0) { printf("compress %d failed %lld\n", lv, (long long)z); return 1; }
            wr(argv[3 + k], a.data(), (size_t)z); }
        return 0; }
    if (argc == 4 && !strcmp(argv[1], "muts")) {
        const std::vector<unsigned char> a = rd(argv[2]); if (a.size() < 68) return 1;
        const uint32_t ver = r32(&a[8]), nb = r32(&a[24]); int id = 0;
        auto mut = [&](const char* part, size_t pos, unsigned char x) { if (pos >= a.size()) return; std::vector<unsigned char> m = a; m[pos] ^= x;
            const std::string f = std::string(argv[3]) + "/m" + std::to_string(id++) + ".aet"; wr(f, m.data(), m.size()); printf("%s\t%s\n", f.c_str(), part); };
        for (size_t p : {12, 16, 20, 24, 28, 31, 35}) mut("header", p, 0x01);           // orig_size, block_size, num_blocks, xxh3, (v3: profile)
        if (ver == 3) {
            const size_t pay = 68 + 8 * ((size_t)nb + 1);
            for (uint32_t b = 0; b < nb && b < 4; b++) {
                const size_t s = pay + r64(&a[68 + 8 * b]); if (s + 12 > a.size()) break;
                const uint32_t ntok = r32(&a[s]), next = r32(&a[s + 4]); const size_t tok = s + 12, lit = tok + 4 * (size_t)ntok + next;
                for (int k = 0; k < 8; k++) {
                    const size_t t = tok + 4 * (size_t)((k * 997 + b * 31) % (ntok ? ntok : 1));
                    mut("distance", t + 2, 0x10);   // d bits 4..11 (tok bits 16..23)
                    mut("length", t + 0, 0x40);     // mc bit 0 (tok bit 6)
                    mut("literal", lit + (size_t)(k * 211 + b * 17) % 4000, 0x01); }
                mut("block_header", s, 0x01); }
            mut("block_table", 68 + 8, 0x01);
        } else {
            const uint64_t zl = r64(&a[36]), zo = r64(&a[44]), zn = r64(&a[52]); const size_t s0 = 68 + 64 * (size_t)nb;
            const size_t lit = s0, off = s0 + zl, len = off + zo, cmd = len + zn;
            for (int k = 0; k < 24; k++) { mut("literal", lit + (size_t)(k * 2711) % (zl ? zl : 1), 0x01); mut("distance", off + (size_t)(k * 389) % (zo ? zo : 1), 0x01);
                mut("length", len + (size_t)(k * 211) % (zn ? zn : 1), 0x01); mut("command", cmd + (size_t)(k * 97) % 64, 0x01); }
            mut("block_table", 68 + 8, 0x01);
        }
        return 0; }
    if (argc == 4 && !strcmp(argv[1], "dec")) {
        const std::vector<unsigned char> a = rd(argv[2]), raw = rd(argv[3]);
        if (a.size() < 68) { printf("%d -1\n", ACEAPEX_ERR_DATA); return 0; }
        const uint64_t hs = r64(&a[12]);   // the header's orig_size, as axdec sizes its buffer (aceapex_decoded_size)
        if (hs > (64ull << 20)) { printf("%d -1\n", ACEAPEX_ERR_DATA); return 0; }
        const int64_t sz = (int64_t)hs;
        std::vector<unsigned char> o((size_t)sz + 1); const int64_t r = aceapex_decompress_ex(a.data(), a.size(), o.data(), (size_t)sz, 1, ACEAPEX_VERIFY_XXH3);
        printf("%lld %d\n", (long long)r, r < 0 ? -1 : (r == (int64_t)raw.size() && !memcmp(o.data(), raw.data(), raw.size())) ? 1 : 0); return 0; }
    fprintf(stderr, "usage: see the header\n"); return 2;
}
