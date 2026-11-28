#ifndef CROWN2_BWT_ENTROPY_HPP
#define CROWN2_BWT_ENTROPY_HPP

#include <cstdint>
#include <string>
#include <vector>

namespace crown2 {

inline constexpr uint32_t FormatBound = uint32_t{1} << 24;

struct EntropyConfig {
    uint32_t token_chunk = 16384;
    uint32_t contexts = 2;
};

// Raw entropy payload only: no checksum or cryptographic integrity check.
// The caller's outer container must validate its checksum before calling decode.
// n must be strictly less than FormatBound. Allowed token_chunk values are
// 4096,16384,65536; contexts is 1 or 2. Four balanced contiguous BWT lanes are
// independent (min(n,4) for tiny input); zero bytes use no reserved alphabet.
// The versioned payload stores n, configuration, normalized sparse bootstrap
// models, lane lengths, chunk token counts, coded lengths and rANS flush states.
// Encoder chooses the smaller COMPLETE payload of ANS and RAW; exact ties use
// RAW. Both mode headers are charged. This fixed size rule applies to every
// input, rather than choosing a codec by corpus identity or measured speed.
// Wire contract: 8-byte "C2ENT001"; ULEB128(mode,chunk,contexts,n,lanes).
// Mode 0 is exactly n raw bytes after this header, with no CDF/chunk records.
// Mode 1 has one sparse global model per context; then each lane's
// ULEB128(length,tokens,chunks) and chunks ULEB128(token_count,coded_length),
// coded bytes. Each sparse model is
// ULEB128(present_count), then sorted (symbol_delta,frequency) pairs: first delta
// is the absolute symbol, later deltas are strictly positive. Frequencies sum
// to 65536 and include ESC=257. Each coded chunk begins with a little-endian
// 32-bit rANS state. There is no padding or trailing data. Subsequent chunk
// models are reconstructed from the previous chunk's per-context token counts;
// an empty context falls back to its global model. Context and MTF/RLE state
// cross chunk boundaries, but each chunk has its own normalized rANS state.
// Encoding does not change payload on failure.
bool entropy_encode(const std::vector<uint8_t>& bwt, EntropyConfig config,
                    std::vector<uint8_t>& payload, std::string& error);

// expected_n must match the length in the payload. All models, MTF/RLE state,
// tables, parsing and decoding are inside this function. An already-sized output
// vector is reused. Input/output vectors must not alias. On failure output can
// contain partial decoded bytes and must not be used. Empty input is supported.
bool entropy_decode(const std::vector<uint8_t>& payload, uint32_t expected_n,
                    std::vector<uint8_t>& output, std::string& error);

}  // namespace crown2

#endif
