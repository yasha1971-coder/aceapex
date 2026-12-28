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
    if (mode != "compress" && mode != "decode") throw std::runtime_error("usage: perfguard-bench compress RAW ARCHIVE LEVEL | decode RAW ARCHIVE DELAY_MS");
    const auto raw = load(argv[2]);
    const int number = std::stoi(argv[4]);
    double ns = 0;
    size_t archive_size = 0;
    if (mode == "compress") {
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
