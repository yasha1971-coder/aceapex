/* aceapex_decode.c - standalone C99 decoder for ACEPX2 archives. See aceapex_decode.h.
 *
 * Header version 3 (the FAST profile, 2.4.0) is read through ax_fast.h: header, u64 block table, independent
 * token blocks, no entropy streams; docs/FORMAT_FAST.md. Header version 6 (the FASTQ record-block profile, FQPROF-1):
 * blocks of whole records, five zstd frames each (docs/FORMAT_FASTQ.md; fq_* below). Header version 8 (the fast profile's
 * absolute-source commands with an XXH3-64 per block, FASTP7-EMBED-1, FORMAT_FAST 7): ax_fast.h again (axf8_*); the block
 * digest is checked by the verified decode and by every region and ranges read. Below: header version 2, the
 * four-stream layout.
 *
 * Archive layout (all little-endian, packed):
 *   Empty input = one AetHeader: num_blocks 0, orig_size 0, stream sizes 0, block_size nonzero.
 *   AetHeader 68 B: magic "ACEPX2\0\0", u32 version, u64 orig_size, u32 block_size,
 *                   u32 num_blocks, u8 xxh3[8], u64 zlit_sz, zoff_sz, zlen_sz, zcmd_sz
 *   BlockOffsets 64 B x num_blocks: lit_off, off_off, len_off, cmd_off, then the 4 sizes,
 *                   each a slice of the decoded lit / off / len / cmd stream
 *   zlit, zoff, zlen, zcmd: the four entropy-coded streams
 * off/len/cmd ("FSE" streams): u64 word = size (bits 0..47) | chunk/4096 (bits 48..62);
 *   u64 cs[nc] (bit 63 set = chunk stored raw); then the chunks as standard zstd frames.
 *   chunk field 0 = archive older than the field: chunk comes from FSE_CHUNK, else 512 KiB.
 * lit stream: u64 word = size | bit62 (zstd lanes) | bit61 (fixed chunks) | bit60 (tagged);
 *   bit62 clear = same layout as an FSE stream. Chunked: u64 CH, u64 zsz[NW], chunks.
 *   Legacy (bit61 clear): NW = 4 equal shares, u64 zsz[4] right after the word.
 *   Tagged chunk: byte 0 = 1 -> DNA pack (u32 nexc,h1..h4; zstd frames seq,cse,gap,val;
 *   2-bit bases MSB-first, case-mask bit -> |0x20, exceptions at cumulative gaps),
 *   any other byte -> zstd frame follows the tag.
 * Block tokens (cmd stream): 0xFF reset reps; c<0x80 literal run of c+1 bytes;
 *   0x80..0xBF rep match: rep index (c>>4)&3, len (c&15)+6, 15 -> +varint from len stream;
 *   0xC0..0xFE new match: len (c&63)+6 or 0xFE -> varint from len, distance varint from
 *   off, reps shift. Distances never leave the block (that is the whole point).
 */
#include "aceapex_decode.h"
#define XXH_INLINE_ALL   /* 2.6.7: XXH3 for aceapex_decompress_ex, private to this file */
#include "ax_xxh_dispatch.h"   /* 2.9.3 (XXHD-293): xxhash.h, AVX2 kernel chosen at run time on x86-64; same values */
#include "ax_bsum.h"     /* the optional block digest trailer of version 2 (BLOCKSUM-1); identical copy of src/ax_bsum.h */
#include "ax_env.h"      /* ax_getenv: FSE_CHUNK of legacy archives only with ACEAPEX_ENV_TUNING */
#include "ax_rans.h"   /* rANS token chunks (entry bit 62); identical copy of src/ax_rans.h */
#include "ax_lit_open.h" /* zstd-free literal chunks, modes 2/3; identical copy of src/ax_lit_open.h */
#include "ax_fast.h"     /* header version 3, the FAST profile (2.4.0): axf_open, axf_dec_block_of; identical copy of src/ax_fast.h */
#include <stdlib.h>
#include <string.h>
#include <zstd.h>
#include "ax_zframe.h"  /* 2.6.5: only zstd v1 frames reach libzstd; identical copy of src/ax_zframe.h */

typedef struct { uint64_t lit_off, off_off, len_off, cmd_off, lit_sz, off_sz, len_sz, cmd_sz; } BO;
typedef struct {
    uint64_t orig; uint32_t bs, nb; const uint8_t* bo;   /* table bytes, 4-aligned: read via memcpy */
    const uint8_t *zl, *zo, *zn, *zc; uint64_t zls, zos, zns, zcs;
    int fast; axf_arc_t fa;                               /* header version 3: the FAST profile, no streams */
    const uint8_t* dig; int bsum;                         /* version 2: the block digests of a valid trailer (or 0), and its state */
    int f8; axf8_arc_t f8a;                               /* header version 8 (fast = 1 as well: no streams); block digests */
    int fq; uint32_t maxb; uint64_t *R, *P; const uint8_t *ftab, *pay;   /* header version 6 (FQPROF-1): prefix sums of raw and
                                                                         stored block sizes (nb + 1 each, malloc'd: arc_free) */
} Arc;
static uint64_t rd64(const uint8_t* p){ uint64_t v; memcpy(&v,p,8); return v; }
static uint32_t rd32(const uint8_t* p){ uint32_t v; memcpy(&v,p,4); return v; }
static BO bo_at(const uint8_t* t, size_t b){ BO o; memcpy(&o,t+64*b,64); return o; }
static int zdec(ZSTD_DCtx* x, void* d, size_t raw, const void* s, size_t n){
    if (!ax_zframes_ok(s, n)) return 0;   /* a legacy or skippable frame: corrupt archive (ax_zframe.h) */
    size_t r = x ? ZSTD_decompressDCtx(x,d,raw,s,n) : ZSTD_decompress(d,raw,s,n); return !ZSTD_isError(r) && r==raw; }

/* ---- archive header / bounds ------------------------------------------------------- */
/* Largest block_size a version-2 archive may declare (bytes; 0 = no limit). Encoders write at most 64 MiB (the release
   encoders at most 1 MiB) and a decoder may refuse larger blocks (FORMAT_ACEPX2.md): a block is decoded whole, so a
   region read of a crafted archive with one huge block would need that much memory - the role of zstd's windowLogMax.
   2.6.4: 64 MiB, ACEAPEX_ERR_DATA above it; raise it by building with -DACEAPEX_MAX_BLOCK=<bytes> (an API parameter: MEM). */
#ifndef ACEAPEX_MAX_BLOCK
#define ACEAPEX_MAX_BLOCK ((uint64_t)64 << 20)
#endif
/* ---- header version 6: the FASTQ record-block profile (FQPROF-1, docs/FORMAT_FASTQ.md) ---------------------------- */
/* CRC-32C (Castagnoli, reflected 0x82F63B78; "123456789" -> 0xE3069283), bitwise: the header and table only */
static uint32_t fq_crc32c(const uint8_t* p, size_t n){
    uint32_t c=0xFFFFFFFFu; while(n--){ c^=*p++; for(int k=0;k<8;k++) c=(c>>1)^(0x82F63B78u&(0u-(c&1u))); } return ~c; }
