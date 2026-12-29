// ranges_local_test.cpp - claims head_ranges_local (+ control) and, with -DRL_C99 (the archives the C++ run wrote), head_ranges_local_c99: in a batch a damaged block
// refuses the ranges that need it and no other (RANGES-1; aceapex.h: "one bad range does not fail the batch").
//  The measure is aceapex_decompress_region: after a change of one bit - of the data, of the block table, of a digest - every range of a batch must have the outcome
//  of the same range read alone: refused where that is refused, else its length and the right bytes. Batches of 60 ranges (one lane; 6 and 16 on levels 21 and 22) and of 700 (four), lying
//  close together so that groups hold many blocks, with ranges of one byte to several blocks. Archives: blocks of 4 and 64 KiB, --ra, --ra-gpu, the default levels, and
//  the profiles with their own block digests (levels 1, 21, 22, 26, fastq).
//  Control -DAX_RANGES_GROUP (until 2.14.0: the group fails as a whole, and with it groups decoded later): ranges refused that are readable alone.
// Usage: ranges_local_test <dir>
#ifdef RL_C99
#include "aceapex_decode.h"
#define WHO "C99 decoder"
#define SUF "_c99"
#else
#include "aceapex.h"
#define WHO "C++ library"
#define SUF ""
#endif
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
typedef std::vector<unsigned char> B;
static uint32_t rnd(uint64_t& s) { s = s * 6364136223846793005ull + 1442695040888963407ull; return (uint32_t)(s >> 33); }
static B load(const std::string& p) { FILE* f = fopen(p.c_str(), "rb"); B v; unsigned char b[65536]; size_t k; if (!f) return v; while ((k = fread(b, 1, sizeof b, f)) > 0) v.insert(v.end(), b, b + k); fclose(f); return v; }
static B make(size_t n, int kind) { B v; uint64_t s = 3 + (uint64_t)kind; v.reserve(n + 400); static const char* w[] = {"range ", "batch ", "block ", "alone ", "refused ", "read\n"};
    while (v.size() < n) { if (kind == 0) { const char* q = w[rnd(s) % 6]; while (*q) v.push_back((unsigned char)*q++); char d[16]; snprintf(d, sizeof d, "%u ", rnd(s) % 100000); for (char* c = d; *c; c++) v.push_back((unsigned char)*c); }
        else if (kind == 1) v.push_back(v.size() % 61 == 60 ? '\n' : (unsigned char)"ACGT"[rnd(s) & 3]);
        else { char h[64]; int k = snprintf(h, sizeof h, "@run.%zu\n", v.size()); v.insert(v.end(), h, h + k); for (int i = 0; i < 100; i++) v.push_back((unsigned char)"ACGT"[rnd(s) & 3]); v.push_back('\n'); v.push_back('+'); v.push_back('\n'); for (int i = 0; i < 100; i++) v.push_back((unsigned char)(33 + 25 + rnd(s) % 15)); v.push_back('\n'); } }
    v.resize(n); return v; }
