// rbench.cpp - DENSEL-PATH-1 on the robot's machines: one DENSE-L point, TurboBench-like timing (one thread, whole file in memory, 1 encode,
// R decodes, best and median). Every decode is compared with the input. rbench <file> <decodes> [key=value ...] (keys of axdo::Q; stock=1: the product's encoder)
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include "optenc.h"
static double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
int main(int c, char** v) { if (c < 3) return 2; FILE* f = fopen(v[1], "rb"); if (!f) return 3; fseek(f, 0, SEEK_END); const size_t n = (size_t)ftell(f); rewind(f); std::vector<uint8_t> in(n), out(n); if (fread(in.data(), 1, n, f) != n) return 3; fclose(f);
  axdo::Q o; int stock = 0; std::string tag; for (int i = 3; i < c; i++) { std::string a = v[i]; tag += a + " "; const size_t q = a.find('='); const std::string k = a.substr(0, q); const int x = atoi(a.c_str() + q + 1);
    if (k == "raw") axdf::RAWT = x; else if (k == "sa") o.sa = x; else if (k == "w1") o.w1 = x; else if (k == "w2") o.w2 = x; else if (k == "b1") o.b1 = x; else if (k == "b2") o.b2 = x; else if (k == "tp") o.tp = x; else if (k == "eb") o.eb = x; else if (k == "tkp") o.tkp = x; else if (k == "lb") o.lb = x; else if (k == "hs") o.hs = x; else if (k == "nice") o.nice = x; else if (k == "stock") stock = x; else return 2; }
  const size_t F = axdl::FRAME_MAX, nf = (n + F - 1) / F; std::vector<std::vector<uint8_t>> fr(nf); axdf::Tabs T; uint64_t sm = 0; const double t0 = now(); size_t z = 76;
  for (size_t i = 0; i < nf; i++) { uint64_t nd = 0; const uint32_t k = (uint32_t)std::min(F, n - i * F); if (!(stock ? axdl::encode_frame(in.data() + i * F, k, fr[i], nd) : axdo::encode_opt(in.data() + i * F, k, fr[i], nd, o, T))) return 4; sm = std::max(sm, nd); z += fr[i].size() + 8; }
  const double C = n / (now() - t0) / 1e6; std::vector<double> d; bool ok = true; std::vector<uint8_t> w;
  for (int r = 0; r < atoi(v[2]); r++) { out[n / 2] ^= 1; const double t = now(); for (size_t i = 0; i < nf; i++) if (axdl::decode_frame(fr[i].data(), fr[i].size(), out.data() + i * F, std::min(F, n - i * F), sm, &w)) ok = false; d.push_back(n / (now() - t) / 1e6); if (memcmp(in.data(), out.data(), n)) ok = false; }
  std::sort(d.begin(), d.end()); uint64_t h = 1469598103934665603ull; for (auto& x : fr) for (uint8_t b : x) h = (h ^ b) * 1099511628211ull;
  printf("DL %s| %zu %.4f %% C %.2f D best %.1f median %.1f fnv %016llx %s\n", tag.c_str(), z, 100. * z / n, C, d.back(), d[d.size() / 2], (unsigned long long)h, ok ? "ok" : "FAIL"); return ok ? 0 : 1; }
