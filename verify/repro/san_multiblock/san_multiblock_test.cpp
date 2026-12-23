// san_multiblock_test.cpp - claim head_san_multiblock (TRINITY-SANCLAIM-1): every encoder on an input of more than one block or
// chunk of its format, through the C++ library as TurboBench builds it (src/aceapex_api.cpp alone), under ASan+UBSan, every buffer of
// the exact size (the archive is copied to a buffer of its length). Origin: DENSE-OOB-1 - a read one entry past a vector at the end
// of a 2^20 chunk that no fuzzer reached (their inputs are shorter than a chunk) and only a Mac turned into a fault.
// Cases (inputs generated here, no corpus; threads 1 and 4 each):
//   fast v3 levels 1, 9, 10 and v8 level 26 - 2^20 + 65537 bytes of text (1 MiB blocks: 2)
//   default v2 levels 12, 13, 14, --ra 12, --ra-gpu 12 - 2^21 + 1 bytes, text then DNA (blocks and literal chunks)
//   DENSE v9 level 27 - 2^21 + 1 bytes, text then DNA: one block of three 2^20 chunks, and three blocks (ACEAPEX_BS=1048576)
//   CM v4 levels 21, 23 - 16 KiB + 4097 with ACEAPEX_BS=16384 (this build: ACEAPEX_ENV_TUNING) - 2 blocks
//   BWT v5 level 22 - 2^20 + 1 with ACEAPEX_BS=262144 - 5 blocks
//   BWT v7 level 22 - a ustar of three records as verify/fixtures/bwt/v7/gen7.py lays them out (20 000 B text, 8 MiB of xorshift bytes -
//     its own block; few matches keep the parse cheap under ASan -, 3 000 B text, the end blocks) with ACEAPEX_BWT7_CLD=force: every block is CLD2, the 8 MiB
//     one in eight 2^20 chunks of the DENSE-L parse (the read of DENSE-OOB-1). Its encode is one block's work whatever the threads
//     (about 40 s under ASan): compressed once with 4 threads, read with 1 and 4
//   FASTQ v6 --profile fastq - records past 4 blocks of about 32 KiB
// Reads: decompress_mt, decompress_ex VERIFY_XXH3, regions across the block multiples and the tail, the same as one ranges batch,
// the stream decoder (STREAM_VERIFY). Each archive is written to <dir> with its original for the C99 half (san_multiblock_c99.c).
// Usage: san_multiblock_test <dir>. Prints one line per case and the claim line; exit 0 only if every case is right.
#include "aceapex.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
static uint32_t X = 2463534242u;
static uint32_t rnd() { X ^= X << 13; X ^= X >> 17; X ^= X << 5; return X; }
static std::vector<uint8_t> text(size_t n) {   // words with repeats: matches at every distance class
    static const char* W[] = {"block", "chunk", "edge", "archive", "the", "of", "decoder", "region", "range", "stream", "tar", "\n"};
    std::vector<uint8_t> v; v.reserve(n);
    while (v.size() < n) { if (v.size() > 5000 && rnd() % 4 == 0) { const size_t d = 1 + rnd() % 4000, l = 8 + rnd() % 200; for (size_t i = 0; i < l && v.size() < n; i++) v.push_back(v[v.size() - d]); }
        else { const char* w = W[rnd() % 12]; for (const char* p = w; *p && v.size() < n; p++) v.push_back((uint8_t)*p); if (v.size() < n) v.push_back(' '); } }
    return v; }
static std::vector<uint8_t> mixed(size_t n) { std::vector<uint8_t> v = text(n / 2); while (v.size() < n) v.push_back("ACGT"[rnd() & 3]); return v; }
static void tar_rec(std::vector<uint8_t>& v, const char* name, const std::vector<uint8_t>& d) {   // ustar header + data + padding
    uint8_t h[512] = {0}; strcpy((char*)h, name); memcpy(h + 100, "0000644", 7); memcpy(h + 108, "0000000", 7); memcpy(h + 116, "0000000", 7);
    snprintf((char*)h + 124, 12, "%011o", (unsigned)d.size()); memcpy(h + 136, "00000000000", 11); h[156] = '0'; memcpy(h + 257, "ustar", 6); memcpy(h + 263, "00", 2);
    memset(h + 148, ' ', 8); unsigned s = 0; for (int i = 0; i < 512; i++) s += h[i]; snprintf((char*)h + 148, 8, "%06o", s);
    v.insert(v.end(), h, h + 512); v.insert(v.end(), d.begin(), d.end()); v.resize((v.size() + 511) / 512 * 512, 0); }
