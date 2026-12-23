// dense_dec_test.cpp - the DENSE-L frame decoder's fast paths (filters 16 bytes at a time, batched command bounds, Huffman without a bit
// counter per symbol) against the same header built from its plain loops (AX_DENSE_REF). This file is compiled twice: with
// -DAX_DENSE_REF -Daxdl=axdl_ref it gives the reference's two functions, without them the test. Cases: every filter on every length up to
// 200 and on random lengths, data dense in E8 / E9; frames of five kinds of generated data, whole, cut, extended and with bytes or bits
// changed: the same verdict and the same bytes. Control (argument "control"): one byte of the reference's output is changed - it must be seen.
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <vector>
#include "dense/dense_codec.h"
#ifdef AX_DENSE_REF
int ref_decode(const uint8_t* f, size_t n, uint8_t* out, uint64_t k, uint64_t lim) { return axdl::decode_frame(f, n, out, k, lim); }
void ref_inv(uint8_t* q, uint32_t k, int f) { if (f == 1) axdl::e8_inv(q, k); else axdl::d_inv(q, k, (uint32_t)f - 1); }
#else
int ref_decode(const uint8_t* f, size_t n, uint8_t* out, uint64_t k, uint64_t lim); void ref_inv(uint8_t* q, uint32_t k, int f);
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
int main(int c, char** a) {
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
