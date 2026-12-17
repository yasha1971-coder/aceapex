/* aceapex_gpu_ipc.h - the shared-memory protocol between aceapex_gpu_decompress_isolated (src/aceapex_gpu_isolate.cpp,
 * the parent) and the worker process aceapex-gpu-worker (src/aceapex_gpu_worker.cu) - GPUSAFE-2 (2.10).
 *
 * The parent creates one anonymous memory file (memfd) of AGW_HDR + in_bytes + out_cap bytes, writes the header and
 * the archive, starts the worker with that file as descriptor 3 and waits at most timeout_ms. The worker maps it,
 * decodes on the GPU, writes the original after the archive and fills the result fields last, then `done` = AGW_DONE.
 * The parent trusts nothing it reads back: it copies the output only when the worker exited with code 0, `done` is
 * AGW_DONE, rc and status are 0 and out_bytes <= out_cap. A worker past the deadline is killed (SIGKILL): a hung GPU
 * kernel ends with its process, the caller's process never touches the device. */
#ifndef ACEAPEX_GPU_IPC_H
#define ACEAPEX_GPU_IPC_H
#include <stdint.h>
#define AGW_MAGIC 0x31574741u   /* "AGW1" */
#define AGW_DONE  0x454e4f44u   /* "DONE" */
#define AGW_HDR   4096u         /* header page; the archive follows, then the output */
#define AGW_FD    3             /* descriptor of the memory file in the worker */
typedef struct {
    uint32_t magic, version;            /* AGW_MAGIC, 1 */
    uint64_t in_bytes, out_cap;         /* archive bytes at AGW_HDR, output room at AGW_HDR + in_bytes */
    uint64_t plan_flags;                /* aceapex_gpu_plan_create flags */
    uint32_t decode_flags, timeout_ms;  /* aceapex_gpu_decompress_sync flags; the worker's own deadline (the parent's) */
    /* written by the worker */
    int32_t  rc, status;                /* ACEAPEX_GPU_* return code, *d_status */
    uint64_t out_bytes;                 /* bytes of the original written */
    uint32_t done, pad;                 /* AGW_DONE last */
} agw_header;
#endif
