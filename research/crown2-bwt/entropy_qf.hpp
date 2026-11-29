#ifndef CROWN2_H23_ENTROPY_QF_HPP
#define CROWN2_H23_ENTROPY_QF_HPP

#include <cstdint>
#include <string>
#include <vector>

namespace crown2h23 {

inline constexpr uint32_t QfFormatBound = uint32_t{1} << 24;

// Clean-room future-local-frequency entropy model, not a libbsc implementation.
// Four balanced contiguous lanes; RLE; reverse-MTF ranks on run heads with the
// first-occurrence alphabet. Decoder knows the current symbol before decoding
// its rank and length. Per-symbol Q5 means select frequency-class contexts.
// Fixed binary rANS12, update shift 5, 65536-run chunks, independent histories.
//
// Wire: "C2QF0001", canonical ULEB(mode,n,lanes=min(n,4),run_chunk=65536).
// RAW mode0: exactly n bytes. Coded mode1, per lane:
// (lane_len,k), k first-occurrence alphabet bytes, (runs,chunks), then each
// chunk (runs_in_chunk,coded_bytes,data). Data starts with a 4-byte LE state.
// No CDF or model table is transmitted. Models persist across chunks.
// Complete RAW/coded payloads are compared; ties select RAW.
// An outer container must verify its complete payload checksum before decode.
bool qf_encode(const std::vector<uint8_t>& input, std::vector<uint8_t>& payload,
               std::string& error);

// All parsing, model initialization, allocation/release, RLE and entropy work
// belong inside this function. Correctly sized output storage is reused.
// Wire length must equal expected_n <2^24; vectors must not alias.
// On failure partial output may remain. No implicit checksum is provided here.
bool qf_decode(const std::vector<uint8_t>& payload, uint32_t expected_n,
               std::vector<uint8_t>& output, std::string& error);

// Future cloud gate: independent hand-derived future-rank vectors, fixed
// probability/mean answers, rANS states and actual coded-model round trips.
bool qf_model_selftest(std::string& error);

}  // namespace crown2h23

#endif
