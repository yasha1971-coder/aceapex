// dense_dec_test.cpp - the DENSE-L frame decoder's fast paths (filters 16 bytes at a time, batched command bounds, Huffman without a bit
// counter per symbol) against the same header built from its plain loops (AX_DENSE_REF). This file is compiled twice: with
// -DAX_DENSE_REF -Daxdl=axdl_ref it gives the reference's two functions, without them the test. Cases: every filter on every length up to
// 200 and on random lengths, data dense in E8 / E9; frames of five kinds of generated data, whole, cut, extended and with bytes or bits
// changed: the same verdict and the same bytes. Control (argument "control"): one byte of the reference's output is changed - it must be seen.
// Argument "table" (claim head_huff_table, HUFTAB27-1; "table_control"): the Huffman decoding table built by doubling against the plain construction, all 2^HL
// entries - streams of 1 to 256 symbols, as written and with the 128 bytes of code lengths changed: the same verdict, table and bytes.
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <vector>
#include "dense/dense_codec.h"
#ifdef AX_DENSE_REF
int ref_decode(const uint8_t* f, size_t n, uint8_t* out, uint64_t k, uint64_t lim) { return axdl::decode_frame(f, n, out, k, lim); }
bool ref_huff(const uint8_t* p, uint32_t z, uint8_t* o, uint32_t n, const uint8_t* e, uint16_t* t) { return axdl::huff_dec(p, z, o, n, e, t); }
void ref_inv(uint8_t* q, uint32_t k, int f) { if (f == 1) axdl::e8_inv(q, k); else axdl::d_inv(q, k, (uint32_t)f - 1); }
#else
int ref_decode(const uint8_t* f, size_t n, uint8_t* out, uint64_t k, uint64_t lim); void ref_inv(uint8_t* q, uint32_t k, int f);
bool ref_huff(const uint8_t* p, uint32_t z, uint8_t* o, uint32_t n, const uint8_t* e, uint16_t* t);
static uint64_t X = 88172645463325252ull;
static uint64_t R() { X ^= X << 13; X ^= X >> 7; X ^= X << 17; return X; }
static std::vector<uint8_t> gen(int kind, uint32_t n) {
    std::vector<uint8_t> v(n); static const char* W[8] = {"block ", "offset ", "the ", "of ", "stream", "\n", "0x", "decode "};
    if (kind == 0) { size_t i = 0; while (i < n) for (const char* s = W[R() % 8]; *s && i < n; ) v[i++] = (uint8_t)*s++; }
    else if (kind == 1) for (uint32_t i = 0; i < n; i++) v[i] = R() % 9 == 0 ? (R() & 1 ? 0xE8 : 0xE9) : R() % 3 ? 0 : (uint8_t)R();          // calls: filter 1
    else if (kind == 2) { uint8_t c[3] = {0, 0, 0}; for (uint32_t i = 0; i < n; i++) v[i] = c[i % 3] = (uint8_t)(c[i % 3] + R() % 5 - 2); }     // a walk: delta filters
    else if (kind == 3) for (auto& b : v) b = (uint8_t)R();
    else for (uint32_t i = 0; i < n; i++) v[i] = i > 5000 && R() % 400 ? v[i - 4000 - (i >> 14)] : (uint8_t)(R() % 7);                          // long matches
    return v; }
