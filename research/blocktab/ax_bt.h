/* ax_bt.h - BLOCKTAB-2: a prototype of an archive for reads of a few KiB from small blocks, and its C99 reader. Not a released format: no release writes or reads
 * it, the version number is outside the range of the real ones, and it may change or go. Include after c/aceapex_decode.c (it uses that file's block decoder,
 * XXH3 and frame checks).
 *
 * One step against version 2: the block table in groups of 64 with the block's digest beside its row, literal chunks from 4 KiB (16 KiB meant), one zstd dictionary for
 * plain literal chunks and one for packed bases, no frame checksums (every block handed out is compared with its XXH3-64). All integers little-endian.
 *
 *   0    8   "ACEPX2\0\0"            8  u32 version = BT_VERSION     12 u64 orig       20 u32 block_size    24 u32 num_blocks    28 u64 XXH3-64 of the original
 *   36  u32 flags (bit 0: packed table)   40 u32 literal chunk       44 u32 token chunk                 48 u32 dictionary L   52 u32 dictionary S (bytes)
 *   56  4 x u64 decoded size of the literal, offset, length, command stream           88  4 x u64 stored size of the four bodies       120 u64 table bytes
 *   128 u64 XXH3-64 of bytes 0..127
 *   136 table | 4 chunk directories | dictionary L | dictionary S | 4 bodies, nothing behind them
 * Table, packed: u32 per group (its start, from the first group) then the groups: 4 x u40 offset of the first row, 4 x u8 width, 4 x u24 smallest size, the
 *   rows (4 sizes minus the smallest, width bits each, LSB first, padded to a byte), 8 bytes of digest per row. Plain (for the comparison): 64 bytes per row as
 *   in version 2, then the digests.
 * Chunk directory: per 64 chunks a u64 (start of the first in the body) and 65 x u32 (starts relative to it, the last one: the end).
 * Literal chunk: a tag byte, 0 = zstd frame (dictionary L), 1 = DNA pack of version 2 (its bases with dictionary S), 2 = raw. Token chunk: raw when as long as its
 *   content, else a zstd frame. */
#ifndef AX_BT_H
#define AX_BT_H
#define BT_VERSION 0x42540001u
#define BT_G 64u
#define BT_HEAD 136u
#define BT_GHEAD 36u
typedef struct { const uint8_t *dir, *body; uint64_t size, bsz; uint32_t chunk, nc; int lit;
                 struct { uint32_t idx, raw; uint8_t* buf; unsigned age; } cc[4]; unsigned tick; uint8_t* win; size_t wcap; } BtCur;
