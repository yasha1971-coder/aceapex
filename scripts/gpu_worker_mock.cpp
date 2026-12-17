// gpu_worker_mock.cpp - a stand-in for aceapex-gpu-worker (claim head_gpu_isolate, GPUSAFE-2): the same protocol
// (src/aceapex_gpu_ipc.h), the decode on the CPU (aceapex_decompress), the behaviour chosen by AX_MOCK:
//   ok       decode, report success
//   slow     300 ms, then as ok
//   hang     never finishes (the parent must kill it)
//   hang2    starts a child that never finishes, writes its pid to the file AX_MOCK_PIDFILE, then hangs (the parent must kill both)
//   hang3s   finishes as ok after 3 s (control AX_ISO_NO_TIMEOUT: the call waits that long)
//   crash    abort() before `done`
//   status   writes WRONG bytes, reports status 16 (HASH) - the parent must not copy them
//   overflow reports out_bytes = out_cap + 1
//   nodone   writes the output, exits 0 without `done`
//   exit1    writes everything, exits 1
//   rc       reports rc = ACEAPEX_GPU_E_ARCHIVE
#include "aceapex.h"
#include "aceapex_gpu.h"
#include "aceapex_gpu_ipc.h"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
static void done(agw_header* h, int rc, int st, uint64_t n) { h->rc = rc; h->status = st; h->out_bytes = n; __sync_synchronize(); h->done = AGW_DONE; }
int main() {
    struct stat s; if (fstat(AGW_FD, &s) != 0) return 3;
    uint8_t* m = (uint8_t*)mmap(nullptr, (size_t)s.st_size, PROT_READ | PROT_WRITE, MAP_SHARED, AGW_FD, 0); if (m == MAP_FAILED) return 3;
    agw_header* h = (agw_header*)m; if (h->magic != AGW_MAGIC) return 3;
    const char* md = getenv("AX_MOCK"); const char* mode = md ? md : "ok";
    uint8_t* out = m + AGW_HDR + h->in_bytes;
    if (!strcmp(mode, "hang")) for (;;) pause();
    if (!strcmp(mode, "hang2")) { const pid_t c = fork(); if (c == 0) { for (;;) pause(); } const char* pf = getenv("AX_MOCK_PIDFILE"); if (pf) { FILE* f = fopen(pf, "w"); if (f) { fprintf(f, "%d\n", (int)c); fclose(f); } } for (;;) pause(); }
    if (!strcmp(mode, "crash")) abort();
    if (!strcmp(mode, "slow")) usleep(300000);
    if (!strcmp(mode, "hang3s")) sleep(3);
    const int64_t r = aceapex_decompress(m + AGW_HDR, (size_t)h->in_bytes, out, (size_t)h->out_cap);
    if (r < 0) { done(h, ACEAPEX_GPU_E_ARCHIVE, 0, 0); return 0; }
    if (!strcmp(mode, "status")) { for (int64_t i = 0; i < r; i++) out[i] ^= 0x5a; done(h, ACEAPEX_GPU_OK, ACEAPEX_GPU_STATUS_HASH, (uint64_t)r); return 0; }
    if (!strcmp(mode, "overflow")) { done(h, ACEAPEX_GPU_OK, 0, h->out_cap + 1); return 0; }
    if (!strcmp(mode, "nodone")) return 0;
    if (!strcmp(mode, "rc")) { done(h, ACEAPEX_GPU_E_ARCHIVE, 0, 0); return 0; }
    done(h, ACEAPEX_GPU_OK, 0, (uint64_t)r);
    return !strcmp(mode, "exit1") ? 1 : 0;
}
