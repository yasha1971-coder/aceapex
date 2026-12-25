/* c99_ranges_stale_test.c - claim head_c99_ranges_stale: aceapex_decompress_ranges after a block that fails to decode.
 * Three archives (header versions 2, 3 and 6), one damaged byte each, in block 1; block 0 is intact. One call, three ranges:
 *   A  the first 100 bytes            (block 0)                  must be right
 *   B  from byte 100 into block 1     (block 1 fails)            must be an error
 *   C  bytes 150..249                 (block 0 again)            must be right, or an error - never other bytes with success
 * The expected bytes come from the intact archive, whose whole decode is checked against its XXH3. The call must return 2 (the
 * ranges that succeeded). C is what went wrong until 2.11.0: block 1 had overwritten the one-block buffer, the reader still
 * took it for block 0.
 * Built three times by scripts/cdec_test.sh: against the C99 decoder (also through the persistent handle), against the C++
 * library (-DRS_CPP, never affected: no success with other bytes), and against the C99 decoder with the old order (-DAX_C99_STALE_BLOCK): there C must
 * come back wrong with success on all three archives -> head_c99_ranges_stale_control.   Usage: c99_ranges_stale_test <dir> */
#ifdef RS_CPP
#include "aceapex.h"
#else
#include "aceapex_decode.h"
#endif
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned char* rd(const char* p, size_t* n){ FILE* f=fopen(p,"rb"); long L; unsigned char* b; if(!f) return 0;
    fseek(f,0,SEEK_END); L=ftell(f); fseek(f,0,SEEK_SET); b=(unsigned char*)malloc(L>0?(size_t)L:1);
    if(L<=0 || fread(b,1,(size_t)L,f)!=(size_t)L){ free(b); b=0; } fclose(f); *n=(size_t)L; return b; }
int main(int argc, char** argv){
    static const struct { const char* name; size_t orig; uint64_t bs; size_t at; unsigned char x; } K[3]={
        {"v2_open.aet",200000,65536,28491,0x01}, {"v3_fast.aet",1100000,1048576,37841,0x55}, {"v6_raw.aet",200000,32768,4432,0x55} };
    int i, j, ok=0, stale=0, handle=0; char bad[256]="";
    if(argc<2) return 2;
    for(i=0;i<3;i++){
        char p[1024]; size_t n=0; unsigned char *a, *o, *w[3]; int g; aceapex_range_t r[3]; int64_t k;
        const uint64_t off[3]={0,100,150}, len[3]={100,K[i].bs,100};
        snprintf(p,sizeof p,"%s/%s",argv[1],K[i].name); a=rd(p,&n); o=(unsigned char*)malloc(K[i].orig);
        for(j=0;j<3;j++){ w[j]=(unsigned char*)calloc(1,(size_t)len[j]); r[j].offset=off[j]; r[j].length=len[j]; r[j].dst=w[j]; r[j].written=0; }
        g = a && aceapex_decompress_ex(a,n,o,K[i].orig,1,ACEAPEX_VERIFY_XXH3)==(int64_t)K[i].orig;
        g = g && aceapex_decompress_ranges(a,n,r,3,1)==3;                     /* intact: all three right */
        for(j=0;j<3 && g;j++) g = r[j].written==(int64_t)len[j] && !memcmp(w[j],o+off[j],(size_t)len[j]);
        if(g){ int c_other;
            a[K[i].at]^=K[i].x;
            for(j=0;j<3;j++){ memset(w[j],0,(size_t)len[j]); r[j].written=0; }
            k=aceapex_decompress_ranges(a,n,r,3,1);
            c_other = r[2].written>=0 && (r[2].written!=100 || memcmp(w[2],o+150,100));
            stale += c_other && r[1].written<0;
#ifdef RS_CPP   /* version 2: the C++ library decodes neighbouring ranges as one group and refuses the group - an error, not other bytes */
            g = r[1].written<0 && !c_other && (r[0].written<0 || !memcmp(w[0],o,100)); (void)k;
#else
            g = k==2 && r[0].written==100 && !memcmp(w[0],o,100) && r[1].written<0 && r[2].written==100 && !c_other;
            {   aceapex_dec_t* h=aceapex_dec_open(a,n);                     /* the same through the handle */
                for(j=0;j<3;j++){ memset(w[j],0,(size_t)len[j]); r[j].written=0; }
                if(h){ k=aceapex_dec_ranges(h,r,3); aceapex_dec_close(h);
                    handle += k==2 && r[1].written<0 && r[2].written==100 && !memcmp(w[2],o+150,100); } }
#endif
        }
        if(g) ok++; else { strcat(bad," "); strcat(bad,K[i].name); }
        for(j=0;j<3;j++) free(w[j]);
        free(a); free(o); }
#if defined(AX_C99_STALE_BLOCK)
    printf("head_c99_ranges_stale_control\t%s\tthe old order (block cache kept after a failed decode): the later range of the intact block returns success with other bytes on %d of 3 archives\n", stale==3?"pass":"fail", stale);
    (void)ok; (void)handle; return 0;
#elif defined(RS_CPP)
    printf("cpp %d stale %d%s\n", ok, stale, bad); (void)handle; return ok==3?0:1;
#else
    printf("c99 %d stale %d handle %d%s\n", ok, stale, handle, bad); return ok==3 && handle==3?0:1;
#endif
}
