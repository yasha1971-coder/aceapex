CC ?= gcc
CXX ?= g++
# MARCH: the target CPU of every object (default native). The clang CI job sets MARCH=x86-64-v3 (CLANG-MARCH-1, 19.12): clang 18
# with -march=native fails on some GitHub runner CPUs ("always_inline function '_mm256_setzero_si256' requires target feature
# 'evex512'", from immintrin.h via src/ax_xxh_dispatch.h). Archive bytes do not depend on it (scripts/clang_gcc_bytes.sh).
MARCH ?= native
CXXFLAGS = -std=c++17 -O3 -march=$(MARCH) -funroll-loops -DACEAPEX_CLI
LD = $(CXX)
PKG_CONFIG ?= pkg-config
ZSTD_CFLAGS := $(shell $(PKG_CONFIG) --cflags libzstd 2>/dev/null)
ZSTD_LIBS := $(shell $(PKG_CONFIG) --libs libzstd 2>/dev/null)

ifeq ($(strip $(ZSTD_LIBS)),)
ZSTD_LIBS := -lzstd
endif

# ZSTD_SRC=<zstd source tree, e.g. zstd-1.5.6>: zstd built from that tree and linked statically into the CLI instead of
# the system libzstd (Ubuntu 22.04 ships 1.4.8; 1.5.x decodes the default profile faster: asm Huffman, BMI2 -
# ace-core chr1 1 thread 0.184 -> 0.154 s). The bytes of zstd-profile archives follow the zstd version (pins per version).
.DEFAULT_GOAL := all
ifneq ($(strip $(ZSTD_SRC)),)
ZSTD_CFLAGS := -I$(ZSTD_SRC)/lib
ZSTD_LIBS := build/zstd/libzstd.a
ZSTD_DEP := build/zstd/libzstd.a
endif
build/zstd/libzstd.a:
	mkdir -p build/zstd
	for f in $(ZSTD_SRC)/lib/common/*.c $(ZSTD_SRC)/lib/compress/*.c $(ZSTD_SRC)/lib/decompress/*.c $(ZSTD_SRC)/lib/decompress/*.S; do \
	  [ -f "$$f" ] && $(CC) -O3 -march=$(MARCH) -I$(ZSTD_SRC)/lib -I$(ZSTD_SRC)/lib/common -c -o build/zstd/$$(basename $$f).o $$f || exit 1; done
	ar rcs $@ build/zstd/*.o

PROG = aceapex
# The CLI is the library plus main(): one translation unit, one copy of the codec.
SRCS = src/aceapex_api.cpp
OBJS := $(SRCS:.cpp=.o)

# BWT profile (2.8.0, docs/FORMAT_BWT.md): the block codec src/bwt (separate units) and libsais (third_party, Apache-2.0).
# AX_BWT=0 builds the library without it (-DAX_NO_BWT: levels 10, 22 and 27 and header versions 5, 7 and 9 refused). A build of
# src/aceapex_api.cpp alone with -Isrc (TurboBench) compiles the codec into that unit (src/ax_bwt_cfg.h, AX_BWT_EMBED).
AX_BWT ?= 1
ifneq ($(AX_BWT),1)
CXXFLAGS += -DAX_NO_BWT
endif
ifeq ($(AX_BWT),1)
BWT_SRCS = src/bwt/archive_h23.cpp src/bwt/entropy_qf.cpp src/bwt/entropy_v3.cpp src/bwt/library_bwt.cpp src/bwt/preprocess.cpp
BWT_OBJS = $(BWT_SRCS:.cpp=.o) third_party/libsais/src/libsais.o
CXXFLAGS += -DAX_BWT -Ithird_party/libsais/include
endif
third_party/libsais/src/libsais.o: third_party/libsais/src/libsais.c third_party/libsais/include/libsais.h
	$(CC) -O3 -march=$(MARCH) -Ithird_party/libsais/include -c -o $@ $<
# src/bwt at -O2 without -funroll-loops (BWT-1 B4, 07.12): with the CLI's -O3 -funroll-loops the QFCdf decoder lost ~2.6 % D
# (HOLD-2 D/bsc 0e0 0.964 -> 0.989 at -O2 -march=native; yasha-context ACEAPEX/bwt1/B4_DIAG.log, B4_FIX.log). Same output bytes.
BWT_CXXFLAGS = -std=c++17 -O2 -march=$(MARCH) -Ithird_party/libsais/include
$(BWT_SRCS:.cpp=.o): %.o: %.cpp src/bwt/archive_h23.hpp src/bwt/entropy_qf.hpp src/bwt/entropy_v3.hpp src/bwt/library_bwt.hpp src/bwt/preprocess.hpp src/bwt/bwt_compat.hpp src/bwt/bwt_sse_emul.hpp
	$(CXX) $(BWT_CXXFLAGS) -c -o $@ $<

%.o: %.cpp
	$(CXX) $(CXXFLAGS) $(ZSTD_CFLAGS) -Isrc -c -o $@ $<

all: $(PROG)

$(PROG): $(OBJS) $(BWT_OBJS) $(ZSTD_DEP)
	$(LD) -o $@ $(OBJS) $(BWT_OBJS) -lpthread $(ZSTD_LIBS)

clean:
	rm -rf $(OBJS) $(BWT_OBJS) $(PROG) axdec libaceapex_decode.so libaceapex_gpu.so.1 libaceapex_gpu.so aceapex-gpu-worker build/zstd

# aceapex_api.cpp #includes aceapex_main.cpp; make must see that edge.
src/aceapex_api.o: src/aceapex_main.cpp src/aceapex.h src/ax_bwt_cfg.h src/ax_align.h src/ax_fast.h src/ax_rv_copy.h src/ax_fast_rv.h src/ax_block_dec.h src/ax_fast_enc.h src/ax_fast_glue.h src/ax_fast_wide.h src/ax_zframe.h src/lit_fse.cpp src/ax_cm.h src/ax_cm_model.h src/ax_cm_model_v2.h src/ax_cm_model_v3.h src/ax_cm_contract_r66.inc src/ax_bwt.h src/ax_cld2.h src/ax_dense.h src/dense/dense_enc.h src/dense/dense_codec.h src/bwt/archive_h23.hpp

# Standalone C99 decoder (no C++, no threads): CLI and a shared library for bindings.
axdec: c/axdec.c c/aceapex_decode.c c/aceapex_decode.h c/ax_rans.h c/ax_lit_open.h c/ax_env.h c/ax_fast.h
	$(CC) -std=c99 -O2 -Wall -DACEAPEX_ENV_TUNING -Ic $(ZSTD_CFLAGS) -o $@ c/axdec.c c/aceapex_decode.c $(ZSTD_LIBS)

libaceapex_decode.so: c/aceapex_decode.c c/aceapex_decode.h c/ax_rans.h c/ax_lit_open.h c/ax_env.h c/ax_fast.h
	$(CC) -std=c99 -O2 -Wall -fPIC -shared -Ic $(ZSTD_CFLAGS) -o $@ c/aceapex_decode.c $(ZSTD_LIBS)

# GPU library (C ABI src/aceapex_gpu.h), shared: libaceapex_gpu.so.1 (SONAME) + libaceapex_gpu.so -> .so.1.
# NVCOMP=<nvCOMP dir> (include/, lib64/) adds zstd frames (nvCOMP 5 + libzstd for ACEAPEX_GPU_VALIDATE_ZSTD);
# without it the library decodes the open profile only. GPU_ARCH: nvcc arch flags (default sm_75 code + PTX).
NVCC ?= nvcc
GPU_ARCH ?= -gencode arch=compute_75,code=sm_75 -gencode arch=compute_75,code=compute_75
GPU_NV := $(if $(NVCOMP),-DACEAPEX_GPU_NVCOMP -I$(NVCOMP)/include -L$(NVCOMP)/lib64 -l:libnvcomp.so.5 -lzstd,)
gpu-lib: libaceapex_gpu.so.1

libaceapex_gpu.so.1: src/aceapex_gpu_lib.cu src/aceapex_gpu_abi.cpp src/aceapex_gpu_isolate.cpp src/aceapex_gpu_ipc.h src/aceapex_gpu.h src/aceapex_gpu_plan.h src/aceapex_gpu_kernels.cuh src/ax_vec.h src/ax_xxh3.h
	$(NVCC) -std=c++17 -O3 $(GPU_ARCH) -Isrc -shared -Xcompiler -fPIC -Xlinker -soname=libaceapex_gpu.so.1 \
		-o $@ src/aceapex_gpu_lib.cu src/aceapex_gpu_abi.cpp src/aceapex_gpu_isolate.cpp $(GPU_NV)
	ln -sf libaceapex_gpu.so.1 libaceapex_gpu.so

# 2.10 (GPUSAFE-2): the worker process of aceapex_gpu_decompress_isolated (untrusted archives), linked with the library
gpu-worker: aceapex-gpu-worker
aceapex-gpu-worker: src/aceapex_gpu_worker.cu src/aceapex_gpu_ipc.h libaceapex_gpu.so.1
	$(NVCC) -std=c++17 -O2 $(GPU_ARCH) -Isrc -o $@ src/aceapex_gpu_worker.cu -L. -laceapex_gpu -Xlinker -rpath='$$ORIGIN'

test:
	./verify.sh HEAD

# speed gate on ace-core against results/baseline_ace-core.tsv (> 5 % slower: fail); see scripts/perf_gate.sh
perf-gate:
	bash scripts/perf_gate.sh
