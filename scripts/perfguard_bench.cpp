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
    if (argc != 5) throw std::runtime_error("usage: perfguard-bench RAW ARCHIVE LEVEL DECODE_DELAY_MS");
    const auto raw = load(argv[1]);
    const int level = std::stoi(argv[3]);
    const auto delay = std::chrono::milliseconds(std::stoi(argv[4]));
    Bytes archive(aceapex_compress_bound(raw.size())), restored(raw.size()), first_archive;
    size_t archive_size = 0;
    auto compress = [&](size_t length) {
        const auto size = aceapex_compress(raw.data(), length, archive.data(), archive.size(), level, 1);
        if (size <= 0 || static_cast<uint64_t>(size) > archive.size()) throw std::runtime_error("compression failed");
        archive_size = static_cast<size_t>(size);
    };
    auto decode = [&] {
        const auto size = aceapex_decompress_mt(archive.data(), archive_size, restored.data(), restored.size(), 1);
        if (size != static_cast<int64_t>(raw.size())) throw std::runtime_error("decompression failed");
        if (delay > 0ms) std::this_thread::sleep_for(delay);
    };
    std::cout << "ready\n" << std::flush;
    std::string command;
    while (std::getline(std::cin, command)) {
        if (command != "round") throw std::runtime_error("unknown benchmark command");
        average_ns(250ms, [&] { compress(std::min(raw.size(), size_t{1} << 20)); });
        const double c_ns = average_ns(250ms, [&] { compress(raw.size()); });
        if (first_archive.empty()) {
            first_archive.assign(archive.begin(), archive.begin() + archive_size);
            std::ofstream output(argv[2], std::ios::binary);
            output.write(reinterpret_cast<const char*>(archive.data()), archive_size);
            output.close();
            if (!output) throw std::runtime_error("archive write failed");
        } else if (archive_size != first_archive.size() ||
                   !std::equal(first_archive.begin(), first_archive.end(), archive.begin())) {
            throw std::runtime_error("archive differs across rounds of the same build");
        }
        average_ns(250ms, decode);
        const double d_ns = average_ns(1s, decode);
        if (restored != raw) throw std::runtime_error("round trip differs");
        std::cout << archive_size << ' ' << std::setprecision(17) << c_ns << ' ' << d_ns << '\n' << std::flush;
    }
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
