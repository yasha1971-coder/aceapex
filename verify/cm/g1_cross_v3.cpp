// g1_cross_v3.cpp - V3EMBED-1 gate G1 (and L23-1 for model 4 with -DG1NS=axcm_v4) (2.9.0, rel290/PLAN_290_CM3.md) at the contract level of src/ax_cm_model_v3.h: cross check
// with the xqbpb core0 stand-alone archives of model v3 (tag model-v3-r66 writes the reference archives FRZ65 = model-v3-r65 bytes),
// both ways. The block of model 3 IS the stand-alone archive (its u64 n with the flag bits included):
//   (a) snapshot -> aceapex: G1NS::axcm_decode_block(reference archive) must give the piece byte for byte;
//   (b) aceapex -> snapshot: G1NS::axcm_encode_block(piece) must equal the reference archive byte for byte.
// Pieces run on G1_THREADS threads (default 1), lines printed in the order given; exit 1 on any difference. Negative control
// G1_CONTROL=1: one byte of the first piece is flipped before encoding and one byte of the first reference archive before
// decoding - both ways must report a difference. With G1_DECODE_ONLY=1 only (a) (an archive set made on another machine).
// Build: g++ -std=c++17 -O2 -w -pthread -Isrc verify/cm/g1_cross_v3.cpp -o g1_cross_v3
// Usage: [G1_EXT=.core0] [G1_THREADS=8] g1_cross_v3 <ref dir (name + G1_EXT archives)> <pieces dir> name...
#include "ax_cm_model.h"
#include "ax_cm_model_v2.h"
#include "ax_cm_model_v3.h"
#include "ax_cm_model_v4.h"
#ifndef G1NS
#define G1NS axcm_v3   // -DG1NS=axcm_v4: model 4 (c7 + LS=1, ACEAPEX-L23-1)
#endif
#include <atomic>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>
static const char* G1_EXT = getenv("G1_EXT") ? getenv("G1_EXT") : ".core0";
static std::vector<uint8_t> rd(const std::string& f) {
    std::vector<uint8_t> v; FILE* p = fopen(f.c_str(), "rb"); if (!p) return v;
    fseek(p, 0, SEEK_END); long n = ftell(p); fseek(p, 0, SEEK_SET); v.resize(n > 0 ? (size_t)n : 0);
    if (n > 0 && fread(v.data(), 1, v.size(), p) != v.size()) v.clear(); fclose(p); return v; }
int main(int argc, char** argv) {
    if (argc < 4) { fprintf(stderr, "usage: g1_cross_v3 <ref dir> <pieces dir> name...\n"); return 2; }
    const bool ctl = getenv("G1_CONTROL") != nullptr, donly = getenv("G1_DECODE_ONLY") != nullptr;
    const int T = getenv("G1_THREADS") ? std::max(1, atoi(getenv("G1_THREADS"))) : 1;
    printf("snapshot: %s\n", G1NS::AXCM_SNAPSHOT); fflush(stdout);
    const int N = argc - 3; std::vector<std::string> line(N); std::vector<int> bad(N, 0); std::atomic<int> next{0};
    auto work = [&]() { for (;;) { const int i = next++; if (i >= N) return;
        const std::string name = argv[3 + i]; std::vector<uint8_t> arc = rd(std::string(argv[1]) + "/" + name + G1_EXT), piece = rd(std::string(argv[2]) + "/" + name);
        if (arc.size() < 9 || piece.empty()) { line[i] = name + "\tMISSING"; bad[i] = 1; continue; }
        const std::vector<uint8_t> ref = arc;
        if (ctl && i == 0) arc[arc.size() / 2] ^= 1;
        std::vector<uint8_t> out(piece.size(), 0xA5);
        const int rc = G1NS::axcm_decode_block(arc.data(), arc.size(), out.data(), out.size(), SIZE_MAX / 4);
        const bool a = rc == 0 && out == piece;
        bool b = true; size_t es = 0, need = 0; std::vector<uint8_t> eb;
        if (!donly) { std::vector<uint8_t> src = piece; if (ctl && i == 0) src[src.size() / 3] ^= 1;
            try { es = G1NS::axcm_encode_block(src.data(), src.size(), eb, need); } catch (const std::bad_alloc&) { es = 0; }
            b = es && eb == ref; }
        char buf[512]; snprintf(buf, sizeof buf, "%s\tbytes %zu\tmode 0x%02x\t(a) snapshot->aceapex %s (rc %d)\t(b) aceapex->snapshot %s (%zu vs %zu B)\tneed %zu",
            name.c_str(), piece.size(), ref[8], a ? "equal" : "DIFFER", rc, donly ? "skipped" : b ? "equal" : "DIFFER", eb.size(), ref.size(), need);
        line[i] = buf; bad[i] = !a || !b; } };
    std::vector<std::thread> th; for (int t = 0; t < T; ++t) th.emplace_back(work); for (auto& x : th) x.join();
    int fails = 0, na = 0; for (int i = 0; i < N; ++i) { printf("%s\n", line[i].c_str()); fails += bad[i]; }
    for (int i = 0; i < N; ++i) na += line[i].find("(a) snapshot->aceapex equal") != std::string::npos;
    printf("G1: %d pieces, (a) equal %d, both ways ok %d: %s\n", N, na, N - fails, fails ? "FAIL" : "pass");
    return fails ? 1 : 0;
}
