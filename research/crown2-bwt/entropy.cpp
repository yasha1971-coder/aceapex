#include "entropy.hpp"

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
using Counts = std::array<uint64_t, 257>;
constexpr uint32_t kRunA = 0;
constexpr uint32_t kRunB = 1;
constexpr uint32_t kEscape = 257;
constexpr uint32_t kSymbols = 258;
constexpr uint32_t kScaleBits = 16;
constexpr uint32_t kScale = uint32_t{1} << kScaleBits;
constexpr uint32_t kRansL = uint32_t{1} << 23;
constexpr uint32_t kStateLimit = uint32_t{1} << 31;
constexpr std::array<uint8_t, 8> kMagic{'C', '2', 'E', 'N', 'T', '0', '0', '1'};

class Invalid : public std::runtime_error {
public:
    explicit Invalid(const char* reason) : std::runtime_error(reason) {}
};

void require(bool condition, const char* reason) {
    if (!condition) {
        throw Invalid(reason);
    }
}

void validate_config(EntropyConfig config) {
    require(config.token_chunk == 4096 || config.token_chunk == 16384 ||
            config.token_chunk == 65536, "unsupported entropy token chunk");
    require(config.contexts == 1 || config.contexts == 2,
            "unsupported entropy context count");
}

uint32_t boundary(uint32_t lane, uint32_t n, uint32_t lanes) {
    return static_cast<uint32_t>((uint64_t{lane} * n) / lanes);
}

uint32_t next_context(uint32_t token, uint32_t contexts) {
    return contexts == 1 || token < 2 ? 0 : 1;
}

uint64_t count_total(const Counts& counts) {
    uint64_t total = 0;
    for (uint64_t count : counts) {
        require(count < FormatBound, "entropy histogram count outside block bound");
        total += count;
    }
    require(total < FormatBound, "entropy histogram total outside block bound");
    return total;
}

struct Model {
    std::array<uint32_t, kSymbols> frequency{};
    std::array<uint32_t, kSymbols> start{};
    std::vector<uint64_t> lookup;
};

void finish_model(Model& model, bool make_lookup) {
    uint32_t total = 0;
    for (uint32_t symbol = 0; symbol < kSymbols; ++symbol) {
        model.start[symbol] = total;
        require(model.frequency[symbol] <= kScale - total,
                "entropy frequencies exceed scale");
        total += model.frequency[symbol];
    }
    require(total == kScale && model.frequency[kEscape] != 0,
            "entropy model lacks full scale or escape symbol");
    if (!make_lookup) {
        return;
    }
    model.lookup.resize(kScale);
    for (uint32_t symbol = 0; symbol < kSymbols; ++symbol) {
        const uint32_t frequency = model.frequency[symbol];
        if (frequency == 0) {
            continue;
        }
        // 9 symbol bits, 17 frequency bits (65536 must fit), 16 start bits.
        // The remaining high bits are unused. No bitfield layout is assumed.
        const uint64_t entry = uint64_t{symbol} | (uint64_t{frequency} << 9) |
                               (uint64_t{model.start[symbol]} << 26);
        std::fill(model.lookup.begin() + model.start[symbol],
                  model.lookup.begin() + model.start[symbol] + frequency, entry);
    }
}

void normalize(Model& model, const Counts& counts, bool make_lookup) {
    struct Share {
        uint32_t symbol;
        uint64_t weight;
        uint64_t remainder;
    };
    std::vector<Share> present;
    present.reserve(kSymbols);
    const uint64_t total_weight = count_total(counts) + 1;
    for (uint32_t symbol = 0; symbol < kEscape; ++symbol) {
        if (counts[symbol] != 0) {
            present.push_back({symbol, counts[symbol], 0});
        }
    }
    present.push_back({kEscape, 1, 0});
    const uint32_t remaining = kScale - static_cast<uint32_t>(present.size());
    model.frequency.fill(0);
    uint32_t assigned = 0;
    for (Share& share : present) {
        const uint64_t weighted = uint64_t{remaining} * share.weight;
        const uint32_t frequency = 1 + static_cast<uint32_t>(weighted / total_weight);
        model.frequency[share.symbol] = frequency;
        share.remainder = weighted % total_weight;
        assigned += frequency;
    }
    require(assigned <= kScale, "entropy normalization exceeded scale");
    const uint32_t leftover = kScale - assigned;
    require(leftover < present.size(), "entropy normalization remainder invalid");
    std::sort(present.begin(), present.end(), [](const Share& a, const Share& b) {
        return a.remainder != b.remainder ? a.remainder > b.remainder : a.symbol < b.symbol;
    });
    for (uint32_t i = 0; i < leftover; ++i) {
        ++model.frequency[present[i].symbol];
    }
    finish_model(model, make_lookup);
}

