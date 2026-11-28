#include "baseline_entropy.hpp"

#include <libbsc/coder/coder.h>
#include <libbsc/libbsc.h>

#include <algorithm>
#include <exception>
#include <utility>

namespace crown2 {
namespace {

constexpr uint32_t kEntropyLengthLimit = uint32_t{1} << 24;

bool initialize_entropy_reference(std::string& error) {
    static const int status = bsc_init(LIBBSC_FEATURE_NONE);
    if (status != LIBBSC_NO_ERROR) {
        error = "entropy reference bsc_init failed: " + std::to_string(status);
        return false;
    }
    return true;
}

uint32_t read_le32(const std::vector<uint8_t>& bytes, std::size_t offset) {
    uint32_t value = 0;
    for (unsigned shift = 0; shift < 32; shift += 8) {
        value |= uint32_t{bytes[offset + shift / 8]} << shift;
    }
    return value;
}

// This describes only the pinned coder.cpp dispatch framing, not QLFC's model
// or arithmetic implementation. The registered baseline is Linux x86-64; its
// public wrapper writes these int fields in little-endian order.
bool valid_reference_framing(const BaselineEntropy& image, std::string& error) {
    if (image.n >= kEntropyLengthLimit) {
        error = "entropy reference n must be below 2^24";
        return false;
    }
    if (image.raw) {
        if (image.payload.size() != image.n) {
            error = "raw entropy reference length differs from n";
            return false;
        }
        return true;
    }
    if (image.n == 0 || image.payload.size() < 2 ||
        image.payload.size() >= image.n) {
        error = "compressed entropy reference has an invalid stored length";
        return false;
    }
    const unsigned blocks = image.payload[0];
    if (blocks == 0) {
        error = "entropy reference has zero subblocks";
        return false;
    }
    if (blocks == 1) {
        // A one-subblock wrapper contains no plain uncompressed-length field.
        // Its QLFC-coded length cannot be authenticated by this framing parser.
        // The trusted encoder/C4 manifest contract remains mandatory.
        return true;
    }
    const std::size_t header = 1 + 8 * std::size_t{blocks};
    if (header > image.payload.size()) {
        error = "truncated entropy reference subblock table";
        return false;
    }
    std::size_t remaining_input = image.payload.size() - header;
    uint32_t remaining_output = image.n;
    for (unsigned block = 0; block < blocks; ++block) {
        const std::size_t offset = 1 + 8 * std::size_t{block};
        const uint32_t decoded = read_le32(image.payload, offset);
        const uint32_t stored = read_le32(image.payload, offset + 4);
        if (decoded == 0 || stored == 0 || decoded > remaining_output ||
            stored > decoded || stored > remaining_input) {
            error = "entropy reference subblock lengths exceed remaining bytes";
            return false;
        }
        remaining_output -= decoded;
        remaining_input -= stored;
    }
    if (remaining_output != 0 || remaining_input != 0) {
        error = "entropy reference subblock table does not consume exact lengths";
        return false;
    }
    return true;
}

}  // namespace

bool baseline_entropy_encode(std::span<const uint8_t> bwt,
                             BaselineEntropy& image, std::string& error) {
    error.clear();
    if (bwt.size() >= kEntropyLengthLimit) {
        error = "entropy reference input must be below 2^24";
        return false;
    }
    try {
        BaselineEntropy result;
        result.n = static_cast<uint32_t>(bwt.size());
        if (bwt.empty()) {
            result.raw = true;
            image = std::move(result);
            return true;
        }
        if (!initialize_entropy_reference(error)) return false;
        // Public API output capacity is n bytes. Input and output do not alias.
        result.payload.resize(bwt.size());
        const int stored = bsc_coder_compress(
            bwt.data(), result.payload.data(), static_cast<int>(bwt.size()),
            LIBBSC_CODER_QLFC_FAST, LIBBSC_FEATURE_NONE);
        if (stored > static_cast<int>(bwt.size())) {
            error = "bsc_coder_compress exceeded its documented output capacity";
            return false;
        }
        if (stored == LIBBSC_NOT_COMPRESSIBLE ||
            stored == static_cast<int>(bwt.size())) {
            result.raw = true;
            result.payload.assign(bwt.begin(), bwt.end());
        } else if (stored > 0) {
            result.raw = false;
            result.payload.resize(static_cast<std::size_t>(stored));
        } else {
            // Allocation/API failures invalidate the probe; do not disguise
            // them as legitimate incompressibility or change its byte result.
            error = "bsc_coder_compress failed: " + std::to_string(stored);
            return false;
        }
        if (!valid_reference_framing(result, error)) return false;
        image = std::move(result);
        return true;
    } catch (const std::exception& ex) {
        error = std::string("entropy reference encode exception: ") + ex.what();
        return false;
    }
}

bool baseline_entropy_decode(const BaselineEntropy& image,
                             std::vector<uint8_t>& out, std::string& error) {
    error.clear();
    if (!valid_reference_framing(image, error)) return false;
    try {
        // resize is a no-op for the correctly prepared output buffer. No copy
        // of the compressed input is introduced into the QLFC phase timer.
        out.resize(image.n);
        if (image.raw) {
            std::copy(image.payload.begin(), image.payload.end(), out.begin());
            return true;
        }
        if (!initialize_entropy_reference(error)) return false;
        const int decoded = bsc_coder_decompress(
            image.payload.data(), out.data(), LIBBSC_CODER_QLFC_FAST,
            LIBBSC_FEATURE_NONE);
        if (decoded < 0 || static_cast<uint32_t>(decoded) != image.n) {
            out.clear();
            error = "bsc_coder_decompress returned an unexpected length: " +
                    std::to_string(decoded);
            return false;
        }
        return true;
    } catch (const std::exception& ex) {
        out.clear();
        error = std::string("entropy reference decode exception: ") + ex.what();
        return false;
    }
}

}  // namespace crown2
