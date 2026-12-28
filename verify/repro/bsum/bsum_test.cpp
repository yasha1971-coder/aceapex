// bsum_test.cpp - claims head_bsum_roundtrip and head_bsum_reject (+ controls): the block digest trailer of version 2 (BLOCKSUM-1,
// docs/FORMAT_ACEPX2.md 5.1) in the C++ library and, with -DBS_C99, in the C99 decoder on the archives the C++ run wrote.
//  roundtrip  --ra and --ra-gpu archives of generated inputs (text, DNA, random, zeros; 1 B .. 300 KB): the trailer is exactly what an
//             independent reading of 5.1 gives (this file's own parser and XXH3 of the original), sits at the end of the command stream and
//             ends the file; whole, checked, stream, regions, ranges give the original; with the trailer cut off the archive is what the
//             writer made before (same bytes in front), and reads the same; the empty input is one header; levels without --ra: no trailer.
//  reject     every byte of the trailer changed, every cut inside it: the reads of the blocks concerned are refused (a cut, the count or the reserved
//             field: every block; a digest: its block), the checked whole decode still gives the original (xxhash decides); a trailer of another
//             archive: refused; every bit of the header changed: no read with other bytes; foreign bytes, zeros,
//             a second archive, bytes behind a valid trailer: read as without them; 6000 one-byte changes of the data (4500 in a --ra-gpu
//             archive, 1500 in a --ra one): no region read returns success with other bytes; data and trailer changed together, 2000 times:
//             no read with other bytes, the magic hit or not.
//  magic      (head_bsum_magic, TRINITY-REVIEW-181) the magic damaged - each bit, alone and with foreign bytes behind, replaced, cut - together with one bit of raw
//             chunks, which have no checksum of their own: no read with other bytes; magic_flip.aet, a stored one, refused. Control -DAXBS_MAGIC_ONLY.
//  Controls: -DAXBS_NO_DIGEST (digests not compared): silent wrong regions appear; -DAXBS_SEAL_IN_REGION (the rule until
//             28.12.2026): one changed digest or the seal refuses the reads of every block.
//  local      (head_bsum_local) another block's digest or the seal changed: the read of an intact block is right.
//  frame sum  (REGION-REGR-1, head_region_frame_sum) the four bytes of a zstd frame's own checksum changed, last frame of each stream of the --ra
//             archive: with the trailer the block digests decide and every read is right; with the trailer cut off the frame's checksum decides
//             and the region is refused, as in 2.10 to 2.14. Control -DAX_REGION_FRAME_SUMS: libzstd checks the frame as well, the read with the
//             trailer is refused - so the claim sees whether the 64 KiB of a chunk are hashed for a 4 KiB read.
// Usage: bsum_test <dir>   (C++: writes <dir>/bs_*.aet + .raw; C99: reads them)
#ifdef BS_C99
#include "aceapex_decode.h"
#else
#include "aceapex.h"
#endif
#define XXH_INLINE_ALL
#include "xxhash.h"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
typedef std::vector<unsigned char> B;
static uint32_t rnd(uint64_t& s) { s = s * 6364136223846793005ull + 1442695040888963407ull; return (uint32_t)(s >> 33); }
static uint64_t rd(const unsigned char* p, int n) { uint64_t v = 0; while (n--) v = v << 8 | p[n]; return v; }
static B make(size_t n, int kind) { B v(n); uint64_t s = 7 + n + (uint64_t)kind; static const char* w[] = {"the ", "block ", "digest ", "region ", "of ", "and\n"};
    for (size_t i = 0; i < n;) { if (kind == 0) { const char* q = w[rnd(s) % 6]; while (*q && i < n) v[i++] = (unsigned char)*q++; } else if (kind == 1) { v[i] = i % 61 == 60 ? '\n' : (unsigned char)"ACGT"[rnd(s) & 3]; i++; } else if (kind == 2) v[i++] = (unsigned char)rnd(s); else v[i++] = 0; } return v; }
static size_t streams_end(const B& a) { size_t e = 68 + 64 * (size_t)rd(&a[24], 4); for (int i = 0; i < 4; i++) e += (size_t)rd(&a[36 + 8 * (size_t)i], 8); return e; }
static bool trailer_ok(const B& a, const B& x) {   // 5.1, read independently
    const size_t e = streams_end(a), nb = (size_t)rd(&a[24], 4), bs = (size_t)rd(&a[20], 4); if (a.size() != e + 24 + 8 * nb || memcmp(&a[e], "AXBSUM01", 8) || rd(&a[e + 8], 4) != nb || rd(&a[e + 12], 4)) return false;
    for (size_t b = 0; b < nb; b++) if (rd(&a[e + 16 + 8 * b], 8) != XXH3_64bits(&x[b * bs], std::min(bs, x.size() - b * bs))) return false;
    B s(a.begin(), a.begin() + 68); s.insert(s.end(), a.begin() + (long)e, a.end() - 8); return XXH3_64bits(s.data(), s.size()) == rd(&a[a.size() - 8], 8); }
