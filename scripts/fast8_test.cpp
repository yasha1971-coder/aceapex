// fast8_test.cpp - claims head_fast8_roundtrip and head_fast8_reject (FASTP7-EMBED-1: header version 8, level 26,
// docs/FORMAT_FAST.md 7), on generated inputs (no corpus).
//  roundtrip: four kinds of input (text-like, DNA-like with repeats, random, zeros) at sizes around the 32-byte source
//             rule, the 128-byte merge and the 1 MiB block: level 26 -> version 8 / profile 5 / min_dist 32, inside
//             aceapex_compress_bound, not larger than the level-9 archive plus its digests (the cap, 7.5), the same
//             bytes at 1 and 3 threads; aceapex_decompress and aceapex_decompress_ex + VERIFY at 1, 2 and the default
//             thread count; 200 regions, a 64-range batch, the stream decoder with and without its check;
//             aceapex_decode_streams refused; a short output buffer refused. Every block of every archive is also
//             decoded by the byte-by-byte model below, written from the specification, and compared.
//  reject:    (a) hand-built blocks: one valid base (normal command, the three escape forms, both extensions, an
//             overlapping match, a source exactly 32 bytes behind) decodes to the model's bytes; each mutant breaks one
//             rule of 7.3 / 7.2 / 7.1 and must be refused by the unchecked decode (aceapex_decompress);
//             (b) 3000 one-byte flips of a 3-block archive through every checked read (aceapex_decompress_ex + VERIFY,
//             regions, a ranges batch, the stream with ACEAPEX_STREAM_VERIFY): none may return success with other
//             bytes; truncations refused.
//  Control -DAX_FAST8_NO_SUM -DAXF8_CONTROL_NO_PAD (digests not compared, pad not checked): silent wrong outputs
//             appear and the pad mutant is accepted -> head_fast8_reject_control.
// Usage: fast8_test [dir]   (dir: archives and originals are written there for head_fast8_c99 and head_fast8_cli)
#include "aceapex.h"
#define XXH_INLINE_ALL
#include "xxhash.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include "fast8_model.h"   // B, r32, r64, model_block: the byte-by-byte model of FORMAT_FAST 7.2 / 7.3
static uint32_t rnd(uint64_t& s) { s = s * 6364136223846793005ull + 1442695040888963407ull; return (uint32_t)(s >> 33); }
static void w32(B& b, uint32_t v) { for (int i = 0; i < 4; i++) b.push_back((unsigned char)(v >> (8 * i))); }
static void w64(B& b, uint64_t v) { for (int i = 0; i < 8; i++) b.push_back((unsigned char)(v >> (8 * i))); }
static B make(size_t n, int kind, uint64_t& s) {
    B v(n);
    if (kind == 0) { const char* w[] = {"the ", "block ", "command ", "absolute ", "source ", "digest ", "0x", "\n"}; size_t i = 0;
        while (i < n) { const char* q = w[rnd(s) % 8]; for (const char* p = q; *p && i < n; p++) v[i++] = (unsigned char)*p; } }
    else if (kind == 1) { size_t i = 0; while (i < n) { const uint32_t k = (rnd(s) % 4 == 0) ? 1 + rnd(s) % 2000 : 1; const unsigned char c = "ACGT"[rnd(s) % 4]; for (uint32_t j = 0; j < k && i < n; j++) v[i++] = c; }
        for (int r = 0; r < 64 && n > 10000; r++) { const size_t a = rnd(s) % (n - 5000), b = rnd(s) % (n - 5000); memmove(&v[b], &v[a], 4000); } }
    else if (kind == 2) { for (size_t i = 0; i < n; i++) v[i] = (unsigned char)rnd(s); }
    return v;   // kind 3: zeros
}
// every block of a version-8 archive through the model, digests compared
static bool model_archive(const B& a, const B& in) {
    if (a.size() < 68 || r32(&a[8]) != 8 || r32(&a[36]) != 5 || r32(&a[40]) != 32) return false;
    const uint64_t orig = r64(&a[12]), bs = r32(&a[20]), nb = r32(&a[24]); if (orig != in.size() || !bs || nb != (orig + bs - 1) / bs) return false;
    const size_t tab = 68, sum = tab + 8 * (nb + 1), pay = sum + 8 * nb; if (pay > a.size() || r64(&a[44]) != a.size() - pay) return false;
    if (XXH3_64bits(in.data(), in.size()) != r64(&a[28])) return false;
    B out;
    for (uint64_t b = 0; b < nb; b++) { const uint64_t o = r64(&a[tab + 8 * b]), e = r64(&a[tab + 8 * b + 8]); const size_t len = (size_t)std::min<uint64_t>(bs, orig - b * bs);
        if (e < o || pay + e > a.size() || !model_block(&a[pay + o], (size_t)(e - o), out, len) || out.size() != len || memcmp(out.data(), &in[b * bs], len)) return false;
        if (XXH3_64bits(out.data(), len) != r64(&a[sum + 8 * b])) return false; }
    return true;
}
struct StrIn { const B* a; };
static int64_t rd_cb(void* c, uint64_t off, void* buf, size_t n) { const B& a = *((StrIn*)c)->a; if (off >= a.size()) return 0; const size_t k = std::min<size_t>(n, a.size() - off); memcpy(buf, a.data() + off, k); return (int64_t)k; }
static int wr_cb(void* c, const void* buf, size_t n) { B& o = *(B*)c; o.insert(o.end(), (const unsigned char*)buf, (const unsigned char*)buf + n); return 0; }
// ---- hand-built archives: one block -------------------------------------------------------------------------
struct Blk { std::vector<uint32_t> cmd; B ext, lit; uint32_t tail; B pad = B(64, 0); };
static B build(const Blk& k, uint64_t orig, const B* out = nullptr) {
    B blk; w32(blk, (uint32_t)k.cmd.size()); w32(blk, (uint32_t)k.ext.size()); w32(blk, k.tail);
    for (uint32_t c : k.cmd) w32(blk, c);
    blk.insert(blk.end(), k.ext.begin(), k.ext.end()); blk.insert(blk.end(), k.lit.begin(), k.lit.end()); blk.insert(blk.end(), k.pad.begin(), k.pad.end());
    B a = {'A', 'C', 'E', 'P', 'X', '2', 0, 0}; w32(a, 8); w64(a, orig); w32(a, 1u << 20); w32(a, 1); w64(a, out ? XXH3_64bits(out->data(), out->size()) : 0);
    w32(a, 5); w32(a, 32); w64(a, blk.size()); w64(a, 0); w64(a, 0);
    w64(a, 0); w64(a, blk.size()); w64(a, out ? XXH3_64bits(out->data(), out->size()) : 0);
    a.insert(a.end(), blk.begin(), blk.end()); return a;
}
static uint32_t N_(uint32_t ll, uint32_t m, uint32_t src) { return ll | (m - 1) << 5 | src << 10; }
static uint32_t E_(uint32_t lf, uint32_t mf, uint32_t src) { return 0x80000000u | src << 11 | mf << 6 | lf; }
int main(int argc, char** argv) {
    uint64_t s = 20261221; int ok = 0, cases = 0; std::string bad; B a3, in3;
#ifndef AX_FAST8_NO_SUM
    const size_t sizes[] = {1, 31, 32, 33, 63, 64, 65, 96, 127, 128, 129, 200, 767, 4096, 65537, 1048575, 1048576, 1048577, 2097275, 3400000};
    for (size_t n : sizes) for (int kind = 0; kind < 4; kind++) {
        if (n > 1048577 && kind >= 2) continue;                    // random and zeros: up to the block boundary
        const B in = make(n, kind, s); cases++;
        B a(aceapex_compress_bound(n)); const int64_t z = aceapex_compress(in.data(), n, a.data(), a.size(), 26, 3);
        bool g = z > 0 && (size_t)z <= a.size(); if (g) a.resize((size_t)z);
        g = g && r32(&a[8]) == 8 && r32(&a[36]) == 5 && r32(&a[40]) == 32;
        if (g) { B a1(aceapex_compress_bound(n)); const int64_t z1 = aceapex_compress(in.data(), n, a1.data(), a1.size(), 26, 1); g = z1 == z && !memcmp(a1.data(), a.data(), (size_t)z); }
        if (g) { B a9(aceapex_compress_bound(n)); const int64_t z9 = aceapex_compress(in.data(), n, a9.data(), a9.size(), 9, 3); g = z9 > 0 && (uint64_t)z <= (uint64_t)z9 + 8ull * r32(&a[24]); }
        g = g && model_archive(a, in);
        B o(n + 1, 0xAB);
        g = g && aceapex_decompress(a.data(), a.size(), o.data(), n) == (int64_t)n && !memcmp(o.data(), in.data(), n) && o[n] == 0xAB;
        for (int dt : {1, 2, 0}) { if (!g) break; memset(o.data(), 0xAB, n + 1);
            g = aceapex_decompress_ex(a.data(), a.size(), o.data(), n, dt, ACEAPEX_VERIFY_XXH3) == (int64_t)n && !memcmp(o.data(), in.data(), n) && o[n] == 0xAB; }
        g = g && (n < 2 || aceapex_decompress_mt(a.data(), a.size(), o.data(), n - 1, 1) == ACEAPEX_ERR_BUFFER);
        uint64_t q = 99 + n; B w(70000);
        for (int i = 0; i < 200 && g; i++) { const uint64_t len = 1 + rnd(q) % std::min<size_t>(i % 5 ? 4096 : 70000, n), off = rnd(q) % (n - len + 1);
            g = aceapex_decompress_region(a.data(), a.size(), w.data(), w.size(), off, len) == (int64_t)len && !memcmp(w.data(), in.data() + off, len); }
        if (g) { unsigned char t4[4]; g = aceapex_decompress_region(a.data(), a.size(), t4, 4, n, 1) < 0 && aceapex_decompress_region(a.data(), a.size(), t4, 4, n, 0) == 0; }
        if (g) { std::vector<aceapex_range_t> rg(64); std::vector<B> bufs(64);
            for (int i = 0; i < 64; i++) { const uint64_t len = 1 + rnd(q) % std::min<size_t>(i % 7 ? 2048 : 1500000, n), off = rnd(q) % (n - len + 1); bufs[i].resize(len); rg[i] = {off, len, bufs[i].data(), 0}; }
            g = aceapex_decompress_ranges(a.data(), a.size(), rg.data(), rg.size(), 2) == 64;
            for (int i = 0; i < 64 && g; i++) g = rg[i].written == (int64_t)rg[i].length && !memcmp(bufs[i].data(), in.data() + rg[i].offset, rg[i].length); }
        for (unsigned fl : {0u, (unsigned)ACEAPEX_STREAM_VERIFY}) { if (!g) break; StrIn si{&a}; B so; g = aceapex_decompress_stream(rd_cb, &si, wr_cb, &so, 2, fl) == (int64_t)n && so == in; }
        if (g) { aceapex_streams_t st; g = aceapex_decode_streams(a.data(), a.size(), &st) == ACEAPEX_ERR_DATA; }
        if (g) ok++; else bad += " n" + std::to_string(n) + "k" + std::to_string(kind);
        if (n == 2097275 && kind == 0) { a3 = a; in3 = in; }
        if (argc > 1 && z > 0 && (n == 1 || n == 129 || n == 65537 || n == 1048577 || n >= 2097275 || (n == 1048576 && kind == 3))) {
            const std::string base = std::string(argv[1]) + "/f8_n" + std::to_string(n) + "k" + std::to_string(kind);
            FILE* fa = fopen((base + ".aet").c_str(), "wb"); if (fa) { fwrite(a.data(), 1, a.size(), fa); fclose(fa); }
            FILE* fr = fopen((base + ".raw").c_str(), "wb"); if (fr) { fwrite(in.data(), 1, n, fr); fclose(fr); } }
    }
    { cases++; unsigned char z[128]; if (aceapex_compress(z, 0, z, sizeof z, 26, 1) == 68 && r32(z + 8) == 2) ok++; else bad += " empty"; }   // the empty archive is version 2, as at every level
#else
    { in3 = make(2097275, 0, s); a3.resize(aceapex_compress_bound(in3.size())); const int64_t z = aceapex_compress(in3.data(), in3.size(), a3.data(), a3.size(), 26, 3); a3.resize(z > 0 ? (size_t)z : 0); }
#endif
    // ---- (a) hand-built blocks ----
    int hb = 0, hbn = 0; std::string hbad; bool pad_accepted = false;
    { Blk k; uint64_t q = 5; B lit(125); for (auto& c : lit) c = (unsigned char)('a' + rnd(q) % 26);
        k.cmd = {E_(40, 7, 0), N_(5, 32, 8), E_(3, 31, 20), E_(63, 4, 100), N_(0, 4, 201)};   // p: 40, 53, 88, 228, 233 (201 + 32 = 233: exactly 32 behind)
        k.ext = {6, 7}; k.lit = lit; k.tail = 7;                  // m of the third: 64 + 6 = 70 (overlaps its own output); ll of the fourth: 63 + 7 = 70
        const uint64_t n = 40 + 8 + 5 + 32 + 3 + 70 + 70 + 5 + 4 + 7;   // 244
        B exp; { B blk = build(k, n); if (!model_block(&blk[68 + 24], blk.size() - 68 - 24, exp, (size_t)n)) exp.clear(); }
        const B base = build(k, n, &exp); B o(n + 1);
        auto dec = [&](const B& a) { return aceapex_decompress(a.data(), a.size(), o.data(), (size_t)n); };
        auto must = [&](const char* name, bool cond) { hbn++; if (cond) hb++; else hbad += std::string(" ") + name; };
        auto dump = [&](const char* name, const B& a) { if (argc > 1) { FILE* f = fopen((std::string(argv[1]) + "/hb_" + name + ".aet").c_str(), "wb"); if (f) { fwrite(a.data(), 1, a.size(), f); fclose(f); } } };
        dump("base", base); if (argc > 1) { FILE* f = fopen((std::string(argv[1]) + "/hb_base.raw").c_str(), "wb"); if (f) { fwrite(exp.data(), 1, exp.size(), f); fclose(f); } }
        must("base", exp.size() == n && dec(base) == (int64_t)n && !memcmp(o.data(), exp.data(), n)
                     && aceapex_decompress_ex(base.data(), base.size(), o.data(), (size_t)n, 1, ACEAPEX_VERIFY_XXH3) == (int64_t)n);
        auto mut = [&](const char* name, Blk m, uint64_t nn = 0) { const B a = build(m, nn ? nn : n, &exp); dump(name, a); must(name, dec(a) < 0); };
        { Blk m = k; m.pad[17] = 1; const B a = build(m, n, &exp); dump("pad", a); const int64_t r = dec(a); pad_accepted = r == (int64_t)n; must("pad", r < 0); }
        { Blk m = k; m.pad[63] = 0x80; mut("pad_last", m); }
        { Blk m = k; m.cmd[4] = N_(0, 4, 202); mut("source_31_behind", m); }
        { Blk m = k; m.cmd[1] = N_(5, 32, 22); mut("source_inside_literals", m); }            // 22 + 32 > 53
        { Blk m = k; m.cmd[0] = E_(40, 7, 9); mut("source_first", m); }                       // 9 + 32 > 40
        { Blk m = k; m.cmd[1] = N_(5, 32, 1u << 20); mut("source_above_block", m); }
        { Blk m = k; m.ext = {0x86, 0x00, 7}; mut("varint_not_shortest", m); }
        { Blk m = k; m.ext = {0x86, 0x80, 0x80, 0x00, 7}; mut("varint_4_bytes", m); }
        { Blk m = k; m.ext = {6, 7, 0}; mut("ext_not_consumed", m); }
        { Blk m = k; m.ext = {6}; mut("ext_short", m); }
        { Blk m = k; m.tail = 8; mut("tail_plus_1", m); }
        { Blk m = k; m.tail = 6; mut("tail_minus_1", m); }
        { Blk m = k; m.lit.pop_back(); mut("literals_short", m); }
        { Blk m = k; m.lit.push_back('z'); mut("literals_long", m); }
        { Blk m = k; m.cmd.pop_back(); mut("command_missing", m); }
        { Blk m = k; m.cmd.push_back(N_(0, 1, 0)); mut("command_extra", m); }
        { Blk m = k; m.cmd[2] = E_(3, 31, 20); m.ext = {0xff, 0x7f, 7}; mut("match_past_output", m); }
        { Blk m = k; m.cmd[3] = E_(63, 4, 100); m.ext = {6, 255, 255, 255, 0}; mut("literals_past_block", m); }
        mut("orig_minus_1", k, n - 1); mut("orig_plus_1", k, n + 1);
        auto hdr = [&](const char* name, size_t at, unsigned char v) { B a = base; a[at] = v; dump(name, a); must(name, dec(a) < 0); };
        hdr("profile", 36, 4); hdr("min_dist", 40, 31); hdr("reserved", 52, 1); hdr("reserved_last", 67, 1); hdr("block_size_0", 22, 0);
        hdr("block_size_above_max", 20, 1); hdr("num_blocks", 24, 2); hdr("boff0", 68, 1); hdr("boff1", 76, (unsigned char)(base[76] + 1)); hdr("payload", 44, (unsigned char)(base[44] - 1));
        { B a = base; a[8] = 3; must("version_3_reader", dec(a) < 0); }     // the same bytes under version 3: refused (profile 5, min match 32)
        { B a = base; a.pop_back(); must("truncated_1", dec(a) < 0); }
    }
    // ---- (b) flips of the 3-block archive through the checked reads ----
    const size_t n = in3.size(); int silent = 0, refused = 0, same = 0, unchecked_wrong = 0; uint64_t q = 31337; B o(n + 1), w(8192);
#ifdef AX_FAST8_NO_SUM
    const int flips = a3.empty() ? 0 : 600;
#else
    const int flips = a3.empty() ? 0 : 3000;
#endif
    for (int i = 0; i < flips; i++) { B m = a3; const size_t at = i < 300 ? rnd(q) % 400 : rnd(q) % m.size(); m[at] ^= (unsigned char)(1u << (rnd(q) % 8));
        bool wrong = false, any_ok = false, any_ref = false;
        { const int64_t r = aceapex_decompress_ex(m.data(), m.size(), o.data(), n, 1 + i % 2, ACEAPEX_VERIFY_XXH3);
          if (r < 0) any_ref = true; else if (r == (int64_t)n && !memcmp(o.data(), in3.data(), n)) any_ok = true; else wrong = true; }
        for (uint64_t off : {(uint64_t)1000, (uint64_t)1048000, (uint64_t)2090000}) { const uint64_t len = 5000;
          const int64_t r = aceapex_decompress_region(m.data(), m.size(), w.data(), w.size(), off, len);
          if (r < 0) any_ref = true; else if (r == (int64_t)len && !memcmp(w.data(), in3.data() + off, len)) any_ok = true; else wrong = true; }
        { aceapex_range_t rg[3]; B bufs[3]; const uint64_t offs[3] = {500000, 1048576 - 100, 2097152 - 200};   // the second and third cross a block boundary; all inside the 2097275 bytes
          for (int j = 0; j < 3; j++) { bufs[j].resize(300); rg[j] = {offs[j], 300, bufs[j].data(), 0}; }
          const int64_t rr = aceapex_decompress_ranges(m.data(), m.size(), rg, 3, 2);
          if (rr < 0) any_ref = true;                              // the call refused the archive: no range was served
          else for (int j = 0; j < 3; j++) { if (rg[j].written < 0) any_ref = true; else if (rg[j].written == 300 && !memcmp(bufs[j].data(), in3.data() + offs[j], 300)) any_ok = true; else wrong = true; } }
        if (i % 4 == 0) { StrIn si{&m}; B so; const int64_t r = aceapex_decompress_stream(rd_cb, &si, wr_cb, &so, 2, ACEAPEX_STREAM_VERIFY);
          if (r < 0) any_ref = true; else if (r == (int64_t)n && so == in3) any_ok = true; else wrong = true; }
        { const int64_t r = aceapex_decompress(m.data(), m.size(), o.data(), n); if (r == (int64_t)n && memcmp(o.data(), in3.data(), n)) unchecked_wrong++; }
        if (wrong) silent++; else if (any_ref) refused++; else if (any_ok) same++; }
    int trunc_ok = 0; if (!a3.empty()) for (size_t cut : {(size_t)0, (size_t)67, (size_t)100, a3.size() / 2, a3.size() - 1}) { B m(a3.begin(), a3.begin() + cut); trunc_ok += aceapex_decompress(m.data(), m.size(), o.data(), n) < 0; }
#ifdef AX_FAST8_NO_SUM
    printf("head_fast8_reject_control\t%s\tblock digests not compared and pad not checked: %d of %d flips return success with other bytes from a checked read; the pad mutant is %s\n",
           silent > 0 && pad_accepted ? "pass" : "fail", silent, flips, pad_accepted ? "accepted" : "refused");
    (void)ok; (void)cases; (void)hb; (void)hbn;
    return 0;
#else
    printf("head_fast8_roundtrip\t%s\t%d/%d cases (4 kinds x sizes 1 B..3.4 MB, the empty input): level 26 -> version 8 / profile 5, the same bytes at 1 and 3 threads, <= the level-9 archive + digests, every block == the byte-by-byte model of FORMAT_FAST 7, decompress / decompress_ex+VERIFY (1, 2, default threads), 200 regions, 64 ranges, stream with and without its check, decode_streams refused%s\n",
           ok == cases ? "pass" : "fail", ok, cases, bad.c_str());
    const bool pr = hb == hbn && silent == 0 && trunc_ok == 5 && flips == 3000 && !pad_accepted;
    printf("head_fast8_reject\t%s\thand-built block: %d/%d (the base decodes to the model's bytes; every one-rule mutant refused without any check)%s; %d one-byte flips of a 3-block archive through decompress_ex+VERIFY, 3 regions, 3 ranges, stream+VERIFY: silent wrong outputs %d, refused %d, decoded right %d (unchecked aceapex_decompress returned other bytes for %d: by contract, 7.4); truncations refused %d/5\n",
           pr ? "pass" : "fail", hb, hbn, hbad.c_str(), flips, silent, refused, same, unchecked_wrong, trunc_ok);
    return ok == cases && pr ? 0 : 1;
#endif
}
