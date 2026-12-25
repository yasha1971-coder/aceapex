// chunk_edge_test.cpp - DENSE-OOB-1 (22.12): the DENSE-L parse of a frame chunk that is not the frame's last (lim = m = 2^20) read
// fln[q][m] and fdst[q][m], one entry past the match finder's vectors (2 and 4 bytes), for every such chunk. The value was never used
// (lim - p = 0 gives no match length), so archives were right, but a vector whose end is a page end (macOS: large blocks have no
// header) can fault: Bus error 10 of TurboBench on Apple M1 at level 22 (silesia.tar, CLD2 blocks). Built with ASan: claim
// head_cld2_chunk_edge encodes and decodes a block of three chunks through CLD2 (axcl, the CLD2 record of header version 7) and
// must stay silent; the control build (AX_DENSE_NO_EDGE_GUARD, the read as before) must be stopped by ASan.
#include "ax_xxh_dispatch.h"
#include "ax_cld2.h"
#include <cstdio>
#include <vector>
int main() {
    const size_t n = (2u << 20) + 40000;   // chunks 0 and 1 are full and not the last: both take the edge
    std::vector<uint8_t> src(n); uint32_t x = 2463534242u;
    for (size_t i = 0; i < n; i++) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; src[i] = i >= 4096 && (x & 3) ? src[i - 4096 + (x >> 28)] : (uint8_t)('a' + (x >> 27)); }
    std::vector<uint8_t> rec;
    if (!axcl::encode(src.data(), n, rec)) { printf("head_cld2_chunk_edge\tfail\tencode failed\n"); return 1; }
    std::vector<uint8_t> out(n);
    const int r = axcl::decode(rec.data(), rec.size(), out.data(), n);
    const bool ok = r == 0 && out == src;
    printf("head_cld2_chunk_edge\t%s\t%zu B (3 chunks of the DENSE-L parse, 2 not the last) -> CLD2 record %zu B, decode %d, %s; under ASan, no read past the finder's vectors\n",
           ok ? "pass" : "fail", n, rec.size(), r, ok ? "same bytes" : "OTHER BYTES");
    return ok ? 0 : 1;
}