typedef struct { const uint8_t *p, *tab, *rows; uint64_t tabsz, orig, xxh; uint32_t bs, nb, flags; BtCur s[4]; ZSTD_DCtx* x; ZSTD_DDict *dl, *ds; uint8_t *blk, *seq, *aux; size_t cur; uint64_t stat_chunks, stat_raw, stat_stored; } Bt;
static uint64_t bt_rd(const uint8_t* p, int n) { uint64_t v = 0; while (n--) v = v << 8 | p[n]; return v; }
static uint64_t bt_bits(const uint8_t* p, uint64_t at, unsigned w) { uint64_t x; if (!w) return 0; memcpy(&x, p + (size_t)(at >> 3), 8); return (x >> (at & 7)) & (((uint64_t)1 << w) - 1); }   /* w <= 32, 8 bytes readable */
static void bt_close(Bt* h) { int i, k; if (!h) return; for (i = 0; i < 4; i++) { for (k = 0; k < 4; k++) free(h->s[i].cc[k].buf); free(h->s[i].win); } if (h->x) ZSTD_freeDCtx(h->x); if (h->dl) ZSTD_freeDDict(h->dl); if (h->ds) ZSTD_freeDDict(h->ds); free(h->blk); free(h->seq); free(h->aux); free(h); }
#define BT_DIR(nc) (((uint64_t)(nc) + BT_G - 1) / BT_G * (8 + 4 * (BT_G + 1)))
/* 0: the archive is not one of these, damaged in its header or cut, or no memory (*err) */
static Bt* bt_open(const uint8_t* p, size_t n, int* err) {
    uint64_t need = BT_HEAD, t; uint32_t i, dl, ds; Bt* h; const uint8_t* q; *err = ACEAPEX_ERR_DATA;
    if (n < BT_HEAD || memcmp(p, "ACEPX2\0\0", 8) || bt_rd(p + 8, 4) != BT_VERSION || ax_xxh3_64(p, 128) != bt_rd(p + 128, 8)) return 0;
    h = (Bt*)calloc(1, sizeof *h); if (!h) { *err = ACEAPEX_ERR_MEMORY; return 0; }
    h->p = p; h->orig = bt_rd(p + 12, 8); h->bs = (uint32_t)bt_rd(p + 20, 4); h->nb = (uint32_t)bt_rd(p + 24, 4); h->xxh = bt_rd(p + 28, 8); h->flags = (uint32_t)bt_rd(p + 36, 4); h->tabsz = bt_rd(p + 120, 8); dl = (uint32_t)bt_rd(p + 48, 4); ds = (uint32_t)bt_rd(p + 52, 4); h->cur = (size_t)-1;
    if (h->bs < 1024 || h->bs > (1u << 20) || !h->nb || (uint64_t)h->nb * h->bs < h->orig || (uint64_t)(h->nb - 1) * h->bs >= h->orig || h->flags > 1) goto bad;
    if (h->tabsz > n - need) goto bad;
    if (h->flags & 1) { if (h->tabsz < 4 * (uint64_t)((h->nb + BT_G - 1) / BT_G) + 8) goto bad; } else if (h->tabsz != 72 * (uint64_t)h->nb) goto bad;
    h->tab = p + need; h->rows = h->tab + 4 * (size_t)((h->nb + BT_G - 1) / BT_G); need += h->tabsz; q = p + need;
    for (i = 0; i < 4; i++) { BtCur* c = &h->s[i]; int k; c->size = bt_rd(p + 56 + 8 * i, 8); c->bsz = bt_rd(p + 88 + 8 * i, 8); c->chunk = (uint32_t)bt_rd(p + (i ? 44 : 40), 4); c->lit = !i; for (k = 0; k < 4; k++) c->cc[k].idx = 0xFFFFFFFFu;
        if (c->chunk < 4096 || c->chunk > (1u << 20) || c->size > (i ? 4 * h->orig + (1u << 20) : h->orig) || c->size / c->chunk >= 0xFFFFFF00u) goto bad;
        c->nc = (uint32_t)((c->size + c->chunk - 1) / c->chunk); t = BT_DIR(c->nc); if (t > n - need) goto bad; c->dir = q; q += t; need += t; }
    if (dl > n - need) goto bad; { const uint8_t* d = q; q += dl; need += dl; if (ds > n - need) goto bad; h->x = ZSTD_createDCtx(); if (!h->x) goto mem;
        if (dl) { h->dl = ZSTD_createDDict_byReference(d, dl); if (!h->dl) goto bad; } if (ds) { h->ds = ZSTD_createDDict_byReference(q, ds); if (!h->ds) goto bad; } q += ds; need += ds; }
    for (i = 0; i < 4; i++) { if (h->s[i].bsz > n - need) goto bad; h->s[i].body = q; q += h->s[i].bsz; need += h->s[i].bsz; }
    if (need != n) goto bad;
    h->blk = (uint8_t*)malloc(h->bs + 64); h->seq = (uint8_t*)malloc(h->s[0].chunk / 4 + 16); h->aux = (uint8_t*)malloc((size_t)h->s[0].chunk * 5 + h->s[0].chunk / 8 + 64); if (!h->blk || !h->seq || !h->aux) goto mem;
    *err = 0; return h;
mem: *err = ACEAPEX_ERR_MEMORY;
bad: bt_close(h); return 0; }
static size_t bt_len(const Bt* h, uint32_t b) { const uint64_t o = (uint64_t)b * h->bs; return (size_t)(h->orig - o < h->bs ? h->orig - o : h->bs); }
/* the row of block b: four offsets, four sizes, the digest */
static int bt_row(const Bt* h, uint32_t b, uint64_t v[9]) {
    if (!(h->flags & 1)) { int k; for (k = 0; k < 8; k++) v[k] = bt_rd(h->tab + 64 * (size_t)b + 8 * k, 8); v[8] = bt_rd(h->tab + 64 * (size_t)h->nb + 8 * (size_t)b, 8); return 1; }
    { const uint32_t g = b / BT_G, j = b % BT_G, n = h->nb - g * BT_G < BT_G ? h->nb - g * BT_G : BT_G; const uint64_t room = h->tabsz - (uint64_t)(h->rows - h->tab), d = bt_rd(h->tab + 4 * (size_t)g, 4); const uint8_t *q, *r; unsigned w[4], sh[4], s = 0; uint64_t mn[4], at = 0; uint32_t x; int k;
      if (d > room || room - d < BT_GHEAD) return 0; q = h->rows + d;
      for (k = 0; k < 4; k++) { v[k] = bt_rd(q + 5 * k, 5); w[k] = q[20 + k]; mn[k] = bt_rd(q + 24 + 3 * k, 3); if (w[k] > 32) return 0; sh[k] = s; s += w[k]; }
      { const uint64_t rb = ((uint64_t)s * n + 7) / 8; if (rb + 8 * (uint64_t)n > room - d - BT_GHEAD) return 0; r = q + BT_GHEAD; v[8] = bt_rd(r + rb + 8 * j, 8); }   /* the digests behind the rows keep 8 bytes readable */
      for (x = 0; x < j; x++, at += s) for (k = 0; k < 4; k++) v[k] += mn[k] + bt_bits(r, at + sh[k], w[k]);
      for (k = 0; k < 4; k++) v[4 + k] = mn[k] + bt_bits(r, at + sh[k], w[k]);
      return 1; } }