static void arc_free(Arc* a){ free(a->R); free(a->P); a->R=a->P=0; }
static int open_fq(const uint8_t* p, size_t n, Arc* a){
    uint8_t h[68]; memcpy(h,p,68); memset(h+48,0,4);
    if(fq_crc32c(h,68)!=rd32(p+48)) return ACEAPEX_ERR_DATA;
    a->orig=rd64(p+12); a->bs=rd32(p+20); a->nb=rd32(p+24); a->maxb=rd32(p+40);
    const uint64_t payload=rd64(p+52);
    if(!a->orig || a->bs<4096 || a->bs>(1u<<24) || !a->nb || rd32(p+36)!=4) return ACEAPEX_ERR_DATA;
    if(!a->maxb || a->maxb>(1u<<26) || rd64(p+60)!=0 || (uint64_t)a->nb>a->orig) return ACEAPEX_ERR_DATA;
    const uint64_t head=68+8*(uint64_t)a->nb;   /* nb <= orig and the table must fit: no allocation beyond the input below */
    if(head>n || payload!=(uint64_t)n-head || payload<a->nb) return ACEAPEX_ERR_DATA;
    a->ftab=p+68; a->pay=p+head;
    if(fq_crc32c(a->ftab,8*(size_t)a->nb)!=rd32(p+44)) return ACEAPEX_ERR_DATA;
    a->R=(uint64_t*)malloc(((size_t)a->nb+1)*8); a->P=(uint64_t*)malloc(((size_t)a->nb+1)*8);
    if(!a->R || !a->P){ arc_free(a); return ACEAPEX_ERR_MEMORY; }
    a->R[0]=0; a->P[0]=0;
    for(uint32_t b=0;b<a->nb;b++){ const uint32_t rs=rd32(a->ftab+8*(size_t)b), ss=rd32(a->ftab+8*(size_t)b+4);
        if(!rs || rs>a->maxb || !ss || rs>a->orig-a->R[b] || ss>payload-a->P[b]){ arc_free(a); return ACEAPEX_ERR_DATA; }
        a->R[b+1]=a->R[b]+rs; a->P[b+1]=a->P[b]+ss; }
    if(a->R[a->nb]!=a->orig || a->P[a->nb]!=payload){ arc_free(a); return ACEAPEX_ERR_DATA; }
    a->fq=1; return ACEAPEX_OK;
}
static int open_arc(const void* src, size_t n, Arc* a){
    const uint8_t* p=(const uint8_t*)src;
    a->fq=0; a->R=a->P=0;
    if(!src || n<68 || memcmp(p,"ACEPX2\0\0",8)) return ACEAPEX_ERR_DATA;
    a->fast=0; a->f8=0; a->dig=0; a->bsum=AXBS_ABSENT;
    if(rd32(p+8)==6) return open_fq(p,n,a);
    if(rd32(p+8)==AXF8_VERSION){ /* fast profile, header version 8: header + both tables + blocks; validated by axf8_open */
        if(axf8_open(p,n,&a->f8a)) return ACEAPEX_ERR_DATA;
        a->fast=1; a->f8=1; a->orig=a->f8a.orig; a->bs=a->f8a.bs; a->nb=a->f8a.nb; a->bo=0;
        a->zl=a->zo=a->zn=a->zc=0; a->zls=a->zos=a->zns=a->zcs=0; return ACEAPEX_OK; }
    if(rd32(p+8)==AXF_VERSION){ /* FAST profile: header + block table + blocks; validated by axf_open */
        if(axf_open(p,n,&a->fa)) return ACEAPEX_ERR_DATA;
        a->fast=1; a->orig=a->fa.orig; a->bs=a->fa.bs; a->nb=a->fa.nb; a->bo=0;
        a->zl=a->zo=a->zn=a->zc=0; a->zls=a->zos=a->zns=a->zcs=0; return ACEAPEX_OK; }
    if(rd32(p+8)!=2) return ACEAPEX_ERR_DATA;             /* version 2: the four-stream layout below */
    a->orig=rd64(p+12); a->bs=rd32(p+20); a->nb=rd32(p+24);
    a->zls=rd64(p+36); a->zos=rd64(p+44); a->zns=rd64(p+52); a->zcs=rd64(p+60);
    if(!a->bs) return ACEAPEX_ERR_DATA;
    if(ACEAPEX_MAX_BLOCK && (uint64_t)a->bs>(uint64_t)ACEAPEX_MAX_BLOCK) return ACEAPEX_ERR_DATA;
    if(!a->nb){ /* empty archive: one header, orig 0, no streams */
        if(a->orig || a->zls || a->zos || a->zns || a->zcs) return ACEAPEX_ERR_DATA; }
    /* the blocks cover orig exactly: the last one is not empty (2.6.4; the C++ stream decoder checks the same) */
    else if((uint64_t)a->nb*a->bs < a->orig || (uint64_t)(a->nb-1)*a->bs >= a->orig) return ACEAPEX_ERR_DATA;
    /* header + table + the four stream sizes, each checked against the bytes left: the u64 sum cannot wrap past n
       (2.6.4; until 2.6.3 a crafted zcs made the total wrap and the streams were read past the archive) */
    uint64_t need=68+(uint64_t)a->nb*64;
    if(need>n) return ACEAPEX_ERR_DATA;
    { const uint64_t z[4]={a->zls,a->zos,a->zns,a->zcs};
      for(int i=0;i<4;i++){ if(z[i]>n-need) return ACEAPEX_ERR_DATA; need+=z[i]; } }
    a->bo=p+68; a->zl=p+68+(size_t)a->nb*64;
    a->zo=a->zl+a->zls; a->zn=a->zo+a->zos; a->zc=a->zn+a->zns;
#ifndef AX_BOFFS_CONTIG_NO_CHECK
    /* 2.6.6 (J3-K of the 2.6.6 gates): block b's slices start where block b-1's end, block 0's at 0 (every encoder writes the
     * running sums). Until 2.6.5 a damaged offset made a block decode another block's slices: success with wrong bytes.
     * The sums are unsigned (a damaged size wraps, defined, and then no later offset equals it). Whole table, once per open. */
    { uint64_t ex[4]={0,0,0,0};
      for(size_t b=0;b<a->nb;b++){ BO o=bo_at(a->bo,b);
          if(o.lit_off!=ex[0] || o.off_off!=ex[1] || o.len_off!=ex[2] || o.cmd_off!=ex[3]) return ACEAPEX_ERR_DATA;
          ex[0]=o.lit_off+o.lit_sz; ex[1]=o.off_off+o.off_sz; ex[2]=o.len_off+o.len_sz; ex[3]=o.cmd_off+o.cmd_sz; } }
#endif
    a->bsum=axbs_region(p,n,(size_t)need,a->nb,&a->dig);    /* BLOCKSUM-1 (FORMAT 5.1): region and ranges reads use it, whole decodes keep the XXH3 */
    return ACEAPEX_OK;
}