void put_var(Bytes& output, uint32_t value) {
    do {
        uint8_t byte = static_cast<uint8_t>(value & 127);
        value >>= 7;
        if (value != 0) {
            byte |= 128;
        }
        output.push_back(byte);
    } while (value != 0);
}

class Reader {
public:
    explicit Reader(const Bytes& data) : data_(data) {}

    uint8_t byte() {
        require(position_ < data_.size(), "truncated entropy payload");
        return data_[position_++];
    }

    uint32_t var(uint32_t maximum) {
        uint32_t result = 0;
        for (uint32_t i = 0; i < 5; ++i) {
            const uint8_t value = byte();
            require(i != 4 || (value & 240) == 0, "entropy integer overflow");
            result |= uint32_t{value & 127u} << (7 * i);
            if ((value & 128) == 0) {
                require(i == 0 || value != 0, "noncanonical entropy integer");
                require(result <= maximum, "entropy integer exceeds field bound");
                return result;
            }
        }
        throw Invalid("unterminated entropy integer");
    }

    std::size_t take(uint32_t count) {
        require(count <= data_.size() - position_, "entropy chunk exceeds payload");
        const std::size_t begin = position_;
        position_ += count;
        return begin;
    }

    bool finished() const { return position_ == data_.size(); }

private:
    const Bytes& data_;
    std::size_t position_ = 0;
};

void put_model(Bytes& output, const Model& model) {
    uint32_t present = 0;
    for (uint32_t frequency : model.frequency) {
        present += static_cast<uint32_t>(frequency != 0);
    }
    put_var(output, present);
    uint32_t previous = 0;
    bool first = true;
    for (uint32_t symbol = 0; symbol < kSymbols; ++symbol) {
        if (model.frequency[symbol] == 0) {
            continue;
        }
        put_var(output, first ? symbol : symbol - previous);
        put_var(output, model.frequency[symbol]);
        first = false;
        previous = symbol;
    }
}

void read_model(Reader& reader, Model& model) {
    const uint32_t present = reader.var(kSymbols);
    require(present != 0, "empty entropy model");
    model.frequency.fill(0);
    uint32_t previous = 0;
    for (uint32_t i = 0; i < present; ++i) {
        const uint32_t delta = reader.var(kSymbols - 1);
        require(i == 0 || delta != 0, "duplicate entropy model symbol");
        const uint32_t symbol = i == 0 ? delta : previous + delta;
        require(symbol < kSymbols, "entropy model symbol outside alphabet");
        const uint32_t frequency = reader.var(kScale);
        require(frequency != 0, "zero frequency in sparse entropy model");
        model.frequency[symbol] = frequency;
        previous = symbol;
    }
    finish_model(model, false);
}

// Each operation is an integer bijection. A symbol of mass f at cumulative c
// sends x to floor(x/f)*65536 + (x mod f) + c. Low bytes removed beforehand are
// emitted in reverse order, so the decoder restores them after the inverse.
void rans_symbol(uint32_t& state, Bytes& emitted, const Model& model, uint32_t symbol) {
    const uint32_t frequency = model.frequency[symbol];
    require(frequency != 0, "encoding absent entropy symbol");
    const uint64_t maximum = uint64_t{(kRansL >> kScaleBits) << 8} * frequency;
    while (state >= maximum) {
        emitted.push_back(static_cast<uint8_t>(state));
        state >>= 8;
    }
    const uint64_t next = (uint64_t{state / frequency} << kScaleBits) +
                          state % frequency + model.start[symbol];
    require(next >= kRansL && next < kStateLimit, "encoded entropy state outside range");
    state = static_cast<uint32_t>(next);
}

