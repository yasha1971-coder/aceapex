#ifndef CROWN2_H23_ENTROPY_QF_HPP
#define CROWN2_H23_ENTROPY_QF_HPP

#include <cstdint>
#include <string>
#include <vector>

namespace crown2h23 {

inline constexpr uint32_t QfFormatBound = uint32_t{1} << 27;   // aceapex BWT-TAR-1: 2^27 (was 2^24); a bound of the reader only - the bytes do not depend on it

enum class QfRankSuffix : uint8_t {
    Adaptive = 0, UniformFrom4 = 4, UniformFrom6 = 6, Categorical = 8
};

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

// H24 variants preserve all run-length and rank-prefix models. If the rank
// bucket q=floor(log2(rank)) reaches 4 or 6, its q low bits are one uniform
// rANS12 symbol rather than q adaptive binary symbols. Those disjoint rank
// suffix models are not updated; all per-symbol means still are. Magic is
// C2QF0002 (UniformFrom4) or C2QF0003 (UniformFrom6); the remaining framing,
// complete RAW tie rule, validation and allocation contract are unchanged.
// Adaptive selects exactly the original C2QF0001 serialization above. Decoders
// require the caller's variant to match the payload, including RAW payloads.
bool qf_encode_variant(const std::vector<uint8_t>& input, QfRankSuffix suffix,
                       std::vector<uint8_t>& payload, std::string& error,
                       uint64_t* stored_transitions = nullptr);
bool qf_decode_variant(const std::vector<uint8_t>& payload, uint32_t expected_n,
                       QfRankSuffix suffix, std::vector<uint8_t>& output,
                       std::string& error);

// Future cloud gate: independent hand-derived future-rank vectors, fixed
// probability/mean answers, rANS states and actual coded-model round trips.
bool qf_model_selftest(std::string& error);
// aceapex BWTENC-2: frees the per-thread cache of QF run transforms (encode_pair calls it when it returns)
void qf_transform_cache_clear();

}  // namespace crown2h23

#endif