static int bt_z(Bt* h, const ZSTD_DDict* d, uint8_t* o, size_t raw, const uint8_t* s, size_t n) { size_t r; if (!ax_zframes_ok(s, n)) return 0; r = d ? ZSTD_decompress_usingDDict(h->x, o, raw, s, n, d) : ZSTD_decompressDCtx(h->x, o, raw, s, n); return !ZSTD_isError(r) && r == raw; }
/* the DNA pack of version 2 (FORMAT_ACEPX2 3.3), its bases with dictionary S */
static int bt_dna(Bt* h, const uint8_t* s, size_t n, uint8_t* o, size_t raw) {
    uint32_t e, l[4], k; const size_t np = (raw + 3) / 4, nq = (raw + 7) / 8; uint8_t *cse = h->aux, *val = cse + nq + 1; uint8_t* gap = val + raw + 1; const uint8_t* p = s + 20; size_t i; uint64_t pos = 0;
    if (n < 20) return 0; e = (uint32_t)bt_rd(s, 4); for (k = 0; k < 4; k++) l[k] = (uint32_t)bt_rd(s + 4 + 4 * k, 4);
    if ((uint64_t)l[0] + l[1] + l[2] + l[3] != n - 20 || e > raw || (e ? !l[2] || !l[3] : l[2] || l[3])) return 0;
    if (!bt_z(h, h->ds, h->seq, np, p, l[0])) return 0; p += l[0]; if (!bt_z(h, 0, cse, nq, p, l[1])) return 0; p += l[1];
    if (e) { if (!bt_z(h, 0, gap, (size_t)e * 4, p, l[2])) return 0; p += l[2]; if (!bt_z(h, 0, val, e, p, l[3])) return 0; }
    { static uint32_t T4[256]; static int ready = 0; if (!ready) { int v; for (v = 0; v < 256; v++) { uint8_t q[4]; q[0] = (uint8_t)"ACGT"[v >> 6 & 3]; q[1] = (uint8_t)"ACGT"[v >> 4 & 3]; q[2] = (uint8_t)"ACGT"[v >> 2 & 3]; q[3] = (uint8_t)"ACGT"[v & 3]; memcpy(&T4[v], q, 4); } ready = 1; }
      for (i = 0; i < raw / 4; i++) memcpy(o + 4 * i, &T4[h->seq[i]], 4); for (i = raw & ~(size_t)3; i < raw; i++) o[i] = (uint8_t)"ACGT"[h->seq[i >> 2] >> (6 - 2 * (i & 3)) & 3]; }
    for (i = 0; i < nq; i++) if (cse[i]) { size_t j; for (j = 0; j < 8 && 8 * i + j < raw; j++) if (cse[i] & (0x80 >> j)) o[8 * i + j] |= 0x20; }
    for (k = 0; k < e; k++) { pos += bt_rd(gap + 4 * (size_t)k, 4); if (pos < raw) o[pos] = val[k]; }
    return 1; }