/* ---- a stream cursor: unpacks the chunks covering [from,to) and caches the window --- */
typedef struct {
    const uint8_t* z; size_t zsz;      /* the compressed stream */
    uint64_t size, chunk; size_t nc;   /* decoded size, chunk size, chunk count */
    int kind;                          /* 0 = FSE layout, 1 = lit chunked, 2 = lit legacy */
    int tagged; const uint8_t* tab; const uint8_t* data;   /* size table, first chunk */
    size_t* coff;                      /* compressed offset of each chunk (prefix sums) */
    uint8_t* win; size_t wcap;         /* assembly buffer for slices that span chunks */
    struct { size_t idx; uint8_t* buf; size_t raw; unsigned age; } cc[4];   /* last decoded chunks */
    unsigned tick;
    ZSTD_DCtx* dctx;                   /* reused across chunks: one workspace per cursor */
    int digests;                       /* REGION-REGR-1: every block made from these chunks is compared with its digest (FORMAT 5.1) */
} Cur;
static uint64_t fse_default_chunk(void){
    const char* e=ax_getenv("FSE_CHUNK"); uint64_t v=e?strtoull(e,0,10):0;
    if(v>=4096){ v&=~(uint64_t)4095; if(v>((uint64_t)16<<20)) v=(uint64_t)16<<20; return v; }
    return 512*1024;
}
/* compressed size of chunk i (the table was checked by cur_open) */
static size_t cur_csize(const Cur* c, size_t i){
    uint64_t e=rd64(c->tab+8*i);
#ifdef AX_STREAM_HDR_NO_CHECK
    if(c->kind){ return (size_t)(e&~((uint64_t)1<<63)); }
#else
    if(c->kind){ return (size_t)e; }   /* 2.6.6: literal chunk sizes carry no flag (FORMAT 3.2); bit 63 was masked, now the size check refuses it */
#endif
    if(e>>63){ uint64_t o=(uint64_t)i*c->chunk, raw=c->chunk; if(o>=c->size) raw=0; else if(o+raw>c->size) raw=c->size-o; return (size_t)raw; }
    return (size_t)(e&(((uint64_t)1<<48)-1));
}
/* compressed offset of chunk i: from the index when there is one, else a straight sum of the sizes before it */
static size_t cur_coff(const Cur* c, size_t i){
    if(c->coff) return c->coff[i];
    uint64_t p=0;
    if(c->kind){ for(size_t k=0;k<i;k++) p+=rd64(c->tab+8*k)&~((uint64_t)1<<63); return (size_t)p; }   /* vectorised */
    /* FSE layout: chunks before i are full (raw size = chunk) */
    for(size_t k=0;k<i;k++){ uint64_t e=rd64(c->tab+8*k); p+=(e>>63)?c->chunk:(e&(((uint64_t)1<<48)-1)); }
    return (size_t)p;
}
/* index = 1: prefix sums of the chunk offsets (a decoder that serves many chunks: full decode, a handle, a range
 * batch); 0: none, a chunk's offset is summed when it is needed (one region per call reads 1-3 chunks of a table that
 * has 12 800 entries on T2T - building the index was a fifth of such a call). The table check is the same either way. */
static int cur_open(Cur* c, const uint8_t* z, size_t zsz, int is_lit, int index){
    memset(c,0,sizeof *c); c->z=z; c->zsz=zsz; for(int k=0;k<4;k++) c->cc[k].idx=(size_t)-1;
    if(zsz<8){ c->size=0; c->nc=0; return ACEAPEX_OK; }   /* empty stream (tiny inputs) */
    uint64_t h=rd64(z);
#ifndef AX_STREAM_HDR_NO_CHECK
    /* 2.6.6 (J3-K of the 2.6.6 gates): the stream header rules of the C++ decoder (ax_fse_check, ax_lit_chunks; FORMAT 3.1:
     * bit 63 = 0). Literal streams: tagged only with chunked; the legacy layout (bit 62 clear) carries no chunk field. Until
     * 2.6.5 this decoder ignored these bits and decoded archives the C++ decoder refused (some to wrong bytes). */
    if(h>>63) return ACEAPEX_ERR_DATA;
    if(is_lit && (h&((uint64_t)1<<62)) && ((h>>60)&1) && !((h>>61)&1)) return ACEAPEX_ERR_DATA;
    if(is_lit && !(h&((uint64_t)1<<62)) && ((h>>48)&0x7FFF)) return ACEAPEX_ERR_DATA;
#endif
    if(is_lit && (h&((uint64_t)1<<62))){
        int chunked=(h>>61)&1; c->tagged=(h>>60)&1; c->kind=chunked?1:2;
        c->size=h&~(((uint64_t)1<<62)|((uint64_t)1<<61)|((uint64_t)1<<60));
        if(chunked){ if(zsz<16) return ACEAPEX_ERR_DATA; c->chunk=rd64(z+8); c->tab=z+16;
#ifndef AX_LITCH_NO_CHECK
            /* SPEC-VAL-1 (2.6.7, D6, D7): CH a multiple of 4096 and >= 65536 (FORMAT 3.2.2), as the C++ decoder */
            if(c->chunk<65536 || c->chunk%4096) return ACEAPEX_ERR_DATA;
#endif
        }
        else { c->chunk=(c->size+3)/4; c->tab=z+8;
            if(!c->size) c->chunk=1;   /* SPEC-VAL-1 (2.6.7, D5): 4 parts of a stream of 0 bytes - 4 empty parts, as C++ / GPU (was refused) */
        }
        if(!c->chunk) return ACEAPEX_ERR_DATA;
        c->nc=chunked?(size_t)((c->size+c->chunk-1)/c->chunk):4;
#ifndef AX_LITCH_NO_CHECK
        if(chunked && c->nc>65535) return ACEAPEX_ERR_DATA;   /* SPEC-VAL-1 (2.6.7, D12): at most 65535 chunks */
#endif
    } else {
        c->kind=0; c->size=h&(((uint64_t)1<<48)-1); uint64_t f=(h>>48)&0x7FFF;
        c->chunk=f?f<<12:fse_default_chunk(); c->tab=z+8;
        if(c->chunk>((uint64_t)16<<20)) return ACEAPEX_ERR_DATA;   /* token chunks of at most 16 MiB (2.6.4, FORMAT_ACEPX2.md) */
        c->nc=(size_t)((c->size+c->chunk-1)/c->chunk);
    }
    if(c->nc>(zsz-(size_t)(c->tab-z))/8) return ACEAPEX_ERR_DATA;
    c->data=c->tab+c->nc*8;
    const size_t room=zsz-(size_t)(c->data-z);             /* bytes the chunk bodies may use */
    /* check: every entry well-formed and the sum of the sizes inside the stream. Sizes are checked <= room and
     * summed in runs of 4096 (4096 x 2^48 < 2^64), each run added to a checked total; a stream of 2^48 bytes or
     * more takes the entry-by-entry path. Same verdict as summing one by one with a bound after each entry. */
    if((uint64_t)zsz>=((uint64_t)1<<48)){   /* uint64: a shift of 48 in a 32-bit size_t is undefined (2.6.4) */
        size_t p=0;
        for(size_t i=0;i<c->nc;i++){ uint64_t e=rd64(c->tab+8*i);
            if(!c->kind && (((e>>48)&0x3FFF) || ((e>>63) && ((e>>62)&1)))) return ACEAPEX_ERR_DATA;
            size_t n=cur_csize(c,i); if(n>room-p) return ACEAPEX_ERR_DATA; p+=n;
            { uint64_t o=(uint64_t)i*c->chunk, raw=o>=c->size?0:(o+c->chunk>c->size?c->size-o:c->chunk);   /* LZ-TINY-1 (2.7.1) */
              int z = c->kind ? !c->tagged : !(e>>63) && !((e>>62)&1);
              if(z && raw && raw>ax_zframe_max(n)) return ACEAPEX_ERR_DATA; } }
    } else {
        uint64_t sum=0;
        for(size_t t0=0;t0<c->nc;t0+=4096){ const size_t t1=c->nc-t0<4096?c->nc:t0+4096; uint64_t mx=0, s=0, bad=0;
#ifdef AX_STREAM_HDR_NO_CHECK
            if(c->kind) for(size_t i=t0;i<t1;i++){ uint64_t n=rd64(c->tab+8*i)&~((uint64_t)1<<63); mx=n>mx?n:mx; s+=n; }
#else
            if(c->kind) for(size_t i=t0;i<t1;i++){ uint64_t n=rd64(c->tab+8*i); mx=n>mx?n:mx; s+=n;   /* 2.6.6: unmasked, as the C++ lit_table_check */
                /* LZ-TINY-1 (2.7.1): an untagged chunk / part is one zstd frame - its output within what n bytes can hold
                   (tagged chunks: checked by mode in cur_chunk_get, before their buffer) */
                if(!c->tagged){ uint64_t o=(uint64_t)i*c->chunk, raw=o>=c->size?0:(o+c->chunk>c->size?c->size-o:c->chunk);
                    if(raw && raw>ax_zframe_max(n)) bad=1; } }
#endif
            else for(size_t i=t0;i<t1;i++){ uint64_t e=rd64(c->tab+8*i);
                /* bits 48..61 reserved; raw (63) and rANS (62) exclusive */
                bad|=((e>>48)&0x3FFF)|((e>>63)&(e>>62)&1);
                uint64_t o=(uint64_t)i*c->chunk, raw=o>=c->size?0:(o+c->chunk>c->size?c->size-o:c->chunk);
                uint64_t n=(e>>63)?raw:(e&(((uint64_t)1<<48)-1)); mx=n>mx?n:mx; s+=n;
                if(!(e>>63) && !((e>>62)&1) && raw && raw>ax_zframe_max(n)) bad=1; }   /* LZ-TINY-1 (2.7.1): a zstd chunk */
            if(bad || mx>room || s>room-sum) return ACEAPEX_ERR_DATA;
            sum+=s; }
    }
    if(index && c->nc){
        c->coff=(size_t*)malloc((c->nc+1)*sizeof(size_t)); if(!c->coff) return ACEAPEX_ERR_MEMORY;
        size_t p=0; for(size_t i=0;i<c->nc;i++){ c->coff[i]=p; p+=cur_csize(c,i); } c->coff[c->nc]=p;
    }
    return ACEAPEX_OK;
}
static void cur_close(Cur* c){ free(c->coff); free(c->win); c->coff=0; c->win=0;
    for(int k=0;k<4;k++){ free(c->cc[k].buf); c->cc[k].buf=0; }
    if(c->dctx){ ZSTD_freeDCtx(c->dctx); c->dctx=0; } }

