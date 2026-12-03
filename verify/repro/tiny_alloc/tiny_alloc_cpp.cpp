// tiny_alloc_cpp.cpp - claim head_lz_tiny_alloc, C++ part (2.7.1, LZ-TINY-1): the C++ library and CLI size no buffer
// from a chunk or slice its bytes cannot back. Inputs: verify/repro/tiny_alloc (gen.py), 284 B - 6.5 KB archives whose
// orig grows through 100 blocks of 64 MiB; v2.7.0 asked for 268 MiB - 6.7 GB on decompress_mt (with a 16 MiB buffer),
// region, ranges, stream, decode_streams, CLI d and faidx, and CLI d wrote 6.7 GB to its temporary file.
// Every call in a child process (cpp_alloc_test.cpp's harness: malloc and kin replaced over glibc, a request above the
// limit refused). Mode check: t_lit4p, t_litch, t_littag, t_tokwin, t_claim x decompress_mt (dst 16 MiB), region, ranges,
// stream (VERIFY), decode_streams, CLI d --max-out 1048576, CLI faidx index / region. Pass: every call fails (t_claim
// decode_streams may succeed: its streams are empty), no signal, no request above 65 MiB (t_claim: the 64 MiB block
// buffer is the one legal large buffer). Mode limit16 (ACEAPEX_LZ_MEM_LIMIT=16M): t_claim region / ranges / stream refuse
// with ACEAPEX_ERR_DATA, no request above 16 MiB. Mode limit65 (65M): t_litrans (mode-3 chunk, no bound by bytes)
// region / ranges / stream refused with ACEAPEX_ERR_DATA, no request above 65 MiB. decompress_mt gets a buffer below
// the claim: ACEAPEX_ERR_BUFFER before any stream is allocated (2.7.1; v2.7.0 decoded the streams first).
// Prints one line: <claim> <pass|fail> <detail>. Usage: tiny_alloc_cpp <check|limit16|limit65> <verify/repro dir> <tmp dir> <claim>
#define ACEAPEX_CLI
#define main aceapex_cli_main
#include "aceapex_api.cpp"
#undef main
#include <sys/wait.h>
#include <unistd.h>
#include <malloc.h>
#include <string>
#include <vector>

static size_t LIMIT = (size_t)65 << 20;
static size_t g_max = 0;
#ifndef CA_SAN
extern "C" { void* __libc_malloc(size_t); void* __libc_calloc(size_t, size_t); void* __libc_realloc(void*, size_t); void* __libc_memalign(size_t, size_t); }
static inline bool over(size_t n) { if (n > g_max) g_max = n; return n > LIMIT; }
extern "C" void* malloc(size_t n) { if (over(n)) { errno = ENOMEM; return nullptr; } return __libc_malloc(n); }
extern "C" void* calloc(size_t a, size_t b) { const size_t n = (b && a > SIZE_MAX / b) ? SIZE_MAX : a * b; if (over(n)) { errno = ENOMEM; return nullptr; } return __libc_calloc(a, b); }
extern "C" void* realloc(void* p, size_t n) { if (over(n)) { errno = ENOMEM; return nullptr; } return __libc_realloc(p, n); }
extern "C" void* memalign(size_t al, size_t n) { if (over(n)) { errno = ENOMEM; return nullptr; } return __libc_memalign(al, n); }
extern "C" void* aligned_alloc(size_t al, size_t n) { return memalign(al, n); }
extern "C" int posix_memalign(void** p, size_t al, size_t n) { void* q = memalign(al, n); if (!q) return ENOMEM; *p = q; return 0; }
#endif

struct Res { int64_t rc; size_t maxreq; int sig; };
template <class F> static Res child(F fn) {
    int fd[2]; if (pipe(fd)) return {-999, 0, 0};
    fflush(stdout); fflush(stderr);
    const pid_t pid = fork();
    if (pid == 0) { close(fd[0]); if (!freopen("/dev/null", "w", stderr)) {} if (!freopen("/dev/null", "w", stdout)) {}
        g_max = 0; Res r{fn(), 0, 0}; r.maxreq = g_max; if (write(fd[1], &r, sizeof r) != (ssize_t)sizeof r) {} _exit(0); }
    close(fd[1]); Res r{-998, 0, 0}; const bool got = read(fd[0], &r, sizeof r) == (ssize_t)sizeof r; close(fd[0]);
    int st = 0; waitpid(pid, &st, 0);
    if (WIFSIGNALED(st)) { r.sig = WTERMSIG(st); r.rc = -997; } else if (!got) { r.rc = -996; r.sig = -1; }   // died without a result (a sanitizer report exits 1): signal -1
    return r;
}
static std::vector<uint8_t> slurp(const std::string& p) {
    std::vector<uint8_t> b; FILE* f = fopen(p.c_str(), "rb"); if (!f) return b;
    int c; while ((c = fgetc(f)) != EOF) b.push_back((uint8_t)c); fclose(f); return b;
}
static void put(const std::string& p, const void* d, size_t n) { FILE* f = fopen(p.c_str(), "wb"); if (f) { if (n) fwrite(d, 1, n, f); fclose(f); } }
static int cli(std::vector<std::string> a) {
    std::vector<char*> v; for (auto& s : a) v.push_back(&s[0]); v.push_back(nullptr);
    return aceapex_cli_main((int)a.size(), v.data());
}
struct Mem { const uint8_t* p; size_t n; };
static int64_t mem_rd(void* c, uint64_t off, void* dst, size_t n) { Mem* m = (Mem*)c; if (off >= m->n) return 0; const size_t k = std::min<uint64_t>(n, m->n - off); memcpy(dst, m->p + off, k); return (int64_t)k; }
static int null_wr(void*, const void*, size_t) { return 0; }

