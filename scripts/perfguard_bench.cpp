// perfguard_bench.cpp - the benchmark worker of scripts/perfguard.py. Commands on stdin: "round" times the buffers as malloc gives them,
// "round IN OUT" the same decode with the archive and the output IN and OUT bytes past a 4096-byte boundary (GATE-PHASE-1: on Zen 4 the
// speed of one archive depends on these phases, level 1 by up to 4.3 %). Answer: archive bytes, C ns (first round) or -, D ns, and the
// three phases of the decode: input mod 4096, output mod 4096, (input - output) mod 4096.
#include "aceapex.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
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

constexpr size_t PAGE = 4096;
static size_t phase(const uint8_t* p) { return reinterpret_cast<uintptr_t>(p) % PAGE; }
// the first address inside `space` that is `offset` bytes past a page boundary (space: the payload + 2 pages)
static uint8_t* at_phase(Bytes& space, size_t offset) { return space.data() + (PAGE - phase(space.data())) % PAGE + offset; }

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
    Bytes archive(aceapex_compress_bound(raw.size())), restored(raw.size());
    Bytes input_space, output_space;   // only for "round IN OUT"
    const uint8_t* source = archive.data();
    uint8_t* target = restored.data();
    size_t archive_size = 0;
    auto compress = [&](size_t length) {
        const auto size = aceapex_compress(raw.data(), length, archive.data(), archive.size(), level, 1);
        if (size <= 0 || static_cast<uint64_t>(size) > archive.size()) throw std::runtime_error("compression failed");
        archive_size = static_cast<size_t>(size);
    };
    auto decode = [&] {
        const auto size = aceapex_decompress_mt(source, archive_size, target, raw.size(), 1);
        if (size != static_cast<int64_t>(raw.size())) throw std::runtime_error("decompression failed");
        if (delay > 0ms) std::this_thread::sleep_for(delay);
    };
    std::cout << "ready\n" << std::flush;
    std::string command;
    while (std::getline(std::cin, command)) {
        std::istringstream words(command);
        std::string word;
        size_t in = 0, out = 0;
        words >> word;
        const bool placed = static_cast<bool>(words >> in);
        if (word != "round" || (placed && !(words >> out)) || in >= PAGE || out >= PAGE) throw std::runtime_error("unknown benchmark command");
        const bool first_round = archive_size == 0;
        double c_ns = 0;
        if (first_round) {
            average_ns(250ms, [&] { compress(std::min(raw.size(), size_t{1} << 20)); });
            c_ns = average_ns(250ms, [&] { compress(raw.size()); });
            std::ofstream output(argv[2], std::ios::binary);
            output.write(reinterpret_cast<const char*>(archive.data()), archive_size);
            output.close();
            if (!output) throw std::runtime_error("archive write failed");
        }
        source = archive.data();
        target = restored.data();
        if (placed) {
            if (input_space.empty()) { input_space.resize(archive.size() + 2 * PAGE); output_space.resize(raw.size() + 2 * PAGE); }
            uint8_t* moved = at_phase(input_space, in);
            std::memcpy(moved, archive.data(), archive_size);
            source = moved;
            target = at_phase(output_space, out);
        }
        average_ns(250ms, decode);
        const double d_ns = average_ns(1s, decode);
        if (std::memcmp(target, raw.data(), raw.size()) != 0) throw std::runtime_error("round trip differs");
        std::cout << archive_size << ' ' << std::setprecision(17);
        if (first_round) std::cout << c_ns;
        else std::cout << '-';
        std::cout << ' ' << d_ns << ' ' << phase(source) << ' ' << phase(target) << ' ' << (phase(source) + PAGE - phase(target)) % PAGE
                  << '\n' << std::flush;
    }
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
