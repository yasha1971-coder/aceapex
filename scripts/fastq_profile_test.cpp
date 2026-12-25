// fastq_profile_test.cpp - claims head_fastq_roundtrip and head_fastq_reject (FQPROF-1, header version 6,
// docs/FORMAT_FASTQ.md), on synthetic FASTQ (no corpus needed).
//  roundtrip: cases - 2 MiB of reads, one record, a record longer than the block (40 KiB read), CRLF lines, a '+' line
//             repeating the name, a missing '+' (raw from there), a final record without LF, empty sequences, a text file
//             (not FASTQ: raw blocks only), 1 byte; each through aceapex_compress_fastq -> version 6 (or the empty
//             archive), verified decode (XXH3), 300 random regions and one aceapex_decompress_ranges batch, the stream
//             decoder with its check; the default level-12 bytes are the same before and after a FASTQ call.
//  reject:    2000 one-byte flips over the whole archive of the 2 MiB case (header, table, block headers, frames) through
//             aceapex_decompress WITHOUT the XXH3 check: no flip may decode to success with other bytes (refused, or the
//             original); plus truncations. Control -DAX_FASTQ_NO_CHECKSUM (frames written without their checksum): silent
//             wrong outputs appear -> head_fastq_reject_control.
// Usage: fastq_profile_test [dir]   (dir: every case's archive and original are written there for the C99 check, head_fastq_c99)
#include "aceapex.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
typedef std::vector<unsigned char> B;
static uint32_t rnd(uint64_t& s) { s = s * 6364136223846793005ull + 1442695040888963407ull; return (uint32_t)(s >> 33); }
static void rec(std::string& o, uint64_t& s, size_t L, const char* nl = "\n", bool plus_name = false) {
    char nm[64]; snprintf(nm, sizeof nm, "SRR%u.%u length=%zu", rnd(s) % 1000, rnd(s) % 100000, L);
    o += "@"; o += nm; o += nl;
    for (size_t i = 0; i < L; i++) o += "ACGTN"[rnd(s) % (i % 97 == 0 ? 5 : 4)];
    o += nl; o += "+"; if (plus_name) o += nm; o += nl;
    for (size_t i = 0; i < L; i++) o += (char)('#' + rnd(s) % 40);
    o += nl; }
