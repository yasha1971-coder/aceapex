/* bt_write.h - BLOCKTAB-2: the writer of the prototype (ax_bt.h). It takes an archive of version 2 with small blocks and the original, keeps its parse and its
 * token chunks (their frame checksums removed) and writes the table, the literals and the digests anew. Each part has a switch. Needs zdict.h. */
#ifndef BT_WRITE_H
#define BT_WRITE_H
#include <zdict.h>
typedef struct { int packed; uint32_t chunk; uint32_t dict; int level; } BtOpt;   /* packed table; literal chunk; dictionary bytes (0: none); zstd level of the literals */
typedef struct { uint8_t* p; size_t n, cap; } BtBuf;
static int bt_put(BtBuf* b, const void* s, size_t n) { if (n > b->cap - b->n) { size_t c = b->cap * 2 + n + 4096; uint8_t* q = (uint8_t*)realloc(b->p, c); if (!q) return 0; b->p = q; b->cap = c; } if (n && s) memcpy(b->p + b->n, s, n); else if (n) memset(b->p + b->n, 0, n); b->n += n; return 1; }
static void bt_wr(uint8_t* p, uint64_t v, int n) { int i; for (i = 0; i < n; i++) p[i] = (uint8_t)(v >> (8 * i)); }
static int bt_num(BtBuf* b, uint64_t v, int n) { uint8_t t[8]; bt_wr(t, v, n); return bt_put(b, t, (size_t)n); }
static int bt_is_dna(const uint8_t* s, size_t n) { size_t step = n > 65536 ? n / 65536 : 1, bad = 0, cnt = 0, i; if (n < 4096) return 0; for (i = 0; i < n; i += step) { const uint8_t u = s[i] & 0xDF; bad += u != 'A' && u != 'C' && u != 'G' && u != 'T'; cnt++; } return 10 * bad < cnt; }
/* the four parts of the DNA pack; exceptions counted in *e */
static void bt_split(const uint8_t* s, size_t n, uint8_t* seq, uint8_t* cse, uint8_t* gap, uint8_t* val, uint32_t* e) { size_t i, prev = 0; uint32_t k = 0; memset(seq, 0, (n + 3) / 4); memset(cse, 0, (n + 7) / 8);
    for (i = 0; i < n; i++) { const uint8_t b = s[i], u = b & 0xDF; uint8_t c = 0; if (u == 'C') c = 1; else if (u == 'G') c = 2; else if (u == 'T') c = 3; else if (u != 'A') { bt_wr(gap + 4 * (size_t)k, i - prev, 4); prev = i; val[k++] = b; } seq[i >> 2] |= (uint8_t)(c << (6 - 2 * (i & 3))); if (b >= 0x61 && b <= 0x7a) cse[i >> 3] |= (uint8_t)(0x80 >> (i & 7)); } *e = k; }
