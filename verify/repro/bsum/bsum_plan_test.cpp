// bsum_plan_test.cpp - claim head_bsum_gpu_plan: the GPU library's host side of the block digest trailer (BLOCKSUM-1), no CUDA. On the archives of
// bsum_test: the plan takes the trailer for valid and holds the XXH3-64 of every block; the lane functions the kernels run (axh_lane with the block
// terms computed before and without, axh_merge, axh_short) give those digests; every changed byte and every cut of the trailer: damaged - the plan of
// the whole archive is still built, a plan of blocks refused; cut off, foreign or with a changed magic: absent. axh_host = XXH3 on lengths 0..5000.
// Usage: bsum_plan_test <dir with bs_*.aet and .raw>
#include "aceapex_gpu_plan.h"
#define XXH_INLINE_ALL
#include "xxhash.h"
#include <cstdio>
#include <string>
#include <vector>
typedef std::vector<uint8_t> B;
static B load(const std::string& p) { FILE* f = fopen(p.c_str(), "rb"); B v; uint8_t b[65536]; size_t k; if (!f) return v; while ((k = fread(b, 1, sizeof b, f)) > 0) v.insert(v.end(), b, b + k); fclose(f); return v; }
static uint64_t lanes(const uint8_t* p, uint64_t l, bool terms) { if (l <= 240) return axh_short(p, l, axh_secret); const uint64_t nb = (l - 1) / AXH_BLOCK; std::vector<uint64_t> S(8 * nb + 8); uint64_t a[8];
    if (terms) for (uint64_t b = 0; b < nb; b++) for (unsigned k = 0; k < 8; k++) S[8 * b + k] = axh_block_lane(p + b * AXH_BLOCK, axh_secret, k);
    for (unsigned k = 0; k < 8; k++) a[k] = axh_lane(p, l, terms ? S.data() : nullptr, axh_secret, k); return axh_merge(a, l, axh_secret); }
static uint64_t nvt(size_t, size_t, size_t) { return 4096; }
int main(int, char** v) {
    int n = 0, ok = 0, d = 0, dok = 0, hb = 0; B big; const std::string dir = v[1];
    { B x(5000); uint64_t s = 3; for (auto& c : x) { s = s * 6364136223846793005ull + 1442695040888963407ull; c = (uint8_t)(s >> 40); } for (size_t l = 0; l <= x.size(); l++) hb += axh_host(x.data(), l) != XXH3_64bits(x.data(), l); }
    for (const char* sz : {"1", "65535", "65536", "65537", "300000"}) for (int k = 0; k < 4; k++) for (const char* m : {"r", "g"}) { const std::string f = dir + "/bs_" + sz + "_" + std::to_string(k) + m; const B a = load(f + ".aet"), x = load(f + ".raw"); n++;
        agp::Plan P; bool g = !a.empty() && agp::build(a.data(), a.size(), P, nvt) == 0 && P.bsum == AXBS_VALID && P.dig.size() == P.nb;
        for (uint32_t b = 0; b < P.nb && g; b++) { const uint64_t o = (uint64_t)b * P.bs, l = std::min<uint64_t>(P.bs, x.size() - o); g = P.dig[b] == XXH3_64bits(&x[o], l) && lanes(&x[o], l, true) == P.dig[b] && lanes(&x[o], l, false) == P.dig[b]; }
        ok += g; if (std::string(sz) == "300000" && k == 0 && *m == 'g') big = a; }
    size_t e = 68 + 64ull * agp::rd32(&big[24]); for (int i = 0; i < 4; i++) e += agp::rd64(&big[36 + 8 * i]);
    auto st = [&](const B& a, int want) { d++; agp::Plan P, Q; const int r = agp::build(a.data(), a.size(), P, nvt), q = agp::build(a.data(), a.size(), Q, nvt, 1, 3); dok += r == 0 && P.bsum == want && P.dig.empty() == (want != AXBS_VALID) && (q == 0) == (want != AXBS_DAMAGED); };
    st(big, AXBS_VALID); for (size_t i = e; i < big.size(); i++) { B m = big; m[i] ^= 4; st(m, AXBS_DAMAGED); m.insert(m.end(), 50, 9); st(m, AXBS_DAMAGED); }
    for (size_t k = e; k < big.size(); k++) st(B(big.begin(), big.begin() + (long)k), k == e ? AXBS_ABSENT : AXBS_DAMAGED);
    { B m(big.begin(), big.begin() + (long)e); m.insert(m.end(), 300, 0); st(m, AXBS_ABSENT); m = big; m[30] ^= 1; st(m, AXBS_DAMAGED); m = big; m.insert(m.end(), 99, 7); st(m, AXBS_VALID); }   // zeros; a changed xxhash in the header breaks the seal; bytes behind
    const bool p = ok == n && dok == d && !hb;
    printf("head_bsum_gpu_plan\t%s\tGPU plan on the CPU: %d/%d archives - trailer valid, digests and the kernels' lane functions = XXH3-64 of every block; %d/%d trailers changed, cut, foreign, or under a changed header hash: the right state, a plan of blocks refused when damaged; axh_host != XXH3 on %d of 5001 lengths\n", p ? "pass" : "fail", ok, n, dok, d, hb);
    return p ? 0 : 1; }
