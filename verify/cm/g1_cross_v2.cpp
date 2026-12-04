// g1_cross_v2.cpp - CM-2 gate G1 (2.8.0, rel280/PLAN_280.md) at the contract level of src/ax_cm_model_v2.h: cross decode with
// the xqbpb core0 rev 53 stand-alone archives (tag model-v2-r53), both ways.
//   (a) snapshot -> aceapex: the reference archive (n u64 LE | rest) becomes the aceapex block of model 2 (the rest: rev 53's
//       mode byte, its 8-byte length word with the transform flags, regions, W1, coded bytes - unchanged) and
//       axcm_v2::axcm_decode_block must give the piece byte for byte;
//   (b) aceapex -> snapshot: axcm_v2::axcm_encode_block(piece) with n prepended must equal the reference archive byte for byte.
// One line per piece; exit 1 on any difference. Negative control G1_CONTROL=1: one byte of the first piece is flipped before
// encoding and one byte of the first reference archive before decoding - both ways must report a difference.
// Build: g++ -std=c++17 -O2 -w -Isrc verify/cm/g1_cross_v2.cpp -o g1_cross_v2
// Usage: [G1_EXT=.core0] g1_cross_v2 <ref dir (name + G1_EXT archives)> <pieces dir> name...
#include "ax_cm_model.h"
#include "ax_cm_model_v2.h"
#include <cstdio>
#include <string>
#include <vector>
static const char* G1_EXT = getenv("G1_EXT") ? getenv("G1_EXT") : ".core0";
static std::vector<uint8_t> rd(const std::string& f) {
    std::vector<uint8_t> v; FILE* p = fopen(f.c_str(), "rb"); if (!p) return v;
    fseek(p, 0, SEEK_END); long n = ftell(p); fseek(p, 0, SEEK_SET); v.resize(n > 0 ? (size_t)n : 0);
    if (n > 0 && fread(v.data(), 1, v.size(), p) != v.size()) v.clear(); fclose(p); return v; }
static uint64_t le64(const uint8_t* p) { uint64_t v = 0; for (int i = 7; i >= 0; --i) v = v << 8 | p[i]; return v; }
int main(int argc, char** argv) {
    if (argc < 4) { fprintf(stderr, "usage: g1_cross_v2 <ref dir> <pieces dir> name...\n"); return 2; }
    const bool ctl = getenv("G1_CONTROL") != nullptr; int fails = 0, n_ok_a = 0, n_ok_b = 0, total = 0;
    printf("snapshot: %s\n", axcm_v2::AXCM_SNAPSHOT);
    for (int i = 3; i < argc; ++i) {
        const std::string name = argv[i]; std::vector<uint8_t> arc = rd(std::string(argv[1]) + "/" + name + G1_EXT), piece = rd(std::string(argv[2]) + "/" + name);
        if (arc.size() < 9 || piece.empty()) { printf("%s\tMISSING\n", name.c_str()); ++fails; continue; }
        ++total;
        const std::vector<uint8_t> ref = arc;
        if (ctl && i == 3) { arc[arc.size() / 2] ^= 1; }
        const uint64_t n = le64(arc.data()); const unsigned md = arc[8];
        std::vector<uint8_t> blk(arc.begin() + 8, arc.end());
        std::vector<uint8_t> out(piece.size(), 0xA5);
        const int rc = n == piece.size() ? axcm_v2::axcm_decode_block(blk.data(), blk.size(), out.data(), out.size(), SIZE_MAX / 4) : -9;
        const bool a = rc == 0 && out == piece; n_ok_a += a;
        std::vector<uint8_t> src = piece; if (ctl && i == 3) src[src.size() / 3] ^= 1;
        std::vector<uint8_t> eb; size_t need = 0; const size_t es = axcm_v2::axcm_encode_block(src.data(), src.size(), eb, need);
        std::vector<uint8_t> sa; if (es) { for (int k = 0; k < 8; ++k) sa.push_back((uint8_t)((uint64_t)piece.size() >> (8 * k))); sa.insert(sa.end(), eb.begin(), eb.end()); }
        const bool b = es && sa == ref; n_ok_b += b;
        printf("%s\tbytes %zu\tmode %u\t(a) snapshot->aceapex %s (rc %d)\t(b) aceapex->snapshot %s (%zu vs %zu B)\tneed %zu\n", name.c_str(), piece.size(), md,
               a ? "equal" : "DIFFER", rc, b ? "equal" : "DIFFER", sa.size(), ref.size(), need);
        fflush(stdout); if (!a || !b) ++fails;
    }
    printf("G1: %d pieces, (a) equal %d, (b) equal %d: %s\n", total, n_ok_a, n_ok_b, fails ? "FAIL" : "pass");
    return fails ? 1 : 0;
}