struct StrIn { const B* a; };
static int64_t rd_cb(void* c, uint64_t off, void* buf, size_t n) { const B& a = *((StrIn*)c)->a; if (off >= a.size()) return 0; const size_t k = std::min<size_t>(n, a.size() - off); memcpy(buf, a.data() + off, k); return (int64_t)k; }
static int wr_cb(void* c, const void* buf, size_t n) { B& o = *(B*)c; o.insert(o.end(), (const unsigned char*)buf, (const unsigned char*)buf + n); return 0; }
int main(int argc, char** argv) {
    uint64_t s = 20261218; std::vector<std::pair<std::string, std::string>> cs;
    { std::string o; while (o.size() < (2u << 20)) rec(o, s, 100 + rnd(s) % 60); cs.push_back({"reads2M", o}); }
    { std::string o; rec(o, s, 150); cs.push_back({"one", o}); }
    { std::string o; rec(o, s, 100); rec(o, s, 40000); rec(o, s, 100); cs.push_back({"longread", o}); }
    { std::string o; for (int i = 0; i < 500; i++) rec(o, s, 120, "\r\n"); cs.push_back({"crlf", o}); }
    { std::string o; for (int i = 0; i < 500; i++) rec(o, s, 90, "\n", true); cs.push_back({"plusname", o}); }
    { std::string o; for (int i = 0; i < 400; i++) rec(o, s, 80); std::string t; rec(t, s, 80); t[t.find('+')] = '-'; o += t; for (int i = 0; i < 400; i++) rec(o, s, 80); cs.push_back({"noplus", o}); }
    { std::string o; for (int i = 0; i < 300; i++) rec(o, s, 70); o.pop_back(); cs.push_back({"nofinallf", o}); }
    { std::string o; for (int i = 0; i < 300; i++) rec(o, s, 0); cs.push_back({"emptyseq", o}); }
    { std::string o; while (o.size() < 300000) { o += "the quick brown fox "; o += std::to_string(rnd(s)); o += "\n"; } cs.push_back({"text", o}); }
    cs.push_back({"onebyte", "@"});
    int ok = 0; std::string bad; B a0;
    for (auto& c : cs) {
        const B in(c.second.begin(), c.second.end()); const size_t n = in.size();
        const B before = [&] { B d(aceapex_compress_bound(n)); d.resize((size_t)std::max<int64_t>(0, aceapex_compress(in.data(), n, d.data(), d.size(), 12, 4))); return d; }();
        B a(aceapex_compress_bound(n)); const int64_t z = aceapex_compress_fastq(in.data(), n, a.data(), a.size(), 4);
        bool g = z > 0; if (g) a.resize((size_t)z);
        uint32_t ver = 0; if (g) memcpy(&ver, &a[8], 4);
        g = g && ver == 6;
        B o(n + 1); g = g && aceapex_decompress_ex(a.data(), a.size(), o.data(), n, 2, ACEAPEX_VERIFY_XXH3) == (int64_t)n && !memcmp(o.data(), in.data(), n);
        uint64_t q = 99; B w(4096);
        for (int i = 0; i < 300 && g; i++) { const uint64_t len = 1 + rnd(q) % std::min<size_t>(4096, n), off = rnd(q) % (n - len + 1);
            g = aceapex_decompress_region(a.data(), a.size(), w.data(), w.size(), off, len) == (int64_t)len && !memcmp(w.data(), in.data() + off, len); }
        if (g) { std::vector<aceapex_range_t> rg(64); std::vector<B> bufs(64);
            for (int i = 0; i < 64; i++) { const uint64_t len = 1 + rnd(q) % std::min<size_t>(2048, n), off = rnd(q) % (n - len + 1); bufs[i].resize(len); rg[i] = {off, len, bufs[i].data(), 0}; }
            g = aceapex_decompress_ranges(a.data(), a.size(), rg.data(), rg.size(), 2) == 64;
            for (int i = 0; i < 64 && g; i++) g = rg[i].written == (int64_t)rg[i].length && !memcmp(bufs[i].data(), in.data() + rg[i].offset, rg[i].length); }
        if (g) { StrIn si{&a}; B so; g = aceapex_decompress_stream(rd_cb, &si, wr_cb, &so, 2, ACEAPEX_STREAM_VERIFY) == (int64_t)n && so == in; }
        const B after = [&] { B d(aceapex_compress_bound(n)); d.resize((size_t)std::max<int64_t>(0, aceapex_compress(in.data(), n, d.data(), d.size(), 12, 4))); return d; }();
        g = g && before == after && !before.empty();
        if (g) ok++; else bad += " " + c.first;
        if (c.first == "reads2M") a0 = a;
        if (argc > 1 && z > 0) { const std::string base = std::string(argv[1]) + "/fq_" + c.first;
            FILE* fa = fopen((base + ".aet").c_str(), "wb"); if (fa) { fwrite(a.data(), 1, a.size(), fa); fclose(fa); }
            FILE* fr = fopen((base + ".raw").c_str(), "wb"); if (fr) { fwrite(in.data(), 1, n, fr); fclose(fr); } }
    }
    // reject: flips and truncations of the 2 MiB archive, decoded without the XXH3 check
    const B in(cs[0].second.begin(), cs[0].second.end()); const size_t n = in.size(); int silent = 0, refused = 0, same = 0; uint64_t q = 31337; B o(n + 1);
    for (int i = 0; i < 2000; i++) { B m = a0; const size_t at = i < 200 ? rnd(q) % 4096 : rnd(q) % m.size(); m[at] ^= (unsigned char)(1u << (rnd(q) % 8));
        const int64_t r = aceapex_decompress(m.data(), m.size(), o.data(), n);
        if (r < 0) refused++; else if (r == (int64_t)n && !memcmp(o.data(), in.data(), n)) same++; else silent++; }
    int trunc_ok = 0; for (size_t cut : {(size_t)0, (size_t)67, (size_t)100, a0.size() / 2, a0.size() - 1}) { B m(a0.begin(), a0.begin() + cut); trunc_ok += aceapex_decompress(m.data(), m.size(), o.data(), n) < 0; }
#ifdef AX_FASTQ_NO_CHECKSUM
    printf("head_fastq_reject_control\t%s\tframes without checksum: %d of 2000 flips decode with success to wrong bytes\n", silent ? "pass" : "fail", silent);
    return 0;
#else
    printf("head_fastq_roundtrip\t%s\t%d/%zu cases (reads, one record, a 40 KiB read, CRLF, '+name', missing '+', no final LF, empty reads, text, 1 byte): version 6, verified decode, 300 regions, a 64-range batch, stream with its check, default bytes unchanged%s\n",
           ok == (int)cs.size() ? "pass" : "fail", ok, cs.size(), bad.c_str());
    const bool pr = silent == 0 && trunc_ok == 5;
    printf("head_fastq_reject\t%s\t2000 one-byte flips (200 in header, table and first blocks) without the XXH3 check: silent wrong outputs %d, refused %d, decoded right %d; truncations refused %d/5\n",
           pr ? "pass" : "fail", silent, refused, same, trunc_ok);
    return ok == (int)cs.size() && pr ? 0 : 1;
#endif
}
