// cb.cpp - CROWN27-1: level 27's frame encoder and decoder on files, one thread. Per file: size, C (best of RC), D (median of RD), phase times of the
// encoder (AXDE_T hooks), every decode compared. Usage: cb <RC> <RD> <file>...   Last line: the sums over the files. V=1: a line per file.
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
static double g_t[8], g_last;
static double nowns() { return std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
#define AXDE_T(k) do { const double t_ = nowns(); g_t[k] += t_ - g_last; g_last = t_; } while (0)
#include ENC
#include "xxhash.h"
static uint64_t hx(const void* p, size_t n) { return XXH3_64bits(p, n); }
int main(int c, char** v) {
    const int RC = atoi(v[1]), RD = atoi(v[2]); double N = 0, Z = 0, TC = 0, TD = 0, P[8] = {0}; axde::Work w; uint64_t H = 0;
    for (int i = 3; i < c; i++) {
        FILE* f = fopen(v[i], "rb"); if (!f) return 3; fseek(f, 0, SEEK_END); const size_t n = (size_t)ftell(f); rewind(f);
        std::vector<uint8_t> in(n), out(n); if (fread(in.data(), 1, n, f) != n) return 3; fclose(f);
        const size_t F = axdl::FRAME_MAX, nf = (n + F - 1) / F; std::vector<std::vector<uint8_t>> fr(nf); uint64_t sm = 0; double tc = 1e18, bp[8] = {0}; size_t z = 76;
        for (int r = 0; r < RC; r++) { for (double& x : g_t) x = 0; const double t0 = g_last = nowns();
            for (size_t k = 0; k < nf; k++) { uint64_t nd = 0, dg; if (!axde::encode_frame(in.data() + k * F, (uint32_t)std::min(F, n - k * F), fr[k], nd, dg, w, hx)) return 4; sm = std::max(sm, nd); }
            const double t = nowns() - t0; if (t < tc) { tc = t; std::copy(g_t, g_t + 8, bp); } }
        for (auto& x : fr) { z += x.size() + 17; H = H * 31 + hx(x.data(), x.size()); }
        std::vector<double> d; std::vector<uint8_t> wk;
        for (int r = 0; r <= RD; r++) { out[n / 2] ^= 1; const double t0 = nowns();
            for (size_t k = 0; k < nf; k++) if (axdl::decode_frame(fr[k].data(), fr[k].size(), out.data() + k * F, std::min(F, n - k * F), sm, &wk)) { printf("BAD %s\n", v[i]); return 5; }
            if (r) d.push_back(nowns() - t0);
            if (out != in) { printf("DIFF %s\n", v[i]); return 6; } }
        std::sort(d.begin(), d.end()); const double td = d.empty() ? 1e9 : d[d.size() / 2];
        if (getenv("V")) printf("  %-26s %9zu %7.3f %% C %6.2f D %5.0f\n", strrchr(v[i], '/') + 1, z, 100. * z / n, n * 1e3 / tc, n * 1e3 / td);
        N += n; Z += z; TC += tc; TD += td; for (int k = 0; k < 8; k++) P[k] += bp[k]; }
    printf("SUM %.0f %.4f %% C %.2f D %.0f | ns/B: filt %.1f sais %.1f nbrs %.1f find %.1f parse %.1f emit %.1f | %016llx\n", Z, 100 * Z / N, N * 1e3 / TC, N * 1e3 / TD, P[0] / N, P[1] / N, P[2] / N, P[3] / N, P[4] / N, P[5] / N, (unsigned long long)H); }
