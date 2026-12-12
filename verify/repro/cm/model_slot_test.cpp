// model_slot_test.cpp - the model slot of the CM profile (docs/CM-1.md 2, FORMAT_CM 5): the library carries every model it
// shipped in axc::kModels, found by the header's model_version; an unknown version is refused before anything is allocated.
//   default build:   claim head_cm_model_slot - a fresh archive (2.9.0: the encoder writes model 3) with model_version set to
//                    0, 5, 6, 255 is refused by decompress, mt, ex VERIFY, region, ranges and stream (ACEAPEX_ERR_DATA), each
//                    call allocating < 1 MiB; the original (version 3) decodes on all six; the table holds models 1, 2, 3 and 4
//   -DAX_CM_TEST_MODEL2=...: claim head_cm_model_slot_dispatch - with a stand-in model 5 in the table (model 3's functions under
//                    version 5) the same archive rewritten to version 5 decodes byte for byte through entry 5, version 6 is
//                    still refused: the reader routes by model_version and the slot takes a model by one table line
// Build: g++ -std=c++17 -O2 -DACEAPEX_ENV_TUNING -Isrc verify/repro/cm/model_slot_test.cpp -lzstd -lpthread
//        (dispatch: add -DAX_CM_TEST_MODEL2='{5, (uint8_t)axcm_v3::AXCM_HB, axcm_v3::AXCM_MODEL_BYTES, "stand-in model 5",
//         axcm_v3::axcm_m_bound, axcm_v3::axcm_decode_block, axcm_v3::axcm_encode_block}')
#include "../../../src/aceapex_api.cpp"
#include <atomic>
#include <cstdio>
#include <new>
#include <vector>
static std::atomic<size_t> g_sum{0}; static std::atomic<bool> g_track{false};
static void* acct_alloc(size_t n) { void* p = malloc(n ? n : 1); if (!p) throw std::bad_alloc(); if (g_track.load()) g_sum.fetch_add(n); return p; }
void* operator new(size_t n) { return acct_alloc(n); }
void* operator new[](size_t n) { return acct_alloc(n); }
void operator delete(void* p) noexcept { free(p); }
void operator delete[](void* p) noexcept { free(p); }
void operator delete(void* p, size_t) noexcept { free(p); }
void operator delete[](void* p, size_t) noexcept { free(p); }

struct RC { const std::vector<uint8_t>* z; }; struct WC { std::vector<uint8_t> out; };
static int64_t rdf(void* c, uint64_t off, void* buf, size_t len) { const std::vector<uint8_t>& z = *((RC*)c)->z; if (off >= z.size()) return 0; const size_t k = std::min<size_t>(len, z.size() - (size_t)off); memcpy(buf, z.data() + off, k); return (int64_t)k; }
static int wrf(void* c, const void* buf, size_t len) { WC* w = (WC*)c; w->out.insert(w->out.end(), (const uint8_t*)buf, (const uint8_t*)buf + len); return 0; }
// the six entry points: returns how many gave the original back (want_ok) or refused with ERR_DATA (want_refuse); max bytes allocated in one call
static int six(const std::vector<uint8_t>& z, const std::vector<uint8_t>& in, bool want_ok, size_t& maxsum) {
    int good = 0; const size_t n = in.size(); std::vector<uint8_t> o(n + 64);
    auto chk = [&](int64_t r, const uint8_t* got) { if (want_ok) good += r == (int64_t)n && !memcmp(got, in.data(), n); else good += r == ACEAPEX_ERR_DATA; };
    auto run = [&](auto f) { g_sum = 0; g_track = true; f(); g_track = false; maxsum = std::max(maxsum, g_sum.load()); };
    run([&] { chk(aceapex_decompress(z.data(), z.size(), o.data(), n), o.data()); });
    run([&] { chk(aceapex_decompress_mt(z.data(), z.size(), o.data(), n, 2), o.data()); });
    run([&] { chk(aceapex_decompress_ex(z.data(), z.size(), o.data(), n, 2, ACEAPEX_VERIFY_XXH3), o.data()); });
    run([&] { chk(aceapex_decompress_region(z.data(), z.size(), o.data(), n, 0, n), o.data()); });
    run([&] { aceapex_range_t g = {0, n, o.data(), 0}; const int64_t t = aceapex_decompress_ranges(z.data(), z.size(), &g, 1, 1);
              chk(t < 0 ? t : t == 1 ? g.written : ACEAPEX_ERR_DATA, o.data()); });
    run([&] { RC rc{&z}; WC wc; const int64_t r = aceapex_decompress_stream(rdf, &rc, wrf, &wc, 2, ACEAPEX_STREAM_VERIFY); chk(r, wc.out.data()); });
    return good;
}
int main() {
    std::vector<uint8_t> in(60000); for (size_t i = 0; i < in.size(); i++) in[i] = (uint8_t)("the model slot of the archive\n"[i % 30]);
    std::vector<uint8_t> z(aceapex_compress_bound(in.size()));
    const int64_t zs = aceapex_compress(in.data(), in.size(), z.data(), z.size(), 21, 1); if (zs <= 0) { printf("model_slot\tfail\tcompress %lld\n", (long long)zs); return 1; }
    z.resize((size_t)zs); size_t ms = 0;
    const bool wrote2 = z[48] == axc::WRITE_VERSION && axc::WRITE_VERSION == 3;
    const int ok2w = six(z, in, true, ms);
#ifndef AX_CM_TEST_MODEL2
    int refused = 0, calls = 0; size_t maxsum = 0;
    for (unsigned v : {0u, 5u, 6u, 255u}) { std::vector<uint8_t> b = z; b[48] = (uint8_t)v; refused += six(b, in, false, maxsum); calls += 6; }
    const bool pass = wrote2 && ok2w == 6 && refused == calls && maxsum < (1u << 20) && axc::model_of(1) && axc::model_of(2) && axc::model_of(3) && axc::model_of(4);
    printf("head_cm_model_slot\t%s\tmodels in the table: %zu (versions:", pass ? "pass" : "fail", sizeof(axc::kModels) / sizeof(axc::kModels[0]));
    for (const axc::Model& m : axc::kModels) printf(" %u", (unsigned)m.version);
    printf("); encoder writes version %u; version 3 decodes on %d/6 entry points; versions 0, 5, 6, 255 refused on %d/%d calls, at most %zu B allocated in a refused call\n",
           (unsigned)z[48], ok2w, refused, calls, maxsum);
#else
    std::vector<uint8_t> b3 = z; b3[48] = 5; std::vector<uint8_t> b4 = z; b4[48] = 6; size_t m3 = 0, m4 = 0;   // (names kept: b3 = the stand-in's version 5, b4 = version 6)
    const int ok3 = six(b3, in, true, m3), ref4 = six(b4, in, false, m4);
    const bool pass = wrote2 && ok2w == 6 && ok3 == 6 && ref4 == 6 && axc::model_of(5) != nullptr;
    printf("head_cm_model_slot_dispatch\t%s\twith a stand-in model 5 in the table: the archive under version 5 decodes byte for byte on %d/6 entry points through entry 5 (\"%s\"), version 3 on %d/6, version 6 refused on %d/6\n",
           pass ? "pass" : "fail", ok3, axc::model_of(5) ? axc::model_of(5)->snapshot : "-", ok2w, ref4);
#endif
    return pass ? 0 : 1;
}
