#include "entropy_qf.hpp"

#include <algorithm>
#include <array>
#include "bwt_compat.hpp"   // aceapex: C++17 (was <bit>)
#include <cstddef>
#include <cstring>
#include <memory>
#include <new>
#include <stdexcept>
#include <type_traits>
#include <utility>
#if (defined(__SSE2__) || defined(_M_X64)) && defined(__SSSE3__) && !defined(AX_BWT_SCALAR)   // aceapex: SSE path, else scalar
#include <emmintrin.h>
#include <tmmintrin.h>
#else
#include "bwt_sse_emul.hpp"   // the same operations on plain lanes (ARM, macOS arm64; AX_BWT_SCALAR for the judge)
#endif

// BWT-QLFC-1 (decoder only, same bytes): QF_C1 interleaves the 4 independent lanes of the categorical decoder; QF_C2 writes
// short runs with one 16-byte store inside the lane; QF_C5 moves the inverse-MTF list in 16-byte blocks for ranks >= 16.
#ifndef QF_C1
#define QF_C1 1
#endif
#ifndef QF_C2
#define QF_C2 0                           // step 1 measured slower (x0.97); off
#endif
#ifndef QF_C5
#define QF_C5 0                           // step 1 measured slower (x0.99); off
#endif
// TRINITY-QLFC-3: QF_IL = lanes decoded together (1 = one after another, 2 = in pairs, 4 = all four; QF_C1 = 1 is IL 4);
// QF_B = 1 decodes without value-dependent branches: no single-length fast path, fixed-length predicated bit / uniform steps
// (an inactive step has frequency 4096 / start 0: state unchanged, no byte read, model unchanged), runs <= 8 in one store.
#ifndef QF_IL
#define QF_IL (QF_C1 ? 4 : 1)
#endif
#ifndef QF_B
#define QF_B 0
#endif
namespace crown2h23 {
namespace {

using Bytes = std::vector<uint8_t>;
using Events = std::vector<uint16_t>;
constexpr uint32_t RunChunk = 65536;
constexpr uint32_t ScaleBits = 12;
constexpr uint32_t Scale = uint32_t{1} << ScaleBits;
constexpr uint32_t RansL = uint32_t{1} << 23;
constexpr uint32_t StateLimit = uint32_t{1} << 31;
constexpr uint32_t MaxEventsPerRun = 61;
constexpr uint32_t RankPrefixCount = 9 * 7;
constexpr uint32_t LastZeroCount = 9;
constexpr uint32_t RankLowCount = 247;
constexpr uint32_t LengthPrefixCount = 16 * 23;
constexpr uint32_t LengthLowCount = 276;
constexpr std::array<uint32_t, 8> RankOffsets{0, 0, 1, 4, 11, 26, 57, 120};
constexpr std::array<uint8_t, 8> Magic{'C','2','Q','F','0','0','0','1'};
constexpr std::array<uint8_t, 8> Magic4{'C','2','Q','F','0','0','0','2'};
constexpr std::array<uint8_t, 8> Magic6{'C','2','Q','F','0','0','0','3'};
constexpr std::array<uint8_t, 8> MagicCategorical{'C','2','Q','F','0','0','0','4'};
constexpr uint16_t UniformTag = 0x8000;

class Invalid : public std::runtime_error {
public:
    explicit Invalid(const char* text) : std::runtime_error(text) {}
};

void require(bool condition, const char* text) {
    if (!condition) throw Invalid(text);
}

const std::array<uint8_t,8>& variant_magic(QfRankSuffix suffix) {
    switch (suffix) {
    case QfRankSuffix::Adaptive: return Magic;
    case QfRankSuffix::UniformFrom4: return Magic4;
    case QfRankSuffix::UniformFrom6: return Magic6;
    case QfRankSuffix::Categorical: return MagicCategorical;
    }
    throw Invalid("unsupported qf rank suffix variant");
}

bool uniform_suffix(QfRankSuffix suffix, uint32_t q) {
    return suffix != QfRankSuffix::Adaptive && q >= static_cast<uint32_t>(suffix);
}

uint32_t log2_floor(uint32_t value) {
    require(value != 0, "qf logarithm of zero");
    uint32_t result = 0;
    while (value > 1) { value >>= 1; ++result; }
    return result;
}

uint32_t boundary(uint32_t lane, uint32_t n, uint32_t lanes) {
    return static_cast<uint32_t>((uint64_t{lane} * n) / lanes);
}

uint64_t maximum_payload(uint32_t n) {
    // At most 15*n+one last-zero flag per lane binary events overall.
    // Two renormalization bytes/event, plus conservative metadata/state room.
    const uint64_t chunks = (uint64_t{n} + RunChunk - 1) / RunChunk + 4;
    return uint64_t{32} * n + 65536 + uint64_t{64} * chunks;
}

void put_var(Bytes& data, uint32_t value) {
    do {
        const uint8_t byte = static_cast<uint8_t>(value & 127);
        value >>= 7;
        data.push_back(static_cast<uint8_t>(byte | (value ? 128 : 0)));
    } while (value != 0);
}

class Reader {
public:
    explicit Reader(const Bytes& data) : data_(data) {}
    uint8_t byte() {
        require(position_ < data_.size(), "truncated qf payload");
        return data_[position_++];
    }
    uint32_t var(uint32_t maximum) {
        uint32_t value = 0;
        for (uint32_t i = 0; i < 5; ++i) {
            const uint8_t part = byte();
            require(i != 4 || (part & 240) == 0, "qf integer overflow");
            value |= uint32_t{part & 127u} << (7 * i);
            if ((part & 128) == 0) {
                require((i == 0 || part != 0) && value <= maximum,
                        "noncanonical or excessive qf integer");
                return value;
            }
        }
        throw Invalid("unterminated qf integer");
    }
    std::size_t take(uint32_t count) {
        require(count <= data_.size() - position_, "qf data exceeds payload");
        const auto result = position_;
        position_ += count;
        return result;
    }
    bool finished() const { return position_ == data_.size(); }
private:
    const Bytes& data_;
    std::size_t position_ = 0;
};

void update_probability(uint16_t& p1, uint32_t bit) {
    uint32_t p = p1;
    if (bit != 0) p = std::min(Scale - 1, p + ((Scale - p + 31) >> 5));
    else p = std::max(uint32_t{1}, p - ((p + 31) >> 5));
    p1 = static_cast<uint16_t>(p);
}

void update_mean(uint32_t& mean, uint32_t value) {
    const uint32_t target = value << 5;
    if (target > mean) mean += (target - mean + 31) >> 5;
    else mean -= (mean - target + 31) >> 5;
}

void event(Events& events, uint16_t& p1, uint32_t bit) {
    events.push_back(static_cast<uint16_t>((uint32_t{p1} << 1) | bit));
    update_probability(p1, bit);
}

void uniform_event(Events& events, uint32_t q, uint32_t value) {
    require(q >= 4 && q <= 7 && value < (uint32_t{1} << q),
            "invalid qf uniform suffix event");
    // Binary events are <=8191. Bit15 identifies a uniform event; bits8..10
    // store q and bits0..6 its value. No tag is serialized into the payload.
    events.push_back(static_cast<uint16_t>(UniformTag | (q << 8) | value));
}

struct Interval {
    uint16_t start;
    uint16_t frequency;
};

Interval logged_interval(uint16_t input) {
    if ((input & UniformTag) != 0) {
        require((input & 0x7880) == 0, "noncanonical qf uniform event tag");
        const uint32_t q = (input >> 8) & 7;
        const uint32_t value = input & 127;
        require(q >= 4 && q <= 7 && value < (uint32_t{1} << q),
                "qf logged uniform symbol outside range");
        const uint32_t frequency = uint32_t{1} << (ScaleBits - q);
        return {static_cast<uint16_t>(value * frequency), static_cast<uint16_t>(frequency)};
    }
    const uint32_t p1 = input >> 1;
    require(p1 != 0 && p1 < Scale, "qf logged probability outside range");
    const uint16_t p0 = static_cast<uint16_t>(Scale - p1);
    if (input & 1) return {p0, static_cast<uint16_t>(p1)};
    return {0, p0};
}

Interval logged_interval(Interval input) { return input; }

template<typename Event>
Bytes encode_events(const std::vector<Event>& events, uint32_t runs) {
    require(!events.empty() && events.size() <= uint64_t{MaxEventsPerRun} * runs,
            "qf event count exceeds run bound");
    uint32_t state = RansL;
    Bytes emitted;
    emitted.reserve(events.size() * 2);
    for (auto it = events.rbegin(); it != events.rend(); ++it) {
        const auto [start, frequency] = logged_interval(*it);
        require(frequency != 0 && start + frequency <= Scale, "qf invalid logged interval");
        const uint64_t maximum = uint64_t{(RansL >> ScaleBits) << 8} * frequency;
        while (state >= maximum) {
            emitted.push_back(static_cast<uint8_t>(state));
            state >>= 8;
        }
        const uint64_t next = (uint64_t{state / frequency} << ScaleBits) +
                              state % frequency + start;
        require(next >= RansL && next < StateLimit, "qf encoded state outside range");
        state = static_cast<uint32_t>(next);
    }
    require(emitted.size() <= events.size() * 2, "qf event emission exceeds bound");
    Bytes coded;
    coded.reserve(emitted.size() + 4);
    for (uint32_t shift = 0; shift < 32; shift += 8)
        coded.push_back(static_cast<uint8_t>(state >> shift));
    coded.insert(coded.end(), emitted.rbegin(), emitted.rend());
    require(coded.size() <= uint64_t{4} + uint64_t{122} * runs,
            "qf coded chunk exceeds run bound");
    return coded;
}

struct RansReader {
    uint32_t state = 0;
    const uint8_t* cursor = nullptr;
    const uint8_t* end = nullptr;
    void start(const Bytes& data, std::size_t offset, uint32_t bytes) {
        require(bytes >= 4 && offset <= data.size() && bytes <= data.size() - offset,
                "invalid qf ANS data range");
        cursor = data.data() + offset;
        end = cursor + bytes;
        state = 0;
        for (uint32_t shift = 0; shift < 32; shift += 8)
            state |= uint32_t{*cursor++} << shift;
        require(state >= RansL && state < StateLimit, "invalid qf initial ANS state");
    }
    template<bool MaskedRefill = false>
    uint32_t bit(uint16_t& p1) {
        const uint32_t zero_frequency = Scale - p1;
        const uint32_t slot = state & (Scale - 1);
        const uint32_t value = static_cast<uint32_t>(slot >= zero_frequency);
        if constexpr (MaskedRefill) {
            const uint32_t mask = 0u - value;
            const uint32_t frequency = zero_frequency ^ ((zero_frequency ^ p1) & mask);
            const uint32_t start = zero_frequency & mask;
            // Round toward the selected endpoint before clamping to 1..4095.
            const uint32_t next = ((31u * (p1 + value)) >> 5) + (value << 7);
            advance<true>(frequency, slot - start);
            p1 = static_cast<uint16_t>(next + (next == 0) - (next >> ScaleBits));
        } else {
            const uint32_t frequency = value ? p1 : zero_frequency;
            const uint32_t start = value ? zero_frequency : 0;
            advance(frequency, slot - start);
            update_probability(p1, value);
        }
        return value;
    }
    template<bool MaskedRefill = false>
    uint32_t uniform(uint32_t q) {
        require(q >= 1 && q <= ScaleBits, "invalid qf uniform suffix width");
        const uint32_t frequency = uint32_t{1} << (ScaleBits-q);
        const uint32_t value = (state & (Scale-1)) >> (ScaleBits-q);
        advance<MaskedRefill>(frequency, state & (frequency - 1));
        return value;
    }
    // QF_B: a binary decision when active, else the identity step (frequency Scale, start 0: no state change, no byte, no update)
    uint32_t bit_if(uint16_t& p1, uint32_t active) {
        const uint32_t a = 0u - active, p = p1 & a;
        const uint32_t zero_frequency = Scale - p;
        const uint32_t slot = state & (Scale - 1);
        const uint32_t value = static_cast<uint32_t>(slot >= zero_frequency);
        const uint32_t mask = 0u - value;
        const uint32_t frequency = zero_frequency ^ ((zero_frequency ^ p) & mask);
        const uint32_t start = zero_frequency & mask;
        const uint32_t next = ((31u * (p + value)) >> 5) + (value << 7);
        advance<true>(frequency, slot - start);
        const uint32_t updated = next + (next == 0) - (next >> ScaleBits);
        p1 = static_cast<uint16_t>((updated & a) | (p1 & ~a));
        return value;
    }
    // QF_B: q uniform bits when q >= 1; q == 0 is the identity step and returns 0
    uint32_t uniform_raw(uint32_t q) {
        const uint32_t frequency = uint32_t{1} << (ScaleBits - q);
        const uint32_t value = (state & (Scale - 1)) >> (ScaleBits - q);
        advance<true>(frequency, state & (frequency - 1));
        return value;
    }
    template<bool MaskedRefill = false>
    void advance(uint32_t frequency, uint32_t residue) {
        state = frequency * (state >> ScaleBits) + residue;
        if constexpr (MaskedRefill) {
            if (state >= (RansL >> 8) && cursor != end) [[likely]] {
                // One byte is available and sufficient. The cursor advances
                // only when the inverse transition needs that byte.
                const uint32_t refill = state < RansL;
                state = (state << (8 * refill)) | (uint32_t{*cursor} & (0u - refill));
                cursor += refill;
                return;
            }
        }
        if (state >= RansL) return;
        // The inverse transition cannot yield less than RansL / Scale.
        // Two bytes bring that minimum back above RansL.
        if (state >= (RansL >> 8)) {
            require(cursor != end, "qf ANS renormalization exceeds chunk");
            state = (state << 8) | *cursor++;
            return;
        }
        require(end - cursor >= 2, "qf ANS renormalization exceeds chunk");
        state = (state << 16) | (uint32_t{cursor[0]} << 8) | cursor[1];
        cursor += 2;
    }
    void finish() const {
        require(state == RansL && cursor == end, "qf final state or consumption differs");
    }
};

struct Models {
    std::array<uint16_t, RankPrefixCount> rank_prefix;
    std::array<uint16_t, LastZeroCount> last_zero;
    std::array<uint16_t, RankLowCount> rank_low;
    std::array<uint16_t, LengthPrefixCount> length_prefix;
    std::array<uint16_t, LengthLowCount> length_low;
    std::array<uint32_t, 256> rank_mean;
    std::array<uint32_t, 256> length_mean;
    void reset() {
        rank_prefix.fill(2048); last_zero.fill(2048); rank_low.fill(2048);
        length_prefix.fill(2048); length_low.fill(2048);
        rank_mean.fill(32); length_mean.fill(32);
    }
};

uint32_t rank_context(const Models& models, uint8_t symbol) {
    return log2_floor(1 + (models.rank_mean[symbol] >> 5));
}

uint32_t length_context(const Models& models, uint8_t symbol) {
    return std::min(uint32_t{15},
                    log2_floor(std::max(uint32_t{1}, models.length_mean[symbol] >> 5)));
}

void encode_length(Events& events, Models& models, uint8_t symbol, uint32_t length) {
    require(length != 0 && length < QfFormatBound, "invalid qf run length");
    const uint32_t q = log2_floor(length);
    const uint32_t context = length_context(models, symbol);
    for (uint32_t j = 0; j < 23; ++j) {
        const uint32_t more = static_cast<uint32_t>(q > j);
        event(events, models.length_prefix[context * 23 + j], more);
        if (!more) break;
    }
    const uint32_t base = q * (q - (q != 0)) / 2;
    for (uint32_t i = 0; i < q; ++i)
        event(events, models.length_low[base + i], (length >> (q - 1 - i)) & 1);
}

uint32_t decode_length(RansReader& reader, Models& models, uint8_t symbol) {
    const uint32_t context = length_context(models, symbol);
    uint32_t q = 0;
    while (q < 23 && reader.bit(models.length_prefix[context * 23 + q])) ++q;
    uint32_t value = uint32_t{1} << q;
    const uint32_t base = q * (q - (q != 0)) / 2;
    for (uint32_t i = 0; i < q; ++i)
        value |= reader.bit(models.length_low[base + i]) << (q - 1 - i);
    return value;
}

void encode_rank(Events& events, Models& models, uint8_t symbol, uint32_t rank,
                 bool last, uint32_t alphabet, QfRankSuffix suffix) {
    require(rank < alphabet && (last || rank != 0), "invalid qf future rank");
    const uint32_t context = rank_context(models, symbol);
    require(context < 9, "qf rank context exceeds bound");
    if (last) {
        event(events, models.last_zero[context], static_cast<uint32_t>(rank == 0));
        if (rank == 0) return;
    }
    const uint32_t q = log2_floor(rank);
    for (uint32_t j = 0; j < 7; ++j) {
        const uint32_t more = static_cast<uint32_t>(q > j);
        event(events, models.rank_prefix[context * 7 + j], more);
        if (!more) break;
    }
    if (uniform_suffix(suffix,q)) {
        uniform_event(events,q,rank-(uint32_t{1} << q));
        return;
    }
    uint32_t node = 1;
    for (uint32_t i = 0; i < q; ++i) {
        const uint32_t bit = (rank >> (q - 1 - i)) & 1;
        event(events, models.rank_low[RankOffsets[q] + node - 1], bit);
        node = node * 2 + bit;
    }
}

template<QfRankSuffix Suffix>
uint32_t decode_rank(RansReader& reader, Models& models, uint8_t symbol,
                     bool last, uint32_t alphabet) {
    const uint32_t context = rank_context(models, symbol);
    require(context < 9, "qf decoded rank context exceeds bound");
    if (last && reader.bit(models.last_zero[context])) return 0;
    uint32_t q = 0;
    while (q < 7 && reader.bit(models.rank_prefix[context * 7 + q])) ++q;
    uint32_t rank = uint32_t{1} << q;
    // Variant dispatch happens once at the public entry point. In particular
    // QF1 has exactly its adaptive suffix loop, with no runtime mode branch.
    if constexpr (Suffix != QfRankSuffix::Adaptive) {
        if (q >= static_cast<uint32_t>(Suffix)) {
            rank |= reader.uniform(q);
            require(rank < alphabet, "qf decoded rank exceeds alphabet");
            return rank;
        }
    }
    uint32_t node = 1;
    for (uint32_t i = 0; i < q; ++i) {
        const uint32_t bit = reader.bit(models.rank_low[RankOffsets[q] + node - 1]);
        rank |= bit << (q - 1 - i);
        node = node * 2 + bit;
    }
    require(rank < alphabet, "qf decoded rank exceeds alphabet");
    return rank;
}

using Intervals = std::vector<Interval>;

void record_uniform(Intervals& events, uint32_t width, uint32_t value) {
    const uint32_t frequency = Scale >> width;
    events.push_back({static_cast<uint16_t>(value * frequency),
                      static_cast<uint16_t>(frequency)});
}

void record_bit(Intervals& events, uint16_t& p1, uint32_t bit) {
    const uint16_t p0 = static_cast<uint16_t>(Scale - p1);
    events.push_back(bit ? Interval{p0, p1} : Interval{0, p0});
    update_probability(p1, bit);
}

struct alignas(16) ExponentCdf {
    // C_0 stays at zero. C_8 is implicit and stays at Scale.
    std::array<uint16_t, 8> values{0, 512, 1024, 1536, 2048, 2560, 3072, 3584};