static int64_t whole(const B& a, B& o, size_t n, bool v) { o.assign(n + 1, 0xA5); return v ? aceapex_decompress_ex(a.data(), a.size(), o.data(), n, 1, ACEAPEX_VERIFY_XXH3) : aceapex_decompress(a.data(), a.size(), o.data(), n); }
// 0 error, 1 right, 2 success with other bytes; region, ranges (three ranges in one call) and, in C99, the handle
static int reads(const B& a, const B& x, uint64_t off, uint64_t len, bool several = true) { B w((size_t)len); int r = 0; bool err = false;
    auto add = [&](int64_t k, const unsigned char* p, uint64_t o, uint64_t l) { if (k < 0) err = true; else if (k != (int64_t)l || memcmp(p, &x[(size_t)o], (size_t)l)) r = 2; };
    add(aceapex_decompress_region(a.data(), a.size(), w.data(), w.size(), off, len), w.data(), off, len);
    if (several) { const uint64_t l = std::min<uint64_t>(50, x.size()); B q(3 * 50 + (size_t)len); aceapex_range_t g[3] = {{0, l, &q[0], 0}, {off, len, &q[50], 0}, {x.size() - l, l, &q[50 + (size_t)len], 0}};
      const int64_t k = aceapex_decompress_ranges(a.data(), a.size(), g, 3, 1); if (k < 0) err = true; else for (auto& y : g) add(y.written, (unsigned char*)y.dst, y.offset, y.length); }
#ifdef BS_C99
    { aceapex_dec_t* h = aceapex_dec_open(a.data(), a.size()); if (!h) err = true; else { add(aceapex_dec_region(h, w.data(), w.size(), off, len), w.data(), off, len); aceapex_dec_close(h); } }
#endif
    return r == 2 ? 2 : err ? 0 : 1; }
