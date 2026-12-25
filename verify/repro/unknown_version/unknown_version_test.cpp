// unknown_version_test.cpp - claim head_unknown_version (VERCHECK-1): a header version this build does not know is refused by every
// entry point before anything is allocated and before a byte is handed out.
// Archives: the empty archive and one non-empty archive of every version the library writes (files given on the command line, each
// checked first: it decodes to its original), relabelled with the version numbers of UNK. 99 is the project's "always unknown"
// number; 9 is the next free one and leaves the list when it is assigned.
// For every pair and every call: ACEAPEX_ERR_DATA (or the GPU plan's E_HEADER), no byte allocated while the call runs (malloc, calloc,
// realloc, operator new, mmap counted on all threads), the output buffer untouched, the stream's write callback never called and
// nothing past the 68 header bytes read. Two calls hold a constant of their own: STREAM_FIXED below and the C99 handle's struct.
// -DUV_C99: the C99 decoder instead of the C++ library (its handle: aceapex_dec_open must return NULL; its own small struct is allowed).
// Control -DAX_HDR_VERSION_NO_CHECK (the C++ library of 2.6.5: any unknown version read as version 2): must fail.
// Usage: unknown_version_test <empty.aet> <archive>=<original> ...
#ifdef UV_C99
#include "aceapex_decode.h"
#else
#include "aceapex.h"
#include "aceapex_gpu_plan.h"
#endif
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#if defined(__linux__)   // (and glibc: checked below) the allocation counter
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif
static std::atomic<bool> g_on{false}; static std::atomic<uint64_t> g_bytes{0};
#if defined(__GLIBC__)   // elsewhere (macOS, musl) the refusals and the untouched output are checked, the allocations are not counted
#define UV_COUNTS "nothing allocated or written"
extern "C" { void* __libc_malloc(size_t); void* __libc_calloc(size_t, size_t); void* __libc_realloc(void*, size_t);
void* malloc(size_t n) { if (g_on) g_bytes += n; return __libc_malloc(n); }
void* calloc(size_t a, size_t b) { if (g_on) g_bytes += a * b; return __libc_calloc(a, b); }
void* realloc(void* p, size_t n) { if (g_on) g_bytes += n; return __libc_realloc(p, n); }
void* mmap(void* a, size_t n, int pr, int fl, int fd, off_t o) noexcept { if (g_on) g_bytes += n; return (void*)syscall(SYS_mmap, a, n, pr, fl, fd, o); } }
#else
#define UV_COUNTS "nothing written (allocations not counted on this target)"
#endif
typedef std::vector<uint8_t> V;
static V rd(const std::string& p) { FILE* f = fopen(p.c_str(), "rb"); if (!f) { printf("cannot read %s\n", p.c_str()); exit(2); } V v; uint8_t b[65536]; size_t k; while ((k = fread(b, 1, sizeof b, f)) > 0) v.insert(v.end(), b, b + k); fclose(f); return v; }
// the stream decoder builds its (empty) work queue before it reads the header: a constant of libstdc++'s deque (576 B), nothing that
// depends on the archive
static const uint64_t STREAM_FIXED = 1024;
static int fails = 0, calls = 0; static std::string first;
static V g_out;
template <class F> static void call(const std::string& what, uint64_t allow, F f) {   // f returns true for a refusal with the right code
    memset(g_out.data(), 0xA5, g_out.size()); g_bytes = 0; g_on = true; const bool ok = f(); g_on = false; const uint64_t b = g_bytes; calls++;
    bool clean = true; for (uint8_t x : g_out) if (x != 0xA5) { clean = false; break; }
    if (!ok || b > allow || !clean) { fails++; if (first.empty()) first = what + (ok ? "" : ": not refused with the data error") + (b > allow ? ": allocated " + std::to_string(b) + " B" : "") + (clean ? "" : ": output written"); } }