static int dna_unpack(ZSTD_DCtx* x, const uint8_t* s, size_t n, uint8_t* dst, size_t raw){
    if(n<20) return 0;
    uint32_t nexc=rd32(s),h1=rd32(s+4),h2=rd32(s+8),h3=rd32(s+12),h4=rd32(s+16);
    if(20+(uint64_t)h1+h2+h3+h4>n) return 0;
    if(nexc>raw) return 0;                     /* at most one exception per base (2.6.4: was unbounded - 16 + 4 GiB) */
#ifndef AX_DNA_EXC_NO_CHECK
    if(nexc && (!h3 || !h4)) return 0;         /* 2.6.6: exceptions need both their frames (FORMAT 3.3; was: zeros put in) */
#endif
#ifndef AX_DNA_NOEXC_NO_CHECK
    if(!nexc && (h3 || h4)) return 0;          /* SPEC-VAL-1 (2.6.7, D18): FORMAT 3.3, h3 = h4 = 0 when nexc = 0 */
#endif
    size_t np=(raw+3)/4, nq=(raw+7)/8; const uint8_t* p=s+20; int ok=1;
    uint8_t* seq=(uint8_t*)malloc(np+1); uint8_t* cse=(uint8_t*)malloc(nq+1);
    uint32_t* gap=(uint32_t*)malloc((size_t)nexc*4+4); uint8_t* val=(uint8_t*)malloc((size_t)nexc+1);
    if(!seq||!cse||!gap||!val){ ok=0; goto out; }
    ok = zdec(x,seq,np,p,h1); p+=h1;
    ok = ok && zdec(x,cse,nq,p,h2); p+=h2;
    if(h3){ ok = ok && zdec(x,gap,(size_t)nexc*4,p,h3); } else memset(gap,0,(size_t)nexc*4); p+=h3;
    if(h4){ ok = ok && zdec(x,val,nexc,p,h4); } else memset(val,0,nexc);
    if(!ok) goto out;
    { /* bases: one packed byte -> four ASCII bases through a 256-entry u32 table, one store each */
      static uint32_t T4[256]; static int ready=0;
      if(!ready){ for(int v=0;v<256;v++){ uint8_t q[4]={(uint8_t)"ACGT"[(v>>6)&3],(uint8_t)"ACGT"[(v>>4)&3],(uint8_t)"ACGT"[(v>>2)&3],(uint8_t)"ACGT"[v&3]}; uint32_t w; memcpy(&w,q,4); T4[v]=w; } ready=1; }
      size_t full=raw>>2; uint32_t* d32=(uint32_t*)dst;                 /* dst comes from malloc: aligned */
      /* unrolled x4 (2.6.4): the one-step loop's speed swung -4..+9 % with code placement alone (A/B 22.11) */
      size_t k=0;
      for(;k+4<=full;k+=4){ const uint32_t a=T4[seq[k]],b=T4[seq[k+1]],c=T4[seq[k+2]],e=T4[seq[k+3]]; d32[k]=a; d32[k+1]=b; d32[k+2]=c; d32[k+3]=e; }
      for(;k<full;k++) d32[k]=T4[seq[k]];
      for(size_t i=full<<2;i<raw;i++) dst[i]=(uint8_t)"ACGT"[(seq[i>>2]>>(6-2*(i&3)))&3]; }
    { /* case: one mask byte -> eight bytes of 0x20/0x00 through a 256-entry u64 table, one OR each */
      static uint64_t M8[256]; static int mready=0;
      if(!mready){ for(int v=0;v<256;v++){ uint8_t q[8]; for(int j=0;j<8;j++) q[j]=(v&(0x80>>j))?0x20:0; uint64_t w; memcpy(&w,q,8); M8[v]=w; } mready=1; }
      size_t fullq=raw>>3; uint64_t* d64=(uint64_t*)dst;
      size_t k=0;   /* x4 as above; four zero mask bytes (an upper-case run) skipped with one test */
      for(;k+4<=fullq;k+=4){ uint32_t m4; memcpy(&m4,cse+k,4); if(!m4) continue;
        for(int j=0;j<4;j++){ const uint8_t m=cse[k+j]; if(m) d64[k+j]|=M8[m]; } }
      for(;k<fullq;k++){ uint8_t m=cse[k]; if(m) d64[k]|=M8[m]; }
      if(fullq<nq){ uint8_t m=cse[fullq]; size_t b=fullq<<3; for(size_t j=0;b+j<raw;j++) if(m&(0x80>>j)) dst[b+j]|=0x20; } }
    { uint64_t pos=0; for(uint32_t k=0;k<nexc;k++){ pos+=gap[k]; if(pos<raw) dst[pos]=val[k]; } }
out:
    free(seq); free(cse); free(gap); free(val); return ok;
}
/* decode chunk i into dst (raw bytes) */
static int cur_chunk(Cur* c, size_t i, uint8_t* dst, size_t raw){
    if(!c->dctx){ c->dctx=ZSTD_createDCtx();   /* NULL -> fall back to one-shot decompress */
#ifndef AX_REGION_FRAME_SUMS   /* control of head_region_frame_sum_c99 only: the frame sums are computed as well */
        /* REGION-REGR-1: the frame's XXH64 covers the whole chunk (64 KiB of literals for a 4 KiB read); the block's digest covers what is
           handed out. A libzstd without the parameter (ZSTD_d_forceIgnoreChecksum) refuses it and goes on checking */
        if(c->dctx && c->digests) (void)ZSTD_DCtx_setParameter(c->dctx,ZSTD_d_experimentalParam3,1);
#endif
    }
    uint64_t e=rd64(c->tab+8*i); const uint8_t* p=c->data+cur_coff(c,i); size_t n=cur_csize(c,i);
    if(c->kind==0){ if(e>>63){ memcpy(dst,p,raw); return 1; }
        if((e>>62)&1) return axr_decode(p,n,dst,raw)==0;
        return zdec(c->dctx,dst,raw,p,n); }
    if(!n) return raw==0;
    if(!c->tagged) return zdec(c->dctx,dst,raw,p,n);
    if(p[0]==1) return dna_unpack(c->dctx,p+1,n-1,dst,raw);
    if(p[0]==2) return axo_dna_decode(p+1,n-1,dst,raw)==0;      /* open DNA pack (ADR-019) */
    if(p[0]==3) return axo_piece_decode(p+1,n-1,dst,raw)==0;    /* open plain */
    return zdec(c->dctx,dst,raw,p+1,n-1);
}
/* decoded chunk i, from the 4-entry cache or freshly decoded into the least recently used slot */
static const uint8_t* cur_chunk_get(Cur* c, size_t i, size_t* raw_out, int* err){
    uint64_t o=(uint64_t)i*c->chunk; size_t raw=(size_t)((o+c->chunk<=c->size)?c->chunk:c->size-o); *raw_out=raw;
    int slot=-1; unsigned oldest=~0u; int victim=0;
    for(int k=0;k<4;k++){ if(c->cc[k].idx==i){ slot=k; break; } if(c->cc[k].age<oldest){ oldest=c->cc[k].age; victim=k; } }
    if(slot<0){ slot=victim;
        /* LZ-TINY-1 (2.7.1): before the buffer - a tagged chunk's output within what its mode can hold in its bytes, and
           the opt-in ACEAPEX_LZ_MEM_LIMIT (untagged and token chunks: checked in cur_open) */
        if(c->tagged && raw){ size_t n=cur_csize(c,i); if(!n || raw>ax_lit_tagged_max(c->data+cur_coff(c,i),n)){ *err=ACEAPEX_ERR_DATA; return 0; } }
        if(!ax_lz_mem_ok((uint64_t)raw+64)){ *err=ACEAPEX_ERR_DATA; return 0; }
        uint8_t* b=(uint8_t*)realloc(c->cc[slot].buf,raw+64); if(!b){ *err=ACEAPEX_ERR_MEMORY; return 0; }
        c->cc[slot].buf=b; c->cc[slot].idx=(size_t)-1;
        if(!cur_chunk(c,i,b,raw)){ *err=ACEAPEX_ERR_DATA; return 0; }
        c->cc[slot].idx=i; c->cc[slot].raw=raw; }
    c->cc[slot].age=++c->tick; return c->cc[slot].buf;
}
/* make the slice [off, off+sz) of the decoded stream available; returns pointer to byte 'off'. A slice inside one
 * chunk is served from that chunk's buffer; a slice spanning chunks is assembled by copying. The slice is checked as
 * offset and size against the stream (2.6.4: as [from, from+size) a block entry whose sum wrapped past 2^64 looked
 * empty, and the block decoder read its huge size from the archive itself - past its end) */
