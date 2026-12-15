// gpu_plan_empty.cpp - claim head_gpu_plan_empty (rule 16: one format - what the CPU decoders accept, the GPU library accepts).
// The empty archive (FORMAT_ACEPX2 1.2) and three mutants of it go through the CPU library (aceapex_decompress) and the GPU
// library's plan builder (agp::build, host code shared with src/aceapex_gpu_lib.cu): both must accept the empty archive (CPU:
// 0 bytes) and both must refuse each mutant (zlit_sz 1, block_size 0, block_size 64 MiB + 1). Until 2.9.1 the plan refused the
// empty archive (found 15.12 in SITEMAP-1B). Control (-DAX_GPU_EMPTY_NO_ACCEPT, the old rule): the claim must fail.
// Build: g++ -std=c++17 -O2 -Isrc scripts/gpu_plan_empty.cpp src/aceapex_api.cpp -lzstd -lpthread [-DAX_GPU_EMPTY_NO_ACCEPT]
#include "aceapex.h"
#include "aceapex_gpu_plan.h"
#include <cstdio>
#include <cstring>
#include <vector>
#include <string>
static uint64_t nvt(size_t n, size_t, size_t) { return 64 * n; }
int main() {
    unsigned char dummy = 0; std::vector<unsigned char> A(aceapex_compress_bound(0) + 64);
    const int64_t az = aceapex_compress(&dummy, 0, A.data(), A.size(), 12, 1); A.resize(az > 0 ? az : 0);
    struct Case { const char* name; std::vector<unsigned char> a; bool valid; };
    std::vector<Case> cs = {{"empty", A, true}};
    auto mut = [&](const char* n, size_t off, uint64_t v, int w) { std::vector<unsigned char> m = A; if (m.size() >= off + w) memcpy(m.data() + off, &v, w); cs.push_back({n, m, false}); };
    mut("zlit_sz=1", 36, 1, 8); mut("block_size=0", 20, 0, 4); mut("block_size=64MiB+1", 20, (64u << 20) + 1, 4);
    int agree = 0, bad = 0; std::string why;
    for (auto& c : cs) {
        unsigned char out[16]; const int64_t r = aceapex_decompress(c.a.data(), c.a.size(), out, sizeof out);
        agp::Plan P; const int e = agp::build(c.a.data(), c.a.size(), P, nvt);
        const bool cpu_ok = r == 0, gpu_ok = e == agp::E_OK && P.orig == 0 && P.temp_bytes > 0;
        if (cpu_ok == gpu_ok && cpu_ok == c.valid) agree++; else { bad++; why += std::string(" ") + c.name + ": cpu " + (cpu_ok ? "accepts" : "refuses") + ", plan " + (gpu_ok ? "accepts" : "refuses") + ";"; }
    }
#ifdef AX_GPU_EMPTY_NO_ACCEPT
    const bool caught = bad > 0;
    printf("head_gpu_plan_empty_control\t%s\tthe plan rule of 2.9.1 (empty archive refused): %d of %zu cases disagree with the CPU library -%s\n",
           caught ? "pass" : "fail", bad, cs.size(), caught ? why.c_str() : " the claim would not see it");
#else
    printf("head_gpu_plan_empty\t%s\tempty archive (%lld B) and 3 mutants: CPU library and GPU plan agree on %d of %zu (empty accepted by both, 0 bytes; mutants refused by both)%s\n",
           (bad == 0 && az == 68) ? "pass" : "fail", (long long)az, agree, cs.size(), why.c_str());
#endif
    return 0; }
