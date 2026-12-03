#ifndef CROWN2_BWT_ENTROPY_V2_HPP
#define CROWN2_BWT_ENTROPY_V2_HPP

#include <cstdint>
#include <string>
#include <vector>

namespace crown2 {

inline constexpr uint32_t EntropyV2FormatBound = uint32_t{1} << 24;

struct EntropyV2Config {
    uint32_t token_chunk = 16384;
    uint32_t contexts = 16;
    uint32_t prior_tokens = 0;
};

// Future raw entropy layer; no experiment or complete archive is implied.
// n < EntropyV2FormatBound. Allowed grid: token_chunk=16384/65536,
// contexts=16/32, prior_tokens=0/64. Four balanced contiguous lanes (min(n,4)
// for tiny input) have independent MTF, RLE and context state. The complete
// ANS and RAW serializations are compared; equal bytes choose RAW.
//
// Wire: eight-byte "C2ENT002", then canonical ULEB128 fields IN THIS ORDER:
// (mode,token_chunk,contexts,prior_tokens,n,lanes). Mode 0 stores exactly n raw
// bytes next. Mode 1 stores one sparse global CDF per context, then each lane's
// (length,tokens,chunks) and each chunk's (token_count,coded_length,coded_bytes).
// A sparse CDF is present_count followed by sorted symbol_delta/frequency pairs;
// first symbol_delta is absolute, subsequent deltas must be positive. Scale is
// 65536; ESC=257 is mandatory. Each chunk starts with its 32-bit LE rANS state.
// No padding or trailing data is permitted. The outer archive must checksum the
// entire payload before decode: this raw layer has no CRC or cryptographic hash.
//
// The context is last_nonrun_rank_bucket*stages+run_stage, stages=2 or 4.
// rank_bucket=min(7,floor(log2(nonrun_token-1))); RUN tokens increment run_stage
// with saturation; a nonrun token sets the bucket and clears the stage.
// Both begin at zero and persist across chunks. Models use previous-chunk
// per-context counts; empty history selects the global CDF directly. Prior=64
// blends count*65536 with global_frequency*64 before exact normalization.
bool entropy_v2_encode(const std::vector<uint8_t>& bwt, EntropyV2Config config,
                       std::vector<uint8_t>& payload, std::string& error);

// All parsing/model construction/compact decode tables/MTF/RLE are inside this
// function. Output storage of the right size is reused. Input and output vector
// objects must not alias; failed decode may leave partial output. expected_n
// must equal the wire length and obey the same strict bound. Empty input works.
bool entropy_v2_decode(const std::vector<uint8_t>& payload, uint32_t expected_n,
                       std::vector<uint8_t>& output, std::string& error);

}  // namespace crown2

#endif
