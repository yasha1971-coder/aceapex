#pragma once

#include "baseline.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace crown2 {

// Reference-only in-memory representation, with no serialization of its own.
// payload includes every header emitted by bsc_coder_compress. The H2.2 harness
// stores n/mode inside its common 32-byte C2EP frame; full cost is 32+payload,
// with no additional or uncharged wrapper fields.

struct BaselineEntropy {
    uint32_t n = 0;
    bool raw = false;
    std::vector<uint8_t> payload;
};

[[nodiscard]] CROWN2_BASELINE_API bool baseline_entropy_encode(
    std::span<const uint8_t> bwt, BaselineEntropy& image, std::string& error);

// TRUSTED REFERENCE ONLY: image must come from this exact pinned encoder, with
// n/mode/payload bound to the validated C4 SHA manifest. Check the outer archive
// integrity before calling. The libbsc API accepts no input/output lengths;
// framing checks and an outer CRC do NOT make it an adversarial archive decoder.
// Never pass mutated/fuzzed QLFC payloads here for a negative control.
//
// Reuses a caller-preallocated n-byte out buffer, without a preparation copy for
// QLFC. Timers include the complete bsc_coder_decompress call, its model/workspace
// initialization and allocation/release. Raw fallback necessarily copies bytes.
[[nodiscard]] CROWN2_BASELINE_API bool baseline_entropy_decode(
    const BaselineEntropy& image, std::vector<uint8_t>& out, std::string& error);

}  // namespace crown2
