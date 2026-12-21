# XXHGPU-1 — research prototype: the integrity check of a GPU decode without one serial chain

Research code, in no release and not built by `make`. Published on this branch (no PR) so that the measurement can be repeated
on other GPUs. Nothing here changes the format or the library.

The question: the ACEPX2 header carries one XXH3-64 of the whole original, which is one serial chain. Two layouts that can be
checked in parallel on the device, both measured by the driver on the decoded output in VRAM:

- **A** — a table of the eight XXH3 accumulator states every STEP bytes: every segment runs from its stored state and must
  reach the next one; the last adds the tail and must give the header's XXH3.
- **B** — an XXH3-64 of every output block (8 bytes per block).

Files:
- `xxhgpu.cu` — the driver: the library's verified decode by phase (`aceapex_gpu_debug_phase_hook`), the decode with and
  without the library's check, layouts A and B (check alone, and decode + check on one stream), negative controls (a changed
  output byte in the first, middle and last block; a changed stored state / digest — each must be refused), nvCOMP zstd on the
  same input beside it. Usage: `xxhgpu <archive> <original> <R>` (R = repetitions, the median is printed).
- `xxhcpu.cpp` — the CPU price of the same two layouts with xxHash's own kernels. Usage: `xxhcpu <file> <threads>`.
- `colab_xxhgpu.py` — the whole run on one GPU machine: nvCOMP from pip, this repository's `dev`, chr1 (hg38, UCSC) and
  silesia.tar, archives at level 12 with and without `--ra-gpu`, two rounds.

Build (CUDA 12, nvCOMP 5.x; `$INC` / `$LIBDIR` / `$SONAME` — where pip put nvCOMP, see `colab_xxhgpu.py`):

    nvcc -std=c++17 -O3 -arch=native -Isrc -o xxhgpu research/xxhgpu/xxhgpu.cu src/aceapex_gpu_lib.cu src/aceapex_gpu_abi.cpp \
         src/aceapex_gpu_isolate.cpp -DACEAPEX_GPU_NVCOMP -I$INC -L$LIBDIR -l:$SONAME -lzstd -Xlinker -rpath=$LIBDIR
    g++ -std=c++17 -O3 -march=native -Isrc -o xxhcpu research/xxhgpu/xxhcpu.cpp -lpthread

Inputs of the first run: `chr1.fa` (hg38, 253 935 557 B) and `silesia.tar` (211 947 520 B, sha256 a667bac8…).