static int table(bool ctl) { long n = 0, bad = 0, built = 0, refused = 0, one = 0; std::vector<uint16_t> x(1u << axdl::HL), y(1u << axdl::HL);
    for (int t = 0; t < 3000; t++) { const uint32_t k = t % 4 == 0 ? 1 + (uint32_t)(R() % 4) : 1 + (uint32_t)(R() % 256), len = 64 + (uint32_t)(R() % 3000), step = 1 + 2 * (uint32_t)(R() % 128), sh = (uint32_t)(R() % 7); std::vector<uint8_t> d(len);
        for (auto& b : d) { uint32_t v = (uint32_t)(R() % k); for (uint32_t i = 0; i < sh; i++) { const uint32_t w = (uint32_t)(R() % k); if (w < v) v = w; } b = (uint8_t)(v * step); }   // skewed: codes of every length
        const std::vector<uint8_t> z = axdl::huff_enc(d.data(), len);
        for (int m = 0; m < 24; m++) { std::vector<uint8_t> b = z; for (int q = m ? 1 + (int)(R() % 3) : 0; q > 0; q--) { if (m % 3) b[R() % 128] ^= (uint8_t)(1u << (R() % 8)); else { const size_t i = R() % 256, j = R() % 256; auto g = [&](size_t s) -> int { return b[s >> 1] >> ((s & 1) * 4) & 15; }; auto w = [&](size_t s, int v) { b[s >> 1] = (uint8_t)((b[s >> 1] & (s & 1 ? 15 : 240)) | v << ((s & 1) * 4)); }; const int u = g(i), v = g(j); w(i, v); w(j, u); } }   // m % 3 == 0: two lengths change places, the code stays complete
            for (auto& e : x) e = 0xFFFF; y = x; std::vector<uint8_t> o(len + 64), r(len + 64); const uint32_t sz = (uint32_t)b.size(); const bool p = axdl::huff_dec(b.data(), sz, o.data(), len, b.data() + sz, x.data()), q = ref_huff(b.data(), sz, r.data(), len, b.data() + sz, y.data());
            if (ctl && t == 5 && m == 3) y[1777] ^= 256;
            n++; const bool tb = x[1] != 0xFFFF; built += tb; refused += !tb; one += tb && k == 1; bad += p != q || x != y || (p && memcmp(o.data(), r.data(), len)) || (!m && (!p || memcmp(o.data(), d.data(), len))); } }
    if (ctl) { printf("head_huff_table_control\t%s\tone changed table entry seen %ld times\n", bad == 1 ? "pass" : "fail", bad); return bad != 1; }
    const bool g = !bad && built > 1000 && refused > 1000 && one > 0; printf("head_huff_table\t%s\t%ld Huffman streams: %ld tables of 2048 entries (%ld of one symbol) equal the plain construction, %ld sets of lengths refused by both, %ld differences\n", g ? "pass" : "fail", n, built, one, refused, bad); return !g; }
int main(int c, char** a) {
    if (c > 1 && !strncmp(a[1], "table", 5)) return table(a[1][5] != 0);
    const bool ctl = c > 1 && !strcmp(a[1], "control"); long cases = 0, bad = 0, ok = 0, refused = 0;
    for (int t = 0; t < 12000; t++) { const uint32_t k = t < 1005 ? t % 201 : (uint32_t)(R() % 4000); std::vector<uint8_t> d(k + 1); const unsigned den = (unsigned)(R() % 7); for (auto& x : d) x = R() % 8 < den ? (R() & 1 ? 0xE8 : 0xE9) : (uint8_t)R();
        for (int f = 1; f <= 5; f++) { auto x = d, y = d; if (f == 1) axdl::e8_inv(x.data(), k); else axdl::d_inv(x.data(), k, (uint32_t)f - 1); ref_inv(y.data(), k, f); if (ctl && t == 7) y[0] ^= 1; cases++; bad += x != y; } }
    for (int t = 0; t < 60; t++) { const uint32_t n = t % 4 == 0 ? (uint32_t)(R() % 300) : t % 4 == 3 ? 1000000 + (uint32_t)(R() % 1500000) : (uint32_t)(R() % 60000); const auto in = gen(t % 5, n); std::vector<uint8_t> z; uint64_t need = 0;
        if (!axdl::encode_frame(in.data(), n, z, need)) { printf("head_dense_dec\tfail\tencode_frame failed\n"); return 1; }
        for (int m = 0; m < (n > 100000 ? 12 : 160); m++) { std::vector<uint8_t> b = z; const int op = m ? (int)(R() % 5) : 9;
            if (op == 0) b.resize((size_t)(R() % (b.size() + 1))); else if (op == 1) b.push_back((uint8_t)R());
            else if (op <= 4) for (int q = 1 + (int)(R() % 3); q > 0; q--) { const size_t at = R() % 2 ? R() % (b.size() < 200 ? b.size() : 200) : R() % b.size(); if (op == 2) b[at] = (uint8_t)R(); else b[at] ^= (uint8_t)(1u << (R() % 8)); }
            b.shrink_to_fit(); std::vector<uint8_t> x(n + 1), y(n + 1); const int p = axdl::decode_frame(b.data(), b.size(), x.data(), n, need), q = ref_decode(b.data(), b.size(), y.data(), n, need); if (ctl && !m && !t) y[0] ^= 1;
            cases++; (p ? refused : ok)++; bad += p != q || (p == 0 && x != y) || (!m && (p || memcmp(x.data(), in.data(), n))); } }
    if (ctl) { printf("head_dense_dec_control\t%s\ta changed byte of the reference seen %ld times\n", bad == 6 ? "pass" : "fail", bad); return bad != 6; }
    printf("head_dense_dec\t%s\t%ld cases, %ld frames decoded, %ld refused, %ld different from the plain loops\n", bad ? "fail" : "pass", cases, ok, refused, bad); return bad != 0; }
#endif
