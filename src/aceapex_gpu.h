/* aceapex_gpu.h - GPU decoder of ACEPX2 archives, C ABI (gate 5; docs/GPU_API.md).
 *
 * Two phases, as batched GPU codecs do:
 *   1. on the host, once per archive: aceapex_gpu_plan_create parses the header and every chunk table of a
 *      host copy of the archive, checks the framing and uploads its job tables to the device (the only
 *      allocation and the only copy this library makes on its own).
 *   2. on a stream, as often as needed: aceapex_gpu_decompress_async / _range_async launch the decode of a
 *      device copy of the same archive. They allocate nothing, copy nothing from the host and never
 *      synchronize; the caller provides the temp buffer. The result is valid when the stream reaches it.
 *
 * Fail-closed: framing errors are found by plan_create (NULL, see aceapex_gpu_last_error). Content errors
 * found on the device - a rANS piece, an open DNA pack, a zstd frame or a block whose tokens do not decode
 * to its size - are reported in *d_status (device memory, one int, written at the end of the call; 0 =
 * success, else a bitmask of ACEAPEX_GPU_STATUS_*). A decode never reads or writes outside the buffers it
 * was given. Bytes stored raw inside the archive (literal runs, raw pieces, zstd raw blocks) carry no check
 * of their own, and nvCOMP does not check zstd frame checksums: only the archive's XXH3 of the whole original
 * catches them. Since 2.4 (2.10) a full decode computes it on the device by default (ACEAPEX_GPU_STATUS_HASH);
 * flag ACEAPEX_GPU_NO_VERIFY turns it off. A range decode and a plan of blocks cannot check it (the hash covers
 * the whole original).
 *
 * Buffers: d_in = the archive bytes (in_bytes, any alignment); d_temp = aceapex_gpu_temp_bytes() bytes
 * (range: aceapex_gpu_range_temp_bytes()), 256-byte aligned (cudaMalloc is); d_out = the original
 * (aceapex_gpu_output_bytes()) or the range (length bytes). One temp buffer per call in flight.
 * A plan is read-only after creation: several streams may use it at once, each with its own temp.
 * Archives of every profile; zstd frames (the default and rANS-token profiles) need the library built
 * with nvCOMP (-DACEAPEX_GPU_NVCOMP), the open profile (AX_PROFILE=open) needs nothing but CUDA.
 *
 * Untrusted archives: nvCOMP 5.3 does not finish on some corrupt zstd frames (verify/repro/README.md); a kernel
 * that never returns cannot be stopped from its own process - cudaDeviceReset blocks too (GPUSAFE-1). Three ways:
 *   - aceapex_gpu_decompress_isolated (2.4): the decode runs in a worker process (aceapex-gpu-worker) that is
 *     killed at the deadline; the caller never waits longer than timeout_ms and never touches the device.
 *   - aceapex_gpu_decompress_sync (2.4): in this process, waits at most timeout_ms; on ACEAPEX_GPU_E_TIMEOUT a kernel
 *     may still run, the device of this process is poisoned - every later call returns ACEAPEX_GPU_E_POISONED -
 *     and the process should end (its exit frees the device).
 *   - plan_create with ACEAPEX_GPU_VALIDATE_ZSTD: every zstd frame decoded with libzstd on the host first, so
 *     nvCOMP only sees frames libzstd decoded to their exact size; or the open profile (no zstd frame).
 */