void rans_bits9(uint32_t& state, Bytes& emitted, uint32_t value) {
    require(value < 512, "entropy bypass literal outside nine bits");
    const uint32_t maximum = (kRansL >> 9) << 8;
    while (state >= maximum) {
        emitted.push_back(static_cast<uint8_t>(state));
        state >>= 8;
    }
    const uint64_t next = (uint64_t{state} << 9) | value;
    require(next >= kRansL && next < kStateLimit, "encoded bypass state outside range");
    state = static_cast<uint32_t>(next);
}

struct LaneTokens {
    uint32_t length = 0;
    std::vector<uint16_t> tokens;
    std::vector<uint8_t> contexts;
};

LaneTokens tokenize(const Bytes& input, uint32_t begin, uint32_t length,
                    uint32_t context_count, std::array<Counts, 2>& global) {
    LaneTokens lane;
    lane.length = length;
    lane.tokens.reserve(length);
    lane.contexts.reserve(length);
    std::array<uint8_t, 256> mtf;
    for (uint32_t i = 0; i < 256; ++i) {
        mtf[i] = static_cast<uint8_t>(i);
    }
    uint32_t context = 0;
    const auto emit = [&](uint32_t token) {
        lane.tokens.push_back(static_cast<uint16_t>(token));
        lane.contexts.push_back(static_cast<uint8_t>(context));
        ++global[context][token];
        context = next_context(token, context_count);
    };
    uint32_t zero_run = 0;
    const auto flush_run = [&]() {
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
        while (rank < 256 && mtf[rank] != value) {
            ++rank;
        }
        require(rank < 256, "MTF permutation lost a byte");
        if (rank == 0) {
            ++zero_run;
            continue;
        }
        flush_run();
        emit(rank + 1);
        for (uint32_t j = rank; j != 0; --j) {
            mtf[j] = mtf[j - 1];
        }
        mtf[0] = value;
    }
    flush_run();
    require(!lane.tokens.empty() && lane.tokens.size() <= length,
            "MTF/RLE token count outside lane length");
    return lane;
}

Bytes encode_chunk(const LaneTokens& lane, uint32_t begin, uint32_t count,
                   const std::array<const Model*, 2>& models) {
    uint32_t state = kRansL;
    Bytes emitted;
    emitted.reserve(std::size_t{count} * 2);
    for (uint32_t i = begin + count; i != begin; ) {
        --i;
        const uint32_t token = lane.tokens[i];
        const Model& model = *models[lane.contexts[i]];
        if (model.frequency[token] == 0) {
            // Decoding order is ESC then literal; rANS encoding reverses it.
            rans_bits9(state, emitted, token);
            rans_symbol(state, emitted, model, kEscape);
        } else {
            rans_symbol(state, emitted, model, token);
        }
    }
    Bytes coded;
    coded.reserve(emitted.size() + 4);
    for (uint32_t shift = 0; shift < 32; shift += 8) {
        coded.push_back(static_cast<uint8_t>(state >> shift));
    }
    coded.insert(coded.end(), emitted.rbegin(), emitted.rend());
    require(coded.size() <= uint64_t{4} + uint64_t{4} * count,
            "coded entropy chunk exceeds conservative byte bound");
    return coded;
}

struct ChunkSpec {
    uint32_t tokens = 0;
    uint32_t bytes = 0;
    std::size_t offset = 0;
};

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
    uint32_t state = 0;
    const uint8_t* cursor = nullptr;
    const uint8_t* end = nullptr;
    uint32_t position = 0;
    uint32_t context = 0;
    uint64_t run = 0;
    uint64_t run_weight = 1;
    std::array<uint8_t, 256> mtf;
    std::array<Counts, 2> history{};
    std::array<Model, 2> local_models;
    std::array<const Model*, 2> models{};
    bool active = false;
};

void start_chunk(LaneDecoder& lane, const Bytes& payload) {
    const ChunkSpec& chunk = lane.spec->chunks[lane.chunk];
    lane.cursor = payload.data() + chunk.offset;
    lane.end = lane.cursor + chunk.bytes;
    lane.state = 0;
    for (uint32_t shift = 0; shift < 32; shift += 8) {
        lane.state |= uint32_t{*lane.cursor++} << shift;
    }
    require(lane.state >= kRansL && lane.state < kStateLimit,
            "invalid initial entropy state");
    lane.tokens_remaining = chunk.tokens;
}

void renormalize(LaneDecoder& lane) {
    while (lane.state < kRansL) {
        require(lane.cursor != lane.end, "entropy renormalization exceeds chunk");
        lane.state = (lane.state << 8) | *lane.cursor++;
    }
}

