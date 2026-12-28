#include "aceapex.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using Bytes = std::vector<uint8_t>;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

// One measurement per process (PERFGUARD-PAIR-1): a process keeps the speed state it started in (level 1: two states about 3 % apart), so
// perfguard.py starts a new one for every figure. Prints "<archive bytes> <ns per operation>".

static Bytes load(const char* path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    const auto count = input.tellg();
    if (count <= 0) throw std::runtime_error("input is empty or unavailable");
    Bytes bytes(static_cast<size_t>(count));
    input.seekg(0);
    if (!input.read(reinterpret_cast<char*>(bytes.data()), count)) throw std::runtime_error("short input");
    return bytes;
}

template<class Operation>
static double average_ns(std::chrono::milliseconds minimum, Operation op) {
    const auto start = Clock::now();
    unsigned count = 0;
    auto elapsed = Clock::duration::zero();
    do {
        op();
        ++count;
        elapsed = Clock::now() - start;
    } while (elapsed < minimum);
    return std::chrono::duration<double, std::nano>(elapsed).count() / count;
}

int main(int argc, char** argv) try {
    const std::string mode = argc == 5 ? argv[1] : "";
    if (mode != "compress" && mode != "decode" && mode != "compress-ra" && mode != "region")
        throw std::runtime_error("usage: perfguard-bench compress RAW ARCHIVE LEVEL | decode RAW ARCHIVE DELAY_MS | compress-ra RAW ARCHIVE LEVEL | region RAW ARCHIVE BYTES");
    const auto raw = load(argv[2]);
    const int number = std::stoi(argv[4]);
    double ns = 0;
    size_t archive_size = 0;
    if (mode == "region") {   // reads of BYTES at 256 fixed places, one aceapex_decompress_region call each: the median read (REGION-REGR-1)
        const auto archive = load(argv[3]);
        archive_size = archive.size();
        const size_t length = static_cast<size_t>(number), places = 256;
        if (raw.size() <= length) throw std::runtime_error("input shorter than a read");
        std::vector<size_t> at(places);
        uint64_t state = 702;
        for (auto& offset : at) { state = state * 6364136223846793005u + 1442695040888963407u; offset = static_cast<size_t>((state >> 20) % (raw.size() - length + 1)); }
        Bytes part(length);
        std::vector<double> times;
        const auto start = Clock::now();
        for (bool timed = false;;) {
            for (const auto offset : at) {
                const auto t0 = Clock::now();
                const auto got = aceapex_decompress_region(archive.data(), archive_size, part.data(), length, offset, length);
                const auto t1 = Clock::now();
                if (got != static_cast<int64_t>(length) || !std::equal(part.begin(), part.end(), raw.begin() + static_cast<std::ptrdiff_t>(offset))) throw std::runtime_error("region read differs");
                if (timed) times.push_back(std::chrono::duration<double, std::nano>(t1 - t0).count());
            }
            const auto elapsed = Clock::now() - start;
            if (timed && elapsed >= 1250ms) break;
            timed = timed || elapsed >= 250ms;
        }
        std::nth_element(times.begin(), times.begin() + static_cast<std::ptrdiff_t>(times.size() / 2), times.end());
        ns = times[times.size() / 2];
    } else if (mode == "compress-ra") {   // the --ra archive the region reads use
        Bytes archive(aceapex_compress_bound(raw.size()));
        ns = average_ns(0ms, [&] {
            const auto size = aceapex_compress_ra(raw.data(), raw.size(), archive.data(), archive.size(), number, 0);
            if (size <= 0) throw std::runtime_error("compression failed");
            archive_size = static_cast<size_t>(size); });
        std::ofstream output(argv[3], std::ios::binary);
        output.write(reinterpret_cast<const char*>(archive.data()), static_cast<std::streamsize>(archive_size));
        output.close();
        if (!output) throw std::runtime_error("archive write failed");
    } else if (mode == "compress") {
        Bytes archive(aceapex_compress_bound(raw.size()));
        auto compress = [&](size_t length) {
            const auto size = aceapex_compress(raw.data(), length, archive.data(), archive.size(), number, 1);
            if (size <= 0 || static_cast<uint64_t>(size) > archive.size()) throw std::runtime_error("compression failed");
            archive_size = static_cast<size_t>(size);
        };
        average_ns(250ms, [&] { compress(std::min(raw.size(), size_t{1} << 20)); });
        ns = average_ns(250ms, [&] { compress(raw.size()); });
        std::ofstream output(argv[3], std::ios::binary);
        output.write(reinterpret_cast<const char*>(archive.data()), static_cast<std::streamsize>(archive_size));
        output.close();
        if (!output) throw std::runtime_error("archive write failed");
    } else {
        const auto archive = load(argv[3]);
        const auto delay = std::chrono::milliseconds(number);
        Bytes restored(raw.size());
        archive_size = archive.size();
        auto decode = [&] {
            const auto size = aceapex_decompress_mt(archive.data(), archive_size, restored.data(), restored.size(), 1);
            if (size != static_cast<int64_t>(raw.size())) throw std::runtime_error("decompression failed");
            if (delay > 0ms) std::this_thread::sleep_for(delay);
        };
        average_ns(250ms, decode);
        ns = average_ns(1s, decode);
        if (restored != raw) throw std::runtime_error("round trip differs");
    }
    std::cout << archive_size << ' ' << std::setprecision(17) << ns << '\n';
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
