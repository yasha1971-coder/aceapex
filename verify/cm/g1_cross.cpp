// g1_cross.cpp - CM-1 gate G1 (docs/CM-1.md 7) at the contract level of src/ax_cm_model.h: cross decode with the xqbpb
// snapshot's stand-alone archives, both ways, on the DEV-2 and HOLD-2 pieces.
//   (a) snapshot -> aceapex: the reference archive (n u64 LE | mode u8 | [m u64 LE if dict or CRLF] | rest) becomes the
//       aceapex block (mode | [m u32 LE] | rest) and axcm_decode_block must give the piece byte for byte;
//   (b) aceapex -> snapshot: axcm_encode_block(piece) rewrapped as a stand-alone archive must equal the reference archive
//       byte for byte (so the reference decoder reads it, and the coded part is the same both ways - (c)).
// One line per piece; exit 1 on any difference. Negative control G1_CONTROL=1: one byte of the first piece is flipped
// before encoding and one byte of the first reference archive before decoding - both ways must report a difference.
// Build: g++ -std=c++17 -O2 -w -Isrc verify/cm/g1_cross.cpp -o g1_cross
// Usage: [G1_EXT=.m1] g1_cross <ref dir (name + G1_EXT archives)> <pieces dir> name...
#include "ax_cm_model.h"
#include <cstdio>
#include <string>
#include <vector>
static const char* G1_EXT = getenv("G1_EXT") ? getenv("G1_EXT") : ".m1";   // the reference archives' suffix (rev 26: .rev26)
static std::vector<uint8_t> rd(const std::string& f) {
    std::vector<uint8_t> v; FILE* p = fopen(f.c_str(), "rb"); if (!p) return v;
    fseek(p, 0, SEEK_END); long n = ftell(p); fseek(p, 0, SEEK_SET); v.resize(n > 0 ? (size_t)n : 0);
    if (n > 0 && fread(v.data(), 1, v.size(), p) != v.size()) v.clear(); fclose(p); return v; }
static uint64_t le64(const uint8_t* p) { uint64_t v = 0; for (int i = 7; i >= 0; --i) v = v << 8 | p[i]; return v; }
int main(int argc, char** argv) {
    if (argc < 4) { fprintf(stderr, "usage: g1_cross <ref dir> <pieces dir> name...\n"); return 2; }
    const bool ctl = getenv("G1_CONTROL") != nullptr; int fails = 0, n_ok_a = 0, n_ok_b = 0, total = 0;
    printf("snapshot: %s\n", axcm::AXCM_SNAPSHOT);
    for (int i = 3; i < argc; ++i) {
        const std::string name = argv[i]; std::vector<uint8_t> arc = rd(std::string(argv[1]) + "/" + name + G1_EXT), piece = rd(std::string(argv[2]) + "/" + name);
        if (arc.size() < 9 || piece.empty()) { printf("%s\tMISSING\n", name.c_str()); ++fails; continue; }
        ++total;
        if (ctl && i == 3) { arc[arc.size() / 2] ^= 1; }
        // (a) snapshot archive -> aceapex block -> decode
        const uint64_t n = le64(arc.data()); const unsigned md = arc[8]; size_t off = 9; uint64_t m = n;
        std::vector<uint8_t> blk; blk.push_back((uint8_t)md);
        if (md & (axcm::M_DICT | axcm::M_CRLF)) { m = le64(arc.data() + 9); off = 17; for (int k = 0; k < 4; ++k) blk.push_back((uint8_t)(m >> (8 * k))); }
        blk.insert(blk.end(), arc.begin() + off, arc.end());
        std::vector<uint8_t> out(piece.size(), 0xA5);
        const int rc = n == piece.size() ? axcm::axcm_decode_block(blk.data(), blk.size(), out.data(), out.size(), SIZE_MAX / 4) : -9;
        const bool a = rc == 0 && out == piece; n_ok_a += a;
        // (b) aceapex encode -> stand-alone archive -> compare with the reference archive
        std::vector<uint8_t> src = piece; if (ctl && i == 3) src[src.size() / 3] ^= 1;
        std::vector<uint8_t> eb; size_t need = 0; const size_t es = axcm::axcm_encode_block(src.data(), src.size(), eb, need);
        std::vector<uint8_t> sa;
        if (es) { for (int k = 0; k < 8; ++k) sa.push_back((uint8_t)((uint64_t)piece.size() >> (8 * k))); sa.push_back(eb[0]); size_t eo = 1;
            if (eb[0] & (axcm::M_DICT | axcm::M_CRLF)) { const uint64_t em = (uint64_t)eb[1] | (uint64_t)eb[2] << 8 | (uint64_t)eb[3] << 16 | (uint64_t)eb[4] << 24;
                for (int k = 0; k < 8; ++k) sa.push_back((uint8_t)(em >> (8 * k))); eo = 5; }
            sa.insert(sa.end(), eb.begin() + eo, eb.end()); }
        std::vector<uint8_t> ref = rd(std::string(argv[1]) + "/" + name + G1_EXT);
        const bool b = es && sa == ref; n_ok_b += b;
        printf("%s\tbytes %zu\tmode %u m %llu\t(a) snapshot->aceapex %s (rc %d)\t(b) aceapex->snapshot %s (%zu vs %zu B)\n", name.c_str(), piece.size(), md,
               (unsigned long long)m, a ? "equal" : "DIFFER", rc, b ? "equal" : "DIFFER", sa.size(), ref.size());
        fflush(stdout); if (!a || !b) ++fails;
    }
    printf("G1: %d pieces, (a) equal %d, (b) equal %d: %s\n", total, n_ok_a, n_ok_b, fails ? "FAIL" : "pass");
    return fails ? 1 : 0;
}
