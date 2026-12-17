// aceapex_gpu_worker.cu - aceapex-gpu-worker: the process side of aceapex_gpu_decompress_isolated (GPUSAFE-2, 2.10).
// Started by the parent with the shared memory file as descriptor 3 (src/aceapex_gpu_ipc.h): plan, upload, decode with the
// requested flags (the XXH3 check by default), wait at most timeout_ms, download, result fields, `done` last, exit 0. If
// the decode does not finish the parent kills this process at its deadline; its exit frees the device.
// Build: make gpu-worker [NVCOMP=<dir>]  (links libaceapex_gpu.so.1)
#include "aceapex_gpu.h"
#include "aceapex_gpu_ipc.h"
#include <cuda_runtime.h>
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

static void finish(agw_header* h, int rc, int status, uint64_t out_bytes) {
    h->rc = rc; h->status = status; h->out_bytes = out_bytes; __sync_synchronize(); h->done = AGW_DONE; __sync_synchronize();
    _exit(0);   // no destructors: a CUDA context with a running kernel is not waited for here
}
int main() {
    struct stat st; if (fstat(AGW_FD, &st) != 0 || (uint64_t)st.st_size < AGW_HDR) return 3;
    uint8_t* m = (uint8_t*)mmap(nullptr, (size_t)st.st_size, PROT_READ | PROT_WRITE, MAP_SHARED, AGW_FD, 0);
    if (m == MAP_FAILED) return 3;
    agw_header* h = (agw_header*)m;
    if (h->magic != AGW_MAGIC || h->version != 1 || h->in_bytes > (uint64_t)st.st_size - AGW_HDR ||
        h->out_cap > (uint64_t)st.st_size - AGW_HDR - h->in_bytes) return 3;
    const uint8_t* in = m + AGW_HDR; uint8_t* out = m + AGW_HDR + h->in_bytes;
    aceapex_gpu_plan* p = aceapex_gpu_plan_create(in, (size_t)h->in_bytes, h->plan_flags);
    if (!p) finish(h, aceapex_gpu_last_error(), 0, 0);
    const size_t n = aceapex_gpu_output_bytes(p), tb = aceapex_gpu_temp_bytes(p);
    if (n > h->out_cap) finish(h, ACEAPEX_GPU_E_ARGS, 0, 0);
    void *d_in = nullptr, *d_out = nullptr, *d_temp = nullptr; int* d_st = nullptr;
    if (cudaMalloc(&d_in, h->in_bytes ? h->in_bytes : 1) || cudaMalloc(&d_out, n ? n : 1) || cudaMalloc(&d_temp, tb > 256 ? tb : 256) ||
        cudaMalloc(&d_st, sizeof(int)) || cudaMemcpy(d_in, in, (size_t)h->in_bytes, cudaMemcpyHostToDevice) || cudaMemset(d_st, 0, sizeof(int)))
        finish(h, ACEAPEX_GPU_E_CUDA, 0, 0);
    int status = 0;
    const int rc = aceapex_gpu_decompress_sync(p, d_in, d_out, d_temp, d_st, h->decode_flags, 0, h->timeout_ms, &status);
    if (rc != ACEAPEX_GPU_OK) finish(h, rc, status, 0);
    if (n && cudaMemcpy(out, d_out, n, cudaMemcpyDeviceToHost) != cudaSuccess) finish(h, ACEAPEX_GPU_E_CUDA, 0, 0);
    finish(h, ACEAPEX_GPU_OK, 0, n);
    return 0;
}
