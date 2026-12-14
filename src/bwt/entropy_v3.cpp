#include "entropy_v3.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <memory>
#include <new>
#include <stdexcept>
#include <utility>

namespace crown2 {
namespace {

using Bytes = std::vector<uint8_t>;
using Events = std::vector<uint16_t>;
constexpr uint32_t kTokenChunk = 65536;
constexpr uint32_t kScaleBits = 12;
constexpr uint32_t kScale = uint32_t{1} << kScaleBits;
constexpr uint32_t kRansL = uint32_t{1} << 23;
constexpr uint32_t kStateLimit = uint32_t{1} << 31;
constexpr uint32_t kStages = 8;
constexpr uint32_t kPrefixModels = 8 * 7;
constexpr uint32_t kLowModels = 8 * 247;
constexpr uint32_t kMaxEventsPerToken = 15;
constexpr std::array<uint32_t, 8> kTreeOffset{0, 0, 1, 4, 11, 26, 57, 120};
constexpr std::array<uint8_t, 8> kMagic{'C', '2', 'E', 'N', 'T', '0', '0', '3'};

class Invalid : public std::runtime_error {
public:
    explicit Invalid(const char* reason) : std::runtime_error(reason) {}
};

void require(bool condition, const char* reason) {
    if (!condition) throw Invalid(reason);
}

void validate_config(EntropyV3Config config) {
    require(config.front_char_groups == 16 || config.front_char_groups == 256,
            "unsupported v3 front-character grouping");
    require(config.update_shift == 5 || config.update_shift == 7,
            "unsupported v3 probability update shift");
}

uint32_t boundary(uint32_t lane, uint32_t n, uint32_t lanes) {
    return static_cast<uint32_t>((uint64_t{lane} * n) / lanes);
}

uint64_t maximum_payload(uint32_t n) {
    const uint64_t maximum_chunks = (uint64_t{n} + kTokenChunk - 1) / kTokenChunk + 4;
    return uint64_t{32} * n + 65536 + uint64_t{64} * maximum_chunks;
}

void put_var(Bytes& output, uint32_t value) {
    do {
        uint8_t byte = static_cast<uint8_t>(value & 127);
        value >>= 7;
        if (value != 0) byte |= 128;
        output.push_back(byte);
    } while (value != 0);
}

class Reader {
public:
    explicit Reader(const Bytes& data) : data_(data) {}
    uint8_t byte() {
        require(position_ < data_.size(), "truncated v3 entropy payload");
        return data_[position_++];
    }
    uint32_t var(uint32_t maximum) {
        uint32_t value = 0;
        for (uint32_t i = 0; i < 5; ++i) {
            const uint8_t part = byte();
            require(i != 4 || (part & 240) == 0, "v3 entropy integer overflow");
            value |= uint32_t{part & 127u} << (7 * i);
            if ((part & 128) == 0) {
                require((i == 0 || part != 0) && value <= maximum,
                        "noncanonical or excessive v3 entropy integer");
                return value;
            }
        }
        throw Invalid("unterminated v3 entropy integer");
    }
    std::size_t take(uint32_t count) {
        require(count <= data_.size() - position_, "v3 entropy chunk exceeds payload");
        const std::size_t begin = position_;
        position_ += count;
        return begin;
    }
    bool finished() const { return position_ == data_.size(); }
private:
    const Bytes& data_;
    std::size_t position_ = 0;
};

// p1 is always in [1,4095]. Ceil updates (not truncating shifts) let each
// deterministic stream reach its endpoint; clamping keeps both bits possible.
void update(uint16_t& p1, uint32_t bit, uint32_t shift) {
    const uint32_t rounding = (uint32_t{1} << shift) - 1;
    uint32_t p = p1;
    if (bit != 0) {
        p += (kScale - p + rounding) >> shift;
        p = std::min(p, kScale - 1);
    } else {
        p -= (p + rounding) >> shift;
        p = std::max(p, uint32_t{1});
    }
    p1 = static_cast<uint16_t>(p);
}

void record_bit(Events& events, uint16_t& p1, uint32_t bit, uint32_t shift) {
    events.push_back(static_cast<uint16_t>((uint32_t{p1} << 1) | bit));
    update(p1, bit, shift);
}

void encode_event(uint32_t& state, Bytes& emitted, uint16_t event) {
    const uint32_t bit = event & 1;
    const uint32_t p1 = event >> 1;
    require(p1 != 0 && p1 < kScale, "v3 logged probability outside range");
    const uint32_t zero_frequency = kScale - p1;
    const uint32_t frequency = bit == 0 ? zero_frequency : p1;
    const uint32_t start = bit == 0 ? 0 : zero_frequency;
    // rANS definition: C(s,x)=floor(x/f_s)*4096+(x mod f_s)+start_s.
    // Renormalization keeps x in [L,256L), L=2^23. Since f_s>=1,
    // at most two bytes are emitted per binary event for a 12-bit model.
    const uint64_t maximum = uint64_t{(kRansL >> kScaleBits) << 8} * frequency;
    while (state >= maximum) {
        emitted.push_back(static_cast<uint8_t>(state));
        state >>= 8;
    }
    const uint64_t next = (uint64_t{state / frequency} << kScaleBits) +
                          state % frequency + start;
    require(next >= kRansL && next < kStateLimit, "v3 encoded rANS state outside range");
    state = static_cast<uint32_t>(next);
}

Bytes encode_events(const Events& events, uint32_t tokens) {
    require(!events.empty() && events.size() <= uint64_t{kMaxEventsPerToken} * tokens,
            "v3 event count exceeds token bound");
    Bytes emitted;
    emitted.reserve(events.size() * 2);
    uint32_t state = kRansL;
    for (auto event = events.rbegin(); event != events.rend(); ++event)
        encode_event(state, emitted, *event);
    require(emitted.size() <= events.size() * 2, "v3 event emission exceeds two bytes");
    Bytes coded;
    coded.reserve(emitted.size() + 4);
    for (uint32_t shift = 0; shift < 32; shift += 8)
        coded.push_back(static_cast<uint8_t>(state >> shift));
    coded.insert(coded.end(), emitted.rbegin(), emitted.rend());
    require(coded.size() <= uint64_t{4} + uint64_t{32} * tokens,
            "v3 coded chunk exceeds conservative byte bound");
    return coded;
}

struct RansReader {
    uint32_t state = 0;
    const uint8_t* cursor = nullptr;
    const uint8_t* end = nullptr;

