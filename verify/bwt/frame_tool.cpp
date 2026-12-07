// frame_tool.cpp - C2BWT001 frames of the block codec, one entropy coder at a time (BWT-1; the tool that wrote verify/fixtures/bwt
// from the frozen H2.32 sources, tag crown2-h232-freeze, built here against src/bwt for claim head_bwt_frames). No libbsc.
// encode <in> <out> <v3|cdf|best>   (best = the H2.32 release policy: the smaller complete frame, ties V3)
// decode <frame> <n> <out>
#include "archive_h23.hpp"
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
using crown2h23::Bytes;
static Bytes rd(const char* p) { std::ifstream f(p, std::ios::binary); return Bytes(std::istreambuf_iterator<char>(f), {}); }
static void wr(const char* p, const Bytes& b) { std::ofstream f(p, std::ios::binary); f.write((const char*)b.data(), (std::streamsize)b.size()); }
int main(int argc, char** argv) {
    try {
        std::string e;
        if (argc == 5 && std::string(argv[1]) == "encode") {
            const Bytes in = rd(argv[2]); const std::string m = argv[4]; Bytes v3, cdf; crown2h23::ArchiveChoice c3, cc;
            if (m != "cdf" && !crown2h23::encode(in, crown2h23::Entropy::V3, v3, c3, e)) { std::cerr << "v3: " << e << "\n"; return 2; }
            if (m != "v3" && !crown2h23::encode(in, crown2h23::Entropy::QFCdf, cdf, cc, e)) { std::cerr << "cdf: " << e << "\n"; return 2; }
            const bool use_cdf = m == "cdf" || (m == "best" && cdf.size() < v3.size());
            const Bytes& f = use_cdf ? cdf : v3; const auto& ch = use_cdf ? cc : c3; wr(argv[3], f);
            std::cout << in.size() << "\t" << f.size() << "\t" << (use_cdf ? "QFCdf" : "V3") << "\tfilter " << (unsigned)ch.filter << "\n"; return 0;
        }
        if (argc == 5 && std::string(argv[1]) == "decode") {
            const Bytes f = rd(argv[2]); Bytes out; if (!crown2h23::decode(f, (std::uint32_t)std::stoul(argv[3]), out, e)) { std::cerr << e << "\n"; return 3; }
            wr(argv[4], out); return 0;
        }
    } catch (const std::exception& x) { std::cerr << "exception: " << x.what() << "\n"; return 4; }
    std::cerr << "usage: frame_tool encode <in> <out> v3|cdf|best | decode <frame> <n> <out>\n"; return 1;
}