uint32_t decode_symbol(LaneDecoder& lane, const Model& model) {
    const uint32_t slot = lane.state & (kScale - 1);
    const uint64_t entry = model.lookup[slot];
    const uint32_t symbol = static_cast<uint32_t>(entry & 511);
    const uint32_t frequency = static_cast<uint32_t>((entry >> 9) & 131071);
    const uint32_t start = static_cast<uint32_t>((entry >> 26) & 65535);
    lane.state = frequency * (lane.state >> kScaleBits) + slot - start;
    renormalize(lane);
    return symbol;
}

uint32_t decode_bits9(LaneDecoder& lane) {
    const uint32_t value = lane.state & 511;
    lane.state >>= 9;
    renormalize(lane);
    return value;
}

void flush_run(LaneDecoder& lane, Bytes& output) {
    require(lane.run <= lane.spec->length - lane.position,
            "MTF zero run exceeds lane output");
    if (lane.run != 0) {
        std::fill_n(output.data() + lane.spec->begin + lane.position,
                    static_cast<std::size_t>(lane.run), lane.mtf[0]);
        lane.position += static_cast<uint32_t>(lane.run);
    }
    lane.run = 0;
    lane.run_weight = 1;
}

void consume_token(LaneDecoder& lane, uint32_t token, Bytes& output) {
    if (token == kRunA || token == kRunB) {
        const uint64_t increment = lane.run_weight * (token == kRunA ? 1u : 2u);
        const uint64_t remaining = lane.spec->length - lane.position;
        require(lane.run <= remaining && increment <= remaining - lane.run,
                "MTF zero-run accumulator exceeds lane output");
        lane.run += increment;
        // An accepted increment bounds this shift by twice the block length.
        lane.run_weight <<= 1;
        return;
    }
    require(token <= 256, "entropy literal outside MTF alphabet");
    flush_run(lane, output);
    require(lane.position < lane.spec->length, "MTF literal exceeds lane output");
    const uint32_t rank = token - 1;
    const uint8_t value = lane.mtf[rank];
    output[lane.spec->begin + lane.position++] = value;
    for (uint32_t j = rank; j != 0; --j) {
        lane.mtf[j] = lane.mtf[j - 1];
    }
    lane.mtf[0] = value;
}

void finish_chunk(LaneDecoder& lane, const Bytes& payload, Bytes& output,
                  const std::array<Model, 2>& global, uint32_t contexts) {
    require(lane.state == kRansL && lane.cursor == lane.end,
            "entropy chunk final state or byte consumption mismatch");
    ++lane.chunk;
    if (lane.chunk == lane.spec->chunks.size()) {
        flush_run(lane, output);
        require(lane.position == lane.spec->length, "entropy lane decoded length mismatch");
        lane.active = false;
        return;
    }
    for (uint32_t context = 0; context < contexts; ++context) {
        if (count_total(lane.history[context]) == 0) {
            lane.models[context] = &global[context];
        } else {
            normalize(lane.local_models[context], lane.history[context], true);
            lane.models[context] = &lane.local_models[context];
        }
        lane.history[context].fill(0);
    }
    start_chunk(lane, payload);
}

}  // namespace