int main(int argc, char** argv) {
    if (argc < 5) { fprintf(stderr, "usage: %s <check|limit16|limit65> <verify/repro dir> <tmp dir> <claim>\n", argv[0]); return 2; }
    const std::string mode = argv[1], rep = argv[2], tmp = argv[3]; const char* id = argv[4];
    const int lim = mode == "limit16" ? 1 : mode == "limit65" ? 2 : 0;
    if (lim == 1) LIMIT = (size_t)16 << 20;
    std::vector<std::string> names;
    if (lim == 1) names = {"t_claim"}; else if (lim == 2) names = {"t_litrans"};
    else names = {"t_lit4p", "t_litch", "t_littag", "t_tokwin", "t_claim"};
    std::string detail; int bad = 0, n_calls = 0; size_t worst = 0;
    for (const std::string& nm : names) {
        const std::vector<uint8_t> v = slurp(rep + "/tiny_alloc/" + nm + ".aet");
        if (v.empty()) { printf("%s\tfail\tcannot read %s\n", id, nm.c_str()); return 1; }
        struct Exact { uint8_t* p; size_t n; const uint8_t* data() const { return p; } size_t size() const { return n; } } a{(uint8_t*)malloc(v.size()), v.size()};
        memcpy(a.p, v.data(), v.size());
        const size_t cap = lim == 1 ? ((size_t)1 << 20) : ((size_t)16 << 20);   // the test's own buffer under the limit
        const std::string arc = tmp + "/a.aet"; put(arc, a.data(), a.size()); remove((arc + ".fai").c_str());
        Res r[8];
        r[0] = child([&] { std::vector<uint8_t> d(cap + 64); g_max = 0; return aceapex_decompress_mt(a.data(), a.size(), d.data(), cap, 1); });
        r[1] = child([&] { std::vector<uint8_t> d(4096 + 64); g_max = 0; return aceapex_decompress_region(a.data(), a.size(), d.data(), 4096, 0, 4096); });
        r[2] = child([&] { std::vector<uint8_t> d(4096 + 64); aceapex_range_t g{0, 4096, d.data(), 0}; g_max = 0;
                           const int64_t k = aceapex_decompress_ranges(a.data(), a.size(), &g, 1, 1); return k < 0 ? k : (g.written < 0 ? g.written : (int64_t)1); });
        r[3] = child([&] { Mem m{a.data(), a.size()}; return aceapex_decompress_stream(mem_rd, &m, null_wr, nullptr, 1, ACEAPEX_STREAM_VERIFY); });
        r[4] = child([&] { aceapex_streams_t s; const int k = aceapex_decode_streams(a.data(), a.size(), &s); if (k == 0) aceapex_streams_free(&s); return (int64_t)(k ? k : 1); });
        r[5] = child([&] { return (int64_t)-cli({"aceapex", "d", "--in", arc, "--out", tmp + "/out.bin", "--threads", "1", "--max-out", "1048576"}); });
        r[6] = child([&] { return (int64_t)-cli({"aceapex", "faidx", arc}); });
        r[7] = child([&] { return (int64_t)-cli({"aceapex", "faidx", arc, "x:1-10"}); });
        static const char* calls[] = {"decompress_mt", "region", "ranges", "stream", "decode_streams", "CLI d --max-out", "CLI faidx index", "CLI faidx region"};
        for (int k = 0; k < 8; k++) {
            bool ok = r[k].rc < 0 || (k == 4 && nm == "t_claim");
            if (lim && (k == 1 || k == 2 || k == 3)) ok = ok && r[k].rc == ACEAPEX_ERR_DATA;   // the limit refuses as corrupt / unsupported (as the CM limit)
            n_calls++; worst = std::max(worst, r[k].maxreq);
            if (ok && r[k].maxreq <= LIMIT && !r[k].sig) continue;
            bad++; char b[256]; snprintf(b, sizeof b, "%s%s %s: rc %lld, signal %d, largest request %zu B", detail.empty() ? "" : "; ", nm.c_str(), calls[k], (long long)r[k].rc, r[k].sig, r[k].maxreq);
            if (detail.size() < 1500) detail += b;
        }
        free(a.p);
    }
    if (!bad) printf("%s\tpass\t%s: %zu archives x 8 entry points, %d calls, 0 signals, largest request %zu B (limit %zu B)\n", id, mode.c_str(), names.size(), n_calls, worst, LIMIT);
    else printf("%s\tfail\t%s: %d of %d calls: %s\n", id, mode.c_str(), bad, n_calls, detail.c_str());
    return bad ? 1 : 0;
}