    void start(const Bytes& payload, std::size_t offset, uint32_t bytes) {
        require(bytes >= 4 && offset <= payload.size() && bytes <= payload.size() - offset,
                "v3 rANS input range invalid");
        cursor = payload.data() + offset;
        end = cursor + bytes;
        state = 0;
        for (uint32_t shift = 0; shift < 32; shift += 8)
            state |= uint32_t{*cursor++} << shift;
        require(state >= kRansL && state < kStateLimit, "invalid initial v3 rANS state");
    }
    uint32_t bit(uint16_t& p1, uint32_t shift) {
        const uint32_t zero_frequency = kScale - p1;
        const uint32_t slot = state & (kScale - 1);
        const uint32_t value = static_cast<uint32_t>(slot >= zero_frequency);
        const uint32_t frequency = value == 0 ? zero_frequency : p1;
        const uint32_t start = value == 0 ? 0 : zero_frequency;
        // Inverse of C: x=f_s*floor(state/4096)+slot-start_s.
        state = frequency * (state >> kScaleBits) + slot - start;
        while (state < kRansL) {
            require(cursor != end, "v3 rANS renormalization exceeds chunk");
            state = (state << 8) | *cursor++;
        }
        update(p1, value, shift);
        return value;
    }
    void finish() const {
        require(state == kRansL && cursor == end,
                "v3 chunk final state or byte consumption differs");
    }
};

struct Models {
    std::vector<uint16_t> run;
    std::vector<uint16_t> digit;
    std::array<uint16_t, kPrefixModels> prefix;
    std::array<uint16_t, kLowModels> low;

