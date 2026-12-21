// xxhgpu.cu - ACEAPEX-XXHGPU-1 (research driver; branch xxhgpu-proto, not in a release, not built by make): the integrity check of a GPU decode without one serial chain.
// One archive on one GPU, the standard GPU library for the decode; the check kernels below run on the decoded output in VRAM.
//   profile  the library's verified decode by phase (aceapex_gpu_debug_phase_hook: a stream sync and a host clock after each phase)
//   now      library decode with its XXH3 check (flags 0) and without (ACEAPEX_GPU_NO_VERIFY), device-resident, median of R
//   A        table of XXH3 accumulator states (8 x u64) every STEP bytes, written by the encoder side (here: the host, from the
//            original). Kernel k_terms (the library's block terms, all 1 KiB blocks in parallel) + k_segA: 8 threads per segment,
//            each lane runs its chain from the stored state and must reach the next stored state; the last segment adds the tail,
//            merges and must equal the archive header's XXH3. Accepted only if every segment passes. Steps 1 MiB and 64 KiB.
//   B        XXH3-64 of every output block of BS bytes (8 B per block): k_terms + k_blkB, 8 threads per block: chain from the
//            initial state, tail, merge, compare with the block's stored digest. BS = the archive's block size and 64 KiB.
//   Each: the check alone on a resident output (median of R) and decode (no library check) + check on one stream, one sync.
//   Negative controls (each must be refused): one output byte changed on the device (first, middle, last block), one stored
//   accumulator / digest changed. Positive: the clean output passes; output == original once.
//   nvCOMP zstd beside it (same session): the original in 64 KiB chunks, libzstd level 3 frames, nvcompBatchedZstdDecompressAsync,
//   device-resident, median of R, output compared once.
// Usage: xxhgpu <archive> <original> <R>
#include "aceapex_gpu.h"
#include "ax_xxh3.h"
#include <cuda_runtime.h>
#include <nvcomp/zstd.h>
#include <zstd.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#define CK(x) do { cudaError_t e_ = (x); if (e_) { printf("CUDA %s line %d\n", cudaGetErrorString(e_), __LINE__); return 1; } } while (0)
typedef void (*phase_fn)(const char*, cudaStream_t);
extern "C" void aceapex_gpu_debug_phase_hook(phase_fn);
static std::vector<unsigned char> rd(const char* f) { std::vector<unsigned char> v; FILE* p = fopen(f, "rb"); if (!p) return v; fseek(p, 0, SEEK_END);
    long n = ftell(p); fseek(p, 0, SEEK_SET); v.resize(n); if (n && fread(v.data(), 1, n, p) != (size_t)n) v.clear(); fclose(p); return v; }
static double med(std::vector<double> x) { std::sort(x.begin(), x.end()); return x[x.size() / 2]; }
static double now_ms() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// ---- device kernels
__global__ void k_terms(const uint8_t* __restrict__ in, uint64_t nb, uint64_t* __restrict__ S) {   // = the library's kg_xxh_blocks
    const bool al = ((uintptr_t)in & 7) == 0;
    for (uint64_t t = blockIdx.x * (uint64_t)blockDim.x + threadIdx.x; t < nb * 8; t += (uint64_t)gridDim.x * blockDim.x) {
        const unsigned lane = (unsigned)(t & 7); const uint8_t* blk = in + (t >> 3) * AXH_BLOCK;
        S[t] = al ? axh_block_lane_w((const uint64_t*)blk, axh_k64, lane) : axh_block_lane(blk, axh_secret, lane); } }