static const uint8_t* cur_get(Cur* c, uint64_t off, uint64_t sz, int* err){
    if(off>c->size || sz>c->size-off){ *err=ACEAPEX_ERR_DATA; return 0; }
    if(!sz) return c->z;                            /* empty slice: any valid pointer (the decoder reads 0 bytes) */
    const uint64_t from=off, to=off+sz;
    size_t c0=(size_t)(from/c->chunk), c1=(size_t)((to-1)/c->chunk), raw;
    if(c0==c1){ const uint8_t* b=cur_chunk_get(c,c0,&raw,err); return b ? b+(from-(uint64_t)c0*c->chunk) : 0; }
    /* LZ-TINY-1 (2.7.1): the window grows with the chunks decoded into it (doubling, at most the slice), so a slice that
       fails at its first chunk costs that chunk only - until 2.7.0 the whole slice (256 MiB from a 284-byte archive) was
       allocated first; the slice against ACEAPEX_LZ_MEM_LIMIT before anything */
    const size_t need=(size_t)(to-from); if(!ax_lz_mem_ok((uint64_t)need+64)){ *err=ACEAPEX_ERR_DATA; return 0; }
    size_t done=0;
    for(size_t i=c0;i<=c1;i++){ const uint8_t* b=cur_chunk_get(c,i,&raw,err); if(!b) return 0;
        uint64_t o=(uint64_t)i*c->chunk; uint64_t lo = from>o ? from : o; uint64_t hi = to<o+raw ? to : o+raw;
        if(hi>lo){ const size_t take=(size_t)(hi-lo);
            if(done+take+64>c->wcap){ size_t w2=c->wcap*2; if(w2<done+take+64) w2=done+take+64; if(w2>need+64) w2=need+64;
                uint8_t* w=(uint8_t*)realloc(c->win,w2); if(!w){ *err=ACEAPEX_ERR_MEMORY; return 0; } c->win=w; c->wcap=w2; }
            memcpy(c->win+done,b+(lo-o),take); done+=take; } }
    return c->win;
}

/* ---- one block: literals + matches ----------------------------------------------- */
/* SPEC-VAL-1 (2.6.7, D9), as the C++ read_varint: a varint cut by the slice end, longer than 5 bytes or above 31 bits reads
   as AX_VARINT_BAD (0x7FFFFFFF) - as a distance > out, as a length past the block: decode_block refuses it. Until 2.6.6 the
   partial value was used and lv + 6 could wrap. AX_VARINT_NO_CHECK: negative control of verify/repro/varint only. */
#define AX_VARINT_BAD 0x7FFFFFFFu
static uint32_t varint(const uint8_t* b, size_t* p, size_t lim){
    uint32_t v=0, sh=0;
#ifndef AX_VARINT_NO_CHECK
    while(*p<lim){ uint8_t x=b[(*p)++]; if(sh==28 && (x&0xF8)) return AX_VARINT_BAD; v|=(uint32_t)(x&0x7F)<<sh; if(!(x&0x80)) return v; sh+=7; }
    return AX_VARINT_BAD;
#else
    while(*p<lim){ uint8_t x=b[(*p)++]; v|=(uint32_t)(x&0x7F)<<sh; if(!(x&0x80)) break; sh+=7; if(sh>28) break; }
    return v;
#endif
}
static void copy_match(uint8_t* d, size_t out, uint32_t dist, uint32_t len){
    uint8_t* t=d+out; const uint8_t* s=t-dist;
    if(dist>=len){ memcpy(t,s,len); return; }
    if(dist==1){ memset(t,s[0],len); return; }
    uint32_t done=0; while(done+dist<=len){ memcpy(t+done,s,dist); done+=dist; }
    if(done<len) memcpy(t+done,s,len-done);
}
static int decode_block(uint8_t* dst, size_t dsz, const uint8_t* lit, size_t ls,
                        const uint8_t* off, size_t os, const uint8_t* len, size_t ns,
                        const uint8_t* cmd, size_t cs){
    size_t lp=0, op=0, np=0, cp=0, out=0; uint32_t rep[4]={1,2,4,8};
    while(out<dsz && cp<cs){
        uint8_t c=cmd[cp++];
        if(c==0xFF){ rep[0]=1; rep[1]=2; rep[2]=4; rep[3]=8; continue; }
        if(c<0x80){ uint32_t l=c+1; if(lp+l>ls||out+l>dsz) return 0; memcpy(dst+out,lit+lp,l); out+=l; lp+=l; }
        else if((c&0xC0)==0x80){
            uint32_t ri=(c>>4)&3, lv=c&15; if(lv==15) lv+=varint(len,&np,ns);
            uint32_t l=lv+6, dist=rep[ri];
            if(ri){ for(int i=ri;i>0;i--) rep[i]=rep[i-1]; rep[0]=dist; }
            if(!dist||dist>out||out+l>dsz) return 0;
            copy_match(dst,out,dist,l); out+=l;
        } else {
            uint32_t lv=(c==0xFE)?varint(len,&np,ns):(uint32_t)(c&0x3F);
            uint32_t l=lv+6, dist=varint(off,&op,os);
            rep[3]=rep[2]; rep[2]=rep[1]; rep[1]=rep[0]; rep[0]=dist;
            if(!dist||dist>out||out+l>dsz) return 0;
            copy_match(dst,out,dist,l); out+=l;
        }
    }
    return out==dsz;
}