bool entropy_encode(const std::vector<uint8_t>& bwt, EntropyConfig config,
                    std::vector<uint8_t>& payload, std::string& error) {
    error.clear();
    try {
        validate_config(config);
        require(bwt.size() < FormatBound, "entropy input exceeds format bound");
        const uint32_t n = static_cast<uint32_t>(bwt.size());
        const uint32_t lanes = std::min(uint32_t{4}, n);
        std::array<Counts, 2> global_counts{};
        std::array<LaneTokens, 4> tokens;
        for (uint32_t lane = 0; lane < lanes; ++lane) {
            const uint32_t begin = boundary(lane, n, lanes);
            const uint32_t end = boundary(lane + 1, n, lanes);
            tokens[lane] = tokenize(bwt, begin, end - begin, config.contexts, global_counts);
        }
        std::array<Model, 2> global;
        for (uint32_t context = 0; context < config.contexts; ++context) {
            normalize(global[context], global_counts[context], false);
        }
        Bytes encoded(kMagic.begin(), kMagic.end());
        encoded.reserve(bwt.size() + 8192);
        // Wire order: magic; mode,chunk,contexts,n,lanes; bootstrap models; then each
        // lane's length, token total, chunk count and (tokens,bytes,coded) chunks.
        // All integers except rANS flush states are canonical unsigned LEB128.
        put_var(encoded, 1);  // ANS mode; compare its complete size with RAW below.
        put_var(encoded, config.token_chunk);
        put_var(encoded, config.contexts);
        put_var(encoded, n);
        put_var(encoded, lanes);
        for (uint32_t context = 0; context < config.contexts; ++context) {
            put_model(encoded, global[context]);
        }
        for (uint32_t lane = 0; lane < lanes; ++lane) {
            const LaneTokens& tokenized = tokens[lane];
            const uint32_t count = static_cast<uint32_t>(tokenized.tokens.size());
            const uint32_t chunks = (count + config.token_chunk - 1) / config.token_chunk;
            put_var(encoded, tokenized.length);
            put_var(encoded, count);
            put_var(encoded, chunks);
            std::array<Counts, 2> previous{};
            std::array<Model, 2> local;
            for (uint32_t chunk = 0, begin = 0; chunk < chunks; ++chunk) {
                std::array<const Model*, 2> models{};
                for (uint32_t context = 0; context < config.contexts; ++context) {
                    if (chunk == 0 || count_total(previous[context]) == 0) {
                        models[context] = &global[context];
                    } else {
                        normalize(local[context], previous[context], false);
                        models[context] = &local[context];
                    }
                    previous[context].fill(0);
                }
                const uint32_t chunk_tokens = std::min(config.token_chunk, count - begin);
                Bytes coded = encode_chunk(tokenized, begin, chunk_tokens, models);
                put_var(encoded, chunk_tokens);
                put_var(encoded, static_cast<uint32_t>(coded.size()));
                encoded.insert(encoded.end(), coded.begin(), coded.end());
                for (uint32_t i = begin; i < begin + chunk_tokens; ++i) {
                    ++previous[tokenized.contexts[i]][tokenized.tokens[i]];
                }
                begin += chunk_tokens;
            }
        }
        Bytes raw(kMagic.begin(), kMagic.end());
        raw.reserve(bwt.size() + 32);
        put_var(raw, 0);
        put_var(raw, config.token_chunk);
        put_var(raw, config.contexts);
        put_var(raw, n);
        put_var(raw, lanes);
        raw.insert(raw.end(), bwt.begin(), bwt.end());
        // Select solely by complete serialized bytes. Retaining ANS on equality
        // would spend extra decoder work without buying a byte, so RAW wins ties.
        if (raw.size() <= encoded.size()) {
            payload.swap(raw);
        } else {
            payload.swap(encoded);
        }
        return true;
    } catch (const Invalid& invalid) {
        error = invalid.what();
    } catch (const std::bad_alloc&) {
        error = "allocation failed during entropy encoding";
    } catch (const std::length_error&) {
        error = "allocation length invalid during entropy encoding";
    }
    return false;
}