    Interval interval(uint32_t symbol) const {
        if (symbol == values.size() - 1) {
            const uint16_t begin = values.back();
            return {begin, static_cast<uint16_t>(Scale - begin)};
        }
        uint32_t pair;
        std::memcpy(&pair, values.data() + symbol, sizeof(pair));
        const auto begin = static_cast<uint16_t>(pair);
        return {begin, static_cast<uint16_t>((pair >> 16) - begin)};
    }

    __m128i load() const {
        return _mm_load_si128(reinterpret_cast<const __m128i*>(values.data()));
    }

    static __m128i preceding_boundaries(__m128i boundaries, uint32_t slot) {
        return _mm_cmpgt_epi16(_mm_set1_epi16(static_cast<short>(slot + 1)), boundaries);
    }

    static uint32_t exponent(__m128i preceding) {
        const auto mask = static_cast<uint32_t>(_mm_movemask_epi8(preceding));
        // The zero endpoint always precedes the slot.
        return axbwt::popcount32(mask) / 2 - 1;
    }

    void update(__m128i boundaries, __m128i target) {
        const __m128i step = _mm_srai_epi16(_mm_sub_epi16(target, boundaries), 5);
        _mm_store_si128(reinterpret_cast<__m128i*>(values.data()), _mm_add_epi16(boundaries, step));
    }

