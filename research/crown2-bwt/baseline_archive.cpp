// Own bounded wrapper over public full-block libbsc APIs only.
#include "baseline_archive.hpp"

#include <libbsc/libbsc.h>

#include <exception>
#include <limits>
#include <memory>
#include <utility>

namespace crown2 {
namespace {

constexpr std::uint32_t kArchiveBound = std::uint32_t{1} << 28;
constexpr int kFeatures = LIBBSC_FEATURE_FASTMODE;
static_assert(LIBBSC_HEADER_SIZE == 28);
static_assert(LIBBSC_BLOCKSORTER_BWT == 1);
static_assert(LIBBSC_CODER_QLFC_FAST == 3);
static_assert(LIBBSC_FEATURE_FASTMODE == 1);

bool initialize(std::string& error) {
    static const int status = bsc_init(kFeatures);
    if (status == LIBBSC_NO_ERROR) return true;
    error = "full bsc reference initialization failed: " + std::to_string(status);
    return false;
}

bool valid_length(std::size_t n, std::string& error) {
    if (n == 0 || n >= kArchiveBound ||
        n > static_cast<std::size_t>(std::numeric_limits<int>::max()-LIBBSC_HEADER_SIZE)) {
        error = "full bsc reference needs a nonempty block shorter than 2^28";
        return false;
    }
    return true;
}

bool make_packet(const std::vector<std::uint8_t>& input,
                 std::vector<std::uint8_t>& packet, std::string& error,
                 bool store_control) {
    error.clear();
    if (std::addressof(input) == std::addressof(packet)) {
        error = "full bsc input/output vectors alias";
        return false;
    }
    if (!valid_length(input.size(),error)) return false;
    try {
        if (!initialize(error)) return false;
        std::vector<std::uint8_t> encoded(input.size()+LIBBSC_HEADER_SIZE);
        const int n = static_cast<int>(input.size());
        const int stored = store_control
            ? bsc_store(input.data(),encoded.data(),n,kFeatures)
            : bsc_compress(input.data(),encoded.data(),n,15,72,
                           LIBBSC_BLOCKSORTER_BWT,LIBBSC_CODER_QLFC_FAST,kFeatures);
        if (stored < LIBBSC_HEADER_SIZE ||
            static_cast<std::size_t>(stored) > encoded.size()) {
            error = store_control ? "full bsc store control failed: " : "strict bsc 0e0 compression failed: ";
            error += std::to_string(stored);
            return false;
        }
        if (store_control && static_cast<std::size_t>(stored) != encoded.size()) {
            error = "full bsc store control did not emit n+28 bytes";
            return false;
        }
        int declared_stored=0,declared_n=0;
        const int info = bsc_block_info(encoded.data(),LIBBSC_HEADER_SIZE,
                                        &declared_stored,&declared_n,kFeatures);
        if (info != LIBBSC_NO_ERROR || declared_stored != stored || declared_n != n) {
            error = "full bsc encoder returned inconsistent public block-info fields";
            return false;
        }
        encoded.resize(static_cast<std::size_t>(stored));
        packet = std::move(encoded);
        return true;
    } catch (const std::exception& exception) {
        error = std::string("full bsc reference encode exception: ")+exception.what();
        return false;
    }
}

} // namespace

bool baseline_archive_encode(const std::vector<std::uint8_t>& input,
                             std::vector<std::uint8_t>& packet,
                             std::string& error) {
    return make_packet(input,packet,error,false);
}

bool baseline_archive_store_control(const std::vector<std::uint8_t>& input,
                                    std::vector<std::uint8_t>& packet,
                                    std::string& error) {
    return make_packet(input,packet,error,true);
}

bool baseline_archive_decode(const std::vector<std::uint8_t>& packet,
                             std::uint32_t expected_n,
                             std::vector<std::uint8_t>& output,
                             std::string& error) {
    error.clear();
    if (std::addressof(packet) == std::addressof(output)) {
        error = "full bsc packet/output vectors alias";
        return false;
    }
    if (!valid_length(expected_n,error)) return false;
    if (packet.size() < LIBBSC_HEADER_SIZE ||
        packet.size() > static_cast<std::size_t>(expected_n)+LIBBSC_HEADER_SIZE ||
        packet.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        error = "full bsc reference packet length is outside its bounded capacity";
        return false;
    }
    try {
        if (!initialize(error)) return false;
        int declared_stored=0,declared_n=0;
        const int info = bsc_block_info(packet.data(),LIBBSC_HEADER_SIZE,
                                        &declared_stored,&declared_n,kFeatures);
        if (info != LIBBSC_NO_ERROR || declared_stored < LIBBSC_HEADER_SIZE ||
            static_cast<std::size_t>(declared_stored) != packet.size() ||
            declared_n <= 0 || static_cast<std::uint32_t>(declared_n) != expected_n) {
            error = "full bsc reference block-info does not match exact packet/output lengths";
            return false;
        }
        output.resize(expected_n);
        const int status = bsc_decompress(packet.data(),static_cast<int>(packet.size()),
                                          output.data(),declared_n,kFeatures);
        if (status != LIBBSC_NO_ERROR) {
            error = "full bsc reference decompression failed: "+std::to_string(status);
            return false;
        }
        return true;
    } catch (const std::exception& exception) {
        error = std::string("full bsc reference decode exception: ")+exception.what();
        return false;
    }
}

} // namespace crown2
