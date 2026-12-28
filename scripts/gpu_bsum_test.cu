// gpu_bsum_test.cu - BLOCKSUM-1 on a GPU: the block digest trailer in the library (docs/FORMAT_ACEPX2.md 5.1). For one archive with a trailer:
//   time   whole decode, device-resident, median of R: flags 0 (block digests), ACEAPEX_GPU_VERIFY_XXH3 (the header's hash: what 2.11 did by
//          default), ACEAPEX_GPU_NO_VERIFY, and the same archive with its trailer cut off, flags 0; order rotating; output == original once per mode
//   right  50 ranges, the windows batch (open profile), plans of blocks: status 0, original bytes
//   refuse one digest made wrong and the trailer sealed again (first, middle, last block): the whole decode, a range over that block, windows over
//          it, a plan of blocks with it: ACEAPEX_GPU_STATUS_HASH; a range in another block: right; VERIFY_XXH3: right (the data is intact)
//          200 bytes of the streams changed on the device under the intact plan (open profile only): never status 0 with other bytes; the trailer damaged: range,
//          windows and plan_create_blocks E_ARCHIVE, whole decode right
// Usage: gpu_bsum_test <archive> <original> [R=15]     Last line: BSUMGPU <tab> pass|fail
#include "aceapex_gpu.h"
#include "ax_bsum.h"
#include "ax_xxh3.h"
#include <cuda_runtime.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
typedef std::vector<uint8_t> B;
static int g_bad = 0;
#define CK(x) do { cudaError_t e_ = (x); if (e_) { printf("CUDA %s line %d\nBSUMGPU\tfail\n", cudaGetErrorString(e_), __LINE__); exit(1); } } while (0)
static void need(bool ok, const char* w) { if (!ok) { g_bad++; printf("NOT AS EXPECTED: %s\n", w); } }
static B rd(const char* p) { FILE* f = fopen(p, "rb"); if (!f) { printf("no file %s\n", p); exit(2); } fseek(f, 0, SEEK_END); B v((size_t)ftell(f)); fseek(f, 0, SEEK_SET);
    if (fread(v.data(), 1, v.size(), f) != v.size()) exit(2); fclose(f); return v; }
