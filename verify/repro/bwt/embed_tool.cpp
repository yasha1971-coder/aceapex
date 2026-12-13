// embed_tool.cpp - claim head_bwt_embed (scripts/bwt_test.sh, TB22MAC-1): aceapex_compress at LEVEL with T threads, a round trip
// through aceapex_decompress_mt, the archive to OUT. Linked once with src/aceapex_api.cpp built alone as TurboBench builds it
// (AX_BWT_EMBED, plus another libsais object beside it) and once with the separate-unit build; the two archives must be equal.
// usage: embed_tool IN OUT LEVEL T   -> exit 0, or "ERR <code>" / "RT-FAIL" and exit 1
#include "aceapex.h"
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <cstring>
int main(int c, char** v){ if(c!=5) return 2; FILE* f=fopen(v[1],"rb"); if(!f) return 2; std::vector<unsigned char> in; unsigned char b[65536]; size_t n;
 while((n=fread(b,1,sizeof b,f))>0) in.insert(in.end(),b,b+n); fclose(f);
 std::vector<unsigned char> z(aceapex_compress_bound(in.size())); int64_t zs=aceapex_compress(in.data(),in.size(),z.data(),z.size(),atoi(v[3]),atoi(v[4]));
 if(zs<=0){ printf("ERR %lld\n",(long long)zs); return 1; }
 std::vector<unsigned char> o(in.size()+1); int64_t d=aceapex_decompress_mt(z.data(),zs,o.data(),in.size(),atoi(v[4]));
 if(d!=(int64_t)in.size()||memcmp(o.data(),in.data(),in.size())){ printf("RT-FAIL\n"); return 1; }
 FILE* g=fopen(v[2],"wb"); fwrite(z.data(),1,zs,g); fclose(g); return 0; }
