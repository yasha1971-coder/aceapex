// ax_block_dec.h - the block decoder of header version 2 (levels 0, 11-20, 24, 25): decompress_streams and its copies. Part of aceapex_main.cpp, which includes
// it once, and on RISC-V (AX_RV_COPY, ax_rv_copy.h) twice in two namespaces: with memcpy as the C library's and as ld / sd. No include guard, no includes.
// 16-byte wild copies (the zstd/LZ4 way): a run or match is written in 16-byte steps
// that may run past its end, so the caller guarantees 16 bytes of slack inside the
// block and, for literals, inside the block's literal slice. A match closer than 16
// bytes is first expanded byte-wise to a period P = dist*ceil(16/dist) >= 16, after
// which 16-byte steps from d-P read only bytes already written (self-overlap as
// period; a known technique, see ZSTD_overlapCopy8 / LZ4).
static inline void ax_copy16(uint8_t* d, const uint8_t* s) { memcpy(d, s, 16); }
static inline void ax_wild_copy(uint8_t* d, const uint8_t* s, uint32_t len) {
    uint8_t* e = d + len;
    do { ax_copy16(d, s); d += 16; s += 16; } while (d < e);
}
static inline void ax_wild_copy32(uint8_t* d, const uint8_t* s, uint32_t len) {   // needs 32 bytes of slack, s <= d - 32 or s disjoint
    uint8_t* e = d + len;
    do { memcpy(d, s, 32); d += 32; s += 32; } while (d < e);
}
// Close matches without a byte loop: dist 1 is a run of one byte (16-byte stores of that byte); dist 2..15 builds
// the 16-byte pattern with one pshufb (lane i takes byte i mod dist of the source) and stores it every P bytes,
// P = the largest multiple of dist <= 16, so each store continues the period; dist >= 16 never overlaps a
// 16-byte step. Same bytes as the byte loop; 16 bytes of slack as the wild copies. Without SSSE3: period expansion.
#if defined(__SSSE3__)
alignas(16) static const uint8_t ax_pat_mask[16][16] = {
    {0},{0},{0,1,0,1,0,1,0,1,0,1,0,1,0,1,0,1},{0,1,2,0,1,2,0,1,2,0,1,2,0,1,2,0},{0,1,2,3,0,1,2,3,0,1,2,3,0,1,2,3},
    {0,1,2,3,4,0,1,2,3,4,0,1,2,3,4,0},{0,1,2,3,4,5,0,1,2,3,4,5,0,1,2,3},{0,1,2,3,4,5,6,0,1,2,3,4,5,6,0,1},
    {0,1,2,3,4,5,6,7,0,1,2,3,4,5,6,7},{0,1,2,3,4,5,6,7,8,0,1,2,3,4,5,6},{0,1,2,3,4,5,6,7,8,9,0,1,2,3,4,5},
    {0,1,2,3,4,5,6,7,8,9,10,0,1,2,3,4},{0,1,2,3,4,5,6,7,8,9,10,11,0,1,2,3},{0,1,2,3,4,5,6,7,8,9,10,11,12,0,1,2},
    {0,1,2,3,4,5,6,7,8,9,10,11,12,13,0,1},{0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,0}};
#endif
static inline void ax_match_fast(uint8_t* d, uint32_t dist, uint32_t len) {
    if (dist >= 32) { ax_wild_copy32(d, d - dist, len); return; }
    if (dist >= 16) { ax_wild_copy(d, d - dist, len); return; }
    uint8_t* e = d + len;
#if defined(__SSSE3__)
    __m128i v;
    uint32_t P;
    if (dist == 1) { v = _mm_set1_epi8((char)d[-1]); P = 16; }
    else { v = _mm_shuffle_epi8(_mm_loadu_si128((const __m128i*)(d - dist)), _mm_load_si128((const __m128i*)ax_pat_mask[dist])); P = 16 - 16 % dist; }
    do { _mm_storeu_si128((__m128i*)d, v); d += P; } while (d < e);
#else
    uint32_t P = dist * ((16 + dist - 1) / dist);          // smallest multiple of dist >= 16
    uint32_t head = P < len ? P : len;
    const uint8_t* s = d - dist;
    for (uint32_t i = 0; i < head; i++) d[i] = s[i];
    if (len > head) ax_wild_copy(d + head, d + head - P, len - head);
#endif
}

