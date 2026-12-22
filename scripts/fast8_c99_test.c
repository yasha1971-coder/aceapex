/* fast8_c99_test.c - claim head_fast8_c99 (FASTP7-EMBED-1): the C99 decoder (c/aceapex_decode.c, = python/csrc) reads header
 * version 8 (docs/FORMAT_FAST.md 7). For every archive the C++ claim wrote (f8_<case>.aet + .raw): the verified whole decode
 * (aceapex_decompress_ex + ACEAPEX_VERIFY_XXH3), the unchecked decode, 300 random regions through the persistent handle, a
 * 64-range batch. On the 3-block archive: 1500 one-byte flips through the checked reads (the verified decode, three regions,
 * a batch of three ranges, the handle) - none may return success with other bytes; and the stale-block case: one byte of
 * block 1's literals changed, a batch of three ranges - inside block 0, across blocks 0 and 1, inside block 0 again - must give
 * right bytes, an error, right bytes (until 2.11.0 the one-shot batch served the third from the bytes the failed decode of
 * block 1 left in its buffer: verify/repro/c99_ranges_stale).
 * Controls: -DAX_FAST8_NO_SUM (digests not compared): silent wrong outputs appear -> head_fast8_c99_control;
 * -DAX_C99_STALE_BLOCK (the block cache kept after a failed decode): the third range returns success with other bytes ->
 * head_fast8_c99_stale_control.
 * Usage: fast8_c99_test <dir> <3-block case> <case> [<case> ...] */
#include "aceapex_decode.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned char* rd(const char* p, size_t* n){ FILE* f=fopen(p,"rb"); if(!f) return 0; fseek(f,0,SEEK_END); *n=(size_t)ftell(f); fseek(f,0,SEEK_SET);
    { unsigned char* b=(unsigned char*)malloc(*n?*n:1); if(fread(b,1,*n,f)!=*n){ free(b); b=0; } fclose(f); return b; } }