// A: one block of 8 threads per segment; err bit 0 = a boundary state not reached, bit 1 = the final digest differs
__global__ void __launch_bounds__(8) k_segA(const uint8_t* __restrict__ in, uint64_t len, const uint64_t* __restrict__ S, const uint64_t* __restrict__ tab,
                                            uint32_t bpS, uint64_t nseg, uint64_t want, uint32_t* err) {
    const unsigned lane = threadIdx.x; const uint64_t seg = blockIdx.x, nb = (len - 1) / AXH_BLOCK, key = axh_k64[16 + lane];
    const uint64_t b0 = seg * bpS, b1 = (b0 + bpS < nb) ? b0 + bpS : nb;
    uint64_t acc = seg ? tab[(seg - 1) * 8 + lane] : axh_init(lane);
    for (uint64_t b = b0; b < b1; b++) acc = axh_step_k(acc, S[b * 8 + lane], key);
    if (seg + 1 < nseg) { if (acc != tab[seg * 8 + lane]) atomicOr(err, 1u); return; }
    acc = axh_tail_lane(acc, in, len, axh_secret, lane);
    uint64_t a[8];
    #pragma unroll
    for (int i = 0; i < 8; i++) a[i] = __shfl_sync(0xffu, acc, i);
    if (lane == 0 && axh_merge(a, len, axh_secret) != want) atomicOr(err, 2u); }
// B: one block of 8 threads per data block; err bit 2 = a block digest differs
__global__ void __launch_bounds__(8) k_blkB(const uint8_t* __restrict__ in, uint64_t len, const uint64_t* __restrict__ S, const uint64_t* __restrict__ dig,
                                            uint32_t bs, uint32_t* err) {
    const unsigned lane = threadIdx.x; const uint64_t i = blockIdx.x, off = i * (uint64_t)bs, l = (len - off < bs) ? len - off : bs; const uint8_t* p = in + off;
    if (l <= 240) { if (lane == 0 && axh_short(p, l, axh_secret) != dig[i]) atomicOr(err, 4u); return; }
    const uint64_t nbl = (l - 1) / AXH_BLOCK, base = off / AXH_BLOCK, key = axh_k64[16 + lane];
    uint64_t acc = axh_init(lane);
    for (uint64_t b = 0; b < nbl; b++) acc = axh_step_k(acc, S[(base + b) * 8 + lane], key);
    acc = axh_tail_lane(acc, p, l, axh_secret, lane);
    uint64_t a[8];
    #pragma unroll
    for (int k = 0; k < 8; k++) a[k] = __shfl_sync(0xffu, acc, k);
    if (lane == 0 && axh_merge(a, l, axh_secret) != dig[i]) atomicOr(err, 4u); }

// ---- host: XXH3-64 by the same split functions, and the two tables
static uint64_t h_xxh(const uint8_t* in, uint64_t len) {
    if (len <= 240) return axh_short(in, len, axh_secret);
    const uint64_t nb = (len - 1) / AXH_BLOCK; uint64_t a[8];
    for (unsigned lane = 0; lane < 8; lane++) { uint64_t acc = axh_init(lane);
        for (uint64_t b = 0; b < nb; b++) acc = axh_step_k(acc, axh_block_lane(in + b * AXH_BLOCK, axh_secret, lane), axh_k64[16 + lane]);
        a[lane] = axh_tail_lane(acc, in, len, axh_secret, lane); }
    return axh_merge(a, len, axh_secret); }
static uint64_t h_tabA(const uint8_t* in, uint64_t len, uint32_t bpS, std::vector<uint64_t>& tab) {   // returns the number of segments
    const uint64_t nb = len > 240 ? (len - 1) / AXH_BLOCK : 0, nseg = nb ? (nb + bpS - 1) / bpS : 1; tab.assign((nseg - 1) * 8 + 8, 0);
    for (unsigned lane = 0; lane < 8; lane++) { uint64_t acc = axh_init(lane);
        for (uint64_t b = 0; b < nb; b++) { acc = axh_step_k(acc, axh_block_lane(in + b * AXH_BLOCK, axh_secret, lane), axh_k64[16 + lane]);
            if ((b + 1) % bpS == 0 && b + 1 < nb) tab[((b + 1) / bpS - 1) * 8 + lane] = acc; } }
    return nseg; }

static std::vector<std::pair<std::string, double>> g_ph; static double g_t0;
static void on_phase(const char* p, cudaStream_t s) { cudaStreamSynchronize(s); const double t = now_ms(); g_ph.push_back({p, t - g_t0}); g_t0 = t; }