// Three zones per block. Fast: while the block and the literal slice both have room for the longest literal
// run (128) plus 16 bytes of slack, literal runs are copied with 16-byte steps without any size check and matches
// check only their own length. Checked: the wild copies where the slack allows, exact copies otherwise. The checks
// and their order are those of the checked zone, so a corrupt block stops at the same token with the same bytes.
// out0 > 0 (AX_REFSEG prototype only): dst[0, out0) already holds the block's reference prefix, the block is written
// after it and its matches may reach into it; the bounds checks stay (dist <= out, out + l <= dst_size).
// Returns true only when the block decoded to exactly dst_size bytes (SEC-DEC-2, 27.11: a bad token or a command
// stream that ran out used to end the block silently - its tail was left unwritten and the call reported success, so the
// output carried the old bytes of the caller's buffer or, through region / ranges, uninitialized heap; the C99 decoder
// and the GPU match kernel already refused such a block). Every caller turns false into an error.
#ifdef AX_SHORT_BLOCK_NO_CHECK   /* negative control of verify/repro/short_block only: a short block reported as whole */
#define AX_BLOCK_DONE(ok) return true
#else
#define AX_BLOCK_DONE(ok) return (ok)
#endif
static bool decompress_streams(
    uint8_t* dst, size_t dst_size,
    const uint8_t* lit, size_t lit_sz,
    const uint8_t* off, size_t off_sz,
    const uint8_t* len, size_t len_sz,
    const uint8_t* cmd, size_t cmd_sz, size_t out0 = 0)
{
    size_t lp=0, op=0, np=0, cp=0, out=out0;
    uint32_t rep[4]={1,2,4,8};
    const size_t SL = 32;                                    // slack for wild copies
    const size_t FZ = 128 + SL;                              // fast zone: room for any literal run + slack
    while (cp<cmd_sz && out+FZ<=dst_size && lp+FZ<=lit_sz) {
        uint8_t c=cmd[cp++];
        if (c<0x80) {
            uint32_t l=c+1;
            ax_wild_copy32(dst+out,lit+lp,l);
            out+=l; lp+=l;
            continue;
        }
        if (c==0xFF) { rep[0]=1;rep[1]=2;rep[2]=4;rep[3]=8; continue; }
        uint32_t l, dist;
        if ((c&0xC0)==0x80) {
            uint32_t ri=(c>>4)&3, lv=c&0x0F;
            if (lv==0x0F) lv+=read_varint(len,np,len_sz);
            l=lv+6; dist=rep[ri];
            if (ri>0) { for(int i=ri;i>0;i--) rep[i]=rep[i-1]; rep[0]=dist; }
        } else {
            uint32_t lv=(c==0xFE)?read_varint(len,np,len_sz):(uint32_t)(c&0x3F);
            l=lv+6; dist=read_varint(off,op,off_sz);
            rep[3]=rep[2];rep[2]=rep[1];rep[1]=rep[0];rep[0]=dist;
        }
        if (!dist||dist>out||out+l>dst_size) AX_BLOCK_DONE(false);
        if (out+l+SL<=dst_size) ax_match_fast(dst+out,dist,l); else copy_match(dst,out,dist,l);
        out+=l;
    }
    while (out<dst_size && cp<cmd_sz) {
        uint8_t c=cmd[cp++];
        if (c==0xFF) { rep[0]=1;rep[1]=2;rep[2]=4;rep[3]=8; continue; }
        if (c<0x80) {
            uint32_t l=c+1;
            if (lp+l>lit_sz||out+l>dst_size) break;
            if (out+l+SL<=dst_size && lp+l+SL<=lit_sz) ax_wild_copy(dst+out,lit+lp,l);
            else memcpy(dst+out,lit+lp,l);
            out+=l; lp+=l;
        } else if ((c&0xC0)==0x80) {
            uint32_t ri=(c>>4)&3, lv=c&0x0F;
            if (lv==0x0F) lv+=read_varint(len,np,len_sz);
            uint32_t l=lv+6, dist=rep[ri];
            if (ri>0) { for(int i=ri;i>0;i--) rep[i]=rep[i-1]; rep[0]=dist; }
            // dist>out would read before the start of the block buffer.
            // A corrupted offset made this read arbitrary memory -> SIGSEGV.
            if (!dist||dist>out||out+l>dst_size) break;
            if (out+l+SL<=dst_size) ax_match_fast(dst+out,dist,l); else copy_match(dst,out,dist,l);
            out+=l;
        } else {
            uint32_t lv=(c==0xFE)?read_varint(len,np,len_sz):(uint32_t)(c&0x3F);
            uint32_t l=lv+6, dist=read_varint(off,op,off_sz);
            rep[3]=rep[2];rep[2]=rep[1];rep[1]=rep[0];rep[0]=dist;
            // Same guard: a corrupted offset varint yields a huge dist, and
            // copy_match would then read from dst+out-dist, far before the buffer.
            if (!dist||dist>out||out+l>dst_size) break;
            if (out+l+SL<=dst_size) ax_match_fast(dst+out,dist,l); else copy_match(dst,out,dist,l);
            out+=l;
        }
    }
    AX_BLOCK_DONE(out==dst_size);
}