#ifndef BS_C99
struct St { const B* a; B out; };
static int64_t rcb(void* c, uint64_t off, void* d, size_t k) { St* s = (St*)c; if (off >= s->a->size()) return 0; k = std::min<size_t>(k, s->a->size() - (size_t)off); memcpy(d, s->a->data() + off, k); return (int64_t)k; }
static int wcb(void* c, const void* d, size_t k) { St* s = (St*)c; s->out.insert(s->out.end(), (const unsigned char*)d, (const unsigned char*)d + k); return 0; }
#endif
static B load(const std::string& p) { FILE* f = fopen(p.c_str(), "rb"); B v; unsigned char b[65536]; size_t k; if (!f) return v; while ((k = fread(b, 1, sizeof b, f)) > 0) v.insert(v.end(), b, b + k); fclose(f); return v; }
static void save(const std::string& p, const B& b) { FILE* f = fopen(p.c_str(), "wb"); if (f) { fwrite(b.data(), 1, b.size(), f); fclose(f); } }
int main(int argc, char** argv) {
    if (argc < 2) return 2;
    const std::string dir = argv[1]; int ok = 0, n = 0; std::string bad; B A, X, A2; uint64_t q = 11; B A3, A4, X4;
#ifdef BS_C99
#define WHO "C99 decoder"
#define SUF "_c99"
#else
#define WHO "C++ library"
#define SUF ""
#endif
    for (size_t sz : {(size_t)1, (size_t)65535, (size_t)65536, (size_t)65537, (size_t)300000}) for (int kind = 0; kind < 4; kind++) for (int gpu = 0; gpu < 2; gpu++) {
        const B x = make(sz, kind); const std::string id = std::to_string(sz) + "_" + std::to_string(kind) + (gpu ? "g" : "r"), f = dir + "/bs_" + id; B a, o; n++;
#ifndef BS_C99
        a.resize(aceapex_compress_bound(sz)); const int64_t z = gpu ? aceapex_compress_ra_gpu(x.data(), sz, a.data(), a.size(), 12, 2) : aceapex_compress_ra(x.data(), sz, a.data(), a.size(), 12, 2);
        if (z <= 0) { bad += " enc" + id; continue; } a.resize((size_t)z); save(f + ".aet", a); save(f + ".raw", x);
        B small((size_t)z - 1); bool g = (gpu ? aceapex_compress_ra_gpu(x.data(), sz, small.data(), small.size(), 12, 2) : aceapex_compress_ra(x.data(), sz, small.data(), small.size(), 12, 2)) == ACEAPEX_ERR_BUFFER;
        { B d(aceapex_compress_bound(sz)); const int64_t k = aceapex_compress(x.data(), sz, d.data(), d.size(), 12, 2); d.resize(k > 0 ? (size_t)k : 0); g = g && k > 0 && streams_end(d) == d.size(); }   // without --ra: nothing behind the streams
        for (unsigned fl = 0; fl < 2; fl++) { St s{&a, B()}; g = g && aceapex_decompress_stream(rcb, &s, wcb, &s, 2, fl ? ACEAPEX_STREAM_VERIFY : 0) == (int64_t)sz && s.out == x; }
#else
        a = load(f + ".aet"); bool g = a.size() > 68 && load(f + ".raw") == x;
#endif
        g = g && trailer_ok(a, x); B cut(a.begin(), a.begin() + (long)streams_end(a));
        for (const B* p : {(const B*)&a, (const B*)&cut}) { for (int v = 0; v < 2; v++) g = g && whole(*p, o, sz, v) == (int64_t)sz && !memcmp(o.data(), x.data(), sz) && o[sz] == 0xA5;
            for (int i = 0; i < 20 && g; i++) { const uint64_t l = 1 + rnd(q) % std::min<size_t>(sz, 70000), f0 = rnd(q) % (sz - l + 1); g = reads(*p, x, f0, l) == 1; } }
        if (g) ok++; else bad += " " + id;
        if (sz == 300000 && kind == 0) { if (gpu) A2 = a; else { A = a; X = x; } } if (sz == 300000 && kind == 1 && !gpu) A3 = a;
        if (sz == 300000 && kind == 2 && gpu) { A4 = a; X4 = x; } }
#ifndef BS_C99
    { n++; unsigned char e[256]; if (aceapex_compress_ra(e, 0, e, sizeof e, 12, 1) == 68) ok++; else bad += " empty"; }
#endif
    // ---- reject, on the --ra archive of 300 000 B of text (5 blocks)
    const size_t E = streams_end(A), N = X.size(); int t_n = 0, t_ok = 0, f_n = 0, f_ok = 0, silent = 0, ref = 0, right = 0, both = 0; std::string rb; B o;
    // a changed trailer: the read of block 0 is refused (want 0: its own digest, the trailer's size or count) or right (want 1: another block's digest, the seal)
    int loc_n = 0, loc_ok = 0, hd_n = 0, hd_bad = 0;
    auto local = [&](const B& m, int want, const char* w) { if (want) { loc_n++; const bool r = reads(m, X, 1000, 3000, false) == 1; if (r) loc_ok++; else if (rb.empty()) rb = w; } };
    auto damaged = [&](const B& m, const char* w) { t_n++; const bool r = reads(m, X, 1000, 3000, false) == 0 && reads(m, X, 1000, 3000) == 0 && whole(m, o, N, true) == (int64_t)N && !memcmp(o.data(), X.data(), N); if (r) t_ok++; else if (rb.empty()) rb = w; };
    auto same = [&](const B& m, const char* w) { f_n++; const bool r = reads(m, X, 1000, 3000) == 1 && whole(m, o, N, true) == (int64_t)N && !memcmp(o.data(), X.data(), N); if (r) f_ok++; else if (rb.empty()) rb = w; };
    for (size_t i = E + 8; i < A.size(); i++) { B m = A; m[i] ^= (unsigned char)(1u << (i & 7)); if (i < E + 24) damaged(m, "trailer byte"); else { local(m, 1, "another block's digest or the seal");
            t_n++; if (whole(m, o, N, true) == (int64_t)N && !memcmp(o.data(), X.data(), N) && (i >= A.size() - 8 || reads(m, X, 65536 * ((i - E - 16) / 8) + 5, 100, false) == 0)) t_ok++; else if (rb.empty()) rb = "digest of the block read"; } }
    for (int i = 0; i < 68 * 8; i++) { B m = A; m[(size_t)i / 8] ^= (unsigned char)(1u << (i & 7)); for (uint64_t f0 : {(uint64_t)0, (uint64_t)65500, (uint64_t)(N - 60)}) { hd_n++; hd_bad += reads(m, X, f0, 60) == 2; } }   // every bit of the header
    for (size_t k = E + 8; k < A.size(); k++) damaged(B(A.begin(), A.begin() + (long)k), "cut trailer");
    { B m(A.begin(), A.begin() + (long)E); m.insert(m.end(), A3.begin() + (long)streams_end(A3), A3.end()); damaged(m, "trailer of another archive"); }
    for (size_t i = E; i < E + 8; i++) { B m = A; m[i] ^= 1; damaged(m, "magic byte"); }
    for (size_t k = E + 1; k < E + 8; k++) damaged(B(A.begin(), A.begin() + (long)k), "cut magic");
    same(B(A.begin(), A.begin() + (long)E), "no trailer");
    { const B c(A.begin(), A.begin() + (long)E); for (int i = 0; i < 4; i++) { B m = i == 3 ? A : c; if (i == 0) m.insert(m.end(), 200, 0); if (i == 1) m.insert(m.end(), A2.begin(), A2.end()); if (i == 2) for (int k = 0; k < 500; k++) m.push_back((unsigned char)rnd(q)); if (i == 3) m.insert(m.end(), 77, 0xEE); same(m, "foreign bytes"); } }
    // magic: raw chunks (A4: random bytes in the open profile) have no checksum of their own; the trailer's magic and the data damaged together
    int mg_n = 0, mg_silent = 0, mg_ref = 0; { const size_t e4 = streams_end(A4), n4 = X4.size(); std::vector<B> bad4;
        for (int b = 0; b < 64; b++) { B m = A4; m[e4 + (size_t)b / 8] ^= (unsigned char)(1u << (b & 7)); bad4.push_back(m); m.insert(m.end(), 100, (unsigned char)b); bad4.push_back(m); }   // every bit; the same with foreign bytes behind
        for (int k = 0; k < 4; k++) { B m = A4; for (int i = 0; i < 8; i++) m[e4 + (size_t)i] = k == 0 ? 0 : k == 1 ? 0xFF : k == 2 ? (unsigned char)rnd(q) : (unsigned char)"AXBSUM02"[i]; bad4.push_back(m); }
        for (size_t k = 1; k < 8; k++) bad4.push_back(B(A4.begin(), A4.begin() + (long)(e4 + k)));   // cut inside the magic
        for (const B& w : bad4) for (int i = 0; i < 6; i++) { B m = w; m[e4 - 1 - rnd(q) % 200000] ^= (unsigned char)(1u << (rnd(q) % 8)); int r = 0; for (uint64_t f0 = 0; f0 < n4; f0 += 60000) { const int z = reads(m, X4, f0, std::min<uint64_t>(60000, n4 - f0)); mg_n++; if (z == 2) r = 2; else if (z == 0) mg_ref++; } mg_silent += r == 2; }
#ifndef AXBS_MAGIC_ONLY
        const B s = load("verify/repro/bsum/magic_flip.aet"), sx = make(20000, 2);   // the regression input: 20000 random bytes, one bit of the data and one of the magic changed (as example_magic_flip.aet of TRINITY-REVIEW-181)
        if (s.size() < 20000 || reads(s, sx, 0, 16384) != 0 || reads(s, sx, 0, 20000) != 0) { mg_silent++; }
#endif
    }
    // the data: --ra-gpu (A2: raw and rANS pieces, no checksum of their own) and --ra (A: zstd frames, whose own checksum libzstd checks)
    int ra_silent = 0, unexplained = 0;
    for (int i = 0; i < 6000; i++) { const bool g = i % 4 != 0; const B& a = g ? A2 : A; B m = a; const size_t e = streams_end(a), at = rnd(q) % e; m[at] ^= (unsigned char)(1u << (rnd(q) % 8)); const uint64_t l = 1 + rnd(q) % 3000, f0 = rnd(q) % (N - l + 1); const int r = reads(m, X, f0, l);
        if (r == 2) { silent++; ra_silent += !g; } else if (r) right++; else ref++; }
    for (int i = 0; i < 2000; i++) { B m = A2; const size_t e = streams_end(A2), tb = e + rnd(q) % (m.size() - e); m[68 + rnd(q) % (e - 68)] ^= (unsigned char)(1u << (rnd(q) % 8)); m[tb] ^= (unsigned char)(1u << (rnd(q) % 8)); const uint64_t l = 1 + rnd(q) % 3000, f0 = rnd(q) % (N - l + 1); if (reads(m, X, f0, l) == 2) { both++; unexplained += tb >= e + 8; } }
#if !defined(AXBS_NO_DIGEST) && !defined(AXBS_SEAL_IN_REGION) && !defined(AXBS_MAGIC_ONLY)
    {   int fr = 0, with = 0, without = 0, lit = 0; size_t e = 68 + 64 * (size_t)rd(&A[24], 4);
        for (int s = 0; s < 4; s++) { e += (size_t)rd(&A[36 + 8 * (size_t)s], 8); if (!rd(&A[36 + 8 * (size_t)s], 8)) continue;
            for (size_t k = 1; k <= 4; k++) { B m = A; m[e - k] ^= 0x10; const B c(m.begin(), m.begin() + (long)E); const int64_t w = whole(c, o, N, false);
                if (w >= 0 || s != 0) { if (w >= 0) continue; }   // not a zstd frame at the end of this stream (raw or rANS chunk)
                fr++; lit += s == 0; without += reads(c, X, 0, N) == 0; with += reads(m, X, 0, N) == 1; } }
#ifdef AX_REGION_FRAME_SUMS
        printf("head_region_frame_sum" SUF "_control\t%s\t" WHO ", frame sums computed as well: %d of %d reads refused though the block digests hold\n", fr && with < fr ? "pass" : "fail", fr - with, fr); return 0;
#else
        printf("head_region_frame_sum" SUF "\t%s\t" WHO ": %d changed bytes of zstd frame checksums (%d in the literal stream): with the block digest trailer %d reads right (the digests decide), without it %d refused\n", fr >= 4 && lit == 4 && with == fr && without == fr ? "pass" : "fail", fr, lit, with, without);
#endif
    }
#endif
#if defined(AXBS_MAGIC_ONLY)
    printf("head_bsum_magic" SUF "_control\t%s\t" WHO ", the magic alone tells a trailer (BLOCKSUM-1): %d archives with the magic and the data damaged hand out other bytes with success\n", mg_silent ? "pass" : "fail", mg_silent); (void)ok; (void)ra_silent; (void)unexplained; (void)both; return 0;
#elif defined(AXBS_NO_DIGEST)
    printf("head_bsum_reject" SUF "_control\t%s\t" WHO ", digests not compared: %d of 6000 one-byte changes give a region with other bytes and success (%d of them in the zstd-framed --ra archive)\n", silent ? "pass" : "fail", silent, ra_silent); (void)ok; (void)both; (void)unexplained; return 0;
#elif defined(AXBS_SEAL_IN_REGION)
    printf("head_bsum_local" SUF "_control\t%s\t" WHO ", the seal compared in region reads: %d of %d reads of an intact block refused because another block's digest or the seal changed\n", loc_ok < loc_n ? "pass" : "fail", loc_n - loc_ok, loc_n); (void)ok; (void)ra_silent; (void)unexplained; return 0;
#else
    printf("head_bsum_roundtrip" SUF "\t%s\t" WHO ": %d/%d - --ra and --ra-gpu archives of 4 kinds x 5 sizes: the trailer equals an independent reading of FORMAT_ACEPX2 5.1; whole, checked%s, regions, ranges right with it and with it cut off%s\n", ok == n ? "pass" : "fail", ok, n,
#ifdef BS_C99
           ", handle",
#else
           ", stream; none written without --ra, none for the empty input",
#endif
           bad.c_str());
    printf("head_bsum_magic" SUF "\t%s\t" WHO ": the trailer's magic damaged (each of 64 bits, with and without foreign bytes behind, replaced, cut) together with the data of raw chunks: %d reads, %d refused, archives with other bytes %d; the stored magic_flip.aet refused\n", mg_silent == 0 && mg_ref > 0 ? "pass" : "fail", mg_n, mg_ref, mg_silent);
    // data and trailer changed together: no other bytes, also where the magic itself was hit (5.1, States)
    const bool p = t_ok == t_n && f_ok == f_n && silent == 0 && both == 0 && hd_bad == 0;
    printf("head_bsum_local" SUF "\t%s\t" WHO ": %d/%d reads of an intact block are right although another block's digest or the seal is changed (a read depends on the blocks it hands out only)\n", loc_n && loc_ok == loc_n ? "pass" : "fail", loc_ok, loc_n);
    printf("head_bsum_reject" SUF "\t%s\t" WHO ": %d/%d damaged trailers (every byte, every cut, another archive's): the reads of the blocks concerned refused, checked whole decode right; %d/%d foreign or absent ones: read as without; 6000 one-byte changes of the data (4500 in a --ra-gpu archive): silent %d, refused %d, right %d; data and trailer changed together (2000): silent %d, %d of them with the magic intact; every bit of the header changed (%d reads): silent %d%s%s\n",
           p ? "pass" : "fail", t_ok, t_n, f_ok, f_n, silent, ref, right, both, unexplained, hd_n, hd_bad, rb.empty() ? "" : "; first: ", rb.c_str());
    return ok == n && p && loc_ok == loc_n && mg_silent == 0 ? 0 : 1;
#endif
}
