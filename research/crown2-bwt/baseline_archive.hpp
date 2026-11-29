#pragma once

#include <cstdint>
#include <string>
#include <vector>

#ifndef CROWN2_BASELINE_API
#if defined(__GNUC__) || defined(__clang__)
#define CROWN2_BASELINE_API __attribute__((visibility("default")))
#else
#define CROWN2_BASELINE_API
#endif
#endif

namespace crown2 {

// Full pinned libbsc block archives, exactly the TurboBench bsc,0e0 API
// parameters: LZP hash 15, minimum 72, BWT, QLFC_FAST, FASTMODE only.
// This is reference-only public API use; no libbsc implementation is copied.
// Every byte emitted by libbsc, including its 28-byte header, is charged.
// Incompressibility (-3) is an error here, never a silent store/fallback.
[[nodiscard]] CROWN2_BASELINE_API bool baseline_archive_encode(
    const std::vector<std::uint8_t>& input,
    std::vector<std::uint8_t>& packet, std::string& error);

// Validate bounded public block-info fields before full bsc_decompress.
// expected_n comes from the independently SHA-bound reference input, not an
// unchecked archive field. Complete API work and output resize are inside.
// This API is for the trusted benchmark reference, not a production service.
[[nodiscard]] CROWN2_BASELINE_API bool baseline_archive_decode(
    const std::vector<std::uint8_t>& packet, std::uint32_t expected_n,
    std::vector<std::uint8_t>& output, std::string& error);

// Method control only: explicitly call bsc_store. This is never invoked as
// fallback by baseline_archive_encode or by the main DEV-2/Silesia baseline.
[[nodiscard]] CROWN2_BASELINE_API bool baseline_archive_store_control(
    const std::vector<std::uint8_t>& input,
    std::vector<std::uint8_t>& packet, std::string& error);

} // namespace crown2
