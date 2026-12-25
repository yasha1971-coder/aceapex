/* fastq_c99_test.c - claim head_fastq_c99 (FQPROF-1 gate 5): the C99 decoder (c/aceapex_decode.c) reads the FASTQ profile,
 * header version 6. For every archive the C++ claim wrote (fq_<case>.aet + .raw): the verified whole decode
 * (aceapex_decompress_ex + XXH3), 300 random regions through the persistent handle (aceapex_dec_open / aceapex_dec_region),
 * a 64-range batch (aceapex_decompress_ranges); and 1000 one-byte flips of the largest archive decoded WITHOUT the XXH3
 * check: none may decode to success with other bytes.  Usage: fastq_c99_test <dir> <case> [<case> ...] */
#include "aceapex_decode.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned char* rd(const char* p, size_t* n){ FILE* f=fopen(p,"rb"); if(!f) return 0; fseek(f,0,SEEK_END); *n=(size_t)ftell(f); fseek(f,0,SEEK_SET);
    unsigned char* b=(unsigned char*)malloc(*n?*n:1); if(fread(b,1,*n,f)!=*n){ free(b); b=0; } fclose(f); return b; }
static uint32_t rnd(uint64_t* s){ *s=*s*6364136223846793005ull+1442695040888963407ull; return (uint32_t)(*s>>33); }
int main(int argc, char** argv){
    if(argc<3) return 2;
    int ok=0, cases=argc-2; char bad[512]=""; size_t bigN=0, bigA=0; unsigned char *bigR=0, *bigAr=0;
    for(int c=2;c<argc;c++){
        char pa[1024], pr[1024]; snprintf(pa,sizeof pa,"%s/fq_%s.aet",argv[1],argv[c]); snprintf(pr,sizeof pr,"%s/fq_%s.raw",argv[1],argv[c]);
        size_t na=0, nr=0; unsigned char *a=rd(pa,&na), *r=rd(pr,&nr); int g = a && r;
        unsigned char* o=(unsigned char*)malloc(nr+1); uint64_t s=7;
        g = g && aceapex_decompress_ex(a,na,o,nr,1,ACEAPEX_VERIFY_XXH3)==(int64_t)nr && !memcmp(o,r,nr);
        aceapex_dec_t* h = g ? aceapex_dec_open(a,na) : 0; g = g && h;
        for(int i=0;i<300 && g;i++){ const uint64_t len=1+rnd(&s)%(nr<4096?nr:4096), off=rnd(&s)%(nr-len+1);
            g = aceapex_dec_region(h,o,nr+1,off,len)==(int64_t)len && !memcmp(o,r+off,len); }
        if(h) aceapex_dec_close(h);
        if(g){ aceapex_range_t rg[64]; unsigned char* bufs[64];
            for(int i=0;i<64;i++){ const uint64_t len=1+rnd(&s)%(nr<2048?nr:2048), off=rnd(&s)%(nr-len+1); bufs[i]=(unsigned char*)malloc(len); rg[i].offset=off; rg[i].length=len; rg[i].dst=bufs[i]; rg[i].written=0; }
            g = aceapex_decompress_ranges(a,na,rg,64,1)==64;
            for(int i=0;i<64;i++){ if(g) g = rg[i].written==(int64_t)rg[i].length && !memcmp(bufs[i],r+rg[i].offset,rg[i].length); free(bufs[i]); } }
        if(g) ok++; else { strncat(bad," ",sizeof bad-strlen(bad)-1); strncat(bad,argv[c],sizeof bad-strlen(bad)-1); }
        if(a && r && nr>bigN){ free(bigR); free(bigAr); bigN=nr; bigA=na; bigR=r; bigAr=a; } else { free(a); free(r); }
        free(o); }
    int silent=0, refused=0, same=0; uint64_t s=4242; unsigned char* o=(unsigned char*)malloc(bigN+1); unsigned char* m=(unsigned char*)malloc(bigA);
    for(int i=0;i<1000 && bigAr;i++){ memcpy(m,bigAr,bigA); m[rnd(&s)%bigA]^=(unsigned char)(1u<<(rnd(&s)%8));
        const int64_t r=aceapex_decompress(m,bigA,o,bigN);
        if(r<0) refused++; else if(r==(int64_t)bigN && !memcmp(o,bigR,bigN)) same++; else silent++; }
    const int pass = ok==cases && silent==0 && bigAr;
    printf("head_fastq_c99\t%s\tC99 decoder, header version 6: %d/%d archives - verified decode, 300 regions through the persistent handle, a 64-range batch%s; 1000 flips of the largest without XXH3: silent %d, refused %d, decoded right %d\n",
           pass?"pass":"fail", ok, cases, bad, silent, refused, same);
    free(o); free(m); free(bigR); free(bigAr); return pass?0:1; }
