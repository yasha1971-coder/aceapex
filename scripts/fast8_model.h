// fast8_model.h - one block of header version 8 decoded byte by byte, written from docs/FORMAT_FAST.md 7.2 / 7.3 with no code
// shared with the library: the reference the claims compare the decoder with (scripts/fast8_test.cpp, scripts/fast8_fuzz.cpp).
#pragma once
#include <cstdint>
#include <cstring>
#include <vector>
typedef std::vector<unsigned char> B;
static uint32_t r32(const unsigned char* p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint64_t r64(const unsigned char* p) { uint64_t v; memcpy(&v, p, 8); return v; }
// z: the block as stored (zs bytes, pad included); n: the block's original length. true: out = the n bytes; false: the block
// breaks a rule of 7.2 / 7.3.
static bool model_block(const unsigned char* z, size_t zs, B& out, size_t n) {
    if (zs < 12 + 64) return false;
    const uint64_t ncmd = r32(z), next = r32(z + 4), tail = r32(z + 8);
    if (12 + 4 * ncmd + next + 64 > zs) return false;
    const unsigned char *c = z + 12, *x = c + 4 * ncmd, *xe = x + next, *l = xe, *le = z + zs - 64;
    for (int i = 0; i < 64; i++) if (le[i]) return false;
    out.clear();
    for (uint64_t i = 0; i < ncmd; i++, c += 4) {
        const uint32_t t = r32(c); uint64_t ll, m, src;
        if (t >> 31) { const uint32_t lf = t & 63, mf = (t >> 6) & 31; src = (t >> 11) & 0xfffff; ll = lf;
            if (lf == 63) { for (;;) { if (x >= xe) return false; const unsigned char u = *x++; ll += u; if (ll > (1u << 30) + 63) return false; if (u != 255) break; } }
            if (lf < 32) { m = 33 + mf; if (mf == 31) { uint64_t v = 0; int k = 0; for (;; k++) { if (x >= xe || k == 3) return false; const unsigned char u = *x++; v |= (uint64_t)(u & 127) << (7 * k); if (!(u & 128)) { if (u == 0 && k) return false; break; } } m = 64 + v; } }
            else m = 1 + mf; }
        else { ll = t & 31; m = ((t >> 5) & 31) + 1; src = t >> 10; }
        if ((uint64_t)(le - l) < ll || out.size() + ll > n) return false;
        out.insert(out.end(), l, l + ll); l += ll;
        if (src + 32 > out.size() || out.size() + m > n) return false;
        for (uint64_t k = 0; k < m; k++) out.push_back(out[src + k]);
    }
    if (x != xe || (uint64_t)(le - l) != tail || n - out.size() != tail) return false;
    out.insert(out.end(), l, l + tail);
    return true;
}
