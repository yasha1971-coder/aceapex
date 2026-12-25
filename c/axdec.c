/* axdec - tiny CLI over aceapex_decode.c, used by the judge and as an embedding example.
 *   axdec [--no-check] <archive.aet> <out>    whole archive, checked against the archive's XXH3-64 of the original
 *   axdec <archive.aet> <out> <offset> <len>  one region
 *   axdec <archive.aet> <out> -r <file>       ranges: lines "offset length", concatenated
 * Whole archive (2.9.2, C99XXH-1, rule 16: damaged data is never output as valid): the output is checked against the
 * archive's XXH3-64 by default (aceapex_decompress_ex with ACEAPEX_VERIFY_XXH3), as the C++ CLI does. A mismatch exits
 * with the ACEAPEX_ERR_DATA code and leaves no output file. --no-check skips the check (aceapex_decompress) and says so on
 * stderr. Every ACEPX2 archive carries the XXH3 (header offset 28, version 2 and 3), so no archive is decoded unchecked by
 * default. Region and ranges reads cannot use it (it covers the whole original, FORMAT_ACEPX2 5): they are checked for
 * structure only - a damage that breaks no format rule decodes to other bytes there; read untrusted data whole. Header
 * version 8 (FORMAT_FAST 7) carries an XXH3-64 per block: its whole decode is checked block by block, and so are its
 * region and ranges reads.
 * Exit 0 on success; error codes from aceapex_decode.h otherwise (-rc + 1); on any error the output file is removed. */
#include "aceapex_decode.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t* slurp(const char* p, size_t* n){
    FILE* f=fopen(p,"rb"); if(!f){ perror(p); exit(10); }
    fseek(f,0,SEEK_END); long L=ftell(f); fseek(f,0,SEEK_SET);
    uint8_t* b=(uint8_t*)malloc(L>0?(size_t)L:1); if(!b){ fputs("oom\n",stderr); exit(11); }
    if(L>0 && fread(b,1,(size_t)L,f)!=(size_t)L){ fputs("short read\n",stderr); exit(12); }
    fclose(f); *n=(size_t)L; return b;
}
int main(int argc, char** argv){
    int check=1;
    if(argc>1 && strcmp(argv[1],"--no-check")==0){ check=0; argv++; argc--; }
    if(argc<3){ fputs("usage: axdec [--no-check] <archive> <out> [offset len | -r ranges.txt]\n"
                      "  whole archive: checked against the archive's XXH3 (--no-check: not checked - damaged data can decode to wrong bytes)\n"
                      "  region / ranges: structure checks only (the XXH3 covers the whole original); header version 8: checked by its block digests\n",stderr); return 1; }
    if(!check && argc!=3){ fputs("--no-check applies to the whole archive only\n",stderr); return 1; }
    size_t n; uint8_t* a=slurp(argv[1],&n);
    FILE* o=fopen(argv[2],"wb"); if(!o){ perror(argv[2]); return 10; }
    int64_t rc;
    if(argc==3){
        int64_t sz=aceapex_decoded_size(a,n); if(sz<0){ fprintf(stderr,"bad archive (%lld)\n",(long long)sz); free(a); fclose(o); remove(argv[2]); return 2; }
        uint8_t* d=(uint8_t*)malloc((size_t)sz+1); if(!d) return 11;
#ifndef AXDEC_NO_DEFAULT_CHECK   /* negative control of head_c99_xxh only: the 2.9.1 default (no check) */
        if(check) rc=aceapex_decompress_ex(a,n,d,(size_t)sz,0,ACEAPEX_VERIFY_XXH3);
        else
#endif
        { if(!check) fputs("axdec: --no-check: the output is NOT checked against the archive's XXH3\n",stderr);
          rc=aceapex_decompress(a,n,d,(size_t)sz); }
        if(rc>=0) fwrite(d,1,(size_t)rc,o);
        if(rc==ACEAPEX_ERR_DATA && check) fputs("axdec: data error - damaged archive or XXH3 of the output differs from the archive's; no output written\n",stderr);
        free(d);
    } else if(argc==5 && strcmp(argv[3],"-r")!=0){
        uint64_t off=strtoull(argv[3],0,10), len=strtoull(argv[4],0,10);
        uint8_t* d=(uint8_t*)malloc((size_t)len+1); if(!d) return 11;
        rc=aceapex_decompress_region(a,n,d,(size_t)len,off,len);
        if(rc>=0) fwrite(d,1,(size_t)rc,o);
        free(d);
    } else if(argc==5){
        FILE* rf=fopen(argv[4],"r"); if(!rf){ perror(argv[4]); return 10; }
        size_t cap=1024, cnt=0; aceapex_range_t* rg=(aceapex_range_t*)malloc(cap*sizeof *rg);
        unsigned long long off,len;
        while(fscanf(rf,"%llu %llu",&off,&len)==2){
            if(cnt==cap){ cap*=2; rg=(aceapex_range_t*)realloc(rg,cap*sizeof *rg); }
            rg[cnt].offset=off; rg[cnt].length=len; rg[cnt].dst=malloc((size_t)len+1); rg[cnt].written=0; cnt++;
        }
        fclose(rf);
        rc=aceapex_decompress_ranges(a,n,rg,cnt,0);
        for(size_t i=0;i<cnt;i++){ if(rg[i].written>=0) fwrite(rg[i].dst,1,(size_t)rg[i].written,o); else rc=rg[i].written; free(rg[i].dst); }
        if(rc>=0) rc=(int64_t)cnt;
        free(rg);
    } else { fputs("bad arguments\n",stderr); fclose(o); remove(argv[2]); return 1; }
    fclose(o); free(a);
    if(rc<0){ remove(argv[2]); fprintf(stderr,"decode error %lld\n",(long long)rc); return (int)(-rc)+1; }
    return 0;
}
