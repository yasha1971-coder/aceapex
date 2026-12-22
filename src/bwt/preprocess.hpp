#ifndef CROWN2_H23_PREPROCESS_HPP
#define CROWN2_H23_PREPROCESS_HPP

#include <cstdint>
#include <string>
#include <vector>

namespace crown2h23 {

using Bytes = std::vector<uint8_t>;
enum class Filter : uint32_t { Plain = 0, E8E9 = 1, Dictionary = 2 };
inline constexpr uint32_t PreprocessBound = uint32_t{1} << 27;   // aceapex BWT-TAR-1: 2^27 (was 2^24)

// Adapted from MIT xqbpb/fast evolve_fast.cpp at the commit recorded in
// PREPROCESS_SOURCES.md. Three exclusive candidates, not combined filters.
// Inputs and outputs must be smaller than PreprocessBound; vectors cannot alias.
// Dictionary uses the original adaptive hybrid: absent-byte codes when at least
// two bytes are absent, otherwise mixed escape codes (scheme3/cap8160/count16).
// It adds ONE charged subtype byte: 0 absent-byte payload, 1 escape payload.
// The following payload bytes have the pinned upstream transform grammar.
// A Dictionary false return with EMPTY error means not applicable; output is
// unchanged. Every other false return explains an actual error. No data-dependent
// transform choice is made here: the encoder compares complete archive bytes.
bool transform(const Bytes& input, Filter filter, Bytes& output, std::string& error);

// Strict bounded/canonical-varint parsing, exact expected length and consumption.
// expected_n is the original block size and must be below PreprocessBound.
// Output storage is reused. A failed decode may leave partial output.
bool untransform(const Bytes& input, Filter filter, uint32_t expected_n,
                 Bytes& output, std::string& error);

// Future cloud-only method gate: known E8/E9 boundary answers, both dictionary
// branches, deterministic roundtrips, inapplicability and malformed/alias tests.
// This function has not run merely because the source was prepared.
bool preprocess_selftest(std::string& error);

}  // namespace crown2h23

#endif