#ifndef UV_C99
struct St { const V* a; uint64_t far; int wrote; };
static int64_t rcb(void* c, uint64_t off, void* d, size_t n) { St* s = (St*)c; if (off + n > s->far) s->far = off + n; if (off >= s->a->size()) return 0; const size_t k = std::min<size_t>(n, s->a->size() - (size_t)off); memcpy(d, s->a->data() + off, k); return (int64_t)k; }
static int wcb(void* c, const void*, size_t) { ((St*)c)->wrote++; return 0; }
#endif
int main(int argc, char** argv) {
    static const uint32_t UNK[] = {0, 1, 10, 11, 99, 0x102, 0x02000000u, 0x80000002u, 0xFFFFFFFFu}; const size_t NU = sizeof UNK / sizeof *UNK;
    std::vector<std::pair<std::string, V>> A; std::string seen; size_t biggest = 1;
    if (argc < 3) return 2;
    A.push_back({"empty", rd(argv[1])});
    for (int i = 2; i < argc; i++) { std::string s = argv[i]; const size_t e = s.find('='); const V z = rd(s.substr(0, e)), x = rd(s.substr(e + 1)); V o(x.size() + 1);
        const uint32_t v = z[8]; const int64_t r = aceapex_decompress_ex(z.data(), z.size(), o.data(), x.size(), 1, ACEAPEX_VERIFY_XXH3);
#ifdef UV_C99
        if ((v == 4 || v == 5 || v == 7 || v == 9) && r == ACEAPEX_ERR_DATA) { A.push_back({"v" + std::to_string(v), z}); seen += " " + std::to_string(v) + "(refused as such)"; biggest = std::max(biggest, x.size()); continue; }   // versions the C99 decoder does not read
#endif
        if (r != (int64_t)x.size() || memcmp(o.data(), x.data(), x.size())) { printf("head_unknown_version%s\tfail\tthe intact archive %s does not decode (%lld)\n", "", s.c_str(), (long long)r); return 1; }
        A.push_back({"v" + std::to_string(v), z}); seen += " " + std::to_string(v); biggest = std::max(biggest, x.size()); }
    g_out.resize(biggest + 64);
    for (auto& a : A) for (size_t u = 0; u < NU; u++) {
        V z = a.second; for (int i = 0; i < 4; i++) z[8 + (size_t)i] = (uint8_t)(UNK[u] >> (8 * i));
        const std::string w = a.first + " as " + std::to_string(UNK[u]) + " "; const void* p = z.data(); const size_t n = z.size(), cap = g_out.size(); uint8_t* o = g_out.data(); const int64_t E = ACEAPEX_ERR_DATA;
        call(w + "decompress", 0, [&] { return aceapex_decompress(p, n, o, cap) == E; });
        for (int t = 0; t <= 2; t++) call(w + "decompress_ex", 0, [&] { return aceapex_decompress_ex(p, n, o, cap, t, ACEAPEX_VERIFY_XXH3) == E; });
        call(w + "region", 0, [&] { return aceapex_decompress_region(p, n, o, cap, 0, 1) == E; });
        call(w + "region of 0", 0, [&] { return aceapex_decompress_region(p, n, o, cap, 0, 0) == E; });
        for (int t = 1; t <= 2; t++) call(w + "ranges", 0, [&] { aceapex_range_t r[2] = {{0, 1, o, 0}, {0, 0, o, 0}}; return aceapex_decompress_ranges(p, n, r, 2, t) == E; });
#ifdef UV_C99
        call(w + "decoded_size", 0, [&] { return aceapex_decoded_size(p, n) == E; });
        call(w + "dec_open", 4096, [&] { aceapex_dec_t* h = aceapex_dec_open(p, n); const bool r = h == nullptr; if (h) aceapex_dec_close(h); return r; });
#else
        for (int t = 1; t <= 2; t++) call(w + "decompress_mt", 0, [&] { return aceapex_decompress_mt(p, n, o, cap, t) == E; });
        call(w + "decode_streams", 0, [&] { aceapex_streams_t s; return aceapex_decode_streams(p, n, &s) == E; });
        for (unsigned f = 0; f < 2; f++) call(w + "stream", STREAM_FIXED, [&] { St s{&z, 0, 0}; const int64_t r = aceapex_decompress_stream(rcb, &s, wcb, &s, 2, f ? ACEAPEX_STREAM_VERIFY : 0); return r == E && s.wrote == 0 && s.far <= 68; });
        call(w + "gpu plan", 0, [&] { agp::Plan P; return agp::build((const uint8_t*)p, n, P, nullptr) == agp::E_HEADER; });
        call(w + "gpu plan of blocks", 0, [&] { agp::Plan P; return agp::build((const uint8_t*)p, n, P, nullptr, 0, 1) == agp::E_HEADER; });
#endif
    }
    printf("%s %d/%d calls refused, " UV_COUNTS " (%zu archives: empty,%s; %zu unknown numbers)%s%s\n", fails ? "FAIL" : "ok", calls - fails, calls, A.size(), seen.c_str(), NU, fails ? "; first: " : "", first.c_str());
    return fails ? 1 : 0; }