static uint8_t* dev(size_t n) { void* p; CK(cudaMalloc(&p, n + 256)); return (uint8_t*)p; }
static uint8_t *dT = nullptr, *dO, *dA; static size_t nT = 0; static int* dS; static cudaStream_t S;
static uint8_t* temp(size_t n) { if (n > nT) { if (dT) cudaFree(dT); dT = dev(n); nT = n; } return dT; }
static int stat() { int h = -1; CK(cudaStreamSynchronize(S)); CK(cudaMemcpy(&h, dS, 4, cudaMemcpyDeviceToHost)); return h; }
static bool same(const uint8_t* d, const uint8_t* x, size_t n) { static B h; if (h.size() < n) h.resize(n); CK(cudaMemcpy(h.data(), d, n, cudaMemcpyDeviceToHost)); return !memcmp(h.data(), x, n); }
static double now_ms() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
struct Mode { const char* n; aceapex_gpu_plan* p; unsigned f; std::vector<double> t[2]; };
int main(int c, char** v) {
    const B a = rd(v[1]), x = rd(v[2]); const int R = c > 3 ? atoi(v[3]) : 15; const size_t N = x.size(); uint32_t bs, nb; memcpy(&bs, &a[20], 4); memcpy(&nb, &a[24], 4);
    size_t e = 68 + 64ull * nb; for (int i = 0; i < 4; i++) { uint64_t z; memcpy(&z, &a[36 + 8 * i], 8); e += z; }
    if (a.size() != e + axbs_size(nb)) { printf("the archive has no trailer\nBSUMGPU\tfail\n"); return 1; }
    cudaDeviceProp dp; CK(cudaGetDeviceProperties(&dp, 0)); printf("%s | %s | original %zu, archive %zu (trailer %zu), %u blocks of %u\n", dp.name, v[1], N, a.size(), a.size() - e, nb, bs);
    CK(cudaStreamCreate(&S)); dO = dev(N); dA = dev(a.size()); dS = (int*)dev(16); CK(cudaMemcpy(dA, a.data(), a.size(), cudaMemcpyHostToDevice));
    auto plan = [&](const B& z) { aceapex_gpu_plan* p = aceapex_gpu_plan_create(z.data(), z.size(), 0); if (!p) { printf("plan error %d\nBSUMGPU\tfail\n", aceapex_gpu_last_error()); exit(1); } return p; };
    auto whole = [&](aceapex_gpu_plan* p, unsigned f) { uint8_t* T = temp(aceapex_gpu_temp_bytes(p)); const int r = aceapex_gpu_decompress_async(p, dA, dO, T, dS, f, S); return r ? -100 + r : stat(); };
    aceapex_gpu_plan* P = plan(a); const B cut(a.begin(), a.begin() + (long)e); aceapex_gpu_plan* Q = plan(cut);
    Mode m[4]; m[0].n = "block digests (flags 0)"; m[0].p = P; m[0].f = 0; m[1].n = "header XXH3 (VERIFY)"; m[1].p = P; m[1].f = ACEAPEX_GPU_VERIFY_XXH3;
    m[2].n = "no check"; m[2].p = P; m[2].f = ACEAPEX_GPU_NO_VERIFY; m[3].n = "no trailer, flags 0"; m[3].p = Q; m[3].f = 0;
    for (auto& k : m) { CK(cudaMemset(dO, 0xA5, N)); const int s = whole(k.p, k.f); need(s == 0 && same(dO, x.data(), N), k.n); }
    { const double t0 = now_ms(); int w = 0; while (w < 20 || now_ms() - t0 < 1000) { whole(P, 0); w++; } printf("warm-up %d decodes, %.0f ms\n", w, now_ms() - t0); }   // 20 decodes alone are 40 ms on an H100
    for (int r = 0; r < R; r++) for (int i = 0; i < 4; i++) { Mode& k = m[(i + r) % 4]; const double t0 = now_ms(); const int s = whole(k.p, k.f); k.t[r & 1].push_back(now_ms() - t0); need(s == 0, k.n); }
    double med[4];
    for (int i = 0; i < 4; i++) { double h[2]; std::vector<double> all; for (int q = 0; q < 2; q++) { std::vector<double> t = m[i].t[q]; std::sort(t.begin(), t.end()); h[q] = t[t.size() / 2]; all.insert(all.end(), t.begin(), t.end()); }
        std::sort(all.begin(), all.end()); med[i] = all[all.size() / 2]; printf("TIME %-26s %8.3f ms  A/A %.2f %%\n", m[i].n, med[i], 100 * (std::max(h[0], h[1]) / std::min(h[0], h[1]) - 1)); }
    printf("RATIO checked decode, header XXH3 / digests: x%.3f | the check alone: %.3f -> %.3f ms\n", med[1] / med[0], med[1] - med[2], med[0] - med[2]);
    uint64_t q = 9; auto rn = [&]() { q = q * 6364136223846793005ull + 1442695040888963407ull; return q >> 24; };
    auto range = [&](aceapex_gpu_plan* p, uint64_t off, uint64_t len) { uint8_t* T = temp(aceapex_gpu_range_temp_bytes(p, len)); const int r = aceapex_gpu_decompress_range_async(p, dA, off, len, dO, T, dS, S); return r ? -100 + r : stat(); };
    int good = 0; for (int i = 0; i < 50; i++) { const uint64_t l = 1 + rn() % 200000, o = rn() % (N - l); if (range(P, o, l) == 0 && same(dO, &x[o], l)) good++; } need(good == 50, "ranges"); printf("ranges right %d/50\n", good);
    const uint32_t W = 4096, NW = 64; uint64_t* dF = (uint64_t*)dev(NW * 8); std::vector<uint64_t> of(NW); for (auto& o : of) o = rn() % (N - W); CK(cudaMemcpy(dF, of.data(), NW * 8, cudaMemcpyHostToDevice));
    auto windows = [&](aceapex_gpu_plan* p) { uint8_t* T = temp(aceapex_gpu_windows_temp_bytes(p, NW, W)); const int r = aceapex_gpu_decompress_windows_async(p, dA, dF, NW, W, dO, T, dS, S); return r ? -100 + r : stat(); };
    const int ws = windows(P); const bool win = ws != -100 + ACEAPEX_GPU_E_ARGS;
    if (win) { bool g = ws == 0; for (uint32_t i = 0; i < NW && g; i++) g = same(dO + (size_t)i * W, &x[of[i]], W); need(g, "windows"); } printf("windows: %s\n", win ? "run" : "not this profile (zstd frames)");
    auto blocks = [&](const B& z, uint32_t b0, uint32_t b1, bool cmp) { aceapex_gpu_plan* p = aceapex_gpu_plan_create_blocks(z.data(), z.size(), b0, b1, 0); if (!p) return -100 + aceapex_gpu_last_error();
        uint64_t lo, hi; aceapex_gpu_plan_input_window(p, &lo, &hi); uint8_t* T = temp(aceapex_gpu_temp_bytes(p)); const int r = aceapex_gpu_decompress_async(p, dA + lo, dO, T, dS, 0, S); int s = r ? -100 + r : stat();
        if (!s && cmp && !same(dO, &x[(size_t)b0 * bs], aceapex_gpu_output_bytes(p))) s = -1; aceapex_gpu_plan_destroy(p); return s; };
    const uint32_t mid = nb / 2; need(blocks(a, mid, std::min(nb, mid + 7), true) == 0, "plan of blocks"); need(blocks(a, nb - 1, nb, true) == 0, "plan of the last block");
    int caught = 0, tried = 0;
    for (uint32_t b : {0u, mid, nb - 1}) { B z = a; z[e + 16 + 8 * (size_t)b] ^= 1;
        { B h(z.begin(), z.begin() + 68); h.insert(h.end(), z.begin() + (long)e, z.end() - 8); axbs_wr(&z[z.size() - 8], axh_host(h.data(), h.size()), 8); }
        aceapex_gpu_plan* p = plan(z); const uint64_t in = (uint64_t)b * bs, l = std::min<uint64_t>(100, N - in);
        std::vector<uint64_t> o2(NW, std::min<uint64_t>(in, N - W)); CK(cudaMemcpy(dF, o2.data(), NW * 8, cudaMemcpyHostToDevice));
        const int s[4] = {whole(p, 0), range(p, in, l), win ? windows(p) : ACEAPEX_GPU_STATUS_HASH, blocks(z, b, b + 1, false)}; for (int i : s) { tried++; caught += i == ACEAPEX_GPU_STATUS_HASH; }
        need(whole(p, ACEAPEX_GPU_VERIFY_XXH3) == 0 && same(dO, x.data(), N), "VERIFY_XXH3 with a wrong digest");
        if (nb > 1) need(range(p, b ? 0 : (uint64_t)(nb - 1) * bs, 1) == 0, "a range in another block"); aceapex_gpu_plan_destroy(p); }
    need(caught == tried, "wrong digests refused"); printf("wrong digests refused %d/%d (whole, range, windows, plan of blocks; first, middle, last block)\n", caught, tried);
    // not on zstd-framed archives: nvCOMP 5.3 can hang on a damaged frame (verify/repro/nvcomp_zstd_hang) and takes the device with it
    int sil = 0, ref = 0, unch = 0; const int flips = win ? 200 : 0;
    for (int i = 0; i < flips; i++) { const size_t f0 = 68 + 64ull * nb, at = f0 + rn() % (e - f0); const uint8_t w = a[at] ^ (uint8_t)(1u << (rn() & 7)); CK(cudaMemcpy(dA + at, &w, 1, cudaMemcpyHostToDevice));
        const int s = whole(P, 0); if (s) ref++; else if (same(dO, x.data(), N)) unch++; else sil++; CK(cudaMemcpy(dA + at, &a[at], 1, cudaMemcpyHostToDevice)); }
    need(sil == 0, "silent wrong output"); printf("%d stream bytes changed on the device: refused %d, output intact %d, SILENT %d\n", flips, ref, unch, sil);
    { B z = a; z[e + 20] ^= 1; aceapex_gpu_plan* p = plan(z); const int A = -100 + ACEAPEX_GPU_E_ARCHIVE;
      need(range(p, 0, 10) == A && (!win || windows(p) == A) && blocks(z, 0, 1, false) == A, "damaged trailer refused for parts"); need(whole(p, 0) == 0 && same(dO, x.data(), N), "damaged trailer, whole decode"); aceapex_gpu_plan_destroy(p); }
    printf("BSUMGPU\t%s\tchecks not as expected: %d\n", g_bad ? "fail" : "pass", g_bad); return g_bad != 0; }