static const uint8_t* bt_chunk(Bt* h, BtCur* c, uint32_t i, uint32_t* raw, int* err) {
    const uint64_t o = (uint64_t)i * c->chunk; const uint8_t* d; uint64_t base, a, b; int k, v = 0; unsigned old = ~0u; const uint8_t* p; size_t n; int ok;
    *raw = (uint32_t)(c->size - o < c->chunk ? c->size - o : c->chunk);
    for (k = 0; k < 4; k++) { if (c->cc[k].idx == i) { c->cc[k].age = ++c->tick; return c->cc[k].buf; } if (c->cc[k].age < old) { old = c->cc[k].age; v = k; } }
    d = c->dir + (size_t)(i / BT_G) * (8 + 4 * (BT_G + 1)); base = bt_rd(d, 8); a = bt_rd(d + 8 + 4 * (i % BT_G), 4); b = bt_rd(d + 12 + 4 * (i % BT_G), 4);
    if (b <= a || base > c->bsz || b > c->bsz - base) { *err = ACEAPEX_ERR_DATA; return 0; } p = c->body + base + a; n = (size_t)(b - a);
    if (!c->cc[v].buf) { c->cc[v].buf = (uint8_t*)malloc((size_t)c->chunk + 64); if (!c->cc[v].buf) { *err = ACEAPEX_ERR_MEMORY; return 0; } }
    c->cc[v].idx = 0xFFFFFFFFu;
    if (!c->lit) { if (n == *raw) { memcpy(c->cc[v].buf, p, n); ok = 1; } else ok = bt_z(h, 0, c->cc[v].buf, *raw, p, n); }
    else if (p[0] == 2) { ok = n - 1 == *raw; if (ok) memcpy(c->cc[v].buf, p + 1, n - 1); }
    else ok = p[0] == 1 ? bt_dna(h, p + 1, n - 1, c->cc[v].buf, *raw) : p[0] == 0 && bt_z(h, h->dl, c->cc[v].buf, *raw, p + 1, n - 1);
    if (!ok) { *err = ACEAPEX_ERR_DATA; return 0; }
    h->stat_chunks++; h->stat_raw += *raw; h->stat_stored += n; c->cc[v].idx = i; c->cc[v].age = ++c->tick; return c->cc[v].buf; }
static const uint8_t* bt_slice(Bt* h, BtCur* c, uint64_t off, uint64_t sz, int* err) {
    uint32_t c0, c1, i, raw; size_t done = 0; if (off > c->size || sz > c->size - off) { *err = ACEAPEX_ERR_DATA; return 0; } if (!sz) return h->p;
    c0 = (uint32_t)(off / c->chunk); c1 = (uint32_t)((off + sz - 1) / c->chunk); if (c0 == c1) { const uint8_t* b = bt_chunk(h, c, c0, &raw, err); return b ? b + (off - (uint64_t)c0 * c->chunk) : 0; }
    if (c->wcap < sz + 64) { uint8_t* w; if (sz > 4 * (uint64_t)h->bs + 4096) { *err = ACEAPEX_ERR_DATA; return 0; } w = (uint8_t*)realloc(c->win, (size_t)sz + 64); if (!w) { *err = ACEAPEX_ERR_MEMORY; return 0; } c->win = w; c->wcap = (size_t)sz + 64; }
    for (i = c0; i <= c1; i++) { const uint8_t* b = bt_chunk(h, c, i, &raw, err); const uint64_t o = (uint64_t)i * c->chunk, lo = off > o ? off : o, hi = off + sz < o + raw ? off + sz : o + raw; if (!b) return 0; memcpy(c->win + done, b + (lo - o), (size_t)(hi - lo)); done += (size_t)(hi - lo); }
    return c->win; }
/* block b into h->blk, compared with its digest */
static int bt_block(Bt* h, uint32_t b) {
    uint64_t v[9]; const uint8_t* s[4]; int k, err = ACEAPEX_ERR_DATA; const size_t n = bt_len(h, b); if (h->cur == b) return 0; h->cur = (size_t)-1; if (!bt_row(h, b, v)) return err;
    for (k = 0; k < 4; k++) { if (v[4 + k] > 4 * (uint64_t)h->bs + 4096) return err; s[k] = bt_slice(h, &h->s[k], v[k], v[4 + k], &err); if (!s[k]) return err; }
    if (!decode_block(h->blk, n, s[0], (size_t)v[4], s[1], (size_t)v[5], s[2], (size_t)v[6], s[3], (size_t)v[7])) return ACEAPEX_ERR_DATA;
#ifndef BT_NO_DIGEST   /* negative control of bt_test only */
    if (ax_xxh3_64(h->blk, n) != v[8]) return ACEAPEX_ERR_DATA;
#endif
    h->cur = b; return 0; }
/* len bytes from off: len, or an error and nothing promised about dst */
static int64_t bt_region(Bt* h, void* dst, uint64_t off, uint64_t len) {
    uint8_t* o = (uint8_t*)dst; const uint64_t end = off + len; if (off > h->orig || len > h->orig - off) return ACEAPEX_ERR_DATA;
    while (off < end) { const uint32_t b = (uint32_t)(off / h->bs); const uint64_t st = (uint64_t)b * h->bs; uint64_t t = st + bt_len(h, b) - off; const int e = bt_block(h, b); if (e) return e; if (t > end - off) t = end - off; memcpy(o, h->blk + (off - st), (size_t)t); o += t; off += t; }
    return (int64_t)len; }
#endif
