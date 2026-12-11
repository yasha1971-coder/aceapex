#ifndef CROWN2_LIBRARY_BWT_HPP
#define CROWN2_LIBRARY_BWT_HPP

#include <cstdint>
#include "bwt_compat.hpp"   // aceapex: C++17 span (was <span>)
#include <string>
#include <vector>

namespace crown2 {

inline constexpr std::uint32_t LibraryBwtBound = std::uint32_t{1} << 28;
inline constexpr std::uint32_t LibraryBwtIndexLimit = 256;

// A distinct future representation using the permitted pinned libsais library
// in both directions. This does not change the historical own-inverse H2.1
// representation, experiment, or verdict. No libbsc implementation is used.
//
// r is an explicit caller-selected sampling distance, a power of two >=2 that
// fits positive int32_t. For n>0, indexes.size()==1+(n-1)/r<=256; every index is
// unique and in 1..n. indexes[0] is the primary row, not a duplicate extra field.
// For n==0, bwt/indexes are empty. For n==1, bwt is the input byte and I[0]==1.
// A future wire format must charge n, r, all indexes and all payload/framing
// bytes. This in-memory object defines no serialization or archive checksum.
struct LibraryBwtImage {
    std::uint32_t n = 0;
    std::uint32_t r = 2;
    std::vector<std::uint8_t> bwt;
    std::vector<std::int32_t> indexes;
};

// Forward libsais_bwt_aux, fs=0, freq=nullptr. Its success return is zero;
// primary comes from indexes[0]. Output changes only on success.
bool library_bwt_encode(axbwt::span<const std::uint8_t> input, std::uint32_t r,
                        LibraryBwtImage& output, std::string& error);

// Complete inverse-phase entry. Only image.n/r/indexes are read; image.bwt is
// not inspected or copied. working must contain exactly n BWT bytes, prepared
// by the caller (e.g. by entropy decode). T==U is the documented libsais in-place
// contract. working storage must not overlap the index array.
//
// All metadata checks, n+1-int32 temporary workspace allocation, library
// histogram/table/traversal and workspace release occur inside this call. The
// workspace is deliberately not zero-filled before libsais writes it. No
// persistent/context workspace or uncharged prebuilt inverse table is used.
//
// This is a bounded transform wrapper, not an adversarial archive decoder.
// The outer format must check framing/integrity before calling it and verify
// restored integrity afterwards. On failure working may contain partial bytes.
bool library_bwt_decode_inplace(const LibraryBwtImage& image,
                                axbwt::span<std::uint8_t> working,
                                std::string& error);

// Convenience path including a BWT copy; never substitute this for the
// registered inverse-only timing entry above. Output changes only on success.
bool library_bwt_decode(const LibraryBwtImage& image,
                        std::vector<std::uint8_t>& output, std::string& error);

} // namespace crown2

#endif