/* ---- a decoder over the four cursors -------------------------------------------- */
typedef struct { Arc a; Cur l,o,n,c; uint8_t* fs[5]; size_t fcap[5]; ZSTD_DCtx* fdc; } Dec;   /* fs, fcap, fdc: version 6 */
static int dec_open(Dec* d, const void* src, size_t n, int index){
    memset(d->fs,0,sizeof d->fs); memset(d->fcap,0,sizeof d->fcap); d->fdc=0;
    /* cursors zeroed first: every caller runs dec_close on failure (2.6.4; until 2.6.3 a header the decoder refused left
       them uninitialised and dec_close freed stack bytes) */
    memset(&d->l,0,sizeof(Cur)); memset(&d->o,0,sizeof(Cur)); memset(&d->n,0,sizeof(Cur)); memset(&d->c,0,sizeof(Cur));
    int r=open_arc(src,n,&d->a); if(r) return r;
    if(d->a.fast) return ACEAPEX_OK;                      /* no stream cursors in the FAST profile */
    if(d->a.fq) return ax_lz_mem_ok((uint64_t)d->a.maxb+64) ? ACEAPEX_OK : ACEAPEX_ERR_DATA;   /* version 6: no cursors either */
    if((r=cur_open(&d->l,d->a.zl,(size_t)d->a.zls,1,index))) return r;
    if((r=cur_open(&d->o,d->a.zo,(size_t)d->a.zos,0,index))) return r;
    if((r=cur_open(&d->n,d->a.zn,(size_t)d->a.zns,0,index))) return r;
    if((r=cur_open(&d->c,d->a.zc,(size_t)d->a.zcs,0,index))) return r;
    /* decoded stream sizes: literals at most the original, token streams at most 4 x orig + 1 MiB (the C++ decoder's
       bounds). The chunk buffers are sized from these, so a small archive cannot ask for more than its output (2.6.4:
       a 157-byte archive claimed a 16 GiB literal chunk) */
    { const uint64_t cap=d->a.orig*4+((uint64_t)1<<20);
      if(d->l.size>d->a.orig || d->o.size>cap || d->n.size>cap || d->c.size>cap) return ACEAPEX_ERR_DATA; }
    if(!ax_lz_mem_ok((uint64_t)(d->a.orig<d->a.bs?d->a.orig:d->a.bs)+64)) return ACEAPEX_ERR_DATA;   /* LZ-TINY-1: the block buffer */
    return ACEAPEX_OK;
}
static void dec_close(Dec* d){ cur_close(&d->l); cur_close(&d->o); cur_close(&d->n); cur_close(&d->c);
    for(int k=0;k<5;k++){ free(d->fs[k]); d->fs[k]=0; } if(d->fdc){ ZSTD_freeDCtx(d->fdc); d->fdc=0; } arc_free(&d->a); }
static size_t block_size_of(const Dec* d, size_t b){
    if(d->a.fq) return b<d->a.nb ? (size_t)(d->a.R[b+1]-d->a.R[b]) : 0;
    uint64_t st=(uint64_t)b*d->a.bs; return (size_t)(st>=d->a.orig?0:(d->a.orig-st<d->a.bs?d->a.orig-st:d->a.bs)); }
/* where block b starts in the original, and the block holding byte pos (pos < orig): fixed blocks, or (version 6) the prefix sums */
static uint64_t blk_start(const Dec* d, size_t b){ return d->a.fq ? d->a.R[b] : (uint64_t)b*d->a.bs; }
static size_t blk_index(const Dec* d, uint64_t pos){
    if(!d->a.fq) return (size_t)(pos/d->a.bs);
    size_t lo=0, hi=d->a.nb; while(hi-lo>1){ const size_t m=lo+(hi-lo)/2; if(d->a.R[m]<=pos) lo=m; else hi=m; } return lo; }
/* version 6: one zstd frame of exactly want bytes (the frame alone fills its z bytes, declares want) */
static int fq_unframe(ZSTD_DCtx* x, const uint8_t* f, size_t z, uint8_t* dst, size_t want){
    if(!ax_zframes_ok(f,z) || ZSTD_findFrameCompressedSize(f,z)!=z) return 0;
    const unsigned long long cs=ZSTD_getFrameContentSize(f,z);
    if(cs==ZSTD_CONTENTSIZE_UNKNOWN || cs==ZSTD_CONTENTSIZE_ERROR || cs!=(unsigned long long)want) return 0;
    const size_t r=ZSTD_decompressDCtx(x,dst,want,f,z); return !ZSTD_isError(r) && r==want; }
static uint64_t fq_fsize(const uint8_t* f, size_t z){
    if(!z) return 0;
    if(!ax_zframes_ok(f,z) || ZSTD_findFrameCompressedSize(f,z)!=z) return ~(uint64_t)0;
    const unsigned long long cs=ZSTD_getFrameContentSize(f,z);
    return (cs==ZSTD_CONTENTSIZE_UNKNOWN || cs==ZSTD_CONTENTSIZE_ERROR) ? ~(uint64_t)0 : (uint64_t)cs; }
/* version 6: block b -> exactly its raw size at dst (FORMAT_FASTQ 2, refusals 4) */
static int fq_dec_block(Dec* d, size_t b, uint8_t* dst){
    const uint8_t* blk=d->a.pay+d->a.P[b]; const size_t len=(size_t)(d->a.P[b+1]-d->a.P[b]); const uint32_t rs=(uint32_t)(d->a.R[b+1]-d->a.R[b]);
    if(!d->fdc){ d->fdc=ZSTD_createDCtx(); if(!d->fdc) return ACEAPEX_ERR_MEMORY; }
    if(blk[0]==1) return fq_unframe(d->fdc,blk+1,len-1,dst,rs) ? ACEAPEX_OK : ACEAPEX_ERR_DATA;
    if(blk[0]!=0 || len<25) return ACEAPEX_ERR_DATA;
    const uint32_t nrec=rd32(blk+1); uint32_t z[5]; uint64_t sum=25, dsz[5];
    for(int k=0;k<5;k++){ z[k]=rd32(blk+5+4*k); sum+=z[k]; }
    if(!nrec || nrec>rs/6 || sum!=len) return ACEAPEX_ERR_DATA;
    { const uint64_t bound[5]={rs,rs,rs,rs,4ull*nrec}; const uint8_t* f=blk+25;
      for(int k=0;k<5;k++){ dsz[k]=fq_fsize(f,z[k]); if(dsz[k]>bound[k]) return ACEAPEX_ERR_DATA; f+=z[k]; } }
    if(dsz[1]!=dsz[3]) return ACEAPEX_ERR_DATA;
    { const uint8_t* f=blk+25;
      for(int k=0;k<5;k++){
          if(d->fcap[k]<dsz[k]+1){ uint8_t* nb=(uint8_t*)realloc(d->fs[k],(size_t)dsz[k]+1); if(!nb) return ACEAPEX_ERR_MEMORY; d->fs[k]=nb; d->fcap[k]=(size_t)dsz[k]+1; }
          if(z[k] && !fq_unframe(d->fdc,f,z[k],d->fs[k],(size_t)dsz[k])) return ACEAPEX_ERR_DATA;
          f+=z[k]; } }
    const uint8_t *nm=d->fs[0], *sq=d->fs[1], *pl=d->fs[2], *ql=d->fs[3], *ln=d->fs[4];
    const uint8_t *nme=nm+dsz[0], *ple=pl+dsz[2], *lne=ln+dsz[4]; uint64_t sqo=0; uint8_t* o=dst; uint8_t* const oe=dst+rs;
    for(uint32_t r=0;r<nrec;r++){
        uint32_t L=0; int sh=0;
        for(;;){ if(ln>=lne || sh>21) return ACEAPEX_ERR_DATA; const uint8_t c=*ln++; L|=(uint32_t)(c&0x7f)<<sh; if(!(c&0x80)) break; sh+=7; }
        if(L>=(1u<<26) || L>dsz[1]-sqo) return ACEAPEX_ERR_DATA;
        const uint8_t* ne=(const uint8_t*)memchr(nm,'\n',(size_t)(nme-nm)); if(!ne) return ACEAPEX_ERR_DATA;
        const uint8_t* pe=(const uint8_t*)memchr(pl,'\n',(size_t)(ple-pl)); if(!pe) return ACEAPEX_ERR_DATA;
        const size_t a1=(size_t)(ne-nm), a3=(size_t)(pe-pl);
        const uint64_t need=1+(uint64_t)a1+1+L+1+1+(uint64_t)a3+1+L+1;
        if(need>(uint64_t)(oe-o)) return ACEAPEX_ERR_DATA;
        *o++='@'; memcpy(o,nm,a1); o+=a1; *o++='\n'; memcpy(o,sq+sqo,L); o+=L; *o++='\n';
        *o++='+'; memcpy(o,pl,a3); o+=a3; *o++='\n'; memcpy(o,ql+sqo,L); o+=L; *o++='\n';
        nm=ne+1; pl=pe+1; sqo+=L; }
    return (ln==lne && nm==nme && pl==ple && sqo==dsz[1] && o==oe) ? ACEAPEX_OK : ACEAPEX_ERR_DATA;
}
/* chk8: header version 8, and version 2 with a block digest trailer - the decoded block against its XXH3-64 (bsum). Region and ranges reads always check
   (dec_block); the whole decode checks when the caller asked for the verified decode. AX_FAST8_NO_SUM: negative control of
   head_fast8_c99 only (the digests are not compared). */