static size_t bt_zc(ZSTD_CCtx* c, const ZSTD_CDict* d, uint8_t* o, size_t cap, const uint8_t* s, size_t n, int lv) { size_t r; ZSTD_CCtx_reset(c, ZSTD_reset_session_and_parameters); ZSTD_CCtx_setParameter(c, ZSTD_c_compressionLevel, lv); ZSTD_CCtx_setParameter(c, ZSTD_c_dictIDFlag, 0); if (d) ZSTD_CCtx_refCDict(c, d); r = ZSTD_compress2(c, o, cap, s, n); return ZSTD_isError(r) ? 0 : r; }
static int bt_dirs(BtBuf* o, const uint64_t* st, uint32_t nc) { uint32_t g, k; for (g = 0; g < nc; g += BT_G) { const uint64_t base = st[g]; if (!bt_num(o, base, 8)) return 0; for (k = 0; k <= BT_G; k++) { const uint32_t i = g + k < nc ? g + k : nc; if (((st[i] - base) >> 32) || !bt_num(o, st[i] - base, 4)) return 0; } } return 1; }
/* the whole decoded stream of a version-2 cursor */
static uint8_t* bt_all(Cur* c, int* err) { uint8_t* o = (uint8_t*)malloc((size_t)c->size + 64); size_t i, raw; if (!o) { *err = ACEAPEX_ERR_MEMORY; return 0; } for (i = 0; i < c->nc; i++) { const uint8_t* b = cur_chunk_get(c, i, &raw, err); if (!b) { free(o); return 0; } memcpy(o + (size_t)(i * c->chunk), b, raw); } return o; }
/* v2: an archive of version 2 written with zstd frames (no --ra-gpu); x: the original. 0 or an error; *out is the caller's to free */
static int bt_write(const uint8_t* v2, size_t vn, const uint8_t* x, size_t xn, BtOpt op, uint8_t** out, size_t* outn) {
    Dec d; int err = dec_open(&d, v2, vn, 1), k, rc = ACEAPEX_ERR_DATA; BtBuf o = {0, 0, 0}, body[4], dir[4]; uint8_t *lit = 0, *dl = 0, *ds = 0; size_t nl = 0, ns = 0; uint32_t b, i; uint64_t* st = 0; ZSTD_CCtx* cc = ZSTD_createCCtx(); ZSTD_CDict *cl = 0, *cs = 0; const uint32_t ch = op.chunk;
    const size_t part = (size_t)ch / 4 + 16, cap = ZSTD_compressBound(ch) + 32; uint8_t *seq = (uint8_t*)malloc(part), *cse = (uint8_t*)malloc(ch / 8 + 16), *gap = (uint8_t*)malloc(4 * (size_t)ch + 16), *val = (uint8_t*)malloc(ch + 16), *za = (uint8_t*)malloc(cap), *zb = (uint8_t*)malloc(4 * cap + 4 * ZSTD_compressBound(ch) + 64);
    memset(body, 0, sizeof body); memset(dir, 0, sizeof dir);
    if (err || !cc || !seq || !cse || !gap || !val || !za || !zb) { rc = err ? err : ACEAPEX_ERR_MEMORY; goto end; }
    if (d.a.fast || d.a.fq || d.a.orig != xn || !d.a.nb) goto end;
    lit = bt_all(&d.l, &rc); if (!lit) goto end;
    if (op.dict) {   /* one dictionary per kind of chunk, from about 1500 chunks spread over the stream */
        const uint32_t nc = (uint32_t)(d.l.size / ch), step = nc / 1500 ? nc / 1500 : 1; BtBuf sl = {0, 0, 0}, ss = {0, 0, 0}; size_t *zl = (size_t*)malloc(((size_t)nc + 1) * sizeof(size_t)), *zs = (size_t*)malloc(((size_t)nc + 1) * sizeof(size_t)); uint32_t kl = 0, ks = 0, e;
        for (i = step / 2; zl && zs && i < nc; i += step) { const uint8_t* s = lit + (size_t)i * ch; if (bt_is_dna(s, ch)) { bt_split(s, ch, seq, cse, gap, val, &e); bt_put(&ss, seq, (ch + 3) / 4); zs[ks++] = (ch + 3) / 4; } else { bt_put(&sl, s, ch); zl[kl++] = ch; } }
        dl = (uint8_t*)malloc(op.dict); ds = (uint8_t*)malloc(op.dict); if (dl && kl > 20) { nl = ZDICT_trainFromBuffer(dl, op.dict, sl.p, zl, kl); if (ZDICT_isError(nl)) nl = 0; } if (ds && ks > 20) { ns = ZDICT_trainFromBuffer(ds, op.dict, ss.p, zs, ks); if (ZDICT_isError(ns)) ns = 0; }
        free(sl.p); free(ss.p); free(zl); free(zs); if (nl) cl = ZSTD_createCDict(dl, nl, op.level); if (ns) cs = ZSTD_createCDict(ds, ns, op.level); }
    { const uint32_t nc = (uint32_t)((d.l.size + ch - 1) / ch); st = (uint64_t*)malloc(((size_t)nc + 1) * 8); if (!st) goto mem;
      for (i = 0; i < nc; i++) { const uint8_t* s = lit + (size_t)i * ch; const size_t n = d.l.size - (uint64_t)i * ch < ch ? (size_t)(d.l.size - (uint64_t)i * ch) : ch; size_t z = bt_zc(cc, cl, za, cap, s, n, op.level); uint8_t tag = 0; const uint8_t* src = za; if (!z || z >= n) { z = n; tag = 2; src = s; }
          if (bt_is_dna(s, n)) { uint32_t e; size_t l[4], q = 20; const uint8_t* ps[4]; size_t pn[4]; int ok = 1; bt_split(s, n, seq, cse, gap, val, &e); ps[0] = seq; pn[0] = (n + 3) / 4; ps[1] = cse; pn[1] = (n + 7) / 8; ps[2] = gap; pn[2] = 4 * (size_t)e; ps[3] = val; pn[3] = e;
              for (k = 0; k < 4; k++) { l[k] = 0; if (!pn[k]) continue; l[k] = bt_zc(cc, k ? 0 : cs, zb + q, ZSTD_compressBound(pn[k]) + 8, ps[k], pn[k], op.level); ok &= l[k] > 0; q += l[k]; } bt_wr(zb, e, 4); for (k = 0; k < 4; k++) bt_wr(zb + 4 + 4 * k, l[k], 4); if (ok && q < z) { z = q; tag = 1; src = zb; } }
          st[i] = body[0].n; if (!bt_put(&body[0], &tag, 1) || !bt_put(&body[0], src, z)) goto mem; }
      st[nc] = body[0].n; if (!bt_dirs(&dir[0], st, nc)) goto mem; free(st); st = 0; }
    for (k = 1; k < 4; k++) { Cur* c = k == 1 ? &d.o : k == 2 ? &d.n : &d.c; st = (uint64_t*)malloc((c->nc + 1) * 8); if (!st) goto mem;
        for (i = 0; i < c->nc; i++) { const uint64_t e = rd64(c->tab + 8 * (size_t)i); const uint8_t* s = c->data + cur_coff(c, i); size_t n = cur_csize(c, i); st[i] = body[k].n; if (e >> 62 & 1) goto end;   /* rANS chunks: not in this writer */
            if (!bt_put(&body[k], s, n)) goto mem; if (!(e >> 63) && n > 9 && (s[4] & 4)) { body[k].p[st[i] + 4] &= (uint8_t)~4; body[k].n -= 4; } }   /* the frame without its checksum */
        st[c->nc] = body[k].n; if (!bt_dirs(&dir[k], st, (uint32_t)c->nc)) goto mem; free(st); st = 0; }
    if (!bt_put(&o, 0, BT_HEAD)) goto mem;
    if (op.packed) { const uint32_t ng = (d.a.nb + BT_G - 1) / BT_G; uint32_t g; if (!bt_put(&o, 0, 4 * (size_t)ng)) goto mem;
        for (g = 0; g < ng; g++) { const uint32_t a = g * BT_G, e = a + BT_G < d.a.nb ? a + BT_G : d.a.nb; const size_t at = o.n; uint64_t mn[4], hi[4], bit = 0; unsigned w[4], sum = 0; BO r = bo_at(d.a.bo, a), y; size_t p0; bt_wr(o.p + BT_HEAD + 4 * (size_t)g, at - BT_HEAD - 4 * (size_t)ng, 4); if (!bt_put(&o, 0, BT_GHEAD)) goto mem;
            for (k = 0; k < 4; k++) { mn[k] = ~(uint64_t)0; hi[k] = 0; } for (b = a; b < e; b++) { y = bo_at(d.a.bo, b); for (k = 0; k < 4; k++) { const uint64_t z = (&y.lit_sz)[k]; if (z < mn[k]) mn[k] = z; if (z > hi[k]) hi[k] = z; } }
            for (k = 0; k < 4; k++) { if (mn[k] >> 24 || (&r.lit_off)[k] >> 40) goto end; w[k] = 0; while ((hi[k] - mn[k]) >> w[k]) w[k]++; if (w[k] > 32) goto end; sum += w[k]; bt_wr(o.p + at + 5 * k, (&r.lit_off)[k], 5); o.p[at + 20 + k] = (uint8_t)w[k]; bt_wr(o.p + at + 24 + 3 * k, mn[k], 3); }
            p0 = o.n; if (!bt_put(&o, 0, (size_t)(((uint64_t)sum * (e - a) + 7) / 8))) goto mem; for (b = a; b < e; b++) { y = bo_at(d.a.bo, b); for (k = 0; k < 4; k++) { const uint64_t z = (&y.lit_sz)[k] - mn[k]; unsigned q; for (q = 0; q < w[k]; q++, bit++) o.p[p0 + (size_t)(bit >> 3)] |= (uint8_t)((z >> q & 1) << (bit & 7)); } }
            for (b = a; b < e; b++) { const size_t f = (size_t)b * d.a.bs, l = xn - f < d.a.bs ? xn - f : d.a.bs; if (!bt_num(&o, ax_xxh3_64(x + f, l), 8)) goto mem; } } }
    else { if (!bt_put(&o, d.a.bo, 64 * (size_t)d.a.nb)) goto mem; for (b = 0; b < d.a.nb; b++) { const size_t f = (size_t)b * d.a.bs, l = xn - f < d.a.bs ? xn - f : d.a.bs; if (!bt_num(&o, ax_xxh3_64(x + f, l), 8)) goto mem; } }
    { const uint64_t tab = o.n - BT_HEAD; uint8_t* h; for (k = 0; k < 4; k++) if (!bt_put(&o, dir[k].p, dir[k].n)) goto mem; if (!bt_put(&o, dl, nl) || !bt_put(&o, ds, ns)) goto mem; for (k = 0; k < 4; k++) if (!bt_put(&o, body[k].p, body[k].n)) goto mem;
      h = o.p; memcpy(h, "ACEPX2\0\0", 8); bt_wr(h + 8, BT_VERSION, 4); bt_wr(h + 12, xn, 8); bt_wr(h + 20, d.a.bs, 4); bt_wr(h + 24, d.a.nb, 4); bt_wr(h + 28, ax_xxh3_64(x, xn), 8); bt_wr(h + 36, op.packed ? 1 : 0, 4); bt_wr(h + 40, ch, 4); bt_wr(h + 44, d.o.chunk, 4); bt_wr(h + 48, nl, 4); bt_wr(h + 52, ns, 4);
      { const uint64_t sz[4] = {d.l.size, d.o.size, d.n.size, d.c.size}; for (k = 0; k < 4; k++) { bt_wr(h + 56 + 8 * k, sz[k], 8); bt_wr(h + 88 + 8 * k, body[k].n, 8); } } bt_wr(h + 120, tab, 8); bt_wr(h + 128, ax_xxh3_64(h, 128), 8); }
    if (d.o.chunk != d.n.chunk || d.o.chunk != d.c.chunk) goto end;
    *out = o.p; *outn = o.n; o.p = 0; rc = 0; goto end;
mem: rc = ACEAPEX_ERR_MEMORY;
end: free(o.p); for (k = 0; k < 4; k++) { free(body[k].p); free(dir[k].p); } free(lit); free(dl); free(ds); free(st); free(seq); free(cse); free(gap); free(val); free(za); free(zb); if (cl) ZSTD_freeCDict(cl); if (cs) ZSTD_freeCDict(cs); ZSTD_freeCCtx(cc); dec_close(&d); return rc; }
#endif
