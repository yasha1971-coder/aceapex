// ra_profile_test.cpp - claim head_ra_profile (2.10, ARCH-GPU-1C): aceapex_compress_ra writes the default profile with
// 64 KiB blocks, aceapex_compress_ra_gpu the same with the open profile (AX_PROFILE=open), and nothing else changes.
// Every check below runs for both modes (the tuning parameters of check 2 then include AX_PROFILE=open).
//  1. levels 11-14 (and 0): version 2, block_size 65536; the archive decodes byte for byte with the XXH3 check, and 200 random
//     4 KiB regions decode right (aceapex_decompress_region);
//  2. the bytes equal those of aceapex_compress under the encoder parameters the tuning environment already had
//     (ACEAPEX_BS=65536 LIT_CHUNK=65536 FSE_CHUNK=4096) - the mode supplies those parameters and no other change;
//  3. aceapex_compress before and after an aceapex_compress_ra call on the same thread writes the same bytes, with its own
//     block size (the mode does not leak into the default bytes);
//  4. levels of other profiles (1, 21, 22) are refused (ACEAPEX_ERR_DATA);
//  5. the GPU plan builder (agp::build, host code of the GPU library) accepts the archives;
//  6. the archives are written to <dir> (ra_dna.aet, ra_txt.aet, + originals) for the C99 decoder check in cdec_test.sh.
// Inputs: 4 MiB of DNA-like lines and 4 MiB of text-like bytes (fixed). Build with -DACEAPEX_ENV_TUNING (check 2).
// Control -DAX_RA_LEAK (the mode stays on after the call): check 3 must fail -> head_ra_profile_control.
// Usage: ra_profile_test <dir>
#include "aceapex.h"
#include "aceapex_gpu_plan.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
static uint64_t nvt(size_t n, size_t, size_t) { return 64 * n; }
static uint32_t r32(const unsigned char* p) { uint32_t v; memcpy(&v, p, 4); return v; }
static std::vector<unsigned char> comp(const std::vector<unsigned char>& in, int lv, int ra) {
    std::vector<unsigned char> a(aceapex_compress_bound(in.size()));
    const int64_t z = ra == 2 ? aceapex_compress_ra_gpu(in.data(), in.size(), a.data(), a.size(), lv, 4)
                    : ra ? aceapex_compress_ra(in.data(), in.size(), a.data(), a.size(), lv, 4) : aceapex_compress(in.data(), in.size(), a.data(), a.size(), lv, 4);
    a.resize(z > 0 ? (size_t)z : 0); return a; }
