// ra_profile_test.cpp - claim head_ra_profile (2.10, ARCH-GPU-1C): aceapex_compress_ra writes the default profile with
// 64 KiB blocks, aceapex_compress_ra_gpu the same with the open profile (AX_PROFILE=open), and nothing else changes.
// Every check below runs for both modes (the tuning parameters of check 2 then include AX_PROFILE=open).
//  1. levels 11-14 (and 0): version 2, block_size 65536; the archive decodes byte for byte with the XXH3 check, and 200 random
//     4 KiB regions decode right (aceapex_decompress_region);
//  2. the bytes equal those of aceapex_compress under the encoder parameters the tuning environment already had
//     (ACEAPEX_BS=65536 LIT_CHUNK=65536 FSE_CHUNK=4096), the block digest trailer included - the mode supplies those parameters and no other
//     change; with AX_BSUM=0 the same archive without the trailer;
//  7. (head_bsum_small_blocks) the trailer goes with the block size: ACEAPEX_BS 4096, 16384, 65536 write a valid one at levels 11-14 and 0,
//     131072 and more none, AX_BSUM=1 / 0 turn it on and off; without the environment no level and no input size (1 B to 4 MiB) writes one.
//     Control -DAX_BSUM_NO_RULE (the rule of BLOCKSUM-1: only --ra) -> head_bsum_small_blocks_control;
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
#define XXH_INLINE_ALL
#include "xxhash.h"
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
                const std::vector<unsigned char> whole = comp(I, 12, 0); setenv("AX_BSUM", "0", 1); const std::vector<unsigned char> e = comp(I, 12, 0); unsetenv("AX_BSUM");
                unsetenv("ACEAPEX_BS"); unsetenv("LIT_CHUNK"); unsetenv("FSE_CHUNK"); unsetenv("AX_PROFILE");
                // BLOCKSUM-1: the archive in front of the block digest trailer; the trailer is 24 + 8 x blocks bytes (its content: head_bsum_roundtrip)
                uint32_t nb = 0; if (a.size() > 28) memcpy(&nb, &a[24], 4);
                if (a == whole && a.size() == e.size() + 24 + 8 * (size_t)nb && std::equal(e.begin(), e.end(), a.begin()) && !memcmp(&a[e.size()], "AXBSUM01", 8) && (mode == 1 || e != comp(I, 12, 1))) ok2++; else bad += " " + tag + ":env";   // the open archive differs from --ra
#endif
                agp::Plan P2; if (agp::build(a.data(), a.size(), P2, nvt) == 0) ok5++;
                wr(D + "/ra_" + tag + ".aet", a); wr(D + "/ra_" + tag + ".raw", I); } }
        const std::vector<unsigned char> after = comp(I, 12, 0);
        if (!before.empty() && before == after && r32(&before[20]) != 65536) ok3++; else bad += " " + tag + ":leak";
        std::vector<unsigned char> a(aceapex_compress_bound(n));
        for (int lv : {1, 21, 22}) if ((mode == 2 ? aceapex_compress_ra_gpu : aceapex_compress_ra)(I.data(), n, a.data(), a.size(), lv, 2) == ACEAPEX_ERR_DATA) ok4++;
            else bad += " " + tag + ":L" + std::to_string(lv) + "notrefused";
    }
#if defined(ACEAPEX_ENV_TUNING) && !defined(AX_RA_LEAK)
    {   int k = 0, ok = 0; std::string b7;
        // 1: a trailer that a reader takes for valid (FORMAT_ACEPX2 5.1, read here on its own: size, magic, count, seal) ends the archive, 0: the archive ends with its command stream, -1: neither
        auto trailer = [](const std::vector<unsigned char>& a) { if (a.size() < 68) return -1; size_t e = 68 + 64 * (size_t)r32(&a[24]); for (int i = 0; i < 4; i++) { uint64_t z; memcpy(&z, &a[36 + 8 * i], 8); e += (size_t)z; }
            if (e == a.size()) return 0;
            const size_t nb = r32(&a[24]); if (a.size() != e + 24 + 8 * nb || memcmp(&a[e], "AXBSUM01", 8) || r32(&a[e + 8]) != nb) return -1;
            std::vector<unsigned char> q(a.begin(), a.begin() + 68); q.insert(q.end(), a.begin() + (long)e, a.end() - 8); uint64_t z; memcpy(&z, &a[a.size() - 8], 8); return XXH3_64bits(q.data(), q.size()) == z ? 1 : -1; };
        auto want = [&](const std::vector<unsigned char>& a, int w, const std::string& t) { k++; if (trailer(a) == w) ok++; else b7 += " " + t; };
        const std::vector<unsigned char> half(txt.begin(), txt.begin() + (1 << 20));
        for (const char* bs : {"4096", "16384", "65536", "131072", "1048576"}) { setenv("ACEAPEX_BS", bs, 1); const int w = atoi(bs) <= 65536;
            for (int lv : {0, 11, 12, 13, 14}) want(comp(half, lv, 0), w, std::string(bs) + ":L" + std::to_string(lv));
            setenv("AX_BSUM", "1", 1); want(comp(half, 12, 0), 1, std::string(bs) + ":on"); setenv("AX_BSUM", "0", 1); want(comp(half, 12, 0), 0, std::string(bs) + ":off"); unsetenv("AX_BSUM"); }
        unsetenv("ACEAPEX_BS");
        for (size_t z : {(size_t)1, (size_t)4096, (size_t)65536, (size_t)262144, (size_t)262145, (size_t)1 << 20, n}) for (int lv : {0, 11, 12, 13, 14}) want(comp(std::vector<unsigned char>(txt.begin(), txt.begin() + (long)z), lv, 0), 0, "default " + std::to_string(z) + ":L" + std::to_string(lv));
#ifdef AX_BSUM_NO_RULE
        printf("head_bsum_small_blocks_control\t%s\tthe trailer with --ra only, as BLOCKSUM-1 had it: %d of %d archives as the rule says\n", ok < k ? "pass" : "fail", ok, k); return 0;
#else
        printf("head_bsum_small_blocks\t%s\tthe block digest trailer goes with blocks of at most 64 KiB: %d/%d - ACEAPEX_BS 4 to 64 KiB write a valid one, 128 KiB and 1 MiB none, AX_BSUM=1 / 0 override; no default archive (levels 0, 11-14, 1 B to 4 MiB) has one%s\n", ok == k ? "pass" : "fail", ok, k, b7.c_str());
#endif
    }
#endif
#ifdef AX_RA_LEAK
    printf("head_ra_profile_control\t%s\tthe mode left on after the call: default bytes unchanged for %d of 4 runs\n", ok3 < 4 ? "pass" : "fail", ok3);
    return 0;
#else
    const bool pass = ok1 == n1 && ok2 == 4 && ok3 == 4 && ok4 == 12 && ok5 == 4;
    printf("head_ra_profile\t%s\taceapex_compress_ra and _ra_gpu (open profile), DNA and text 4 MiB: levels 0/11-14 version 2, 64 KiB blocks, verified decode + 200 regions + GPU plan %d/%d; "
           "bytes == tuning-environment parameters, the digest trailer included, %d/4; default bytes before/after unchanged %d/4; other profiles refused %d/12%s\n",
           pass ? "pass" : "fail", ok1, n1, ok2, ok3, ok4, bad.c_str());
    return pass ? 0 : 1;
#endif
}