int main(int argc, char** argv) {
    if (argc < 2) return 2; const std::string dir = argv[1]; const size_t N = 3u << 20; const B src[3] = {make(N, 0), make(N, 1), make(N, 2)};
    struct K { const char* name; int kind, mode, level; const char* bs; } ks[] = {{"text.4k", 0, 0, 12, "4096"}, {"dna.4k", 1, 0, 12, "4096"}, {"text.64k", 0, 0, 12, "65536"}, {"text.ra", 0, 1, 12, 0}, {"dna.ra", 1, 1, 12, 0}, {"text.ra-gpu", 0, 2, 12, 0},
        {"dna.ra-gpu", 1, 2, 12, 0}, {"text.l12", 0, 0, 12, 0}, {"dna.l14", 1, 0, 14, 0}, {"text.l1", 0, 0, 1, 0}, {"text.l26", 0, 0, 26, 0}, {"text.l22", 0, 0, 22, 0}, {"text.l21", 0, 0, 21, 0}, {"reads.fastq", 2, 3, 0, 0}};
    long lost = 0, wrong = 0, extra = 0, refused = 0, right = 0, batches = 0, used = 0, skipped = 0; std::string bad; uint64_t q = 9;
    for (const K& k : ks) { const B& x = src[k.kind]; const std::string f = dir + "/rl_" + k.name; B a;
#ifndef RL_C99
        a.resize(aceapex_compress_bound(N)); if (k.bs) { setenv("ACEAPEX_BS", k.bs, 1); setenv("LIT_CHUNK", "65536", 1); setenv("FSE_CHUNK", "4096", 1); }
        const int64_t z = k.mode == 1 ? aceapex_compress_ra(x.data(), N, a.data(), a.size(), k.level, 4) : k.mode == 2 ? aceapex_compress_ra_gpu(x.data(), N, a.data(), a.size(), k.level, 4) : k.mode == 3 ? aceapex_compress_fastq(x.data(), N, a.data(), a.size(), 4) : aceapex_compress(x.data(), N, a.data(), a.size(), k.level, 4);
        unsetenv("ACEAPEX_BS"); unsetenv("LIT_CHUNK"); unsetenv("FSE_CHUNK"); if (z <= 0) { bad += std::string(" compress:") + k.name; continue; } a.resize((size_t)z);
        if (FILE* o = fopen(f.c_str(), "wb")) { fwrite(a.data(), 1, a.size(), o); fclose(o); }
#else
        a = load(f); if (a.empty()) { bad += std::string(" none:") + k.name; continue; }
#endif
        const int rounds = k.level == 21 ? 2 : k.bs || k.mode == 1 || k.mode == 2 ? 13 : 5;
#ifdef AX_RANGES_GROUP
        if (!k.bs) continue;   // the control: two archives are enough
#endif
        const size_t body = 68 + 64; long l0 = lost, e0 = extra, w0 = wrong; bool reads = true;
        for (int r = 0; r < rounds && reads; r++) { B m = a; if (r) { const size_t at = r % 6 == 1 ? 68 + rnd(q) % 4000 : r % 6 == 2 ? a.size() - 1 - rnd(q) % 300 : body + rnd(q) % (a.size() - body); m[at] ^= (unsigned char)(1u << (rnd(q) % 8)); }   // round 0: intact
            for (size_t cnt : {(size_t)60, (size_t)700}) { if (k.level == 21 || k.level == 22) { if (cnt == 700) continue; cnt = k.level == 21 ? 6 : 16; }   // blocks of 8 MiB: a read decodes the whole input
                std::vector<aceapex_range_t> g(cnt); B out(cnt * 9000, 0x5A), one(9000); const uint64_t base = rnd(q) % (N / 2), wide = cnt <= 60 ? 300000 : N - base - 9000;
                for (size_t i = 0; i < cnt; i++) g[i] = {base + rnd(q) % wide, 1 + (i % 9 ? rnd(q) % 900 : rnd(q) % 9000), &out[i * 9000], 77};
                const int64_t n = aceapex_decompress_ranges(m.data(), m.size(), g.data(), cnt, 4); int64_t okn = 0; batches++;
                if (r == 0 && n < 0) { reads = false; skipped++; break; }   // a profile this decoder does not read
                for (size_t i = 0; i < cnt; i++) { const uint64_t len = g[i].length; const int64_t alone = aceapex_decompress_region(m.data(), m.size(), one.data(), one.size(), g[i].offset, len); const bool got = n >= 0 && g[i].written == (int64_t)len; okn += got;
                    if (got && memcmp(g[i].dst, &x[g[i].offset], (size_t)len)) wrong += alone != (int64_t)len || memcmp(one.data(), g[i].dst, (size_t)len) != 0;   // without digests a read alone may hand out the same damage
                    if (n >= 0 && !got && g[i].written >= 0) wrong++;
                    if (alone == (int64_t)len && !got) lost++; else if (alone < 0 && got) extra++; else if (got) right++; else refused++; }
                if (n >= 0 && n != okn) wrong++; } }
        used += reads; if (lost != l0 || extra != e0 || wrong != w0) bad += std::string(" ") + k.name + ":" + std::to_string(lost - l0) + "/" + std::to_string(extra - e0) + "/" + std::to_string(wrong - w0); }
#ifdef AX_RANGES_GROUP
    printf("head_ranges_local" SUF "_control\t%s\t" WHO ", a group fails as a whole (until 2.14.0): %ld ranges refused in the batch are readable alone\n", lost ? "pass" : "fail", lost); (void)right; return 0;
#else
    const bool ok = !lost && !wrong && !extra && refused > 0 && right > 0 && used >= 9;
    printf("head_ranges_local" SUF "\t%s\t" WHO ": %ld batches on %ld kinds of archives (%ld not read by this decoder), one bit changed: every range as if read alone - %ld right, %ld refused; refused only in the batch %ld, only alone %ld, wrong %ld%s%s\n", ok ? "pass" : "fail", batches, used, skipped, right, refused, lost, extra, wrong, bad.empty() ? "" : "; ", bad.c_str()); return ok ? 0 : 1;
#endif
}
