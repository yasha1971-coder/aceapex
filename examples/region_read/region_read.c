/* region_read - read bytes [offset, offset+length) of the original from an aceapex archive, decoding only the blocks
 * that cover them, and write them to stdout. Installed with the library in share/aceapex/examples (2.9.2).
 *
 * Build against an installed aceapex:
 *   cc -std=c99 region_read.c $(pkg-config --cflags --libs aceapex) -o region_read
 *   or: cmake -S . -B build -DCMAKE_PREFIX_PATH=<prefix> && cmake --build build      (CMakeLists.txt next to this file)
 * Run:
 *   aceapex c --in chr1.fa --out chr1.aet
 *   ./region_read chr1.aet 100000000 1000 > part.fa
 * Exit status 0 only when exactly <length> bytes were decoded; any error (bad archive, range outside the original) gives
 * a message on stderr, no bytes on stdout and status 1. */
#include <aceapex.h>
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char** argv) {
    if (argc != 4) { fprintf(stderr, "usage: %s <archive> <offset> <length>\n", argv[0]); return 1; }
    char* end1; char* end2;
    const unsigned long long off = strtoull(argv[2], &end1, 10), len = strtoull(argv[3], &end2, 10);
    if (*end1 || *end2 || !len || len > (1ull << 30)) { fprintf(stderr, "offset and length: decimal, 1 <= length <= 1 GiB\n"); return 1; }
    FILE* f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 1; }
    if (fseek(f, 0, SEEK_END) != 0) { perror("fseek"); fclose(f); return 1; }
    const long sz = ftell(f);
    if (sz <= 0 || fseek(f, 0, SEEK_SET) != 0) { fprintf(stderr, "%s: empty or unreadable\n", argv[1]); fclose(f); return 1; }
    unsigned char* a = malloc((size_t)sz);
    unsigned char* out = malloc((size_t)len);
    if (!a || !out) { fprintf(stderr, "out of memory\n"); fclose(f); free(a); free(out); return 1; }
    const size_t got = fread(a, 1, (size_t)sz, f);
    fclose(f);
    if (got != (size_t)sz) { fprintf(stderr, "%s: short read\n", argv[1]); free(a); free(out); return 1; }
    const int64_t r = aceapex_decompress_region(a, (size_t)sz, out, (size_t)len, off, len);
    if (r != (int64_t)len) { fprintf(stderr, "region %llu+%llu: error %lld\n", off, len, (long long)r); free(a); free(out); return 1; }
    const int ok = fwrite(out, 1, (size_t)len, stdout) == (size_t)len;
    free(a); free(out);
    return ok ? 0 : 1;
}
