#ifndef CROWN2_H23_ARCHIVE_HPP
#define CROWN2_H23_ARCHIVE_HPP

#include "preprocess.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace crown2h23 {

inline constexpr std::uint32_t ArchiveFormatBound = std::uint32_t{1} << 27;   // aceapex BWT-TAR-1: 2^27 (header version 7 has blocks up to 2^26; version 5 is bounded by its container, 2^23)
inline constexpr std::uint32_t ArchiveHeaderBytes = 64;
enum class Entropy : std::uint32_t { V3 = 0, QF = 1, QF4 = 2, QF6 = 3, QFCdf = 4 };
enum class CandidateState : std::uint32_t { Encoded = 0, Inapplicable = 1, OutputCap = 2 };

struct CandidateStats {
    Filter filter = Filter::Plain;
    CandidateState state = CandidateState::Inapplicable;
    // Zero for an inapplicable/cap-rejected candidate; state makes those fields
    // explicitly non-measurements, rather than zero-byte archive results.
    std::uint32_t trans_n = 0;
    std::uint32_t packet_bytes = 0;
};

struct ArchiveChoice {
    Filter filter = Filter::Plain;
    Entropy entropy = Entropy::V3;
    std::uint32_t orig_n = 0;
    std::uint32_t trans_n = 0;
    std::uint32_t packet_bytes = 0;
    std::vector<CandidateStats> candidates;
};
using Choice = ArchiveChoice;

// Own complete block archive; no old inverse implementation is linked.
// The encoder tries exactly Plain, E8E9 and Dictionary independently. Select
// the smallest COMPLETE frame; ties choose the lower Filter ID. Inapplicable
// dictionary and mechanical >=2^24 preprocessor output caps are recorded,
// never confused with codec/allocation/API errors. V3 is fixed at groups256 /
// shift5; QF uses its separately defined fixed format. H24 QF4/QF6 use distinct
// C2QF0002/C2QF0003 entropy headers; legacy V3/QF bytes remain unchanged.
// Both BWT directions use
// permitted libsais, with r=smallest power of two >=ceil(trans_n/8), minimum2.
//
// Wire: magic "C2BWT001", followed by these little-endian uint32 fields:
// offset8 orig_n;12 trans_n;16 frame_n;20 entropy_n;24 r;28 index_count;
// 32 Filter;36 Entropy;40 originalCRC32C;44 bodyCRC32C;48 headerCRC32C;
// offsets52/56/60 reserved zero. Header CRC covers all64 bytes with its own
// field zeroed. Body is exactly index_count LEuint32 indexes then the complete
// entropy payload. Every byte is charged; no old32-byte phase wrapper exists.
// All transforms' metadata is in-band before BWT, including dictionary subtype.
// Source vectors/frame cannot alias; frame/choice change only on success.
bool encode(const Bytes& input, Entropy entropy, Bytes& frame,
            ArchiveChoice& choice, std::string& error);

// Complete reader. expected_n is independently known by the benchmark caller;
// it must match the protected orig_n. Header/body integrity, exact framing,
// fixed sampling and index checks happen before payload/model allocation.
// Entropy parsing/setup/allocation, permitted libsais inverse workspace,
// preprocessing reversal, all CRCs and temporary release belong inside this
// call. Correctly sized caller output storage is reused. Plain identity is
// decoded directly in that output; filtered paths use required transient data.
// On failure partial output may remain. No persistent decoder context is used.
bool decode(const Bytes& frame, std::uint32_t expected_n,
            Bytes& output, std::string& error);

// Method controls only: use exactly one filter, without auto selection, so
// the native method gate can exercise every parser/inverse branch. A skipped
// inapplicable/cap-rejected candidate returns false with empty error and a
// populated one-candidate choice. This is not used for main DEV-2 archives.
// TRINITY-BWTENC-1: ne entropy coders over one preprocess + one BWT per filter; frames[e] / choices[e] as encode(input, ent[e])
bool encode_pair(const Bytes& input, const Entropy* ent, int ne, Bytes* frames, ArchiveChoice* choices, std::string& error);

bool encode_forced_for_control(const Bytes& input, Entropy entropy, Filter filter,
                               Bytes& frame, ArchiveChoice& choice,
                               std::string& error);

} // namespace crown2h23

#endif