static std::vector<uint8_t> tar3() { std::vector<uint8_t> v, big; const std::vector<uint8_t> a = text(20000), z = text(3000);
    big = text(8u << 20);
    tar_rec(v, "a.txt", a); tar_rec(v, "big.bin", big); tar_rec(v, "z.txt", z); v.resize(v.size() + 1024, 0); return v; }
static std::vector<uint8_t> fastq(size_t want) { std::vector<uint8_t> v; char h[64];
    for (int r = 0; v.size() < want; r++) { const int hl = snprintf(h, sizeof h, "@read%d/1\n", r); v.insert(v.end(), h, h + hl);
        for (int i = 0; i < 150; i++) v.push_back("ACGT"[rnd() & 3]); v.push_back('\n'); v.push_back('+'); v.push_back('\n');
        for (int i = 0; i < 150; i++) v.push_back((uint8_t)('!' + 20 + rnd() % 20)); v.push_back('\n'); }
    return v; }
struct RC { const uint8_t* z; size_t n; };
static int64_t rd(void* c, uint64_t off, void* buf, size_t len) { RC* r = (RC*)c; if (off >= r->n) return 0; const size_t k = r->n - off < len ? r->n - off : len; memcpy(buf, r->z + off, k); return (int64_t)k; }
struct WC { const uint8_t* ref; size_t n, pos; bool bad; };
static int wr(void* c, const void* buf, size_t len) { WC* w = (WC*)c; if (w->pos + len > w->n || memcmp(w->ref + w->pos, buf, len)) w->bad = true; w->pos += len; return 0; }
static void save(const std::string& p, const uint8_t* b, size_t n) { FILE* f = fopen(p.c_str(), "wb"); if (f) { fwrite(b, 1, n, f); fclose(f); } }
static std::vector<uint8_t> g_once;   // the archive of a case compressed once (l22tar), kept for its reads with the other thread count
static int one(const std::string& dir, const char* name, const std::vector<uint8_t>& src, const char* mode, int lev, int T, const char* bs, uint64_t B, bool once) {
    const auto t0 = std::chrono::steady_clock::now();
    const size_t n = src.size(); uint8_t* in = (uint8_t*)malloc(n); memcpy(in, src.data(), n);   // exact size, not the vector's
    const bool cld = bs && !strcmp(bs, "cld"); if (cld) setenv("ACEAPEX_BWT7_CLD", "force", 1); else if (bs) setenv("ACEAPEX_BS", bs, 1);
    const size_t cap = once && !g_once.empty() ? 1 : aceapex_compress_bound(n); uint8_t* out = (uint8_t*)malloc(cap); int64_t c;
    if (once && !g_once.empty()) { c = (int64_t)g_once.size(); }
    else if (!strcmp(mode, "fastq")) c = aceapex_compress_fastq(in, n, out, cap, T);
    else if (!strcmp(mode, "ra")) c = aceapex_compress_ra(in, n, out, cap, lev, T);
    else if (!strcmp(mode, "ragpu")) c = aceapex_compress_ra_gpu(in, n, out, cap, lev, T);
    else c = aceapex_compress(in, n, out, cap, lev, once ? 4 : T);
    if (cld) unsetenv("ACEAPEX_BWT7_CLD"); else if (bs) unsetenv("ACEAPEX_BS");
    if (c <= 0) { printf("%s T%d: compress rc %lld\n", name, T, (long long)c); free(out); free(in); return 1; }
    uint8_t* z = (uint8_t*)malloc((size_t)c); memcpy(z, once && !g_once.empty() ? g_once.data() : out, (size_t)c); free(out);
    if (once && g_once.empty()) g_once.assign(z, z + c);
    uint32_t ver = 0; memcpy(&ver, z + 8, 4); int bad = 0; std::string what;
    { uint8_t* d = (uint8_t*)malloc(n); const int64_t x = aceapex_decompress_mt(z, (size_t)c, d, n, T); if (!(x == (int64_t)n && !memcmp(d, in, n))) { bad++; what += " whole"; } free(d); }
    { uint8_t* d = (uint8_t*)malloc(n); const int64_t x = aceapex_decompress_ex(z, (size_t)c, d, n, T, ACEAPEX_VERIFY_XXH3); if (!(x == (int64_t)n && !memcmp(d, in, n))) { bad++; what += " verify"; } free(d); }
    std::vector<std::pair<uint64_t, uint64_t>> rg;   // across every block multiple, the tail, the last byte
    for (uint64_t k = B; k < n; k += B) { const uint64_t o = k > 1500 ? k - 1500 : 0; rg.push_back({o, std::min<uint64_t>(3000, n - o)}); }
    rg.push_back({n - std::min<size_t>(n, 777), std::min<size_t>(n, 777)}); rg.push_back({n - 1, 1});
    int rb = 0; for (auto& r : rg) { uint8_t* d = (uint8_t*)malloc(r.second); const int64_t x = aceapex_decompress_region(z, (size_t)c, d, r.second, r.first, r.second);
        if (!(x == (int64_t)r.second && !memcmp(d, in + r.first, r.second))) rb++; free(d); }
    if (rb) { bad++; what += " region"; }
    { std::vector<aceapex_range_t> R(rg.size()); for (size_t i = 0; i < rg.size(); i++) R[i] = {rg[i].first, rg[i].second, malloc(rg[i].second), 0};
      aceapex_decompress_ranges(z, (size_t)c, R.data(), R.size(), T); int b2 = 0;
      for (auto& r : R) { if (!(r.written == (int64_t)r.length && !memcmp(r.dst, in + r.offset, r.length))) b2++; free(r.dst); }
      if (b2) { bad++; what += " ranges"; } }
    { RC r{z, (size_t)c}; WC w{in, n, 0, false}; const int64_t x = aceapex_decompress_stream(rd, &r, wr, &w, T, ACEAPEX_STREAM_VERIFY);
      if (!(x == (int64_t)n && !w.bad && w.pos == n)) { bad++; what += " stream"; } }
    printf("%s T%d: %zu -> %lld B, version %u, %zu regions, %.1f s: %s%s\n", name, T, n, (long long)c, ver, rg.size(),
           std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(), bad ? "FAIL" : "ok", what.c_str());
    if (T == 1) { save(dir + "/" + name + ".aet", z, (size_t)c); save(dir + "/" + name + ".raw", in, n); }
    free(z); free(in); return bad; }