static uint32_t rnd(uint64_t* s){ *s=*s*6364136223846793005ull+1442695040888963407ull; return (uint32_t)(*s>>33); }
static uint64_t r64(const unsigned char* p){ uint64_t v; memcpy(&v,p,8); return v; }
int main(int argc, char** argv){
    int ok=0, cases=argc-2, c; char bad[512]=""; size_t bigN=0, bigA=0; unsigned char *bigR=0, *bigAr=0;
    if(argc<3) return 2;
    for(c=2;c<argc;c++){
        char pa[1024], pr[1024]; size_t na=0, nr=0; unsigned char *a, *r, *o; int g, i; uint64_t s=7; aceapex_dec_t* h;
        snprintf(pa,sizeof pa,"%s/f8_%s.aet",argv[1],argv[c]); snprintf(pr,sizeof pr,"%s/f8_%s.raw",argv[1],argv[c]);
        a=rd(pa,&na); r=rd(pr,&nr); g = a && r; o=(unsigned char*)malloc(nr+1);
        g = g && aceapex_decoded_size(a,na)==(int64_t)nr;
        g = g && aceapex_decompress_ex(a,na,o,nr,1,ACEAPEX_VERIFY_XXH3)==(int64_t)nr && !memcmp(o,r,nr);
        if(g){ memset(o,0,nr); g = aceapex_decompress(a,na,o,nr)==(int64_t)nr && !memcmp(o,r,nr); }
        h = g ? aceapex_dec_open(a,na) : 0; g = g && h;
        for(i=0;i<300 && g;i++){ const uint64_t len=1+rnd(&s)%(nr<4096?nr:4096), off=rnd(&s)%(nr-len+1);
            g = aceapex_dec_region(h,o,nr+1,off,len)==(int64_t)len && !memcmp(o,r+off,len); }
        if(h) aceapex_dec_close(h);
        if(g){ aceapex_range_t rg[64]; unsigned char* bufs[64];
            for(i=0;i<64;i++){ const uint64_t len=1+rnd(&s)%(nr<2048?nr:2048), off=rnd(&s)%(nr-len+1); bufs[i]=(unsigned char*)malloc(len); rg[i].offset=off; rg[i].length=len; rg[i].dst=bufs[i]; rg[i].written=0; }
            g = aceapex_decompress_ranges(a,na,rg,64,1)==64;
            for(i=0;i<64;i++){ if(g) g = rg[i].written==(int64_t)rg[i].length && !memcmp(bufs[i],r+rg[i].offset,rg[i].length); free(bufs[i]); } }
        if(g) ok++; else { strncat(bad," ",sizeof bad-strlen(bad)-1); strncat(bad,argv[c],sizeof bad-strlen(bad)-1); }
        if(c==2 && a && r){ bigN=nr; bigA=na; bigR=r; bigAr=a; } else { free(a); free(r); }
        free(o); }
    {   int silent=0, refused=0, same=0, stale=-1, i, flips=0; uint64_t s=4242;
        unsigned char* o=(unsigned char*)malloc(bigN+1); unsigned char* m=(unsigned char*)malloc(bigA?bigA:1); unsigned char w[3][8192];
        const int big3 = bigAr && bigN>2097152+100 && bigN<3145728;
        for(i=0;i<1500 && big3;i++,flips++){ int wrong=0, ref=0, good=0, j; int64_t r;
            memcpy(m,bigAr,bigA); m[i<150?rnd(&s)%400:rnd(&s)%bigA]^=(unsigned char)(1u<<(rnd(&s)%8));
            r=aceapex_decompress_ex(m,bigA,o,bigN,1,ACEAPEX_VERIFY_XXH3);
            if(r<0) ref=1; else if(r==(int64_t)bigN && !memcmp(o,bigR,bigN)) good=1; else wrong=1;
            {   const uint64_t offs[3]={1000,1048576-100,2097152-200}; aceapex_range_t rg[3]; int64_t k; aceapex_dec_t* h;
                for(j=0;j<3;j++){ r=aceapex_decompress_region(m,bigA,w[0],sizeof w[0],offs[j],300);
                    if(r<0) ref=1; else if(r==300 && !memcmp(w[0],bigR+offs[j],300)) good=1; else wrong=1; }
                for(j=0;j<3;j++){ rg[j].offset=offs[j]; rg[j].length=300; rg[j].dst=w[j]; rg[j].written=0; }
                k=aceapex_decompress_ranges(m,bigA,rg,3,1);
                if(k<0) ref=1; else for(j=0;j<3;j++){ if(rg[j].written<0) ref=1; else if(rg[j].written==300 && !memcmp(w[j],bigR+offs[j],300)) good=1; else wrong=1; }
                h=aceapex_dec_open(m,bigA);
                if(!h) ref=1; else { for(j=0;j<3;j++){ r=aceapex_dec_region(h,w[0],sizeof w[0],offs[j],300);
                    if(r<0) ref=1; else if(r==300 && !memcmp(w[0],bigR+offs[j],300)) good=1; else wrong=1; } aceapex_dec_close(h); } }
            if(wrong) silent++; else if(ref) refused++; else if(good) same++; }
        if(big3){   /* the stale-block case */
            const uint64_t nb=3, pay=68+8*(nb+1)+8*nb, e1=r64(bigAr+68+16); aceapex_range_t rg[3]; int64_t k; int j;
            const uint64_t offs[3]={1048576-400,1048576-300,1048576-250}, lens[3]={100,600,100};
            memcpy(m,bigAr,bigA); m[pay+e1-64-10]^=0x20;           /* a literal of block 1 (10 bytes before its pad) */
            for(j=0;j<3;j++){ rg[j].offset=offs[j]; rg[j].length=lens[j]; rg[j].dst=w[j]; rg[j].written=0; }
            k=aceapex_decompress_ranges(m,bigA,rg,3,1);
            /* 0: right; 1: the third range returned success with other bytes (the defect); 2: anything else */
            stale = (k==2 && rg[0].written==100 && !memcmp(w[0],bigR+offs[0],100) && rg[1].written<0
                     && rg[2].written==100 && !memcmp(w[2],bigR+offs[2],100)) ? 0
                  : (rg[1].written<0 && rg[2].written==100 && memcmp(w[2],bigR+offs[2],100)) ? 1 : 2; }
#if defined(AX_C99_STALE_BLOCK)
        printf("head_fast8_c99_stale_control\t%s\tC99 one-shot ranges with the block cache kept after a failed decode: the range of the earlier block %s\n",
               stale==1 ? "pass":"fail", stale==1 ? "returns success with other bytes" : stale==0 ? "is right (defect not reproduced)" : "unexpected result");
        (void)ok; (void)cases; (void)refused; (void)same; (void)silent; (void)flips;
#elif defined(AX_FAST8_NO_SUM)
        printf("head_fast8_c99_control\t%s\tC99 decoder with the block digests not compared: %d of %d flips return success with other bytes from a checked read\n",
               silent>0 ? "pass":"fail", silent, flips);
        (void)ok; (void)cases; (void)refused; (void)same; (void)stale;
#else
        {   const int pass = ok==cases && big3 && flips==1500 && silent==0 && stale==0;
            printf("head_fast8_c99\t%s\tC99 decoder, header version 8: %d/%d archives - verified and unchecked decode, 300 regions through the handle, a 64-range batch%s; %d flips of the 3-block archive through the checked reads (verified decode, regions, ranges, handle): silent %d, refused %d, decoded right %d; ranges after a block that fails its digest: %s\n",
                   pass?"pass":"fail", ok, cases, bad, flips, silent, refused, same, stale==0?"the earlier block is decoded again, right bytes":"WRONG");
            free(o); free(m); free(bigR); free(bigAr); return pass?0:1; }
#endif
        free(o); free(m); free(bigR); free(bigAr); }
    return 0; }