bool entropy_decode(const std::vector<uint8_t>& payload, uint32_t expected_n,
                    std::vector<uint8_t>& output, std::string& error) {
    error.clear();
    try {
        require(std::addressof(payload) != std::addressof(output),
                "entropy input and output vectors must not alias");
        require(expected_n < FormatBound, "expected entropy length exceeds format bound");
        const uint64_t max_payload = uint64_t{4} * expected_n + 16384 +
            uint64_t{64} * ((uint64_t{expected_n} + 4095) / 4096 + 4);
        require(payload.size() <= max_payload, "entropy payload exceeds conservative format bound");
        Reader reader(payload);
        for (uint8_t byte : kMagic) {
            require(reader.byte() == byte, "entropy payload magic or version mismatch");
        }
        const uint32_t mode = reader.var(1);
        EntropyConfig config;
        config.token_chunk = reader.var(65536);
        config.contexts = reader.var(2);
        validate_config(config);
        const uint32_t n = reader.var(FormatBound - 1);
        require(n == expected_n, "entropy payload and expected length differ");
        const uint32_t lanes = reader.var(4);
        require(lanes == std::min(uint32_t{4}, n), "entropy lane count differs from fixed layout");
        if (mode == 0) {
            const std::size_t begin = reader.take(n);
            require(reader.finished(), "trailing bytes after raw entropy payload");
            // Validate the full RAW extent before resizing. Its copy belongs to
            // the entropy phase, matching an independently decoded raw payload.
            output.resize(n);
            if (n != 0) {
                std::copy_n(payload.data() + begin, n, output.data());
            }
            return true;
        }
        std::array<Model, 2> global;
        for (uint32_t context = 0; context < config.contexts; ++context) {
            read_model(reader, global[context]);
        }
        std::array<LaneSpec, 4> specifications;
        for (uint32_t lane = 0; lane < lanes; ++lane) {
            LaneSpec& spec = specifications[lane];
            spec.begin = boundary(lane, n, lanes);
            const uint32_t end = boundary(lane + 1, n, lanes);
            spec.length = reader.var(n);
            require(spec.length == end - spec.begin, "entropy lane length differs from balanced layout");
            spec.tokens = reader.var(spec.length);
            require(spec.tokens != 0, "nonempty entropy lane has no tokens");
            const uint32_t expected_chunks = (spec.tokens + config.token_chunk - 1) / config.token_chunk;
            const uint32_t chunks = reader.var(expected_chunks);
            require(chunks == expected_chunks, "entropy chunk count differs from token count");
            spec.chunks.reserve(chunks);
            uint32_t remaining = spec.tokens;
            for (uint32_t i = 0; i < chunks; ++i) {
                ChunkSpec chunk;
                chunk.tokens = reader.var(config.token_chunk);
                require(chunk.tokens == std::min(config.token_chunk, remaining),
                        "entropy chunk token count differs from fixed chunking");
                chunk.bytes = reader.var(4 + 4 * chunk.tokens);
                require(chunk.bytes >= 4, "entropy chunk lacks flush state");
                chunk.offset = reader.take(chunk.bytes);
                spec.chunks.push_back(chunk);
                remaining -= chunk.tokens;
            }
            require(remaining == 0, "entropy lane token total mismatch");
        }
        require(reader.finished(), "trailing bytes after entropy lanes");
        // All lengths, normalized models and chunk bounds are checked before
        // allocating the full output or any scale-sized decode lookup table.
        output.resize(n);
        if (n == 0) {
            return true;
        }
        for (uint32_t context = 0; context < config.contexts; ++context) {
            finish_model(global[context], true);
        }
        std::array<LaneDecoder, 4> decoders;
        for (uint32_t i = 0; i < lanes; ++i) {
            LaneDecoder& lane = decoders[i];
            lane.spec = &specifications[i];
            lane.active = true;
            for (uint32_t symbol = 0; symbol < 256; ++symbol) {
                lane.mtf[symbol] = static_cast<uint8_t>(symbol);
            }
            for (uint32_t context = 0; context < config.contexts; ++context) {
                lane.models[context] = &global[context];
            }
            start_chunk(lane, payload);
        }
        uint32_t active = lanes;
        while (active != 0) {
            // Decode exactly one token per active lane before returning to it.
            // Chunk transitions rebuild only that lane's next models; MTF,
            // zero-run accumulator and previous-token context remain live.
            for (uint32_t i = 0; i < lanes; ++i) {
                LaneDecoder& lane = decoders[i];
                if (!lane.active) {
                    continue;
                }
                const uint32_t context = lane.context;
                const Model& model = *lane.models[context];
                uint32_t token = decode_symbol(lane, model);
                if (token == kEscape) {
                    token = decode_bits9(lane);
                    require(token < kEscape && model.frequency[token] == 0,
                            "invalid or noncanonical escaped entropy token");
                }
                require(token < kEscape, "decoded entropy token outside MTF/RLE alphabet");
                ++lane.history[context][token];
                consume_token(lane, token, output);
                lane.context = next_context(token, config.contexts);
                require(lane.tokens_remaining != 0, "entropy chunk token counter underflow");
                --lane.tokens_remaining;
                if (lane.tokens_remaining == 0) {
                    finish_chunk(lane, payload, output, global, config.contexts);
                    if (!lane.active) {
                        --active;
                    }
                }
            }
        }
        return true;
    } catch (const Invalid& invalid) {
        error = invalid.what();
    } catch (const std::bad_alloc&) {
        error = "allocation failed during entropy decoding";
    } catch (const std::length_error&) {
        error = "allocation length invalid during entropy decoding";
    }
    return false;
}

}  // namespace crown2
