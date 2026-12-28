/* ax_bsum.h - the optional block digest trailer of a version-2 archive (docs/FORMAT_ACEPX2.md 5.1; BLOCKSUM-1): found, written.
 * C99 and C++; identical copies in src/, c/ and python/csrc/. Include after ax_xxh_dispatch.h (XXH3, ax_xxh3_64, ax_xxh3_update).
 *   magic "AXBSUM01", u32 count = num_blocks, u32 0, u64 digest[count] (XXH3-64 of each block's original bytes), u64 seal
 *   (XXH3-64 of the 68 header bytes and of the trailer up to the seal); little-endian, right after the command stream. */
#ifndef AX_BSUM_H
#define AX_BSUM_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#define AXBS_MAGIC "AXBSUM01"
enum { AXBS_DAMAGED = -1, AXBS_ABSENT = 0, AXBS_VALID = 1 };
static inline uint64_t axbs_size(uint64_t nb) { return 24 + 8 * nb; }
static inline uint64_t axbs_rd(const uint8_t* p, int n) { uint64_t v = 0; int i; for (i = n - 1; i >= 0; i--) v = v << 8 | p[i]; return v; }
static inline void axbs_wr(uint8_t* p, uint64_t v, int n) { int i; for (i = 0; i < n; i++) p[i] = (uint8_t)(v >> (8 * i)); }
static inline uint64_t axbs_digest(const uint8_t* dig, size_t b) { return axbs_rd(dig + 8 * b, 8); }
/* a: the archive, n bytes; e: the end of its command stream (e <= n, checked by the caller, as nb). *t: the trailer. AXBS_VALID here means:
 * everything but the seal holds; who needs the seal compares it (the GPU plan, with its own XXH3). */
static inline int axbs_probe(const uint8_t* a, size_t n, size_t e, uint32_t nb, const uint8_t** t) {
    const size_t left = n - e;
    *t = a + e;
    if (!nb || !left) return AXBS_ABSENT;
#ifndef AXBS_MAGIC_ONLY   /* negative control of head_bsum_magic only: the rule of BLOCKSUM-1, the magic alone tells a trailer */
    if (left < 8) return memcmp(*t, AXBS_MAGIC, left) == 0 ? AXBS_DAMAGED : AXBS_ABSENT;   /* cut inside the magic */
    /* a trailer whose magic is damaged must not pass for none: the region reads would lose their only check of raw and rANS chunks without notice
     * (TRINITY-REVIEW-181). It is known by its size - the writer puts nothing behind it - or by its count and reserved field. Other bytes behind the
     * command stream are ignored, as in every release */
    if (memcmp(*t, AXBS_MAGIC, 8) != 0) return (uint64_t)left == axbs_size(nb) || (left >= 16 && axbs_rd(*t + 8, 4) == nb && axbs_rd(*t + 12, 4) == 0) ? AXBS_DAMAGED : AXBS_ABSENT;
#else
    if (left < 8 || memcmp(*t, AXBS_MAGIC, 8) != 0) return AXBS_ABSENT;
#endif
    if ((uint64_t)left < axbs_size(nb) || axbs_rd(*t + 8, 4) != nb || axbs_rd(*t + 12, 4) != 0) return AXBS_DAMAGED;
    return AXBS_VALID;
}
#ifdef AX_XXH_DISPATCH_H
/* h: the 68 header bytes; t: the trailer; n: its bytes before the seal */
static inline uint64_t axbs_seal(const uint8_t* h, const uint8_t* t, size_t n) {
    XXH3_state_t st; XXH3_64bits_reset(&st); ax_xxh3_update(&st, h, 68); ax_xxh3_update(&st, t, n); return XXH3_64bits_digest(&st); }
/* the trailer for region and ranges reads: *dig = the digests when its size, magic, count and reserved field hold. The seal is not compared: a read
 * checks every block it hands out against that block's own digest, so a changed digest refuses its own block and no other, and the cost of a read does not
 * grow with the archive (the seal hashes 8 bytes per block: 0.5 us per call on chr1, 6 us on a 3 GB genome). The seal is for a reader that takes the
 * digests in place of the header's xxhash (the GPU library). AXBS_SEAL_IN_REGION: negative control of head_bsum_local only (the seal compared). */
static inline int axbs_region(const uint8_t* a, size_t n, size_t e, uint32_t nb, const uint8_t** dig) {
    const uint8_t* t; const int r = axbs_probe(a, n, e, nb, &t);
    *dig = NULL;
    if (r != AXBS_VALID) return r;
#ifdef AXBS_SEAL_IN_REGION
    if (axbs_seal(a, t, 16 + 8 * (size_t)nb) != axbs_rd(t + 16 + 8 * (size_t)nb, 8)) return AXBS_DAMAGED;
#endif
    *dig = t + 16; return AXBS_VALID;
}
/* writes axbs_size(nb) bytes at t: src = the original (n bytes), cut into nb blocks of bs; h = the 68 header bytes as stored */
static inline void axbs_write(uint8_t* t, const uint8_t* h, const uint8_t* src, uint64_t n, uint32_t bs, uint32_t nb) {
    uint32_t b; const size_t k = 16 + 8 * (size_t)nb;
    memcpy(t, AXBS_MAGIC, 8); axbs_wr(t + 8, nb, 4); axbs_wr(t + 12, 0, 4);
    for (b = 0; b < nb; b++) { const uint64_t o = (uint64_t)b * bs, l = n - o < bs ? n - o : bs; axbs_wr(t + 16 + 8 * (size_t)b, ax_xxh3_64(src + o, (size_t)l), 8); }
    axbs_wr(t + k, axbs_seal(h, t, k), 8);
}
#endif   /* AX_XXH_DISPATCH_H */
#endif
