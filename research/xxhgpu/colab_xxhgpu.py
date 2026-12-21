# colab_xxhgpu.py - ACEAPEX-XXHGPU-1 on a Colab GPU (session created by `colab new`, files uploaded by `colab upload`:
# /content/xg/xxhgpu.cu and /content/xg/silesia.tar). dev of aceapex (GPU library, CLI), nvCOMP from pip, chr1 from UCSC.
import subprocess, os, glob, sys, time, site
def sh(c, t=4000, timeout=1500):
    t0=time.time()
    try: r=subprocess.run(c, shell=True, capture_output=True, text=True, timeout=timeout); out=r.stdout+r.stderr
    except subprocess.TimeoutExpired: out="OUTER-TIMEOUT"
    print("$", c[:170], "(%.1f s)" % (time.time()-t0)); print(out[-t:], flush=True); return out
W="/content/xg"; os.makedirs(W, exist_ok=True); os.chdir(W)
sh("nvidia-smi --query-gpu=name,driver_version,memory.total --format=csv,noheader; nvcc --version | tail -1; nproc; ls -la xxhgpu.cu silesia.tar; sha256sum silesia.tar | cut -c1-16")
sh("pip install -q nvidia-nvcomp-cu12==5.3.0.16 2>&1 | tail -1; (dpkg -s libzstd-dev >/dev/null 2>&1 || apt-get -qq install -y libzstd-dev >/dev/null 2>&1); echo deps ok")
roots=site.getsitepackages()
hdr=[p for r in roots for p in glob.glob(r+"/nvidia/**/include/nvcomp/zstd.h", recursive=True)]
lib=[p for r in roots for p in glob.glob(r+"/nvidia/**/libnvcomp.so*", recursive=True)]
if not hdr or not lib: print("STOP nvcomp not found"); sys.exit(0)
inc=os.path.dirname(os.path.dirname(hdr[0])); libdir=os.path.dirname(lib[0]); so=sorted(os.path.basename(x) for x in lib); soname=([x for x in so if x.endswith(".so.5")] or so)[0]
sh("git clone -q --depth 1 -b dev https://github.com/yasha1971-coder/aceapex.git dv && git -C dv log --oneline -1 | cut -c1-60")
sh("make -C dv -j8 aceapex >/dev/null 2>&1; ls -la dv/aceapex", timeout=900)
sh("for i in 1 2 3; do curl -sSL --retry 3 -o chr1.fa.gz https://hgdownload.soe.ucsc.edu/goldenPath/hg38/chromosomes/chr1.fa.gz && break; sleep 20; done; gunzip -f chr1.fa.gz && stat -c%s chr1.fa && sha256sum chr1.fa | cut -c1-16", timeout=900)
NV=f"-DACEAPEX_GPU_NVCOMP -I{inc} -L{libdir} -l:{soname} -lzstd -Xlinker -rpath={libdir}"
sh(f"nvcc -std=c++17 -O3 -arch=native -Idv/src -o xxhgpu xxhgpu.cu dv/src/aceapex_gpu_lib.cu dv/src/aceapex_gpu_abi.cpp dv/src/aceapex_gpu_isolate.cpp {NV} 2>&1 | grep -iE 'error|fatal' | head; ls -la xxhgpu", timeout=900)
if not all(os.path.exists(x) for x in ["dv/aceapex","xxhgpu","chr1.fa","silesia.tar"]): print("STOP build or input missing"); sys.exit(0)
A=[("chr1_ragpu","chr1.fa","--ra-gpu"),("chr1_def","chr1.fa",""),("sil_ragpu","silesia.tar","--ra-gpu"),("sil_def","silesia.tar","")]
for nm,src,opt in A:
    sh(f"./dv/aceapex c --in {src} --out {nm}.aet --level 12 --threads 8 {opt} >/dev/null 2>&1; stat -c%s {nm}.aet", timeout=900)
for rnd in (1,2):
    for nm,src,opt in A:
        sh(f"./xxhgpu {nm}.aet {src} 15", timeout=900)
print("DONE", flush=True)