static int dec_block_x(Dec* d, size_t b, uint8_t* dst, int chk8){
    if(b>=d->a.nb) return ACEAPEX_ERR_DATA;
    if(chk8 && d->a.bsum==AXBS_DAMAGED) return ACEAPEX_ERR_DATA;   /* a damaged trailer: a region read would lose its check without notice (5.1) */
    if(d->a.f8){ const uint32_t len=axf8_dec_block_of(&d->a.f8a,(uint32_t)b,dst);
        if(!len) return ACEAPEX_ERR_DATA;
#ifndef AX_FAST8_NO_SUM
        if(chk8 && ax_xxh3_64(dst,len)!=axf8_bsum(&d->a.f8a,(uint32_t)b)) return ACEAPEX_ERR_DATA;
#else
        (void)chk8;
#endif
        return ACEAPEX_OK; }
    if(d->a.fast) return axf_dec_block_of(&d->a.fa,(uint32_t)b,dst) ? ACEAPEX_OK : ACEAPEX_ERR_DATA;
    if(d->a.fq) return fq_dec_block(d,b,dst);
    BO bov=bo_at(d->a.bo,b); const BO* bo=&bov; size_t sz=block_size_of(d,b); int err=0;
    if(chk8 && d->a.dig) d->l.digests=d->o.digests=d->n.digests=d->c.digests=1;   /* compared below, before the block is handed out */
    { const uint64_t tmax=4*(uint64_t)d->a.bs+4096;   /* a block's token slices: at most 4 x block_size + 4 KiB (2.6.4, FORMAT_ACEPX2.md) */
      if(bo->off_sz>tmax || bo->len_sz>tmax || bo->cmd_sz>tmax) return ACEAPEX_ERR_DATA; }
    const uint8_t* L=cur_get(&d->l,bo->lit_off,bo->lit_sz,&err); if(err) return err;
    const uint8_t* O=cur_get(&d->o,bo->off_off,bo->off_sz,&err); if(err) return err;
    const uint8_t* N=cur_get(&d->n,bo->len_off,bo->len_sz,&err); if(err) return err;
    const uint8_t* C=cur_get(&d->c,bo->cmd_off,bo->cmd_sz,&err); if(err) return err;
    if(!decode_block(dst,sz,L,(size_t)bo->lit_sz,O,(size_t)bo->off_sz,N,(size_t)bo->len_sz,C,(size_t)bo->cmd_sz)) return ACEAPEX_ERR_DATA;
#ifndef AXBS_NO_DIGEST   /* negative control of head_bsum_reject only */
    if(chk8 && d->a.dig && ax_xxh3_64(dst,sz)!=axbs_digest(d->a.dig,b)) return ACEAPEX_ERR_DATA;   /* version 2 with a valid trailer (BLOCKSUM-1) */
#endif
    return ACEAPEX_OK;
}
static int dec_block(Dec* d, size_t b, uint8_t* dst){ return dec_block_x(d,b,dst,1); }

/* ---- public API ------------------------------------------------------------------- */
int64_t aceapex_decoded_size(const void* src, size_t n){ Arc a; int r=open_arc(src,n,&a); arc_free(&a); return r?r:(int64_t)a.orig; }

/* the whole decode; with st, each block's output is added to the XXH3 state right after it is decoded, while it is still in
   cache (2.9.3, XXHD-293). One loop for both entry points. */
static int64_t dec_whole(const void* src, size_t n, void* dst, size_t cap, XXH3_state_t* st, int chk8){
    Dec d; int r=dec_open(&d,src,n,1); if(r){ dec_close(&d); return r; }
    if(cap<d.a.orig){ dec_close(&d); return ACEAPEX_ERR_BUFFER; }
    for(size_t b=0;b<d.a.nb && !r;b++){ uint8_t* o=(uint8_t*)dst+(size_t)blk_start(&d,b); r=dec_block_x(&d,b,o,chk8);
        if(st && !r) ax_xxh3_update(st,o,block_size_of(&d,b)); }
    dec_close(&d); return r?r:(int64_t)d.a.orig;
}
int64_t aceapex_decompress(const void* src, size_t n, void* dst, size_t cap){ return dec_whole(src,n,dst,cap,0,0); }

/* 2.6.7 (API-CHK-1): the whole decode with XXH3-64 of the output checked against the header (offset 28 in both profiles).
   2.9.3 (XXHD-293): the output is hashed block by block right after each block is decoded, while it is still in cache
   (one pass instead of a second pass over the whole output; the same value as before), with the AVX2 kernel where the CPU
   has it (ax_xxh_dispatch.h). xxHash is private to this file (XXH_INLINE_ALL: static, no global XXH* symbols).
   AX_VERIFY_NO_CHECK: negative control of verify/repro/api_verify only (the flag accepted and ignored). */
int64_t aceapex_decompress_ex(const void* src, size_t n, void* dst, size_t cap, int threads, unsigned flags){
    (void)threads;
    if(flags & ~ACEAPEX_VERIFY_XXH3) return ACEAPEX_ERR_BUFFER;
    if(!(flags & ACEAPEX_VERIFY_XXH3)) return dec_whole(src,n,dst,cap,0,0);
    /* header version 8 (FORMAT_FAST 7.4): the check is the digest of every block; the output is not hashed a second time */
    if(src && n>=68 && axf_is_v8((const uint8_t*)src,n)){
#ifndef AX_VERIFY_NO_CHECK
        return dec_whole(src,n,dst,cap,0,1);
#else
        return dec_whole(src,n,dst,cap,0,0);
#endif
    }
    XXH3_state_t st; XXH3_64bits_reset(&st);
    const int64_t r=dec_whole(src,n,dst,cap,&st,0);
    if(r<0) return r;
#ifndef AX_VERIFY_NO_CHECK
    if(n<36) return ACEAPEX_ERR_DATA;   /* unreachable after a successful decode: the bound of the read below */
    if(XXH3_64bits_digest(&st)!=rd64((const uint8_t*)src+28)) return ACEAPEX_ERR_DATA;
#endif
    return r;
}