#ifndef ACEAPEX_GPU_H
#define ACEAPEX_GPU_H
#include <stddef.h>
#include <stdint.h>
#if defined(__has_include)
#if __has_include(<cuda_runtime_api.h>)
#include <cuda_runtime_api.h>   /* cudaStream_t */
#else
typedef struct CUstream_st* cudaStream_t;   /* the CUDA definition: the header compiles without the toolkit */
#endif
#else
#include <cuda_runtime_api.h>
#endif
#ifdef __cplusplus
extern "C" {
#endif

/* version of this API (docs/GPU_API.md "Stability"): major*10000 + minor*100 + patch; aceapex_gpu_version() returns
   the value the library was built with. Shared library: libaceapex_gpu.so.1 (SONAME; `make gpu-lib`). */
#define ACEAPEX_GPU_API_VERSION_MAJOR 2
#define ACEAPEX_GPU_API_VERSION_MINOR 4
#define ACEAPEX_GPU_API_VERSION_PATCH 0
#define ACEAPEX_GPU_API_VERSION (ACEAPEX_GPU_API_VERSION_MAJOR * 10000 + ACEAPEX_GPU_API_VERSION_MINOR * 100 + ACEAPEX_GPU_API_VERSION_PATCH)

typedef struct aceapex_gpu_plan aceapex_gpu_plan;

/* return codes of the host calls (and aceapex_gpu_last_error after a NULL plan) */
#define ACEAPEX_GPU_OK          0
#define ACEAPEX_GPU_E_ARGS     -1   /* null pointer, temp not 256-aligned, empty or out-of-range region */
#define ACEAPEX_GPU_E_ARCHIVE  -2   /* header, block table or chunk framing invalid */
#define ACEAPEX_GPU_E_NVCOMP   -3   /* the archive has zstd frames and the library was built without nvCOMP */
#define ACEAPEX_GPU_E_CUDA     -4   /* a CUDA call failed (allocation or launch) */
#define ACEAPEX_GPU_E_RANGE    -5   /* region reads need block slices laid out back to back (every encoder writes them so) */
#define ACEAPEX_GPU_E_TIMEOUT  -6   /* 2.4: the decode did not finish within timeout_ms (sync: this process is now poisoned) */
#define ACEAPEX_GPU_E_POISONED -7   /* 2.4: an earlier sync call of this process timed out; a kernel may still run - every
                                       call is refused, end the process */
#define ACEAPEX_GPU_E_WORKER   -8   /* 2.4 isolated: the worker could not start, died or broke the protocol (no output) */
#define ACEAPEX_GPU_E_STATUS   -9   /* 2.4 sync/isolated: the decode reported a content error, bits in *h_status (no output) */

/* *d_status after a decode: 0 or a bitmask */
#define ACEAPEX_GPU_STATUS_PIECE   1   /* a rANS token chunk or piece failed its checks (spec 3.1.1) */
#define ACEAPEX_GPU_STATUS_OPEN    2   /* an open DNA pack failed its checks (spec 3.4) */
#define ACEAPEX_GPU_STATUS_ZSTD    4   /* a zstd frame failed or decoded to another size */
#define ACEAPEX_GPU_STATUS_MATCH   8   /* a block's tokens did not decode to exactly its size */
#define ACEAPEX_GPU_STATUS_HASH   16   /* ACEAPEX_GPU_VERIFY_XXH3: XXH3_64bits of the output != the archive header */
#define ACEAPEX_GPU_STATUS_LIMIT  32   /* a kernel loop hit its step limit (a broken invariant: stopped, output invalid) */
#define ACEAPEX_GPU_STATUS_RANGE  64   /* 2.3 windows batch: a window reaches past the end of the original (not written) */

/* flags of aceapex_gpu_plan_create (uint64_t); a bit outside ACEAPEX_GPU_PLAN_FLAGS: NULL, ACEAPEX_GPU_E_ARGS */
#define ACEAPEX_GPU_VALIDATE_ZSTD  UINT64_C(1)   /* decode every zstd frame with libzstd on the host (all hardware threads);
                                                    one that fails or has another size: NULL, ACEAPEX_GPU_E_ARCHIVE */
#define ACEAPEX_GPU_PLAN_FLAGS     (ACEAPEX_GPU_VALIDATE_ZSTD)

/* flags of aceapex_gpu_decompress_async / _sync / _isolated; a bit outside ACEAPEX_GPU_DECODE_FLAGS, or both bits:
   ACEAPEX_GPU_E_ARGS. Since 2.4 flags = 0 hashes the whole output on the device and compares it with the header (a plan
   of blocks: no hash, it covers the whole original). */
#define ACEAPEX_GPU_VERIFY_XXH3    1u  /* the default since 2.4, kept for callers of 2.3; on a plan of blocks: E_ARGS */
#define ACEAPEX_GPU_NO_VERIFY      2u  /* 2.4: no XXH3 of the output (a corrupt archive can then decode to wrong bytes) */
#define ACEAPEX_GPU_DECODE_FLAGS   (ACEAPEX_GPU_VERIFY_XXH3 | ACEAPEX_GPU_NO_VERIFY)

unsigned aceapex_gpu_version(void);                          /* ACEAPEX_GPU_API_VERSION of the built library */
aceapex_gpu_plan* aceapex_gpu_plan_create(const void* h_archive, size_t in_bytes, uint64_t flags);
/* 2.3: a plan of blocks [b0, b1) only - for outputs larger than the device, decoded batch by batch (scripts/gpu_stream.cu).
   Its decode writes the window of those blocks (aceapex_gpu_output_bytes = the window) into d_out, needs a temp sized
   for those blocks' chunks only (aceapex_gpu_temp_bytes), and reads the archive bytes [in_lo, in_hi) given by
   aceapex_gpu_plan_input_window: pass d_in = (the whole archive on the device) + in_lo, or upload just that slice.
   ACEAPEX_GPU_VERIFY_XXH3 and the range call are refused on such a plan (E_ARGS): the hash covers the whole original. */
aceapex_gpu_plan* aceapex_gpu_plan_create_blocks(const void* h_archive, size_t in_bytes, uint32_t b0, uint32_t b1, uint64_t flags);
int     aceapex_gpu_plan_input_window(const aceapex_gpu_plan* plan, uint64_t* in_lo, uint64_t* in_hi);   /* whole plan: 0, in_bytes */
int     aceapex_gpu_last_error(void);                        /* of the last plan_create on this thread */
size_t  aceapex_gpu_temp_bytes(const aceapex_gpu_plan* plan);
size_t  aceapex_gpu_range_temp_bytes(const aceapex_gpu_plan* plan, uint64_t max_length);
size_t  aceapex_gpu_output_bytes(const aceapex_gpu_plan* plan);

int aceapex_gpu_decompress_async(const aceapex_gpu_plan* plan, const void* d_in,
                                 void* d_out, void* d_temp, int* d_status, unsigned flags, cudaStream_t stream);

/* BLOCKSUM-1 (after 2.13; docs/FORMAT_ACEPX2.md 5.1), archives with a block digest trailer (--ra, --ra-gpu): with flags = 0 the XXH3-64 of every
   output block is checked against the trailer instead of the header's XXH3 of the whole output, which is one serial chain; a difference is
   ACEAPEX_GPU_STATUS_HASH as before. ACEAPEX_GPU_VERIFY_XXH3 still checks the header's hash, ACEAPEX_GPU_NO_VERIFY nothing. The range call, the
   windows batch and a plan of blocks check the digests of the blocks they decode (without a trailer they check the structure only, as
   before). A damaged trailer: the whole decode uses the header's hash; the range and windows calls and plan_create_blocks return
   ACEAPEX_GPU_E_ARCHIVE. */

/* bytes [offset, offset+length) of the original into d_out (length bytes): only the blocks covering the
   range and, in each stream, only the chunks those blocks use are decoded */
int aceapex_gpu_decompress_range_async(const aceapex_gpu_plan* plan, const void* d_in,
                                       uint64_t offset, uint64_t length,
                                       void* d_out, void* d_temp, int* d_status, cudaStream_t stream);

/* 2.3, windows batch (training data loaders): n windows of window_len bytes of the original at the offsets in
   d_offsets (device memory, n x uint64) into d_out (n x window_len bytes, window i at i x window_len) - one call, the
   selection on the device: the blocks the windows cover are marked, the chunks of those blocks picked, only those jobs
   and blocks decoded (one slot per block), the windows gathered. No host work beyond the launches, no host copy, no
   synchronization; offsets may change between calls without a new plan. d_temp: aceapex_gpu_windows_temp_bytes(plan,
   n, window_len) bytes (>= the plan's temp). Archives of the open profile (no zstd frame); else ACEAPEX_GPU_E_ARGS.
   A window past the end is not written and sets ACEAPEX_GPU_STATUS_RANGE. */
size_t aceapex_gpu_windows_temp_bytes(const aceapex_gpu_plan* plan, uint64_t max_windows, uint32_t window_len);
int aceapex_gpu_decompress_windows_async(const aceapex_gpu_plan* plan, const void* d_in, const uint64_t* d_offsets,
                                         uint32_t n, uint32_t window_len, void* d_out, void* d_temp, int* d_status, cudaStream_t stream);

void aceapex_gpu_plan_destroy(aceapex_gpu_plan* plan);

/* 2.4: decompress_async, then wait at most timeout_ms (> 0) for the stream; on success *h_status = *d_status and the
   return is ACEAPEX_GPU_OK (a content error: ACEAPEX_GPU_E_STATUS). ACEAPEX_GPU_E_TIMEOUT: the decode is still running -
   this process is poisoned (aceapex_gpu_device_poisoned() = 1, every call ACEAPEX_GPU_E_POISONED); end it. */
int aceapex_gpu_decompress_sync(const aceapex_gpu_plan* plan, const void* d_in, void* d_out, void* d_temp, int* d_status,
                                unsigned flags, cudaStream_t stream, uint32_t timeout_ms, int* h_status);
int aceapex_gpu_device_poisoned(void);

/* 2.4, untrusted archives: the whole decode (plan, upload, decode with flags, download) in a worker process -
   `worker` = path of aceapex-gpu-worker (NULL: found on PATH) - killed at timeout_ms (> 0). Host buffers in and out;
   the output (out_cap >= the original) is written only on success. Returns the original's size, or ACEAPEX_GPU_E_*:
   TIMEOUT (worker killed), WORKER, STATUS (*h_status = the bits), or the worker's plan/decode error. This process never
   touches the device. Linux; elsewhere ACEAPEX_GPU_E_WORKER. */
int64_t aceapex_gpu_decompress_isolated(const char* worker, const void* h_archive, size_t in_bytes, void* h_out, size_t out_cap,
                                        uint64_t plan_flags, unsigned flags, uint32_t timeout_ms, int* h_status);

#ifdef __cplusplus
}
#endif
#endif
