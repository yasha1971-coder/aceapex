// bwt_compat.hpp - BWT-1 (2.8.0): the few C++20 library pieces H2.32 uses, for the C++17 build of aceapex (and of TurboBench /
// lzbench, which build the library with -std=c++17). Behaviour as the standard's for the uses in src/bwt: a non-owning span
// (data, size, empty, operator[]), popcount and bit_width of uint32_t. Little-endian hosts only (static check where H2.32
// had std::endian). Not a general replacement.
#ifndef AX_BWT_COMPAT_HPP
#define AX_BWT_COMPAT_HPP
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <cstring>
#include <utility>
namespace axbwt {
template <class T> class span {
    T* p_ = nullptr; std::size_t n_ = 0;
public:
    span() = default;
    span(T* p, std::size_t n) : p_(p), n_(n) {}
    template <class C, class = std::enable_if_t<std::is_convertible<decltype(std::declval<C&>().data()), T*>::value>>
    span(C& c) : p_(c.data()), n_(c.size()) {}
    T* data() const { return p_; } std::size_t size() const { return n_; } bool empty() const { return n_ == 0; }
    T& operator[](std::size_t i) const { return p_[i]; }
    T* begin() const { return p_; } T* end() const { return p_ + n_; }
};
inline int popcount32(std::uint32_t x) { int c = 0; while (x) { x &= x - 1; ++c; } return c; }
inline std::uint32_t bit_width32(std::uint32_t x) { std::uint32_t w = 0; while (x) { ++w; x >>= 1; } return w; }
// H2.32 reads 16-bit lanes through memcpy and SSE registers: little-endian hosts only
inline bool little_endian_host() { const std::uint16_t v = 1; unsigned char b; std::memcpy(&b, &v, 1); return b == 1; }
} // namespace axbwt
#endif