    void observe(__m128i boundaries, uint32_t symbol) {
        const __m128i indices = _mm_setr_epi16(0, 1, 2, 3, 4, 5, 6, 7);
        const __m128i upper = _mm_cmpgt_epi16(indices, _mm_set1_epi16(static_cast<short>(symbol)));
        // C_i = x_i + i, so the targets for C_i are the former targets plus i.
        const __m128i target = _mm_add_epi16(indices, _mm_and_si128(upper, _mm_set1_epi16(4088)));
        update(boundaries, target);
    }

    void observe_decoded(__m128i boundaries, __m128i preceding) {
        // C_i <= slot exactly when i <= symbol. The remaining lanes take
        // the upper target without broadcasting the decoded exponent.
        const __m128i indices = _mm_setr_epi16(0, 1, 2, 3, 4, 5, 6, 7);
        const __m128i target = _mm_add_epi16(indices, _mm_andnot_si128(preceding, _mm_set1_epi16(4088)));
        update(boundaries, target);
    }
};
static_assert(sizeof(ExponentCdf) == 16);

struct CategoricalModels {
    struct ByteModels { ExponentCdf length, rank; };
    std::array<ByteModels, 256> by_byte;
    std::array<uint16_t, 21> length_low;
    std::array<uint16_t, 11> rank_low;