    void reset(uint32_t groups) {
        run.assign(groups * kStages, 2048);
        digit.assign(groups * kStages * 2, 2048);
        prefix.fill(2048);
        low.fill(2048);
    }
};

struct ContextState {
    uint32_t stage = 0;
    uint32_t last_digit = 0;
    uint32_t previous_bucket = 0;
};

uint32_t front_group(uint8_t front, EntropyV3Config config) {
    return config.front_char_groups == 16 ? uint32_t{front} >> 4 : uint32_t{front};
}

uint32_t rank_bucket(uint32_t rank) {
    uint32_t bucket = 0;
    while (rank > 1) {
        rank >>= 1;
        ++bucket;
    }
    return bucket;
}

void advance_context(ContextState& context, uint32_t token, uint32_t bucket) {
    if (token < 2) {
        context.stage = std::min(context.stage + 1, kStages - 1);
        context.last_digit = token;
    } else {
        context.previous_bucket = bucket;
        context.stage = 0;
        context.last_digit = 0;
    }
}

void token_events(Events& events, uint32_t token, uint8_t front, Models& models,
                  ContextState& context, EntropyV3Config config) {
    require(token <= 256, "v3 encoding token exceeds MTF alphabet");
    const uint32_t key = front_group(front, config) * kStages + context.stage;
    const bool run = token < 2;
    record_bit(events, models.run[key], static_cast<uint32_t>(run), config.update_shift);
    uint32_t bucket = 0;
    if (run) {
        record_bit(events, models.digit[key * 2 + context.last_digit], token, config.update_shift);
    } else {
        const uint32_t rank = token - 1;
        bucket = rank_bucket(rank);
        const uint32_t prefix_base = context.previous_bucket * 7;
        for (uint32_t j = 0; j < 7; ++j) {
            const uint32_t more = static_cast<uint32_t>(bucket > j);
            record_bit(events, models.prefix[prefix_base + j], more, config.update_shift);
            if (more == 0) break;
        }
        // A bucket-b low-bit tree has 2^b-1 internal nodes. Their cumulative
        // offsets for b=1..7 are 0,1,4,11,26,57,120 (247 nodes in total).
        const uint32_t low_base = context.previous_bucket * 247 + kTreeOffset[bucket];
        uint32_t node = 1;
        for (uint32_t remaining = bucket; remaining != 0; --remaining) {
            const uint32_t bit = (rank >> (remaining - 1)) & 1;
            record_bit(events, models.low[low_base + node - 1], bit, config.update_shift);
            node = node * 2 + bit;
        }
    }
    advance_context(context, token, bucket);
}

uint32_t decode_token(RansReader& reader, uint8_t front, Models& models,
                      ContextState& context, EntropyV3Config config) {
    const uint32_t key = front_group(front, config) * kStages + context.stage;
    const bool run = reader.bit(models.run[key], config.update_shift) != 0;
    uint32_t token = 0;
    uint32_t bucket = 0;
    if (run) {
        token = reader.bit(models.digit[key * 2 + context.last_digit], config.update_shift);
    } else {
        const uint32_t prefix_base = context.previous_bucket * 7;
        for (uint32_t j = 0; j < 7; ++j) {
            if (reader.bit(models.prefix[prefix_base + j], config.update_shift) == 0) break;
            ++bucket;
        }
        const uint32_t low_base = context.previous_bucket * 247 + kTreeOffset[bucket];
        uint32_t node = 1;
        for (uint32_t j = 0; j < bucket; ++j)
            node = node * 2 + reader.bit(models.low[low_base + node - 1], config.update_shift);
        // Starting node=1 retains the implicit leading 1; after b decisions it
        // equals 2^b + the b low bits, i.e. rank in [1,255].
        require(node >= 1 && node <= 255, "v3 decoded MTF rank exceeds alphabet");
        token = node + 1;
    }
    advance_context(context, token, bucket);
    return token;
}

struct LaneTokens {
    uint32_t length = 0;
    std::vector<uint16_t> tokens;
    std::vector<uint8_t> fronts;
};

LaneTokens tokenize(const Bytes& input, uint32_t begin, uint32_t length) {
    LaneTokens lane;
    lane.length = length;
    lane.tokens.reserve(length);
    lane.fronts.reserve(length);
    std::array<uint8_t, 256> mtf;
    for (uint32_t i = 0; i < 256; ++i) mtf[i] = static_cast<uint8_t>(i);
    const auto emit = [&](uint32_t token) {
        lane.tokens.push_back(static_cast<uint16_t>(token));
        lane.fronts.push_back(mtf[0]);
    };
    uint32_t zero_run = 0;
    const auto flush = [&]() {
        uint32_t remaining = zero_run;
        while (remaining != 0) {
            --remaining;
            emit(remaining & 1);
            remaining >>= 1;
        }
        zero_run = 0;
    };
    for (uint32_t i = 0; i < length; ++i) {
        const uint8_t value = input[begin + i];
        uint32_t rank = 0;
        while (rank < 256 && mtf[rank] != value) ++rank;
        require(rank < 256, "v3 MTF permutation lost byte");
        if (rank == 0) {
            ++zero_run;
        } else {
            flush();
            emit(rank + 1);  // Capture FRONT before this move-to-front.
            for (uint32_t j = rank; j != 0; --j) mtf[j] = mtf[j - 1];
            mtf[0] = value;
        }
    }
    flush();
    require(!lane.tokens.empty() && lane.tokens.size() <= length,
            "v3 MTF/RLE token count exceeds lane");
    return lane;
}

struct ChunkSpec { uint32_t tokens = 0; uint32_t bytes = 0; std::size_t offset = 0; };
struct LaneSpec {
    uint32_t begin = 0;
    uint32_t length = 0;
    uint32_t tokens = 0;
    std::vector<ChunkSpec> chunks;
};

struct LaneDecoder {
    const LaneSpec* spec = nullptr;
    std::size_t chunk = 0;
    uint32_t tokens_remaining = 0;
    uint32_t position = 0;
    RansReader reader;
    Models models;
    ContextState context;
    uint64_t run = 0;
    uint64_t run_weight = 1;
    std::array<uint8_t, 256> mtf;
    bool active = false;
};

void start_chunk(LaneDecoder& lane, const Bytes& payload) {
    const ChunkSpec& chunk = lane.spec->chunks[lane.chunk];
    lane.reader.start(payload, chunk.offset, chunk.bytes);
    lane.tokens_remaining = chunk.tokens;
}

void flush_run(LaneDecoder& lane, Bytes& output) {
    require(lane.run <= lane.spec->length - lane.position, "v3 zero run exceeds lane");
    if (lane.run != 0) {
        std::fill_n(output.data() + lane.spec->begin + lane.position,
                    static_cast<std::size_t>(lane.run), lane.mtf[0]);
        lane.position += static_cast<uint32_t>(lane.run);
    }
    lane.run = 0;
    lane.run_weight = 1;
}

void consume_token(LaneDecoder& lane, uint32_t token, Bytes& output) {
    if (token < 2) {
        const uint64_t increment = lane.run_weight * (token == 0 ? 1u : 2u);
        const uint64_t remaining = lane.spec->length - lane.position;
        require(lane.run <= remaining && increment <= remaining - lane.run,
                "v3 zero-run accumulator exceeds lane");
        lane.run += increment;
        // Accepted increments bound run_weight by the remaining (<2^24) bytes,
        // so this shift cannot overflow even on a malformed token sequence.
        lane.run_weight <<= 1;
        return;
    }
    require(token <= 256, "v3 literal outside MTF alphabet");
    flush_run(lane, output);
    require(lane.position < lane.spec->length, "v3 MTF literal exceeds lane");
    const uint32_t rank = token - 1;
    const uint8_t value = lane.mtf[rank];
    output[lane.spec->begin + lane.position++] = value;
    for (uint32_t j = rank; j != 0; --j) lane.mtf[j] = lane.mtf[j - 1];
    lane.mtf[0] = value;
}

void finish_chunk(LaneDecoder& lane, const Bytes& payload, Bytes& output) {
    lane.reader.finish();
    ++lane.chunk;
    if (lane.chunk == lane.spec->chunks.size()) {
        flush_run(lane, output);
        require(lane.position == lane.spec->length, "v3 entropy output length differs");
        lane.active = false;
        return;
    }
    // Every probability, MTF item and RUN accumulator carries across chunks;
    // only the independent rANS state and coded-byte cursor are restarted.
    start_chunk(lane, payload);
}

void put_header(Bytes& output, uint32_t mode, EntropyV3Config config,
                uint32_t n, uint32_t lanes) {
    output.insert(output.end(), kMagic.begin(), kMagic.end());
    put_var(output, mode);
    put_var(output, kTokenChunk);
    put_var(output, config.front_char_groups);
    put_var(output, config.update_shift);
    put_var(output, n);
    put_var(output, lanes);
}

void model_selftest() {
    for (uint32_t shift : {5u, 7u}) {
        uint16_t p = 2048;
        for (uint32_t bit : {1u, 1u, 0u}) update(p, bit, shift);
        require(p == (shift == 5 ? 2106 : 2063), "v3 update known answer differs");
        for (uint32_t bit : {0u, 1u}) {
            p = 2048;
            for (uint32_t i = 0; i < 8192; ++i) {
                update(p, bit, shift);
                require(p >= 1 && p < kScale, "v3 update escaped probability range");
            }
            require(p == (bit == 0 ? 1 : 4095), "v3 update clamp endpoint differs");
            update(p, bit, shift);
            require(p == (bit == 0 ? 1 : 4095), "v3 update endpoint is not stable");
        }
        for (uint32_t bit : {0u, 1u}) {
            uint16_t enc_probability = 2048;
            Events event;
            record_bit(event, enc_probability, bit, shift);
            const Bytes coded = encode_events(event, 1);
            const Bytes expected = bit == 0 ? Bytes{0, 0, 0, 1} : Bytes{0, 8, 0, 1};
            require(coded == expected, "v3 binary rANS known state differs");
            RansReader reader;
            reader.start(coded, 0, static_cast<uint32_t>(coded.size()));
            uint16_t dec_probability = 2048;
            require(reader.bit(dec_probability, shift) == bit &&
                    dec_probability == enc_probability, "v3 binary rANS known inverse differs");
            reader.finish();
        }
        // Four differently biased adaptive streams exercise normalization,
        // both frequency-one edges, and the exact OLD-probability event log.
        std::array<uint16_t, 4> encoder{2048, 1, 4095, 2048};
        std::array<uint16_t, 4> decoder = encoder;
        Events events;
        std::vector<uint8_t> bits;
        uint32_t random = 0x6a09e667u;
        for (uint32_t i = 0; i < 4096; ++i) {
            random ^= random << 13;
            random ^= random >> 17;
            random ^= random << 5;
            const uint32_t bit = i % 4 == 1 ? 1u : i % 4 == 2 ? 0u : random & 1;
            bits.push_back(static_cast<uint8_t>(bit));
            record_bit(events, encoder[i % 4], bit, shift);
        }
        const Bytes coded = encode_events(events, static_cast<uint32_t>(bits.size()));
        RansReader reader;
        reader.start(coded, 0, static_cast<uint32_t>(coded.size()));
        for (uint32_t i = 0; i < bits.size(); ++i)
            require(reader.bit(decoder[i % 4], shift) == bits[i],
                    "v3 adaptive rANS event roundtrip differs");
        reader.finish();
        require(encoder == decoder, "v3 adaptive final probabilities differ");
        for (uint32_t groups : {16u, 256u}) {
            const EntropyV3Config config{groups, shift};
            Models enc_models, dec_models;
            enc_models.reset(groups);
            dec_models.reset(groups);
            ContextState enc_context, dec_context;
            std::vector<std::pair<uint16_t, uint8_t>> tokens;
            Events token_bits;
            for (uint32_t i = 0; i < 256; ++i) {
                const uint8_t front = static_cast<uint8_t>(i);
                const uint32_t rank = 1 + (i * 131) % 255;
                tokens.emplace_back(static_cast<uint16_t>(rank + 1), front);
                for (uint32_t j = 0; j < i % 11; ++j)
                    tokens.emplace_back(static_cast<uint16_t>((i + j) & 1), front);
            }
            for (const auto& token : tokens)
                token_events(token_bits, token.first, token.second, enc_models, enc_context, config);
            const Bytes token_coded = encode_events(token_bits, static_cast<uint32_t>(tokens.size()));
            RansReader token_reader;
            token_reader.start(token_coded, 0, static_cast<uint32_t>(token_coded.size()));
            for (const auto& token : tokens)
                require(decode_token(token_reader, token.second, dec_models, dec_context, config) == token.first,
                        "v3 token model roundtrip differs");
            token_reader.finish();
            require(enc_context.stage == dec_context.stage &&
                    enc_context.last_digit == dec_context.last_digit &&
                    enc_context.previous_bucket == dec_context.previous_bucket &&
                    enc_models.run == dec_models.run && enc_models.digit == dec_models.digit &&
                    enc_models.prefix == dec_models.prefix && enc_models.low == dec_models.low,
                    "v3 token model final state differs");
        }
    }
}

}  // namespace

bool entropy_v3_encode(const std::vector<uint8_t>& bwt, EntropyV3Config config,
                       std::vector<uint8_t>& payload, std::string& error) {
    error.clear();
    try {
        require(std::addressof(bwt) != std::addressof(payload), "v3 input/output vectors alias");
        validate_config(config);
        require(bwt.size() < EntropyV3FormatBound, "v3 entropy input exceeds format bound");
        const uint32_t n = static_cast<uint32_t>(bwt.size());
        const uint32_t lanes = std::min(uint32_t{4}, n);
        Bytes encoded;
        encoded.reserve(bwt.size() + 65536);
        put_header(encoded, 1, config, n, lanes);
        for (uint32_t lane = 0; lane < lanes; ++lane) {
            const uint32_t begin = boundary(lane, n, lanes);
            const LaneTokens tokenized = tokenize(bwt, begin, boundary(lane + 1, n, lanes) - begin);
            const uint32_t count = static_cast<uint32_t>(tokenized.tokens.size());
            const uint32_t chunks = (count + kTokenChunk - 1) / kTokenChunk;
            put_var(encoded, tokenized.length);
            put_var(encoded, count);
            put_var(encoded, chunks);
            Models models;
            models.reset(config.front_char_groups);
            ContextState context;
            Events events;
            events.reserve(std::size_t{kMaxEventsPerToken} * std::min(count, kTokenChunk));
            for (uint32_t chunk = 0, offset = 0; chunk < chunks; ++chunk) {
                events.clear();
                const uint32_t tokens = std::min(kTokenChunk, count - offset);
                for (uint32_t i = offset; i < offset + tokens; ++i)
                    token_events(events, tokenized.tokens[i], tokenized.fronts[i], models, context, config);
                const Bytes coded = encode_events(events, tokens);
                put_var(encoded, tokens);
                put_var(encoded, static_cast<uint32_t>(coded.size()));
                encoded.insert(encoded.end(), coded.begin(), coded.end());
                offset += tokens;
            }
        }
        require(encoded.size() <= maximum_payload(n), "v3 encoding exceeds payload bound");
        // aceapex GEMFIX-1 A1: the RAW container (header + the input) only when it is not larger than the coded one - its size is
        // known from the header alone, so the input is not copied for a container that is thrown away (same payload bytes)
        Bytes raw;
        put_header(raw, 0, config, n, lanes);
        if (raw.size() + bwt.size() <= encoded.size()) { raw.insert(raw.end(), bwt.begin(), bwt.end()); payload.swap(raw); }
        else payload.swap(encoded);
        return true;
    } catch (const Invalid& invalid) {
        error = invalid.what();
    } catch (const std::bad_alloc&) {
        error = "allocation failed during v3 entropy encoding";
    } catch (const std::length_error&) {
        error = "allocation length invalid during v3 entropy encoding";
    }
    return false;
}

bool entropy_v3_decode(const std::vector<uint8_t>& payload, uint32_t expected_n,
                       std::vector<uint8_t>& output, std::string& error) {
    error.clear();
    try {
        require(std::addressof(payload) != std::addressof(output), "v3 input/output vectors alias");
        require(expected_n < EntropyV3FormatBound, "expected v3 entropy length exceeds bound");
        require(payload.size() <= maximum_payload(expected_n), "v3 entropy payload exceeds bound");
        Reader reader(payload);
        for (uint8_t byte : kMagic)
            require(reader.byte() == byte, "v3 entropy magic/version differs");
        const uint32_t mode = reader.var(1);
        require(reader.var(kTokenChunk) == kTokenChunk, "unsupported v3 entropy token chunk");
        EntropyV3Config config;
        config.front_char_groups = reader.var(256);
        config.update_shift = reader.var(7);
        validate_config(config);
        const uint32_t n = reader.var(EntropyV3FormatBound - 1);
        require(n == expected_n, "v3 entropy wire and expected length differ");
        const uint32_t lanes = reader.var(4);
        require(lanes == std::min(uint32_t{4}, n), "v3 entropy lane count differs");
        if (mode == 0) {
            const std::size_t begin = reader.take(n);
            require(reader.finished(), "trailing bytes after v3 RAW payload");
            output.resize(n);
            if (n != 0) std::copy_n(payload.data() + begin, n, output.data());
            return true;
        }
        std::array<LaneSpec, 4> specifications;
        for (uint32_t lane = 0; lane < lanes; ++lane) {
            LaneSpec& spec = specifications[lane];
            spec.begin = boundary(lane, n, lanes);
            spec.length = reader.var(n);
            require(spec.length == boundary(lane + 1, n, lanes) - spec.begin,
                    "v3 lane length differs from balanced layout");
            spec.tokens = reader.var(spec.length);
            require(spec.tokens != 0, "nonempty v3 lane has no tokens");
            const uint32_t count = (spec.tokens + kTokenChunk - 1) / kTokenChunk;
            const uint32_t chunks = reader.var(count);
            require(chunks == count, "v3 chunk count differs from token count");
            spec.chunks.reserve(chunks);
            uint32_t remaining = spec.tokens;
            for (uint32_t i = 0; i < chunks; ++i) {
                ChunkSpec chunk;
                chunk.tokens = reader.var(kTokenChunk);
                require(chunk.tokens == std::min(kTokenChunk, remaining),
                        "v3 chunk token count differs from fixed chunking");
                chunk.bytes = reader.var(4 + 32 * chunk.tokens);
                require(chunk.bytes >= 4, "v3 chunk lacks flush state");
                chunk.offset = reader.take(chunk.bytes);
                spec.chunks.push_back(chunk);
                remaining -= chunk.tokens;
            }
            require(remaining == 0, "v3 lane token total differs");
        }
        require(reader.finished(), "trailing bytes after v3 entropy lanes");
        output.resize(n);
        if (n == 0) return true;
        std::array<LaneDecoder, 4> decoders;
        for (uint32_t i = 0; i < lanes; ++i) {
            LaneDecoder& lane = decoders[i];
            lane.spec = &specifications[i];
            lane.active = true;
            lane.models.reset(config.front_char_groups);
            for (uint32_t c = 0; c < 256; ++c) lane.mtf[c] = static_cast<uint8_t>(c);
            start_chunk(lane, payload);
        }
        uint32_t active = lanes;
        while (active != 0) {
            // One complete token per active lane. All four adaptive histories
            // remain independent while their inverse work is interleaved.
            for (uint32_t i = 0; i < lanes; ++i) {
                LaneDecoder& lane = decoders[i];
                if (!lane.active) continue;
                const uint32_t token = decode_token(lane.reader, lane.mtf[0], lane.models,
                                                    lane.context, config);
                consume_token(lane, token, output);
                require(lane.tokens_remaining != 0, "v3 token counter underflow");
                --lane.tokens_remaining;
                if (lane.tokens_remaining == 0) {
                    finish_chunk(lane, payload, output);
                    if (!lane.active) --active;
                }
            }
        }
        return true;
    } catch (const Invalid& invalid) {
        error = invalid.what();
    } catch (const std::bad_alloc&) {
        error = "allocation failed during v3 entropy decoding";
    } catch (const std::length_error&) {
        error = "allocation length invalid during v3 entropy decoding";
    }
    return false;
}

bool entropy_v3_model_selftest(std::string& error) {
    error.clear();
    try {
        model_selftest();
        return true;
    } catch (const Invalid& invalid) {
        error = invalid.what();
    } catch (const std::bad_alloc&) {
        error = "allocation failed during v3 model selftest";
    } catch (const std::length_error&) {
        error = "allocation length invalid during v3 model selftest";
    }
    return false;
}

}  // namespace crown2
