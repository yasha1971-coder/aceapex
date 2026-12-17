// gpu_isolate_test.cpp - claim head_gpu_isolate (GPUSAFE-2, 2.10): aceapex_gpu_decompress_isolated with a stand-in worker
// (scripts/gpu_worker_mock.cpp, the same protocol, the decode on the CPU) on a host without a GPU. Every case: the call
// returns within its timeout + 300 ms, the caller's buffer gets the right original or is left untouched (never wrong
// bytes with a non-negative return), the worker and its children are gone afterwards (no zombie, no orphan).
// Usage: gpu_isolate_test <mock worker path> <scratch dir>
// Controls (separate builds of src/aceapex_gpu_isolate.cpp): -DAX_ISO_TRUST (copies whatever the worker wrote: the
// "status" case gives wrong bytes) -> head_gpu_isolate_control_trust; -DAX_ISO_NO_TIMEOUT (waits however long: the
// "hang3s" case overruns) -> head_gpu_isolate_control_timeout.
#include "aceapex.h"
#include "aceapex_gpu.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <signal.h>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>
static double ms_since(std::chrono::steady_clock::time_point t) { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count(); }
static bool alive(int pid) { return pid > 0 && kill(pid, 0) == 0; }
int main(int c, char** v) {
    if (c != 3) return 2;
    const std::string W = v[1], D = v[2];
    const size_t n = 3u << 20; std::vector<unsigned char> raw(n); uint32_t s = 20261217;
    for (size_t i = 0; i < n; i++) { s = s * 1103515245u + 12345u; raw[i] = (i % 61 == 60) ? '\n' : "ACGT"[(s >> 16) & 3]; }
    std::vector<unsigned char> a(aceapex_compress_bound(n)); const int64_t z = aceapex_compress(raw.data(), n, a.data(), a.size(), 12, 2);
    if (z <= 0) { printf("head_gpu_isolate\tfail\tcompress failed\n"); return 1; } a.resize((size_t)z);
    struct Case { const char* mode; int64_t want; uint32_t timeout; };   // want: >= 0 = n (success), else the code
    const Case cs[] = {{"ok", 0, 5000}, {"slow", 0, 5000}, {"hang", ACEAPEX_GPU_E_TIMEOUT, 500}, {"hang2", ACEAPEX_GPU_E_TIMEOUT, 500},
                       {"crash", ACEAPEX_GPU_E_WORKER, 5000}, {"status", ACEAPEX_GPU_E_STATUS, 5000}, {"overflow", ACEAPEX_GPU_E_WORKER, 5000},
                       {"nodone", ACEAPEX_GPU_E_WORKER, 5000}, {"exit1", ACEAPEX_GPU_E_WORKER, 5000}, {"rc", ACEAPEX_GPU_E_ARCHIVE, 5000},
                       {"hang3s", ACEAPEX_GPU_E_TIMEOUT, 500}};
    int ok = 0, total = 0, wrong = 0, overrun = 0, orphans = 0; std::string bad; double worst = 0;
    std::vector<unsigned char> o(n);
    signal(SIGCHLD, SIG_DFL);
    for (const Case& k : cs) {
#ifdef AX_ISO_NO_TIMEOUT
        if (!strcmp(k.mode, "hang") || !strcmp(k.mode, "hang2")) continue;   // without a deadline these never return: the control runs the bounded cases
#endif
        total++; const std::string pf = D + "/gc.pid"; unlink(pf.c_str());
        setenv("AX_MOCK", k.mode, 1); setenv("AX_MOCK_PIDFILE", pf.c_str(), 1);
        memset(o.data(), 0xAB, n); int st = -1;
        const auto t0 = std::chrono::steady_clock::now();
        const int64_t r = aceapex_gpu_decompress_isolated(W.c_str(), a.data(), a.size(), o.data(), n, 0, 0, k.timeout, &st);
        const double t = ms_since(t0); if (t - k.timeout > worst) worst = t - k.timeout;
        const bool right = r == (int64_t)n && !memcmp(o.data(), raw.data(), n);
        bool untouched = true; for (size_t i = 0; i < n; i += 4093) if (o[i] != 0xAB) { untouched = false; break; }
        if (r >= 0 && !right) wrong++;
        if (t > k.timeout + 300.0) overrun++;
        int gc = 0; if (FILE* f = fopen(pf.c_str(), "r")) { if (fscanf(f, "%d", &gc) != 1) gc = 0; fclose(f); }
        if (gc) { for (int i = 0; i < 50 && alive(gc); i++) usleep(10000); if (alive(gc)) { orphans++; kill(gc, SIGKILL); } }
        const bool pass = (k.want == 0 ? right : (r == k.want && untouched)) && t <= k.timeout + 300.0 && !(k.want == ACEAPEX_GPU_E_STATUS && st != ACEAPEX_GPU_STATUS_HASH);
        if (pass) ok++; else { char b[160]; snprintf(b, sizeof b, " %s:rc%lld/st%d/%.0fms", k.mode, (long long)r, st, t); bad += b; } }
    // arguments and a worker that cannot start
    int st = 0; int arg_ok = 0;
    arg_ok += aceapex_gpu_decompress_isolated(W.c_str(), a.data(), a.size(), o.data(), n, 0, 0, 0, &st) == ACEAPEX_GPU_E_ARGS;   // timeout 0
    arg_ok += aceapex_gpu_decompress_isolated(W.c_str(), a.data(), a.size(), o.data(), n, 0, 0, 1000, nullptr) == ACEAPEX_GPU_E_ARGS;
    arg_ok += aceapex_gpu_decompress_isolated(W.c_str(), a.data(), a.size(), o.data(), n, 0, 3, 1000, &st) == ACEAPEX_GPU_E_ARGS;   // flags outside, or both
    arg_ok += aceapex_gpu_decompress_isolated((D + "/no-such-worker").c_str(), a.data(), a.size(), o.data(), n, 0, 0, 1000, &st) == ACEAPEX_GPU_E_WORKER;
    int zombies = 0; while (waitpid(-1, nullptr, WNOHANG) > 0) zombies++;   // every worker was reaped by the call
#if defined(AX_ISO_TRUST)
    printf("head_gpu_isolate_control_trust\t%s\tparent copies whatever the worker wrote: %d wrong outputs with a non-negative return\n", wrong ? "pass" : "fail", wrong);
    return 0;
#elif defined(AX_ISO_NO_TIMEOUT)
    printf("head_gpu_isolate_control_timeout\t%s\tparent waits without a deadline: %d calls past timeout + 300 ms\n", overrun ? "pass" : "fail", overrun);
    return 0;
#else
    const bool pass = ok == total && arg_ok == 4 && wrong == 0 && overrun == 0 && orphans == 0 && zombies == 0;
    printf("head_gpu_isolate\t%s\t%d/%d stand-in worker cases (ok, slow, hang, hang + child, hang 3 s, crash, status, overflow, no done, exit 1, rc) as required%s; "
           "wrong outputs %d, calls past timeout + 300 ms %d (worst %+.0f ms), orphan children %d, unreaped workers %d; argument / start checks %d/4\n",
           pass ? "pass" : "fail", ok, total, bad.c_str(), wrong, overrun, worst, orphans, zombies, arg_ok);
    return pass ? 0 : 1;
#endif
}
