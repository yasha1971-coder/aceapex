// fast8_fuzz.cpp - the version-8 block decoder (ax_fast.h, axf8_dec_block) against the byte-by-byte model of the
// specification (scripts/fast8_model.h), under ASan/UBSan (claim head_fast8_fuzz; FASTP7-EMBED-1).
// Seeds: level-26 archives of generated inputs (text-like, DNA-like with repeats, random, zeros, a mix; 1 B .. 96 KiB).
// Block mutants: bit flips anywhere, command fields (ll, m, source, bit 31), the three header words, extension bytes, the
// pad, a cut or extended block, a wrong output length, random bytes. Each mutant is copied to heap buffers of exactly its
// size and of exactly the output length, so a read or write outside them is an ASan report, and is decoded by both:
// the decoder and the model must agree - both refuse, or both give the same bytes. Archive mutants (header and tables)
// go through aceapex_decompress_ex + ACEAPEX_VERIFY_XXH3 and a region read: a success must be the original bytes.
// Controls: -DAXF8_NEGATIVE (the output buffer one byte short: ASan must report), -DAXF8_CONTROL_NO_PAD (the decoder
// without its pad check: the comparison with the model must report a disagreement).
// Build: g++ -O1 -g -std=c++17 -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc -o fast8_fuzz scripts/fast8_fuzz.cpp src/aceapex_api.cpp -lzstd -lpthread
// Usage: fast8_fuzz seconds [seed]
#include "aceapex.h"
#include "ax_fast.h"
#define XXH_INLINE_ALL
#include "xxhash.h"
#include "fast8_model.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <random>
static double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
static B gen(std::mt19937_64& rng, size_t n) {
    B v(n); const int kind = (int)(rng() % 5);
    static const char* w[] = {"the ", "block ", "command ", "absolute ", "source ", "digest ", "0x", "\n"};
    for (size_t i = 0; i < n; ) {
        const int k = kind == 4 ? (int)((i * 4) / (n ? n : 1)) : kind;
        if (k == 0) { const char* q = w[rng() % 8]; while (*q && i < n) v[i++] = (unsigned char)*q++; }
        else if (k == 1) { size_t r = rng() % 4 == 0 ? 1 + rng() % 600 : 1; const unsigned char c = "ACGT"[rng() % 4]; while (r-- && i < n) v[i++] = c; }
        else if (k == 2) v[i++] = (unsigned char)rng();
        else v[i++] = 0;
    }
    if (kind == 1 && n > 3000) for (int r = 0; r < 12; r++) { const size_t a = rng() % (n - 1500), b = rng() % (n - 1500); memmove(&v[b], &v[a], 1 + rng() % 1400); }
    return v;
}
int main(int argc, char** argv) {
    const double T = argc > 1 ? atof(argv[1]) : 20; std::mt19937_64 rng(argc > 2 ? strtoull(argv[2], 0, 10) : 1);
    uint64_t seeds = 0, mutants = 0, accepted = 0, rejected = 0, amut = 0, aref = 0, aok = 0; const double t0 = now(); B mo;
    while (now() - t0 < T) {
        uint32_t n = (uint32_t)(1 + rng() % (96u << 10)); if (rng() % 6 == 0) n = (uint32_t)(1 + rng() % 400);
#ifdef AXF8_NEGATIVE
        n = 70000;
#else
        if (seeds < 3) n = seeds == 0 ? 1 : seeds == 1 ? 33 : 70000;
#endif
          // always: a block without commands (the encoder's memcpy of nothing, found here by UBSan), a first match, a large block
        const B in = gen(rng, n);
        B z(aceapex_compress_bound(n)); const int64_t zs = aceapex_compress(in.data(), n, z.data(), z.size(), 26, 1);
        if (zs <= 0) { printf("COMPRESS FAILED n=%u\n", n); return 2; }
        z.resize((size_t)zs);
        axf8_arc_t a; if (axf8_open(z.data(), z.size(), &a) != 0 || a.nb != 1 || a.orig != n) { printf("VALID ARCHIVE REFUSED n=%u\n", n); return 2; }
        const size_t bo = (size_t)(a.data - z.data()), bz = z.size() - bo;      // the one block
        {   std::unique_ptr<uint8_t[]> s(new uint8_t[bz]), d(new uint8_t[n]); memcpy(s.get(), z.data() + bo, bz);
#ifdef AXF8_NEGATIVE
            { std::unique_ptr<uint8_t[]> o(new uint8_t[n - 1]); axf8_dec_block(s.get(), bz, o.get(), n); }   // the block's last byte is written past the buffer
            printf("NEGATIVE CONTROL NOT CAUGHT\n"); return 0;
#endif
            if (axf8_dec_block(s.get(), bz, d.get(), n) != n || memcmp(d.get(), in.data(), n)) { printf("DECODER WRONG on a valid block n=%u\n", n); return 2; }
            if (!model_block(s.get(), bz, mo, n) || mo.size() != n || memcmp(mo.data(), in.data(), n)) { printf("MODEL WRONG on a valid block n=%u\n", n); return 2; }
            if (XXH3_64bits(d.get(), n) != axf8_bsum(&a, 0)) { printf("DIGEST WRONG n=%u\n", n); return 2; }
            seeds++; }
        const uint32_t ncmd = r32(&z[bo]), next = r32(&z[bo + 4]);
        for (int m = 0; m < 96; m++) {
            B x(z.begin() + (long)bo, z.end()); uint32_t nn = n; const int kind = (int)(rng() % 12);
            auto cmd_at = [&]() -> size_t { return 12 + 4 * (size_t)(rng() % ncmd); };
            if (kind == 0) { int k = 1 + (int)(rng() % 6); while (k--) x[rng() % x.size()] ^= (unsigned char)(1u << (rng() % 8)); }
            else if (kind == 1 && ncmd) { const size_t p = cmd_at(); uint32_t t = r32(&x[p]); const int f = (int)(rng() % 6);
                if (f == 0) t ^= 1u << 31; else if (f == 1) t ^= 1u << (rng() % 32); else if (f == 2) t = (t & 0x800003ffu) | (uint32_t)(rng() % (2 * n + 64)) << 10;
                else if (f == 3) t = (t & ~31u) | (uint32_t)(rng() % 32); else if (f == 4) t = (t & ~0x3e0u) | (uint32_t)(rng() % 32) << 5; else t = (uint32_t)rng();
                memcpy(&x[p], &t, 4); }
            else if (kind == 2 && ncmd) { const size_t p = cmd_at(); uint32_t t = r32(&x[p]);       // the source moved around the 32-byte rule
                const uint32_t esc = t >> 31, sh = esc ? 11 : 10; uint32_t s = esc ? (t >> 11) & 0xfffff : t >> 10; s += (uint32_t)(rng() % 70) - 5;
                t = esc ? (t & 0x800007ffu) | (s & 0xfffff) << 11 : (t & 0x3ffu) | (s & 0x1fffff) << sh; memcpy(&x[p], &t, 4); }
            else if (kind == 3) { const size_t p = 4 * (size_t)(rng() % 3); uint32_t t = r32(&x[p]); t += (uint32_t)(rng() % 5) - 2; if (rng() % 8 == 0) t = (uint32_t)rng(); memcpy(&x[p], &t, 4); }
            else if (kind == 4 && next) { x[12 + 4 * (size_t)ncmd + rng() % next] = (unsigned char)(rng() % 4 ? rng() : rng() % 2 ? 255 : 0x80); }
            else if (kind == 5) x[x.size() - 1 - rng() % 64] = (unsigned char)(1 + rng() % 255);     // the pad
            else if (kind == 6) x.resize((size_t)(rng() % (x.size() + 1)));
            else if (kind == 7) { size_t L = 1 + rng() % 200; while (L--) x.push_back(rng() % 2 ? 0 : (unsigned char)rng()); }
            else if (kind == 8) nn = rng() % 2 ? (uint32_t)(1 + rng() % (n + 300)) : n + (uint32_t)(rng() % 3) - 1;
            else if (kind == 9) { const size_t p = rng() % x.size(), L = std::min<size_t>(x.size() - p, 1 + rng() % 48); for (size_t k = 0; k < L; k++) x[p + k] = (unsigned char)rng(); }
            else if (kind == 10) {                                                                   // an archive mutant: header and tables
                B y = z; const size_t fld[] = {8, 12, 20, 24, 28, 36, 40, 44, 52, 60, 68, 76, 84}; const size_t p = fld[rng() % 13];
                if (rng() % 3) y[p + rng() % 8] ^= (unsigned char)(1u << (rng() % 8)); else { uint64_t v = r64(&y[p]) + (rng() % 5) - 2; memcpy(&y[p], &v, 8); }
                std::unique_ptr<uint8_t[]> s(new uint8_t[y.size()]), d(new uint8_t[n]), g(new uint8_t[64]); memcpy(s.get(), y.data(), y.size()); amut++;
                const int64_t r = aceapex_decompress_ex(s.get(), y.size(), d.get(), n, 1, ACEAPEX_VERIFY_XXH3);
                if (r >= 0 && (r != (int64_t)n || memcmp(d.get(), in.data(), n))) { printf("ARCHIVE MUTANT: verified decode returned %lld with other bytes (n=%u, field %zu)\n", (long long)r, n, p); return 3; }
                const uint64_t len = std::min<uint32_t>(64, n), off = rng() % (n - len + 1);
                const int64_t q = aceapex_decompress_region(s.get(), y.size(), g.get(), 64, off, len);
                if (q >= 0 && (q != (int64_t)len || memcmp(g.get(), in.data() + off, len))) { printf("ARCHIVE MUTANT: region returned %lld with other bytes (n=%u, field %zu)\n", (long long)q, n, p); return 3; }
                if (r < 0 && q < 0) aref++; else aok++;
                continue; }
            else { x.resize(12 + 64 + rng() % 600); for (auto& b : x) b = (unsigned char)rng(); const uint32_t c = (uint32_t)(rng() % 40), e = (uint32_t)(rng() % 8), tl = (uint32_t)(rng() % 64);
                memcpy(&x[0], &c, 4); memcpy(&x[4], &e, 4); memcpy(&x[8], &tl, 4); memset(&x[x.size() - 64], 0, 64); nn = (uint32_t)(1 + rng() % 4000); }
            if (!nn) nn = 1;
            std::unique_ptr<uint8_t[]> s(new uint8_t[x.size() ? x.size() : 1]), d(new uint8_t[nn]); if (!x.empty()) memcpy(s.get(), x.data(), x.size());
            mutants++;
            const uint32_t r = axf8_dec_block(s.get(), x.size(), d.get(), nn);
            const bool mok = model_block(x.data(), x.size(), mo, nn);
            if ((r != 0) != mok || (mok && (r != nn || mo.size() != nn || memcmp(d.get(), mo.data(), nn)))) {
                printf("DECODER AND MODEL DISAGREE: decoder %u, model %s (n=%u, mutant kind %d, block %zu B, output %u)\n", r, mok ? "accepts" : "refuses", n, kind, x.size(), nn); return 3; }
            if (r) accepted++; else rejected++;
        }
    }
    printf("head_fast8_fuzz\tpass\t%llu valid blocks (level 26; decoder, model and digest agree with the input), %llu block mutants on exact-size buffers: decoder == the byte-by-byte model on every one (%llu refused, %llu decoded), %llu archive mutants through decompress_ex+VERIFY and a region: %llu refused, %llu right, 0 wrong; no ASan/UBSan report in %.0f s\n",
           (unsigned long long)seeds, (unsigned long long)mutants, (unsigned long long)rejected, (unsigned long long)accepted, (unsigned long long)amut, (unsigned long long)aref, (unsigned long long)aok, now() - t0);
    return 0;
}