/* ranges are served from a block cache: each distinct block decoded once */
typedef struct { size_t b; uint8_t* buf; } Cached;
/* a block never holds more than the original: the buffer is min(bs, orig) (2.6.4: was bs, up to 4 GiB for any archive) */
static size_t blk_cap(const Dec* d){ const uint64_t m = d->a.fq ? d->a.maxb : d->a.bs; return (size_t)(d->a.orig<m?d->a.orig:m); }
static int64_t serve(Dec* d, aceapex_range_t* rg, size_t count){
    uint8_t* blk=(uint8_t*)malloc(blk_cap(d)+64); if(!blk) return ACEAPEX_ERR_MEMORY;
    size_t cur=(size_t)-1; int64_t okn=0;
    /* order of service: by first block, so a block is decoded once for consecutive users */
    size_t* order=(size_t*)malloc(count*sizeof(size_t)); if(!order){ free(blk); return ACEAPEX_ERR_MEMORY; }
    for(size_t i=0;i<count;i++) order[i]=i;
    /* insertion sort by offset is O(n^2) for adversarial input; a simple merge sort instead */
    { size_t* tmp=(size_t*)malloc(count*sizeof(size_t)); if(!tmp){ free(order); free(blk); return ACEAPEX_ERR_MEMORY; }
      for(size_t w=1;w<count;w*=2) for(size_t lo=0;lo<count;lo+=2*w){
        size_t mid=lo+w<count?lo+w:count, hi=lo+2*w<count?lo+2*w:count, i=lo,j=mid,k=lo;
        while(i<mid&&j<hi) tmp[k++]= rg[order[i]].offset<=rg[order[j]].offset ? order[i++] : order[j++];
        while(i<mid) tmp[k++]=order[i++];
        while(j<hi) tmp[k++]=order[j++];
        memcpy(order+lo,tmp+lo,(hi-lo)*sizeof(size_t)); }
      free(tmp); }
    for(size_t oi=0;oi<count;oi++){
        aceapex_range_t* r=&rg[order[oi]];
        if(r->length==0){ r->written=0; okn++; continue; }
        if(!r->dst || r->offset>d->a.orig || r->length>d->a.orig-r->offset){ r->written=ACEAPEX_ERR_DATA; continue; }
        uint64_t pos=r->offset, end=r->offset+r->length; uint8_t* out=(uint8_t*)r->dst; int64_t st=ACEAPEX_OK;
        while(pos<end){
            size_t b=blk_index(d,pos);
            /* the cached block is dropped before the decode, as in serve_h: a block that fails has already written into blk, and
               a later range of the block cached before it must be decoded again. Until 2.11.0 it was served from the overwritten
               buffer: written == length with other bytes (damaged archives only; verify/repro/c99_ranges_stale).
               AX_C99_STALE_BLOCK: negative control of head_c99_ranges_stale only (the old order). */
#ifndef AX_C99_STALE_BLOCK
            if(b!=cur){ cur=(size_t)-1; int e=dec_block(d,b,blk); if(e){ st=e; break; } cur=b; }
#else
            if(b!=cur){ int e=dec_block(d,b,blk); if(e){ st=e; break; } cur=b; }
#endif
            uint64_t bst=blk_start(d,b), take=bst+block_size_of(d,b)-pos; if(take>end-pos) take=end-pos;
            memcpy(out,blk+(pos-bst),(size_t)take); out+=take; pos+=take;
        }
        r->written= st? st : (int64_t)r->length; if(!st) okn++;
    }
    free(order); free(blk); return okn;
}
int64_t aceapex_decompress_region(const void* src, size_t n, void* dst, size_t cap, uint64_t off, uint64_t len){
#ifndef AX_REGION0_NO_CHECK
    /* SPEC-VAL-1 (2.6.7, D13): a read of 0 bytes still checks the archive (FORMAT 1.2 / 4), as the C++ library; until
       2.6.6 it returned 0 for any input. AX_REGION0_NO_CHECK: negative control of verify/repro/region0 only. */
    if(len==0){ Arc a; const int r=open_arc(src,n,&a); arc_free(&a); return r ? ACEAPEX_ERR_DATA : 0; }
#else
    if(len==0) return 0;
#endif
    if(cap<len) return ACEAPEX_ERR_BUFFER;
    Dec d; int r=dec_open(&d,src,n,0); if(!r && d.a.bsum==AXBS_DAMAGED) r=ACEAPEX_ERR_DATA; if(r){ dec_close(&d); return r; }   /* one region: no chunk index */
    aceapex_range_t rg={off,len,dst,0}; int64_t k=serve(&d,&rg,1); dec_close(&d);
    if(k<0) return k;
    return rg.written;
}
int64_t aceapex_decompress_ranges(const void* src, size_t n, aceapex_range_t* rg, size_t count, int threads){
    (void)threads;
    Dec d; int r=dec_open(&d,src,n,count>1); if(!r && d.a.bsum==AXBS_DAMAGED) r=ACEAPEX_ERR_DATA; if(r){ dec_close(&d); return r; }
    int64_t k=serve(&d,rg,count); dec_close(&d); return k;
}

/* ---- persistent handle ------------------------------------------------------------ */
struct aceapex_dec { Dec d; uint8_t* blk; size_t cur; };
aceapex_dec_t* aceapex_dec_open(const void* src, size_t n){
    aceapex_dec_t* h=(aceapex_dec_t*)calloc(1,sizeof *h); if(!h) return 0;
    if(dec_open(&h->d,src,n,1)){ dec_close(&h->d); free(h); return 0; }
    h->blk=(uint8_t*)malloc(blk_cap(&h->d)+64); h->cur=(size_t)-1;
    if(!h->blk){ dec_close(&h->d); free(h); return 0; }
    return h;
}
int64_t aceapex_dec_size(const aceapex_dec_t* h){ return h ? (int64_t)h->d.a.orig : ACEAPEX_ERR_DATA; }
void aceapex_dec_close(aceapex_dec_t* h){ if(!h) return; dec_close(&h->d); free(h->blk); free(h); }
/* serve from the handle's block cache: a range that stays in the last decoded block costs no decode */
static int64_t serve_h(aceapex_dec_t* h, aceapex_range_t* rg, size_t count){
    Dec* d=&h->d; int64_t okn=0;
    for(size_t i=0;i<count;i++){
        aceapex_range_t* r=&rg[i];
        if(r->length==0){ r->written=0; okn++; continue; }
        if(!r->dst || r->offset>d->a.orig || r->length>d->a.orig-r->offset){ r->written=ACEAPEX_ERR_DATA; continue; }
        uint64_t pos=r->offset, end=r->offset+r->length; uint8_t* out=(uint8_t*)r->dst; int64_t st=ACEAPEX_OK;
        while(pos<end){
            size_t b=blk_index(d,pos);
            if(b!=h->cur){ h->cur=(size_t)-1; int e=dec_block(d,b,h->blk); if(e){ st=e; break; } h->cur=b; }
            uint64_t bst=blk_start(d,b), take=bst+block_size_of(d,b)-pos; if(take>end-pos) take=end-pos;
            memcpy(out,h->blk+(pos-bst),(size_t)take); out+=take; pos+=take;
        }
        r->written= st? st : (int64_t)r->length; if(!st) okn++;
    }
    return okn;
}
int64_t aceapex_dec_region(aceapex_dec_t* h, void* dst, size_t cap, uint64_t off, uint64_t len){
    if(!h) return ACEAPEX_ERR_DATA;
    if(len==0) return 0;
    if(cap<len) return ACEAPEX_ERR_BUFFER;
    aceapex_range_t rg={off,len,dst,0}; int64_t k=serve_h(h,&rg,1); if(k<0) return k;
    return rg.written;
}
int64_t aceapex_dec_ranges(aceapex_dec_t* h, aceapex_range_t* rg, size_t count){
    if(!h||(!rg&&count)) return ACEAPEX_ERR_DATA;
    return serve_h(h,rg,count);
}