static void wr(const std::string& f, const std::vector<unsigned char>& b) { FILE* p = fopen(f.c_str(), "wb"); if (p) { fwrite(b.data(), 1, b.size(), p); fclose(p); } }
int main(int c, char** v) {
    if (c != 2) return 2;
    const std::string D = v[1]; const size_t n = 4u << 20; uint32_t s = 20261218;
    std::vector<unsigned char> dna(n), txt(n);
    for (size_t i = 0; i < n; i++) { s = s * 1103515245u + 12345u; dna[i] = (i % 61 == 60) ? '\n' : "ACGT"[(s >> 16) & 3]; }
    static const char* w[] = {"the ", "archive ", "block ", "decoder ", "region ", "of ", "and ", "read ", "64 KiB ", "\n"};
    for (size_t i = 0; i < n;) { s = s * 1103515245u + 12345u; const char* t = w[(s >> 16) % 10]; for (; *t && i < n; t++) txt[i++] = (unsigned char)*t; }
    int ok1 = 0, ok2 = 0, ok3 = 0, ok4 = 0, ok5 = 0, n1 = 0; std::string bad;
    const std::vector<unsigned char>* in[2] = {&dna, &txt}; const char* nm[2] = {"dna", "txt"};
    for (int mode = 1; mode <= 2; mode++)
    for (int k = 0; k < 2; k++) {
        const std::vector<unsigned char>& I = *in[k]; const std::string tag = std::string(nm[k]) + (mode == 2 ? "-gpu" : "");
        const std::vector<unsigned char> before = comp(I, 12, 0);
        for (int lv : {0, 11, 12, 13, 14}) {
            n1++; const std::vector<unsigned char> a = comp(I, lv, mode);
            bool g = a.size() >= 68 && r32(&a[8]) == 2 && r32(&a[20]) == 65536;
            std::vector<unsigned char> o(n);
            g = g && aceapex_decompress_ex(a.data(), a.size(), o.data(), n, 2, ACEAPEX_VERIFY_XXH3) == (int64_t)n && o == I;
            uint32_t q = 7u + k; std::vector<unsigned char> r(4096);
            for (int j = 0; j < 200 && g; j++) { q = q * 1103515245u + 12345u; const uint64_t off = (uint64_t)q % (n - 4096);
                g = aceapex_decompress_region(a.data(), a.size(), r.data(), r.size(), off, 4096) == 4096 && !memcmp(r.data(), I.data() + off, 4096); }
            agp::Plan P; g = g && agp::build(a.data(), a.size(), P, nvt) == 0;
            if (g) ok1++; else bad += " " + tag + ":L" + std::to_string(lv);
            if (lv == 12) {
#ifdef ACEAPEX_ENV_TUNING
                setenv("ACEAPEX_BS", "65536", 1); setenv("LIT_CHUNK", "65536", 1); setenv("FSE_CHUNK", "4096", 1); if (mode == 2) setenv("AX_PROFILE", "open", 1);
                const std::vector<unsigned char> e = comp(I, 12, 0);
                unsetenv("ACEAPEX_BS"); unsetenv("LIT_CHUNK"); unsetenv("FSE_CHUNK"); unsetenv("AX_PROFILE");
                // BLOCKSUM-1: the archive in front of the block digest trailer; the trailer is 24 + 8 x blocks bytes (its content: head_bsum_roundtrip)
                uint32_t nb = 0; if (a.size() > 28) memcpy(&nb, &a[24], 4);
                if (a.size() == e.size() + 24 + 8 * (size_t)nb && std::equal(e.begin(), e.end(), a.begin()) && !memcmp(&a[e.size()], "AXBSUM01", 8) && (mode == 1 || e != comp(I, 12, 1))) ok2++; else bad += " " + tag + ":env";   // the open archive differs from --ra
#endif
                agp::Plan P2; if (agp::build(a.data(), a.size(), P2, nvt) == 0) ok5++;
                wr(D + "/ra_" + tag + ".aet", a); wr(D + "/ra_" + tag + ".raw", I); } }
        const std::vector<unsigned char> after = comp(I, 12, 0);
        if (!before.empty() && before == after && r32(&before[20]) != 65536) ok3++; else bad += " " + tag + ":leak";
        std::vector<unsigned char> a(aceapex_compress_bound(n));
        for (int lv : {1, 21, 22}) if ((mode == 2 ? aceapex_compress_ra_gpu : aceapex_compress_ra)(I.data(), n, a.data(), a.size(), lv, 2) == ACEAPEX_ERR_DATA) ok4++;
            else bad += " " + tag + ":L" + std::to_string(lv) + "notrefused";
    }
#ifdef AX_RA_LEAK
    printf("head_ra_profile_control\t%s\tthe mode left on after the call: default bytes unchanged for %d of 4 runs\n", ok3 < 4 ? "pass" : "fail", ok3);
    return 0;
#else
    const bool pass = ok1 == n1 && ok2 == 4 && ok3 == 4 && ok4 == 12 && ok5 == 4;
    printf("head_ra_profile\t%s\taceapex_compress_ra and _ra_gpu (open profile), DNA and text 4 MiB: levels 0/11-14 version 2, 64 KiB blocks, verified decode + 200 regions + GPU plan %d/%d; "
           "bytes in front of the digest trailer == tuning-environment parameters %d/4; default bytes before/after unchanged %d/4; other profiles refused %d/12%s\n",
           pass ? "pass" : "fail", ok1, n1, ok2, ok3, ok4, bad.c_str());
    return pass ? 0 : 1;
#endif
}
