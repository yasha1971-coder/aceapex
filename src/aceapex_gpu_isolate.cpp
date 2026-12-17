// aceapex_gpu_isolate.cpp - aceapex_gpu_decompress_isolated (src/aceapex_gpu.h): the GPU decode of an untrusted archive in
// a separate worker process with a deadline (GPUSAFE-2, 2.10). nvCOMP 5.3 does not finish on some corrupt zstd frames
// (verify/repro/nvcomp_zstd_hang) and a hung kernel cannot be stopped from its own process - cudaDeviceReset blocks
// (GPUSAFE-1). Ending the process that owns the context frees the device (140 runs, GPUNOHOST-1 / ZCHK-GPU). So: the
// worker (src/aceapex_gpu_worker.cu) owns the GPU, this side never touches it; past the deadline the worker's process
// group is killed and the call returns ACEAPEX_GPU_E_TIMEOUT. Protocol: src/aceapex_gpu_ipc.h. Plain C++, no CUDA: the
// judge checks it with a stand-in worker on a host without a GPU (scripts/gpu_isolate_test.cpp, claim head_gpu_isolate).
// Linux (memfd_create, posix_spawn); elsewhere ACEAPEX_GPU_E_WORKER.
// Controls of the claim only: AX_ISO_NO_TIMEOUT (wait for the worker however long), AX_ISO_TRUST (copy the output
// whatever the worker reported).
#include "aceapex_gpu.h"
#include "aceapex_gpu_ipc.h"
#include <string.h>
#if defined(__linux__)
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
extern char** environ;
static uint64_t ax_now_ms() { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u; }

extern "C" int64_t aceapex_gpu_decompress_isolated(const char* worker, const void* h_archive, size_t in_bytes, void* h_out, size_t out_cap,
                                                   uint64_t plan_flags, unsigned flags, uint32_t timeout_ms, int* h_status) {
    if (h_status) *h_status = 0;
    if (!h_archive || !h_status || (!h_out && out_cap) || !timeout_ms || (plan_flags & ~(uint64_t)ACEAPEX_GPU_PLAN_FLAGS) ||
        (flags & ~ACEAPEX_GPU_DECODE_FLAGS) || (flags & ACEAPEX_GPU_VERIFY_XXH3 && flags & ACEAPEX_GPU_NO_VERIFY)) return ACEAPEX_GPU_E_ARGS;
    if (in_bytes > SIZE_MAX - AGW_HDR || out_cap > SIZE_MAX - AGW_HDR - in_bytes) return ACEAPEX_GPU_E_ARGS;
    const size_t total = AGW_HDR + in_bytes + out_cap;
    int fd = memfd_create("aceapex-gpu", MFD_CLOEXEC);
    if (fd < 0) return ACEAPEX_GPU_E_WORKER;
    if (fd == AGW_FD) { const int f2 = fcntl(fd, F_DUPFD_CLOEXEC, 10); close(fd); fd = f2; if (fd < 0) return ACEAPEX_GPU_E_WORKER; }   // dup2 onto itself would keep CLOEXEC
    if (ftruncate(fd, (off_t)total) != 0) { close(fd); return ACEAPEX_GPU_E_WORKER; }
    uint8_t* m = (uint8_t*)mmap(nullptr, total, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (m == MAP_FAILED) { close(fd); return ACEAPEX_GPU_E_WORKER; }
    agw_header h; memset(&h, 0, sizeof h);
    h.magic = AGW_MAGIC; h.version = 1; h.in_bytes = in_bytes; h.out_cap = out_cap; h.plan_flags = plan_flags; h.decode_flags = flags;
    h.timeout_ms = timeout_ms; h.rc = ACEAPEX_GPU_E_WORKER;
    memcpy(m, &h, sizeof h); if (in_bytes) memcpy(m + AGW_HDR, h_archive, in_bytes);
    posix_spawn_file_actions_t fa; posix_spawnattr_t at; pid_t pid = -1; int ok = 0;
    if (!posix_spawn_file_actions_init(&fa)) {
        if (!posix_spawnattr_init(&at)) {
            sigset_t none, dflt; sigemptyset(&none); sigemptyset(&dflt); sigaddset(&dflt, SIGPIPE);
            if (!posix_spawn_file_actions_adddup2(&fa, fd, AGW_FD) && !posix_spawnattr_setpgroup(&at, 0) && !posix_spawnattr_setsigmask(&at, &none) &&
                !posix_spawnattr_setsigdefault(&at, &dflt) &&
                !posix_spawnattr_setflags(&at, POSIX_SPAWN_SETPGROUP | POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF)) {
                char* argv[] = {(char*)(worker ? worker : "aceapex-gpu-worker"), nullptr};
                ok = (worker ? posix_spawn(&pid, worker, &fa, &at, argv, environ) : posix_spawnp(&pid, argv[0], &fa, &at, argv, environ)) == 0; }
            posix_spawnattr_destroy(&at); }
        posix_spawn_file_actions_destroy(&fa); }
    close(fd);
    if (!ok) { munmap(m, total); return ACEAPEX_GPU_E_WORKER; }
    const uint64_t t0 = ax_now_ms(); int ws = 0, exited = 0, gone = 0;
    for (;;) {
        const pid_t r = waitpid(pid, &ws, WNOHANG);
        if (r == pid) { exited = 1; break; }
        if (r < 0 && errno == ECHILD) { gone = 1; break; }   // SIGCHLD ignored by the caller: reaped elsewhere, no exit code
#ifndef AX_ISO_NO_TIMEOUT
        if (ax_now_ms() - t0 >= timeout_ms) break;
#endif
        struct timespec d = {0, 500000}; nanosleep(&d, nullptr); }
    if (!exited && !gone) {   // past the deadline: end the worker's process group, reap it
        kill(-pid, SIGKILL); kill(pid, SIGKILL); while (waitpid(pid, &ws, 0) < 0 && errno == EINTR) {}
        munmap(m, total); return ACEAPEX_GPU_E_TIMEOUT; }
    memcpy(&h, m, sizeof h);   // one copy: the checks and the copy below use the same values
    int64_t ret;
#ifdef AX_ISO_TRUST
    { const uint64_t n = h.out_bytes <= out_cap ? h.out_bytes : out_cap; if (n) memcpy(h_out, m + AGW_HDR + in_bytes, n); *h_status = 0; munmap(m, total); return (int64_t)n; }
#endif
    if ((exited && !(WIFEXITED(ws) && WEXITSTATUS(ws) == 0)) || h.done != AGW_DONE || h.magic != AGW_MAGIC) ret = ACEAPEX_GPU_E_WORKER;
    else if (h.rc != ACEAPEX_GPU_OK) ret = h.rc < 0 && h.rc >= -9 ? h.rc : ACEAPEX_GPU_E_WORKER;
    else if (h.status != 0) { *h_status = h.status; ret = ACEAPEX_GPU_E_STATUS; }
    else if (h.out_bytes > out_cap) ret = ACEAPEX_GPU_E_WORKER;
    else { if (h.out_bytes) memcpy(h_out, m + AGW_HDR + in_bytes, (size_t)h.out_bytes); ret = (int64_t)h.out_bytes; }
    munmap(m, total); return ret;
}
#else
extern "C" int64_t aceapex_gpu_decompress_isolated(const char*, const void*, size_t, void*, size_t, uint64_t, unsigned, uint32_t, int* h_status) {
    if (h_status) *h_status = 0; return ACEAPEX_GPU_E_WORKER; }
#endif