int main(int argc, char** argv) {
    if (argc < 2) return 2; const std::string dir = argv[1];
    const std::vector<uint8_t> t21 = text((1u << 20) + 65537), m21 = mixed((2u << 20) + 1), t48 = text(16384 + 4097), t20 = text((1u << 20) + 1), fq = fastq(4 * 32768 + 400), tr = tar3();
    struct C { const char* name; const std::vector<uint8_t>* in; const char* mode; int lev; const char* bs; uint64_t B; bool once = false; } cs[] = {
        {"l1", &t21, "", 1, nullptr, 1u << 20}, {"l9", &t21, "", 9, nullptr, 1u << 20}, {"l10", &t21, "", 10, nullptr, 1u << 20}, {"l26", &t21, "", 26, nullptr, 1u << 20},
        {"l12", &m21, "", 12, nullptr, 1u << 20}, {"l13", &m21, "", 13, nullptr, 1u << 20}, {"l14", &m21, "", 14, nullptr, 1u << 20},
        {"ra12", &m21, "ra", 12, nullptr, 65536}, {"ragpu12", &m21, "ragpu", 12, nullptr, 65536},
        {"l27", &m21, "", 27, nullptr, 1u << 20}, {"l27bs", &m21, "", 27, "1048576", 1u << 20},
        {"l21", &t48, "", 21, "16384", 16384}, {"l23", &t48, "", 23, "16384", 16384}, {"l22", &t20, "", 22, "262144", 262144}, {"l22tar", &tr, "", 22, "cld", 1u << 20, true},
        {"fastq", &fq, "fastq", 0, nullptr, 32768}};
    int bad = 0, k = 0; for (auto& c : cs) for (int T : {1, 4}) { bad += one(dir, c.name, *c.in, c.mode, c.lev, T, c.bs, c.B, c.once) != 0; k++; }
    printf("head_san_multiblock_cpp\t%s\t%d/%d cases (16 cases x threads 1, 4) on inputs past one block or chunk, exact-size buffers, ASan+UBSan: whole, verify, regions, ranges, stream%s\n",
           bad ? "fail" : "pass", k - bad, k, bad ? " - see the lines above" : "");
    return bad ? 1 : 0; }