    void reset() {
        by_byte.fill(ByteModels{});
        length_low.fill(2048);
        rank_low.fill(2048);
    }
};
static_assert(sizeof(CategoricalModels) == 8256);

template<bool SingleLength = false>
uint32_t read_exponent(RansReader& reader, ExponentCdf& cdf) {
    const uint32_t slot = reader.state & (Scale - 1);
    const __m128i boundaries = cdf.load();
    if constexpr (SingleLength) {
        const uint32_t first = cdf.values[1];
        if (slot < first) {
            cdf.update(boundaries, _mm_setr_epi16(0, 4089, 4090, 4091, 4092, 4093, 4094, 4095));
            reader.advance<true>(first, slot);
            return 0;
        }
    }
    const __m128i preceding = ExponentCdf::preceding_boundaries(boundaries, slot);
    const uint32_t symbol = ExponentCdf::exponent(preceding);
    const auto [start, frequency] = cdf.interval(symbol);
    cdf.observe_decoded(boundaries, preceding);
    reader.advance<true>(frequency, slot - start);
    return symbol;
}

void record_exponent(Intervals& events, ExponentCdf& cdf, uint32_t symbol) {
    events.push_back(cdf.interval(symbol));
    cdf.observe(cdf.load(), symbol);
}

void encode_length(Intervals& events, CategoricalModels& models, uint8_t symbol, uint32_t length) {
    const uint32_t q = axbwt::bit_width32(length) - 1;
    record_exponent(events, models.by_byte[symbol].length, std::min(q, 7u));
    if (q >= 7) {
        record_uniform(events, 5, q - 7);
        const uint32_t low_width = std::min(q, ScaleBits);
        if (q > low_width)
            record_uniform(events, q - low_width, (length >> low_width) ^ (1u << (q - low_width)));
        record_uniform(events, low_width, length & ((1u << low_width) - 1));
        return;
    }
    const uint32_t base = q * (q - (q != 0)) / 2;
    for (uint32_t i = 0; i < q; ++i)
        record_bit(events, models.length_low[base + i], (length >> (q - 1 - i)) & 1);
}

uint32_t decode_length(RansReader& reader, CategoricalModels& models, uint8_t symbol) {
#if QF_B
    const uint32_t qb = read_exponent<false>(reader, models.by_byte[symbol].length);   // the same symbol and update as the fast path
    if (qb != 7) [[likely]] {
        uint32_t length = 1u << qb;
        const uint32_t base = qb * (qb - (qb != 0)) / 2;
        for (uint32_t i = 0; i < 6; ++i) {
            const uint32_t act = static_cast<uint32_t>(i < qb);
            length |= reader.bit_if(models.length_low[base + i], act) << ((qb - 1 - i) & 31);
        }
        return length;
    }
    uint32_t q = qb;
#else
    uint32_t q = read_exponent<true>(reader, models.by_byte[symbol].length);
#endif
    if (q == 0) return 1;
    if (q == 7) {
        q += reader.uniform<true>(5);
        require(q <= 23, "qf categorical length exponent exceeds bound");
        const uint32_t low_width = std::min(q, ScaleBits);
        const uint32_t high = q > low_width ? reader.uniform<true>(q - low_width) : 0;
        return (1u << q) | (high << low_width) | reader.uniform<true>(low_width);
    }
    uint32_t length = 1u << q;
    const uint32_t base = q * (q - (q != 0)) / 2;
    for (uint32_t i = 0; i < q; ++i)
        length |= reader.bit<true>(models.length_low[base + i]) << (q - 1 - i);
    return length;
}

void encode_rank(Intervals& events, CategoricalModels& models, uint8_t symbol,
                 uint32_t rank, bool last, uint32_t alphabet) {
    require(rank < alphabet && (last || rank != 0), "invalid categorical future rank");
    if (last) {
        record_uniform(events, 1, rank == 0);
        if (rank == 0) return;
    }
    const uint32_t q = axbwt::bit_width32(rank) - 1;
    record_exponent(events, models.by_byte[symbol].rank, q);
    if (q >= 4) {
        record_uniform(events, q, rank ^ (1u << q));
        return;
    }
    uint32_t node = 1;
    for (uint32_t i = 0; i < q; ++i) {
        const uint32_t bit = (rank >> (q - 1 - i)) & 1;
        record_bit(events, models.rank_low[RankOffsets[q] + node - 1], bit);
        node = node * 2 + bit;
    }
}

uint32_t decode_rank(RansReader& reader, CategoricalModels& models, uint8_t symbol,
                     bool last, uint32_t alphabet) {
    if (last && reader.uniform<true>(1)) return 0;
    const uint32_t q = read_exponent(reader, models.by_byte[symbol].rank);
#if QF_B
    {
        const uint32_t hi = static_cast<uint32_t>(q >= 4);
        const uint32_t u = reader.uniform_raw(q & (0u - hi));      // q >= 4: q uniform bits, else the identity step
        uint32_t node = 1;
        for (uint32_t i = 0; i < 3; ++i) {
            const uint32_t act = static_cast<uint32_t>(i < q) & (hi ^ 1u);
            const uint32_t idx = (RankOffsets[q] + node - 1) & (0u - act);
            const uint32_t bit = reader.bit_if(models.rank_low[idx], act);
            node = act ? node * 2 + bit : node;
        }
        const uint32_t rank_b = hi ? ((1u << q) | u) : node;
        require(rank_b < alphabet, "qf categorical decoded rank exceeds alphabet");
        return rank_b;
    }
#endif
    uint32_t rank = 1u << q;
    if (q >= 4) rank |= reader.uniform<true>(q);
    else {
        uint32_t node = 1;
        for (uint32_t i = 0; i < q; ++i)
            node = node * 2 + reader.bit<true>(models.rank_low[RankOffsets[q] + node - 1]);
        rank = node;
    }
    require(rank < alphabet, "qf categorical decoded rank exceeds alphabet");
    return rank;
}

template<QfRankSuffix Suffix>
using LaneModels = std::conditional_t<Suffix == QfRankSuffix::Categorical, CategoricalModels, Models>;

template<QfRankSuffix Suffix>
using EncodeEvents = std::conditional_t<Suffix == QfRankSuffix::Categorical, Intervals, Events>;

struct Runs {
    Bytes alphabet;
    Bytes heads;
    Bytes ranks;
    std::vector<uint32_t> lengths;
};

Runs transform(const Bytes& input, uint32_t begin, uint32_t length) {
    require(begin <= input.size() && length <= input.size() - begin,
            "qf transform range exceeds input");
    Runs runs;
    std::array<bool, 256> seen{};
    for (uint32_t i = 0; i < length; ++i) {
        const uint8_t symbol = input[begin + i];
        if (runs.heads.empty() || runs.heads.back() != symbol) {
            runs.heads.push_back(symbol);
            runs.lengths.push_back(1);
            if (!seen[symbol]) { seen[symbol] = true; runs.alphabet.push_back(symbol); }
        } else ++runs.lengths.back();
    }
    runs.ranks.resize(runs.heads.size());
    Bytes list = runs.alphabet;
    for (std::size_t i = runs.heads.size(); i != 0;) {
        --i;
        const uint8_t symbol = runs.heads[i];
        uint32_t rank = 0;
        while (rank < list.size() && list[rank] != symbol) ++rank;
        require(rank < list.size(), "qf reverse alphabet search failed");
        runs.ranks[i] = static_cast<uint8_t>(rank);
        for (uint32_t j = rank; j > 0; --j) list[j] = list[j - 1];
        list[0] = symbol;
    }
    require(list == runs.alphabet, "qf reverse transform initial list differs");
    return runs;
}

void put_header(Bytes& output, uint32_t mode, uint32_t n, uint32_t lanes,
                QfRankSuffix suffix) {
    const auto& magic = variant_magic(suffix);
    output.insert(output.end(), magic.begin(), magic.end());
    put_var(output, mode); put_var(output, n); put_var(output, lanes);
    put_var(output, RunChunk);
}

struct ChunkSpec { uint32_t runs, bytes; std::size_t offset; };
struct LaneSpec {
    uint32_t begin = 0, length = 0, alphabet = 0, runs = 0;
    std::array<uint8_t, 256> letters{};
    std::vector<ChunkSpec> chunks;
};
template<QfRankSuffix Suffix>
struct LaneDecoder {
    const LaneSpec* spec = nullptr;
    uint32_t chunk = 0, chunk_remaining = 0, runs_done = 0, produced = 0, first_seen = 0;
    bool active = false;
    std::array<uint8_t, 256> list;
    std::array<bool, 256> seen;
    LaneModels<Suffix> models;
    RansReader reader;
};

template<QfRankSuffix Suffix>
void start_chunk(LaneDecoder<Suffix>& lane, const Bytes& payload) {
    require(lane.chunk < lane.spec->chunks.size(), "qf missing next chunk");
    const auto& chunk = lane.spec->chunks[lane.chunk];
    lane.reader.start(payload, chunk.offset, chunk.bytes);
    lane.chunk_remaining = chunk.runs;
}

constexpr auto ShortRankMasks = [] {
    std::array<std::array<uint8_t, 16>, 16> masks{};
    for (uint32_t rank = 0; rank < masks.size(); ++rank) {
        auto& mask = masks[rank];
        for (uint32_t i = 0; i < mask.size(); ++i)
            mask[i] = static_cast<uint8_t>(i < rank ? i + 1 : (i == rank ? 0 : i));
    }
    return masks;
}();

template<QfRankSuffix Suffix>
void move_head(std::array<uint8_t, 256>& list, uint32_t rank, uint8_t symbol) {
    if constexpr (Suffix == QfRankSuffix::Categorical) {
        if (rank < ShortRankMasks.size()) {
            auto* first = reinterpret_cast<__m128i*>(list.data());
            const auto* mask = reinterpret_cast<const __m128i*>(ShortRankMasks[rank].data());
            _mm_storeu_si128(first, _mm_shuffle_epi8(_mm_loadu_si128(first), _mm_loadu_si128(mask)));
            return;
        }
    }
#if QF_C5
    if (Suffix == QfRankSuffix::Categorical && rank >= 16) {   // list[j] = list[j+1] for j < rank, in 16-byte blocks
        uint8_t tail[16], block[16];
        std::memcpy(tail, list.data() + rank - 15, 16);          // source of the last block, read before any store
        uint32_t j = 0;
        for (; j + 16 <= rank; j += 16) { std::memcpy(block, list.data() + j + 1, 16); std::memcpy(list.data() + j, block, 16); }
        std::memcpy(list.data() + rank - 16, tail, 16);           // overlapping tail: the same shifted values
        list[rank] = symbol;
        return;
    }
#endif
    for (uint32_t j = 0; j < rank; ++j) list[j] = list[j + 1];
    list[rank] = symbol;
}

template<QfRankSuffix Suffix, bool CountChunk = true>
void decode_run(LaneDecoder<Suffix>& lane, Bytes& output) {
    const auto& spec = *lane.spec;
    const uint8_t symbol = lane.list[0];
    if (!lane.seen[symbol]) {
        require(lane.first_seen < spec.alphabet && spec.letters[lane.first_seen] == symbol,
                "qf first-occurrence alphabet order differs");
        lane.seen[symbol] = true;
        ++lane.first_seen;
    }
    const uint32_t length = decode_length(lane.reader, lane.models, symbol);
    require(length <= spec.length - lane.produced, "qf run exceeds output lane");
    const bool last = lane.runs_done + 1 == spec.runs;
    uint32_t rank;
    if constexpr (Suffix == QfRankSuffix::Categorical) {
        rank = decode_rank(lane.reader, lane.models, symbol, last, spec.alphabet);
    } else {
        rank = decode_rank<Suffix>(lane.reader,lane.models,symbol,last,spec.alphabet);
        update_mean(lane.models.length_mean[symbol], length);
        update_mean(lane.models.rank_mean[symbol], rank);
    }
    uint8_t* const target = output.data() + spec.begin + lane.produced;
#if QF_B
    if (Suffix == QfRankSuffix::Categorical && length <= 8 && spec.length - lane.produced >= 8) {   // one store inside the lane
        const uint64_t v = 0x0101010101010101ull * symbol; std::memcpy(target, &v, 8);
    } else
#endif
#if QF_C2
    if (Suffix == QfRankSuffix::Categorical && length <= 16 && spec.length - lane.produced >= 16) {   // one store inside the lane
        uint8_t block[16]; std::memset(block, symbol, 16); std::memcpy(target, block, 16);
    } else
#endif
    if (Suffix == QfRankSuffix::Categorical && length == 1) *target = symbol;
    else std::fill_n(target, length, symbol);
    lane.produced += length;
    move_head<Suffix>(lane.list, rank, symbol);
    ++lane.runs_done;
    if constexpr (CountChunk) {
        require(lane.chunk_remaining != 0, "qf chunk run counter underflow");
        --lane.chunk_remaining;
    }
}

template<QfRankSuffix Suffix>
void finish_chunk(LaneDecoder<Suffix>& lane, const Bytes& payload) {
    lane.reader.finish();
    ++lane.chunk;
    if (lane.chunk < lane.spec->chunks.size()) { start_chunk(lane, payload); return; }
    require(lane.runs_done == lane.spec->runs && lane.produced == lane.spec->length &&
            lane.first_seen == lane.spec->alphabet, "qf lane run/output/alphabet totals differ");
    for (uint32_t i = 0; i < lane.spec->alphabet; ++i)
        require(lane.list[i] == lane.spec->letters[i], "qf terminal alphabet list differs");
    lane.active = false;
}

void check_vector(const Bytes& input, const Bytes& alphabet,
                  const std::vector<uint32_t>& lengths, const Bytes& ranks) {
    const Runs runs = transform(input, 0, static_cast<uint32_t>(input.size()));
    require(runs.alphabet == alphabet && runs.lengths == lengths && runs.ranks == ranks,
            "qf hand-derived future-rank vector differs");
    Bytes list = alphabet, output;
    for (std::size_t i = 0; i < ranks.size(); ++i) {
        const uint8_t symbol = list[0];
        output.insert(output.end(), lengths[i], symbol);
        for (uint32_t j = 0; j < ranks[i]; ++j) list[j] = list[j + 1];
        list[ranks[i]] = symbol;
    }
    require(output == input && list == alphabet, "qf hand-derived inverse differs");
}

void rank_suffix_selftest() {
    // These states follow directly from C(s,L) with f=2^(12-q), not from
    // encode/decode agreement. They distinguish rANS12 symbols from bypass.
    const std::array<uint32_t,3> widths{4,6,7};
    const std::array<Bytes,3> known{
        Bytes{0x00,0x0f,0x00,0x08}, Bytes{0xc0,0x0f,0x00,0x20}, Bytes{0xe0,0x0f,0x00,0x40}};
    for (std::size_t i = 0; i < widths.size(); ++i) {
        const uint32_t q = widths[i], value = (uint32_t{1} << q)-1;
        Events events; uniform_event(events,q,value);
        const Bytes coded = encode_events(events,1);
        require(coded == known[i], "qf uniform rANS12 known state differs");
        RansReader reader; reader.start(coded,0,static_cast<uint32_t>(coded.size()));
        require(reader.uniform(q) == value, "qf uniform known symbol differs");
        reader.finish();
    }
    const std::array<uint32_t,11> ranks{1,2,15,16,31,32,63,64,127,128,255};
    for (QfRankSuffix suffix : {QfRankSuffix::Adaptive,QfRankSuffix::UniformFrom4,
                                QfRankSuffix::UniformFrom6}) {
        Models encoded_models, decoded_models;
        encoded_models.reset(); decoded_models.reset();
        Events events;
        for (uint32_t rank : ranks) {
            const uint32_t q = log2_floor(rank);
            const std::size_t before = events.size();
            encode_rank(events,encoded_models,'R',rank,false,256,suffix);
            const uint32_t expected = std::min(q+1,uint32_t{7}) +
                                     (uniform_suffix(suffix,q) ? 1 : q);
            require(events.size()-before == expected, "qf suffix threshold event count differs");
            update_mean(encoded_models.rank_mean['R'],rank);
        }
        const Bytes coded = encode_events(events,static_cast<uint32_t>(ranks.size()));
        RansReader reader; reader.start(coded,0,static_cast<uint32_t>(coded.size()));
        for (uint32_t rank : ranks) {
            const uint32_t decoded = suffix == QfRankSuffix::Adaptive ?
                decode_rank<QfRankSuffix::Adaptive>(reader,decoded_models,'R',false,256) :
                suffix == QfRankSuffix::UniformFrom4 ?
                decode_rank<QfRankSuffix::UniformFrom4>(reader,decoded_models,'R',false,256) :
                decode_rank<QfRankSuffix::UniformFrom6>(reader,decoded_models,'R',false,256);
            require(decoded == rank,
                    "qf rank threshold roundtrip differs");
            update_mean(decoded_models.rank_mean['R'],rank);
        }
        reader.finish();
        require(encoded_models.rank_prefix == decoded_models.rank_prefix &&
                encoded_models.rank_low == decoded_models.rank_low &&
                encoded_models.last_zero == decoded_models.last_zero &&
                encoded_models.rank_mean == decoded_models.rank_mean,
                "qf rank threshold final model differs");
        for (uint32_t q = 4; q <= 7; ++q) {
            if (!uniform_suffix(suffix,q)) continue;
            for (uint32_t j = 0; j < (uint32_t{1} << q)-1; ++j)
                require(encoded_models.rank_low[RankOffsets[q]+j] == 2048,
                        "qf uniform suffix updated adaptive low-bit model");
        }
    }

    Bytes input(4*(RunChunk+33));
    for (uint32_t i = 0; i < input.size(); ++i) input[i] = static_cast<uint8_t>(i);
    const Runs fixture = transform(input,0,RunChunk+33);
    require(std::any_of(fixture.ranks.begin(),fixture.ranks.end(),
                       [](uint8_t rank) { return rank >= 128; }),
            "qf coded method fixture lacks uniform suffix ranks");
    for (QfRankSuffix suffix : {QfRankSuffix::UniformFrom4,QfRankSuffix::UniformFrom6}) {
        Bytes payload, output;
        std::string error;
        require(qf_encode_variant(input,suffix,payload,error), "qf variant method encode failed");
        require(payload.size() > 8 && payload[8] == 1 &&
                payload[7] == (suffix == QfRankSuffix::UniformFrom4 ? '2' : '3'),
                "qf uniform method fixture did not exercise coded variant");
        require(qf_decode_variant(payload,static_cast<uint32_t>(input.size()),suffix,output,error) &&
                output == input, "qf uniform coded method roundtrip differs");
        Bytes again;
        require(qf_encode_variant(input,suffix,again,error) && again == payload,
                "nondeterministic qf uniform representation");
        require(!qf_decode(payload,static_cast<uint32_t>(input.size()),output,error),
                "qf1 accepted uniform variant magic");
        const auto other = suffix == QfRankSuffix::UniformFrom4 ?
            QfRankSuffix::UniformFrom6 : QfRankSuffix::UniformFrom4;
        require(!qf_decode_variant(payload,static_cast<uint32_t>(input.size()),other,output,error),
                "qf decoder accepted other uniform variant");
        Bytes bad = payload; bad.pop_back();
        require(!qf_decode_variant(bad,static_cast<uint32_t>(input.size()),suffix,output,error),
                "truncated qf uniform payload accepted");
        bad = payload; bad.push_back(0);
        require(!qf_decode_variant(bad,static_cast<uint32_t>(input.size()),suffix,output,error),
                "trailing qf uniform byte accepted");
        Reader fields(payload);
        for (uint8_t byte : variant_magic(suffix))
            require(fields.byte() == byte, "qf uniform control magic differs");
        require(fields.var(1) == 1, "qf uniform control mode differs");
        (void)fields.var(QfFormatBound-1); (void)fields.var(4); (void)fields.var(RunChunk);
        (void)fields.var(QfFormatBound-1);
        const uint32_t alphabet = fields.var(256); (void)fields.take(alphabet);
        (void)fields.var(QfFormatBound-1); (void)fields.var(QfFormatBound-1);
        (void)fields.var(RunChunk);
        const uint32_t chunk_bytes = fields.var(4+122*RunChunk);
        const std::size_t state = fields.take(chunk_bytes);
        require(chunk_bytes >= 4, "qf uniform control has no state");
        bad = payload; std::fill_n(bad.data()+state,4,0);
        require(!qf_decode_variant(bad,static_cast<uint32_t>(input.size()),suffix,output,error),
                "invalid qf uniform initial state accepted");
    }
    Bytes legacy, output;
    std::string error;
    require(qf_encode({'A','B','C'},legacy,error) &&
            legacy == Bytes({'C','2','Q','F','0','0','0','1',0,3,3,0x80,0x80,0x04,'A','B','C'}),
            "qf1 RAW known representation differs");
    require(!qf_encode_variant({},static_cast<QfRankSuffix>(5),legacy,error) &&
            !qf_decode_variant({},0,static_cast<QfRankSuffix>(5),output,error),
            "unsupported qf rank suffix variant accepted");
}

void model_selftest() {
    check_vector({}, {}, {}, {});
    check_vector({'A','A','A','A'}, {'A'}, {4}, {0});
    check_vector({'A','B','A'}, {'A','B'}, {1,1,1}, {1,1,0});
    check_vector({'A','B','C'}, {'A','B','C'}, {1,1,1}, {2,2,2});
    check_vector({'A','A','B','B','B','A','A'}, {'A','B'}, {2,3,2}, {1,1,0});
    check_vector({'A','B','A','C'}, {'A','B','C'}, {1,1,1,1}, {1,2,1,2});
    check_vector({'A','B','C','A','B'}, {'A','B','C'}, {1,1,1,1,1}, {2,2,2,1,1});
    Bytes alphabet(256), ranks(256,255);
    for (uint32_t c = 0; c < 256; ++c) alphabet[c] = static_cast<uint8_t>(c);
    check_vector(alphabet, alphabet, std::vector<uint32_t>(256,1), ranks);
    uint16_t p = 2048;
    update_probability(p,1); update_probability(p,1); update_probability(p,0);
    require(p == 2106, "qf probability known answer differs");
    for (uint32_t i = 0; i < 32768; ++i) update_probability(p,1);
    require(p == 4095, "qf positive endpoint differs");
    for (uint32_t i = 0; i < 32768; ++i) update_probability(p,0);
    require(p == 1, "qf negative endpoint differs");
    uint32_t mean = 32; update_mean(mean,3);
    require(mean == 34, "qf positive mean answer differs");
    mean = 33; update_mean(mean,0);
    require(mean == 31, "qf negative mean answer differs");
    for (uint32_t bit = 0; bit < 2; ++bit) {
        Events events{static_cast<uint16_t>((2048u << 1) | bit)};
        Bytes coded = encode_events(events,1);
        require(coded == Bytes({0,static_cast<uint8_t>(bit ? 8 : 0),0,1}),
                "qf single-bit ANS known state differs");
        RansReader reader; reader.start(coded,0,static_cast<uint32_t>(coded.size()));
        uint16_t probability = 2048;
        require(reader.bit(probability) == bit, "qf single-bit ANS roundtrip differs");
        reader.finish();
    }
    Bytes input(32768);
    for (uint32_t i = 0; i < input.size(); ++i)
        input[i] = static_cast<uint8_t>((i / 11) % 3);
    Bytes payload, output;
    std::string error;
    require(qf_encode(input,payload,error), "qf model control encode failed");
    require(payload.size() > 8 && payload[8] == 1, "qf model control did not exercise coded mode");
    require(qf_decode(payload,static_cast<uint32_t>(input.size()),output,error) && output == input,
            "qf model coded control differs");
    rank_suffix_selftest();
}

}  // namespace

template<QfRankSuffix Suffix>
bool qf_encode_impl(const Bytes& input, Bytes& payload, std::string& error,
                    uint64_t* stored_transitions) {
    error.clear();
    try {
        require(std::addressof(input) != std::addressof(payload), "qf input/output alias");
        require(input.size() < QfFormatBound, "qf input exceeds format bound");
        const uint32_t n = static_cast<uint32_t>(input.size());
        const uint32_t lanes = std::min(uint32_t{4}, n);
        Bytes encoded;
        encoded.reserve(input.size() + 65536);
        put_header(encoded,1,n,lanes,Suffix);
        uint64_t transitions = 0;
        for (uint32_t lane = 0; lane < lanes; ++lane) {
            const uint32_t begin = boundary(lane,n,lanes);
            const uint32_t length = boundary(lane+1,n,lanes) - begin;
            Runs runs = transform(input,begin,length);
            const uint32_t count = static_cast<uint32_t>(runs.heads.size());
            const uint32_t chunks = (count + RunChunk - 1) / RunChunk;
            put_var(encoded,length); put_var(encoded,static_cast<uint32_t>(runs.alphabet.size()));
            encoded.insert(encoded.end(),runs.alphabet.begin(),runs.alphabet.end());
            put_var(encoded,count); put_var(encoded,chunks);
            LaneModels<Suffix> models; models.reset();
            EncodeEvents<Suffix> events;
            events.reserve(std::size_t{MaxEventsPerRun} * std::min(count,RunChunk));
            for (uint32_t chunk = 0, offset = 0; chunk < chunks; ++chunk) {
                events.clear();
                const uint32_t take = std::min(RunChunk,count-offset);
                for (uint32_t i = offset; i < offset+take; ++i) {
                    const uint8_t symbol = runs.heads[i];
                    const uint32_t run_length = runs.lengths[i], rank = runs.ranks[i];
                    encode_length(events,models,symbol,run_length);
                    const uint32_t alphabet = static_cast<uint32_t>(runs.alphabet.size());
                    if constexpr (Suffix == QfRankSuffix::Categorical) {
                        encode_rank(events, models, symbol, rank, i + 1 == count, alphabet);
                    } else {
                        encode_rank(events,models,symbol,rank,i+1==count,alphabet,Suffix);
                        update_mean(models.length_mean[symbol],run_length);
                        update_mean(models.rank_mean[symbol],rank);
                    }
                }
                Bytes coded = encode_events(events,take);
                transitions += events.size();
                put_var(encoded,take); put_var(encoded,static_cast<uint32_t>(coded.size()));
                encoded.insert(encoded.end(),coded.begin(),coded.end());
                offset += take;
            }
        }
        require(encoded.size() <= maximum_payload(n), "qf encoding exceeds payload bound");
        Bytes raw;
        raw.reserve(input.size()+32);
        put_header(raw,0,n,lanes,Suffix);
        raw.insert(raw.end(),input.begin(),input.end());
        if (raw.size() <= encoded.size()) {
            payload.swap(raw);
            transitions = 0;
        } else payload.swap(encoded);
        if (stored_transitions != nullptr) *stored_transitions = transitions;
        return true;
    } catch (const Invalid& invalid) {
        error = invalid.what();
    } catch (const std::bad_alloc&) {
        error = "allocation failed during qf encoding";
    } catch (const std::length_error&) {
        error = "allocation length invalid during qf encoding";
    }
    return false;
}

template<QfRankSuffix Suffix>
bool qf_decode_impl(const Bytes& payload, uint32_t expected_n, Bytes& output, std::string& error) {
    error.clear();
    try {
        const auto& magic = variant_magic(Suffix);
        require(std::addressof(payload) != std::addressof(output), "qf payload/output alias");
        require(expected_n < QfFormatBound, "qf expected length exceeds format bound");
        require(payload.size() <= maximum_payload(expected_n), "qf payload exceeds bound");
        Reader reader(payload);
        for (uint8_t byte : magic) require(reader.byte()==byte, "qf magic/version differs");
        const uint32_t mode = reader.var(1);
        const uint32_t n = reader.var(QfFormatBound-1);
        require(n == expected_n, "qf wire and expected length differ");
        const uint32_t lanes = reader.var(4);
        require(lanes == std::min(uint32_t{4},n), "qf lane count differs");
        require(reader.var(RunChunk)==RunChunk, "qf run chunk differs");
        if (mode == 0) {
            const std::size_t begin = reader.take(n);
            require(reader.finished(), "trailing qf RAW data");
            output.resize(n);
            if (n != 0) std::copy_n(payload.data()+begin,n,output.data());
            return true;
        }
        std::array<LaneSpec,4> specifications;
        for (uint32_t lane = 0; lane < lanes; ++lane) {
            auto& spec = specifications[lane];
            spec.begin = boundary(lane,n,lanes);
            spec.length = reader.var(n);
            require(spec.length == boundary(lane+1,n,lanes)-spec.begin,
                    "qf unbalanced lane length");
            spec.alphabet = reader.var(256);
            require(spec.alphabet != 0 && spec.alphabet <= spec.length, "qf alphabet size invalid");
            std::array<bool,256> seen{};
            for (uint32_t i = 0; i < spec.alphabet; ++i) {
                const uint8_t letter = reader.byte();
                require(!seen[letter], "duplicate qf alphabet symbol");
                seen[letter] = true; spec.letters[i] = letter;
            }
            spec.runs = reader.var(spec.length);
            require(spec.runs >= spec.alphabet && spec.runs != 0 &&
                    (spec.alphabet != 1 || spec.runs == 1), "qf run count invalid");
            const uint32_t chunks = reader.var((spec.runs+RunChunk-1)/RunChunk);
            require(chunks == (spec.runs+RunChunk-1)/RunChunk, "qf chunk count differs");
            spec.chunks.reserve(chunks);
            uint32_t remaining = spec.runs;
            for (uint32_t i = 0; i < chunks; ++i) {
                ChunkSpec chunk;
                chunk.runs = reader.var(RunChunk);
                require(chunk.runs == std::min(RunChunk,remaining), "qf chunk run count differs");
                chunk.bytes = reader.var(4 + 122 * chunk.runs);
                require(chunk.bytes >= 4, "qf chunk has no ANS state");
                chunk.offset = reader.take(chunk.bytes);
                spec.chunks.push_back(chunk);
                remaining -= chunk.runs;
            }
            require(remaining == 0, "qf run count total differs");
        }
        require(reader.finished(), "trailing qf coded data");
        output.resize(n);
        if (n == 0) return true;
        std::array<LaneDecoder<Suffix>,4> decoders;
        for (uint32_t lane = 0; lane < lanes; ++lane) {
            auto& dec = decoders[lane];
            dec.spec = &specifications[lane]; dec.active = true;
            dec.models.reset(); dec.seen.fill(false);
            if constexpr (Suffix == QfRankSuffix::Categorical)
                dec.list = dec.spec->letters;
            else
                std::copy_n(dec.spec->letters.data(),dec.spec->alphabet,dec.list.data());
            start_chunk(dec,payload);
        }
        if constexpr (Suffix == QfRankSuffix::Categorical && QF_IL == 2) {
            // Lanes in pairs (0+1, then 2+3): a fixed 2-lane body, fewer live values than all four.
            for (uint32_t g = 0; g < lanes; g += 2) {
                for (;;) {
                    LaneDecoder<Suffix>* act[2]; uint32_t k = 0;
                    for (uint32_t lane = g; lane < std::min(g + 2, lanes); ++lane) if (decoders[lane].active) act[k++] = &decoders[lane];
                    if (k == 0) break;
                    const uint32_t m = k == 2 ? std::min(act[0]->chunk_remaining, act[1]->chunk_remaining) : act[0]->chunk_remaining;
                    if (k == 2) { auto& a = *act[0]; auto& b = *act[1];
                        for (uint32_t r = 0; r < m; ++r) { decode_run<Suffix, false>(a, output); decode_run<Suffix, false>(b, output); } }
                    else { auto& a = *act[0]; for (uint32_t r = 0; r < m; ++r) decode_run<Suffix, false>(a, output); }
                    for (uint32_t j = 0; j < k; ++j) { act[j]->chunk_remaining -= m; if (act[j]->chunk_remaining == 0) finish_chunk(*act[j], payload); }
                }
            }
        } else if constexpr (Suffix == QfRankSuffix::Categorical && QF_IL == 4) {
            // Rounds of one run per active lane, as many as the shortest current chunk allows; lanes write disjoint quarters.
            for (;;) {
                LaneDecoder<Suffix>* act[4]; uint32_t k = 0;
                for (uint32_t lane = 0; lane < lanes; ++lane) if (decoders[lane].active) act[k++] = &decoders[lane];
                if (k == 0) break;
                uint32_t m = act[0]->chunk_remaining;
                for (uint32_t j = 1; j < k; ++j) m = std::min(m, act[j]->chunk_remaining);
                if (k == 4) {
                    auto& a = *act[0]; auto& b = *act[1]; auto& c = *act[2]; auto& d = *act[3];
                    for (uint32_t r = 0; r < m; ++r) {
                        decode_run<Suffix, false>(a, output); decode_run<Suffix, false>(b, output);
                        decode_run<Suffix, false>(c, output); decode_run<Suffix, false>(d, output);
                    }
                } else {
                    for (uint32_t r = 0; r < m; ++r)
                        for (uint32_t j = 0; j < k; ++j) decode_run<Suffix, false>(*act[j], output);
                }
                for (uint32_t j = 0; j < k; ++j) {
                    act[j]->chunk_remaining -= m;
                    if (act[j]->chunk_remaining == 0) finish_chunk(*act[j], payload);
                }
            }
        } else if constexpr (Suffix == QfRankSuffix::Categorical) {
            for (uint32_t lane = 0; lane < lanes; ++lane) {
                auto& dec = decoders[lane];
                while (dec.active) {
                    // Parsed chunk totals cap the loop before any run is decoded.
                    const uint32_t runs = dec.chunk_remaining;
                    for (uint32_t run = 0; run < runs; ++run)
                        decode_run<Suffix, false>(dec,output);
                    dec.chunk_remaining = 0;
                    finish_chunk(dec, payload);
                }
            }
        } else {
            uint32_t active = lanes;
            while (active != 0) {
                for (uint32_t lane = 0; lane < lanes; ++lane) {
                    auto& dec = decoders[lane];
                    if (!dec.active) continue;
                    decode_run<Suffix>(dec,output);
                    if (dec.chunk_remaining == 0) {
                        finish_chunk(dec,payload);
                        if (!dec.active) --active;
                    }
                }
            }
        }
        return true;
    } catch (const Invalid& invalid) {
        error = invalid.what();
    } catch (const std::bad_alloc&) {
        error = "allocation failed during qf decoding";
    } catch (const std::length_error&) {
        error = "allocation length invalid during qf decoding";
    }
    return false;
}

bool qf_encode(const Bytes& input, Bytes& payload, std::string& error) {
    return qf_encode_variant(input,QfRankSuffix::Adaptive,payload,error);
}

bool qf_encode_variant(const Bytes& input, QfRankSuffix suffix, Bytes& payload,
                       std::string& error, uint64_t* stored_transitions) {
    switch (suffix) {
    case QfRankSuffix::Adaptive:
        return qf_encode_impl<QfRankSuffix::Adaptive>(input,payload,error,stored_transitions);
    case QfRankSuffix::UniformFrom4:
        return qf_encode_impl<QfRankSuffix::UniformFrom4>(input,payload,error,stored_transitions);
    case QfRankSuffix::UniformFrom6:
        return qf_encode_impl<QfRankSuffix::UniformFrom6>(input,payload,error,stored_transitions);
    case QfRankSuffix::Categorical:
        return qf_encode_impl<QfRankSuffix::Categorical>(input,payload,error,stored_transitions);
    }
    error = "unsupported qf rank suffix variant";
    return false;
}

bool qf_decode(const Bytes& payload, uint32_t expected_n, Bytes& output, std::string& error) {
    return qf_decode_impl<QfRankSuffix::Adaptive>(payload,expected_n,output,error);
}

bool qf_decode_variant(const Bytes& payload, uint32_t expected_n, QfRankSuffix suffix,
                       Bytes& output, std::string& error) {
    switch (suffix) {
    case QfRankSuffix::Adaptive:
        return qf_decode_impl<QfRankSuffix::Adaptive>(payload,expected_n,output,error);
    case QfRankSuffix::UniformFrom4:
        return qf_decode_impl<QfRankSuffix::UniformFrom4>(payload,expected_n,output,error);
    case QfRankSuffix::UniformFrom6:
        return qf_decode_impl<QfRankSuffix::UniformFrom6>(payload,expected_n,output,error);
    case QfRankSuffix::Categorical:
        return qf_decode_impl<QfRankSuffix::Categorical>(payload,expected_n,output,error);
    }
    error = "unsupported qf rank suffix variant";
    return false;
}

bool qf_model_selftest(std::string& error) {
    error.clear();
    try {
        model_selftest();
        return true;
    } catch (const Invalid& invalid) {
        error = invalid.what();
    } catch (const std::bad_alloc&) {
        error = "allocation failed during qf model selftest";
    } catch (const std::length_error&) {
        error = "allocation length invalid during qf model selftest";
    }
    return false;
}

}  // namespace crown2h23