int main(int c, char** v) {
    if (c != 4) return 2;
    const std::vector<unsigned char> a = rd(v[1]), raw = rd(v[2]); const int R = atoi(v[3]); if (a.empty() || raw.empty()) { printf("XG read failed\n"); return 1; }
    aceapex_gpu_plan* p = aceapex_gpu_plan_create(a.data(), a.size(), 0); if (!p) { printf("XG %s plan NULL %d\n", v[1], aceapex_gpu_last_error()); return 1; }
    const size_t n = aceapex_gpu_output_bytes(p), tb = aceapex_gpu_temp_bytes(p); if (n != raw.size() || n <= 240) { printf("XG size\n"); return 1; }
    uint32_t bsA; memcpy(&bsA, a.data() + 20, 4); uint64_t want; memcpy(&want, a.data() + 28, 8);
    void *di, *dout, *dt; int* ds; uint32_t* derr; uint64_t* dS;
    const uint64_t nb = (n - 1) / AXH_BLOCK;
    CK(cudaMalloc(&di, a.size())); CK(cudaMalloc(&dout, n)); CK(cudaMalloc(&dt, tb)); CK(cudaMalloc(&ds, 4)); CK(cudaMalloc(&derr, 4)); CK(cudaMalloc(&dS, nb * 64));
    CK(cudaMemcpy(di, a.data(), a.size(), cudaMemcpyHostToDevice));
    cudaStream_t s; CK(cudaStreamCreate(&s)); cudaEvent_t e0, e1; CK(cudaEventCreate(&e0)); CK(cudaEventCreate(&e1));
    printf("XG %s archive %zu B, original %zu B, block %u, header XXH3 %016llx, host split XXH3 %s\n", v[1], a.size(), n, bsA, (unsigned long long)want,
           h_xxh(raw.data(), n) == want ? "equal" : "DIFFERS");
    // warm-up (about one second of decodes) and the byte check of the output
    { const double w0 = now_ms(); int k = 0; while (now_ms() - w0 < 1000 || k < 5) { aceapex_gpu_decompress_async(p, di, dout, dt, ds, k & 1 ? ACEAPEX_GPU_NO_VERIFY : 0, s); CK(cudaStreamSynchronize(s)); k++; } }
    { std::vector<unsigned char> g(n); CK(cudaMemcpy(g.data(), dout, n, cudaMemcpyDeviceToHost)); int st = -1; CK(cudaMemcpy(&st, ds, 4, cudaMemcpyDeviceToHost));
      if (st || memcmp(g.data(), raw.data(), n)) { printf("XG FULL FAIL st %d\n", st); return 1; } printf("XG output == original, status 0\n"); }
    // profile of the verified decode by phase (each phase synced: the sum is above the unsynced total)
    { std::vector<std::vector<std::pair<std::string, double>>> runs;
      aceapex_gpu_debug_phase_hook(on_phase);
      for (int r = 0; r < R; r++) { g_ph.clear(); CK(cudaStreamSynchronize(s)); g_t0 = now_ms(); aceapex_gpu_decompress_async(p, di, dout, dt, ds, 0, s); CK(cudaStreamSynchronize(s)); g_ph.push_back({"(rest)", now_ms() - g_t0}); runs.push_back(g_ph); }
      aceapex_gpu_debug_phase_hook(nullptr);
      printf("XG profile (verified decode, synced per phase, median of %d):", R); double sum = 0;
      for (size_t i = 0; i < runs[0].size(); i++) { std::vector<double> t; for (auto& rr : runs) if (i < rr.size()) t.push_back(rr[i].second); const double m = med(t); sum += m; printf(" %s %.3f ms;", runs[0][i].first.c_str(), m); }
      printf(" sum %.3f ms\n", sum); }
    auto timed = [&](auto&& enqueue, double& out_ms) -> int { std::vector<double> t;
        for (int r = 0; r < R; r++) { CK(cudaMemsetAsync(derr, 0, 4, s)); CK(cudaMemsetAsync(ds, 0, 4, s)); CK(cudaEventRecord(e0, s)); enqueue(); CK(cudaEventRecord(e1, s)); CK(cudaStreamSynchronize(s));
            float ms; CK(cudaEventElapsedTime(&ms, e0, e1)); t.push_back(ms); }
        out_ms = med(t); return 0; };
    auto geterr = [&](uint32_t& e, int& st) -> int { CK(cudaMemcpy(&e, derr, 4, cudaMemcpyDeviceToHost)); CK(cudaMemcpy(&st, ds, 4, cudaMemcpyDeviceToHost)); return 0; };
    double t_chk, t_no; uint32_t e; int st;
    if (timed([&] { aceapex_gpu_decompress_async(p, di, dout, dt, ds, 0, s); }, t_chk)) return 1;
    if (timed([&] { aceapex_gpu_decompress_async(p, di, dout, dt, ds, ACEAPEX_GPU_NO_VERIFY, s); }, t_no)) return 1;
    printf("XG now: decode + library XXH3 check %.3f ms (%.2f GB/s), decode without check %.3f ms (%.2f GB/s), check costs %.3f ms\n", t_chk, n / (t_chk * 1e6), t_no, n / (t_no * 1e6), t_chk - t_no);
    const unsigned TG = 256; auto gridT = [&](uint64_t items) { uint64_t g = (items + TG - 1) / TG; return (unsigned)std::min<uint64_t>(g, 1u << 20); };
    double t_terms; if (timed([&] { k_terms<<<gridT(nb * 8), TG, 0, s>>>((const uint8_t*)dout, nb, dS); }, t_terms)) return 1;
    printf("XG terms: block terms of %llu KiB blocks alone %.3f ms\n", (unsigned long long)nb, t_terms);
    // ---- A
    for (uint32_t step : {1u << 20, 1u << 16}) { const uint32_t bpS = step / AXH_BLOCK; std::vector<uint64_t> tab; const uint64_t nseg = h_tabA(raw.data(), n, bpS, tab);
        uint64_t* dtab; CK(cudaMalloc(&dtab, tab.size() * 8)); CK(cudaMemcpy(dtab, tab.data(), tab.size() * 8, cudaMemcpyHostToDevice));
        auto chk = [&] { k_terms<<<gridT(nb * 8), TG, 0, s>>>((const uint8_t*)dout, nb, dS); k_segA<<<(unsigned)nseg, 8, 0, s>>>((const uint8_t*)dout, n, dS, dtab, bpS, nseg, want, derr); };
        double t_seg, t_a, t_da;
        if (timed([&] { k_segA<<<(unsigned)nseg, 8, 0, s>>>((const uint8_t*)dout, n, dS, dtab, bpS, nseg, want, derr); }, t_seg)) return 1;
        if (timed(chk, t_a)) return 1; if (geterr(e, st)) return 1; const uint32_t clean = e;
        if (timed([&] { aceapex_gpu_decompress_async(p, di, dout, dt, ds, ACEAPEX_GPU_NO_VERIFY, s); chk(); }, t_da)) return 1; if (geterr(e, st)) return 1;
        // negative controls: output bytes (first, middle, last block), one stored accumulator (first and last boundary)
        int caught = 0, ctl = 0;
        for (uint64_t pos : {(uint64_t)5, (uint64_t)n / 2 + 3, (uint64_t)n - 2}) { unsigned char b = raw[pos] ^ 0x40; CK(cudaMemcpy((char*)dout + pos, &b, 1, cudaMemcpyHostToDevice));
            CK(cudaMemsetAsync(derr, 0, 4, s)); chk(); CK(cudaStreamSynchronize(s)); uint32_t x; CK(cudaMemcpy(&x, derr, 4, cudaMemcpyDeviceToHost)); ctl++; caught += x != 0;
            CK(cudaMemcpy((char*)dout + pos, &raw[pos], 1, cudaMemcpyHostToDevice)); }
        if (nseg > 1) for (uint64_t k : {(uint64_t)3, (nseg - 2) * 8 + 5}) { uint64_t w = tab[k] ^ (1ull << 17); CK(cudaMemcpy(dtab + k, &w, 8, cudaMemcpyHostToDevice));
            CK(cudaMemsetAsync(derr, 0, 4, s)); chk(); CK(cudaStreamSynchronize(s)); uint32_t x; CK(cudaMemcpy(&x, derr, 4, cudaMemcpyDeviceToHost)); ctl++; caught += x != 0;
            CK(cudaMemcpy(dtab + k, &tab[k], 8, cudaMemcpyHostToDevice)); }
        CK(cudaMemsetAsync(derr, 0, 4, s)); chk(); CK(cudaStreamSynchronize(s)); uint32_t again; CK(cudaMemcpy(&again, derr, 4, cudaMemcpyDeviceToHost));
        printf("XG A step %u: segments %llu, table %zu B (+%.4f %% of the archive) | segment kernel %.3f ms, check (terms + segments) %.3f ms | decode + A %.3f ms (%.2f GB/s) = x%.2f of now | clean err %u/%u status %d | controls caught %d/%d\n",
               step, (unsigned long long)nseg, (size_t)(nseg - 1) * 64, 100.0 * (nseg - 1) * 64 / a.size(), t_seg, t_a, t_da, n / (t_da * 1e6), t_chk / t_da, clean, again, st, caught, ctl);
        CK(cudaFree(dtab)); }
    // ---- B
    for (uint32_t bs : {bsA, 1u << 16}) { if (bs % AXH_BLOCK) { printf("XG B block %u: not a multiple of 1 KiB, skipped\n", bs); continue; }
        const uint64_t nblk = (n + bs - 1) / bs; std::vector<uint64_t> dig(nblk);
        for (uint64_t i = 0; i < nblk; i++) dig[i] = h_xxh(raw.data() + i * bs, std::min<uint64_t>(bs, n - i * bs));
        uint64_t* ddig; CK(cudaMalloc(&ddig, nblk * 8)); CK(cudaMemcpy(ddig, dig.data(), nblk * 8, cudaMemcpyHostToDevice));
        auto chk = [&] { k_terms<<<gridT(nb * 8), TG, 0, s>>>((const uint8_t*)dout, nb, dS); k_blkB<<<(unsigned)nblk, 8, 0, s>>>((const uint8_t*)dout, n, dS, ddig, bs, derr); };
        double t_blk, t_b, t_db;
        if (timed([&] { k_blkB<<<(unsigned)nblk, 8, 0, s>>>((const uint8_t*)dout, n, dS, ddig, bs, derr); }, t_blk)) return 1;
        if (timed(chk, t_b)) return 1; if (geterr(e, st)) return 1; const uint32_t clean = e;
        if (timed([&] { aceapex_gpu_decompress_async(p, di, dout, dt, ds, ACEAPEX_GPU_NO_VERIFY, s); chk(); }, t_db)) return 1; if (geterr(e, st)) return 1;
        int caught = 0, ctl = 0;
        for (uint64_t pos : {(uint64_t)5, (uint64_t)n / 2 + 3, (uint64_t)n - 2}) { unsigned char b = raw[pos] ^ 0x40; CK(cudaMemcpy((char*)dout + pos, &b, 1, cudaMemcpyHostToDevice));
            CK(cudaMemsetAsync(derr, 0, 4, s)); chk(); CK(cudaStreamSynchronize(s)); uint32_t x; CK(cudaMemcpy(&x, derr, 4, cudaMemcpyDeviceToHost)); ctl++; caught += x != 0;
            CK(cudaMemcpy((char*)dout + pos, &raw[pos], 1, cudaMemcpyHostToDevice)); }
        for (uint64_t k : {(uint64_t)0, nblk - 1}) { uint64_t w = dig[k] ^ 2; CK(cudaMemcpy(ddig + k, &w, 8, cudaMemcpyHostToDevice));
            CK(cudaMemsetAsync(derr, 0, 4, s)); chk(); CK(cudaStreamSynchronize(s)); uint32_t x; CK(cudaMemcpy(&x, derr, 4, cudaMemcpyDeviceToHost)); ctl++; caught += x != 0;
            CK(cudaMemcpy(ddig + k, &dig[k], 8, cudaMemcpyHostToDevice)); }
        CK(cudaMemsetAsync(derr, 0, 4, s)); chk(); CK(cudaStreamSynchronize(s)); uint32_t again; CK(cudaMemcpy(&again, derr, 4, cudaMemcpyDeviceToHost));
        printf("XG B block %u: blocks %llu, digests %llu B (+%.4f %% of the archive) | block kernel %.3f ms, check (terms + blocks) %.3f ms | decode + B %.3f ms (%.2f GB/s) = x%.2f of now | clean err %u/%u status %d | controls caught %d/%d\n",
               bs, (unsigned long long)nblk, (unsigned long long)nblk * 8, 100.0 * nblk * 8 / a.size(), t_blk, t_b, t_db, n / (t_db * 1e6), t_chk / t_db, clean, again, st, caught, ctl);
        CK(cudaFree(ddig)); }
    // ---- nvCOMP zstd beside it: 64 KiB chunks, libzstd level 3
    { const size_t CH = 65536, nc = (n + CH - 1) / CH; std::vector<size_t> csz(nc), usz(nc), coff(nc); std::vector<unsigned char> z; z.reserve(n / 2); std::vector<unsigned char> buf(ZSTD_compressBound(CH));
      for (size_t i = 0; i < nc; i++) { usz[i] = std::min(CH, n - i * CH); const size_t k = ZSTD_compress(buf.data(), buf.size(), raw.data() + i * CH, usz[i], 3); if (ZSTD_isError(k)) { printf("XG zstd compress error\n"); return 1; }
          coff[i] = z.size(); csz[i] = k; z.insert(z.end(), buf.begin(), buf.begin() + k); }
      void *dz, *dzo, *dzt; CK(cudaMalloc(&dz, z.size())); CK(cudaMalloc(&dzo, n)); CK(cudaMemcpy(dz, z.data(), z.size(), cudaMemcpyHostToDevice));
      std::vector<void*> cp(nc), op(nc); for (size_t i = 0; i < nc; i++) { cp[i] = (char*)dz + coff[i]; op[i] = (char*)dzo + i * CH; }
      void **dcp, **dop; size_t *dcs, *dos, *dact; nvcompStatus_t* dst;
      CK(cudaMalloc(&dcp, nc * sizeof(void*))); CK(cudaMalloc(&dop, nc * sizeof(void*))); CK(cudaMalloc(&dcs, nc * sizeof(size_t))); CK(cudaMalloc(&dos, nc * sizeof(size_t))); CK(cudaMalloc(&dact, nc * sizeof(size_t))); CK(cudaMalloc(&dst, nc * sizeof(nvcompStatus_t)));
      CK(cudaMemcpy(dcp, cp.data(), nc * sizeof(void*), cudaMemcpyHostToDevice)); CK(cudaMemcpy(dop, op.data(), nc * sizeof(void*), cudaMemcpyHostToDevice));
      CK(cudaMemcpy(dcs, csz.data(), nc * sizeof(size_t), cudaMemcpyHostToDevice)); CK(cudaMemcpy(dos, usz.data(), nc * sizeof(size_t), cudaMemcpyHostToDevice));
      size_t tmp = 0; if (nvcompBatchedZstdDecompressGetTempSizeAsync(nc, CH, nvcompBatchedZstdDecompressDefaultOpts, &tmp, n) != nvcompSuccess) { printf("XG nvCOMP temp size failed\n"); return 1; }
      CK(cudaMalloc(&dzt, tmp ? tmp : 8));
      auto nv = [&] { nvcompBatchedZstdDecompressAsync((const void* const*)dcp, dcs, dos, dact, nc, dzt, tmp, (void* const*)dop, nvcompBatchedZstdDecompressDefaultOpts, dst, s); };
      for (int k = 0; k < 5; k++) { nv(); CK(cudaStreamSynchronize(s)); }
      double t_nv; if (timed(nv, t_nv)) return 1;
      std::vector<unsigned char> g(n); CK(cudaMemcpy(g.data(), dzo, n, cudaMemcpyDeviceToHost));
      printf("XG nvCOMP zstd (64 KiB chunks, libzstd level 3, no checksum check): %zu B (%.2f %% of the original), decode %.3f ms (%.2f GB/s), output %s\n",
             z.size(), 100.0 * z.size() / n, t_nv, n / (t_nv * 1e6), memcmp(g.data(), raw.data(), n) ? "DIFFERS" : "== original"); }
    printf("XG done %s\n", v[1]);
    return 0; }
