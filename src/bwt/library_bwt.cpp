// Own bounded API wrapper around the permitted Apache-2.0 WITH LLVM-exception libsais library.
// No libbsc source or inverse implementation is included or copied here.
#include "library_bwt.hpp"

#include <libsais.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>
#include <exception>
#include <limits>
#include <memory>
#include <utility>

#if defined(__linux__)
#include <sys/mman.h>
#endif

namespace crown2 {
namespace {

bool valid_shape(std::uint32_t n, std::uint32_t r, std::size_t& count,
                 std::string& error) {
    if (n >= LibraryBwtBound) {
        error = "library BWT length must be below 2^28";
        return false;
    }
    if (r < 2 || (r & (r-1)) != 0 ||
        r > static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max())) {
        error = "library BWT sampling distance must be a positive int32 power of two >=2";
        return false;
    }
    count = n == 0 ? 0 : std::size_t{1} + (n-1)/r;
    if (count > LibraryBwtIndexLimit) {
        error = "library BWT auxiliary index count exceeds 256";
        return false;
    }
    return true;
}

bool valid_metadata(const LibraryBwtImage& image, std::string& error) {
    std::size_t count = 0;
    if (!valid_shape(image.n, image.r, count, error)) return false;
    if (image.indexes.size() != count) {
        error = "library BWT auxiliary index count differs from n/r";
        return false;
    }
    std::array<std::int32_t, LibraryBwtIndexLimit> ordered;
    for (std::size_t i=0; i<count; ++i) {
        const auto index = image.indexes[i];
        if (index <= 0 || static_cast<std::uint32_t>(index) > image.n) {
            error = "library BWT auxiliary index is outside 1..n";
            return false;
        }
        ordered[i] = index;
    }
    std::sort(ordered.begin(), ordered.begin()+count);
    if (std::adjacent_find(ordered.begin(), ordered.begin()+count) != ordered.begin()+count) {
        error = "library BWT auxiliary indexes are not unique";
        return false;
    }
    return true;
}

bool overlaps_indexes(const LibraryBwtImage& image,
                      axbwt::span<std::uint8_t> working) {
    if (working.empty() || image.indexes.empty()) return false;
    const auto work = reinterpret_cast<std::uintptr_t>(working.data());
    const auto indexes = reinterpret_cast<std::uintptr_t>(image.indexes.data());
    const auto index_bytes = image.indexes.size()*sizeof(std::int32_t);
    // Subtractions avoid overflow-prone pointer-end arithmetic.
    return work <= indexes ? indexes-work < working.size() : work-indexes < index_bytes;
}

#if defined(__linux__)
using AlignedWorkspace = std::unique_ptr<std::int32_t, decltype(&std::free)>;

AlignedWorkspace large_page_workspace(std::size_t cells) {
    constexpr std::size_t HugePage = 2 * 1024 * 1024;
    const std::size_t bytes = cells * sizeof(std::int32_t);
    if (bytes < HugePage) return {nullptr, std::free};
    const std::size_t rounded = (bytes + HugePage - 1) & ~(HugePage - 1);
    void* memory = nullptr;
    if (::posix_memalign(&memory, HugePage, rounded) != 0) return {nullptr, std::free};
    AlignedWorkspace workspace(static_cast<std::int32_t*>(memory), std::free);
    if (::madvise(memory, rounded, MADV_HUGEPAGE) != 0) workspace.reset();
    return workspace;
}
#endif

} // namespace

bool library_bwt_encode(axbwt::span<const std::uint8_t> input, std::uint32_t r,
                        LibraryBwtImage& output, std::string& error) {
    error.clear();
    if (input.size() >= LibraryBwtBound) {
        error = "library BWT input exceeds the future representation bound";
        return false;
    }
    const auto n = static_cast<std::uint32_t>(input.size());
    std::size_t count = 0;
    if (!valid_shape(n, r, count, error)) return false;
    try {
        LibraryBwtImage image;
        image.n = n;
        image.r = r;
        image.bwt.resize(n);
        image.indexes.resize(count);
        if (n == 1) {
            image.bwt[0] = input[0];
            image.indexes[0] = 1;
        } else if (n > 1) {
            // No value-initialization: the library owns workspace contents.
            std::unique_ptr<std::int32_t[]> workspace(new std::int32_t[n]);
            const auto status = libsais_bwt_aux(input.data(), image.bwt.data(),
                workspace.get(), static_cast<std::int32_t>(n), 0, nullptr,
                static_cast<std::int32_t>(r), image.indexes.data());
            if (status != 0) {
                error = "libsais_bwt_aux failed: " + std::to_string(status);
                return false;
            }
        }
        if (!valid_metadata(image, error)) return false;
        output = std::move(image);
        return true;
    } catch (const std::exception& exception) {
        error = std::string("library BWT encode exception: ") + exception.what();
        return false;
    }
}

bool library_bwt_decode_inplace(const LibraryBwtImage& image,
                                axbwt::span<std::uint8_t> working,
                                std::string& error) {
    error.clear();
    if (!valid_metadata(image, error)) return false;
    if (working.size() != image.n) {
        error = "library BWT working length differs from metadata";
        return false;
    }
    if (overlaps_indexes(image, working)) {
        error = "library BWT working bytes overlap auxiliary indexes";
        return false;
    }
    // Avoid NULL-pointer behavior of the public library API for tiny inputs.
    if (image.n <= 1) return true;
    try {
        const auto inverse = [&](std::int32_t* workspace) {
            return libsais_unbwt_aux(working.data(), working.data(), workspace,
                static_cast<std::int32_t>(image.n), nullptr,
                static_cast<std::int32_t>(image.r), image.indexes.data());
        };
        const int status = [&] {
            const auto cells = static_cast<std::size_t>(image.n)+1;
#if defined(__linux__)
            if (auto workspace = large_page_workspace(cells); workspace)
                return inverse(workspace.get());
#endif
            std::unique_ptr<std::int32_t[]> workspace(new std::int32_t[cells]);
            return inverse(workspace.get());
        }(); // Release is deliberately inside the measured function boundary.
        if (status != 0) {
            error = "libsais_unbwt_aux failed: " + std::to_string(status);
            return false;
        }
        return true;
    } catch (const std::exception& exception) {
        error = std::string("library BWT inverse exception: ") + exception.what();
        return false;
    }
}

bool library_bwt_decode(const LibraryBwtImage& image,
                        std::vector<std::uint8_t>& output, std::string& error) {
    error.clear();
    if (!valid_metadata(image, error)) return false;
    if (image.bwt.size() != image.n) {
        error = "library BWT stored payload length differs from n";
        return false;
    }
    try {
        auto working = image.bwt;
        if (!library_bwt_decode_inplace(image, working, error)) return false;
        output = std::move(working);
        return true;
    } catch (const std::exception& exception) {
        error = std::string("library BWT convenience decode exception: ") + exception.what();
        return false;
    }
}

} // namespace crown2
