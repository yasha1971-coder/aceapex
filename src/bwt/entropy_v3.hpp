#ifndef CROWN2_BWT_ENTROPY_V3_HPP
#define CROWN2_BWT_ENTROPY_V3_HPP

#include <cstdint>
#include <string>
#include <vector>

namespace crown2 {

inline constexpr uint32_t EntropyV3FormatBound = uint32_t{1} << 27;   // aceapex BWT-TAR-1: 2^27 (was 2^24); a bound of the reader only

struct EntropyV3Config {
    uint32_t front_char_groups = 16;
    uint32_t update_shift = 5;
};

// Source preparation for a separate experiment; no timing or archive claim.
// Grid: front_char_groups=16/256, update_shift=5/7. Fixed 65536-token chunks,
// four balanced contiguous BWT lanes (min(n,4) for tiny inputs), n<2^24.
// Each lane owns an MTF list, RUNA/RUNB state and binary models. Models and
// context persist across chunks, begin with p(1)=2048/4096, and update after
// every bit. The encoder logs the OLD probability with each forward bit and
// applies those events to a 12-bit binary rANS state in reverse order.
//
// Wire: eight-byte "C2ENT003", canonical ULEB128 fields IN THIS ORDER:
// (mode,token_chunk=65536,front_char_groups,update_shift,n,lanes).
// Mode 0: exactly n raw bytes. Mode 1: for each lane (length,tokens,chunks),
// followed by each chunk's (token_count,coded_length,coded_bytes). The first
// four coded bytes are the 32-bit LE rANS state. No CDF/model is serialized.
// Complete ANS and RAW representations are compared; ties choose RAW.
// No padding or trailing data is allowed. The outer container must verify its
// complete payload checksum before this phase; this raw layer has no checksum.
//
// A front group is MTF[0]>>4 for 16 groups, otherwise MTF[0]. RUN/nonRUN uses
// (front group,consecutive RUN stage capped at 7). A RUN digit adds the previous
// RUN digit. NonRUN rank bucket is unary-coded, conditioned on the previous
// nonRUN bucket, then its low bits use that bucket's binary tree. See source
// for the explicitly defined model indices. FRONT is captured before MTF move.
bool entropy_v3_encode(const std::vector<uint8_t>& bwt, EntropyV3Config config,
                       std::vector<uint8_t>& payload, std::string& error);

// Includes all parsing, model allocation/initialization/release, MTF/RLE and
// rANS work. Correctly sized output storage is reused. Input/output vector
// objects must not alias. On failure partial output may remain. expected_n
// must equal the wire n and obey the strict format bound. Empty input works.
bool entropy_v3_decode(const std::vector<uint8_t>& payload, uint32_t expected_n,
                       std::vector<uint8_t>& output, std::string& error);

// Future cloud method gate: fixed update answers, clamp endpoints, binary rANS
// known states, and deterministic adaptive-event roundtrips. No timer/counter.
bool entropy_v3_model_selftest(std::string& error);

}  // namespace crown2

#endif
