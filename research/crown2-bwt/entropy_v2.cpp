#include "entropy_v2.hpp"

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
using Histories = std::array<Counts, 32>;
using Weights = std::array<uint64_t, 258>;
constexpr uint32_t kEscape = 257;
constexpr uint32_t kSymbols = 258;
constexpr uint32_t kScaleBits = 16;
constexpr uint32_t kScale = uint32_t{1} << kScaleBits;
constexpr uint32_t kRansL = uint32_t{1} << 23;
constexpr uint32_t kStateLimit = uint32_t{1} << 31;
constexpr uint64_t kWeightBound = uint64_t{1} << 40;
constexpr std::array<uint8_t, 8> kMagic{'C', '2', 'E', 'N', 'T', '0', '0', '2'};

class Invalid : public std::runtime_error {
public:
    explicit Invalid(const char* reason) : std::runtime_error(reason) {}
};

void require(bool condition, const char* reason) {
    if (!condition) throw Invalid(reason);
}

void validate_config(EntropyV2Config config) {
    require(config.token_chunk == 16384 || config.token_chunk == 65536,
            "unsupported v2 entropy token chunk");
    require(config.contexts == 16 || config.contexts == 32,
            "unsupported v2 entropy context count");
    require(config.prior_tokens == 0 || config.prior_tokens == 64,
            "unsupported v2 entropy prior");
}

uint32_t boundary(uint32_t lane, uint32_t n, uint32_t lanes) {
    return static_cast<uint32_t>((uint64_t{lane} * n) / lanes);
}

struct ContextState {
    uint32_t bucket = 0;
    uint32_t stage = 0;
};

uint32_t context_id(const ContextState& state, uint32_t contexts) {
    return state.bucket * (contexts / 8) + state.stage;
}

void advance_context(ContextState& state, uint32_t token, uint32_t contexts) {
    const uint32_t stages = contexts / 8;
    if (token < 2) {
        state.stage = std::min(state.stage + 1, stages - 1);
        return;
    }
    require(token <= 256, "v2 context token outside MTF alphabet");
    uint32_t rank = token - 1;
    uint32_t bucket = 0;
    while (rank > 1) {
        rank >>= 1;
        ++bucket;
    }
    state.bucket = std::min(uint32_t{7}, bucket);
    state.stage = 0;
}

uint64_t count_total(const Counts& counts) {
    uint64_t total = 0;
    for (uint64_t count : counts) {
        require(count < EntropyV2FormatBound, "v2 entropy histogram count exceeds bound");
        total += count;
    }
    require(total < EntropyV2FormatBound, "v2 entropy histogram total exceeds bound");
    return total;
}

struct Active {
    uint32_t end;
    uint32_t frequency;
    uint16_t symbol;
};

struct Model {
    // Arrays are assigned completely before use. There is no scale-sized table.
    std::array<uint32_t, kSymbols> frequency;
    std::array<uint32_t, kSymbols> start;
    std::array<uint16_t, 256> hint;
    std::vector<Active> active;
};

void finish_model(Model& model, bool make_lookup) {
    uint32_t total = 0;
    for (uint32_t symbol = 0; symbol < kSymbols; ++symbol) {
        model.start[symbol] = total;
        require(model.frequency[symbol] <= kScale - total,
                "v2 entropy frequencies exceed scale");
        total += model.frequency[symbol];
    }
    require(total == kScale && model.frequency[kEscape] != 0,
            "v2 entropy model lacks full scale or escape");
    if (!make_lookup) return;
    model.active.clear();
    model.active.reserve(kSymbols);
    for (uint32_t symbol = 0; symbol < kSymbols; ++symbol) {
        if (model.frequency[symbol] != 0) {
            model.active.push_back({model.start[symbol] + model.frequency[symbol],
                                    model.frequency[symbol], static_cast<uint16_t>(symbol)});
        }
    }
    require(!model.active.empty() && model.active.back().end == kScale,
            "v2 compact CDF lacks terminal scale");
    std::size_t index = 0;
    for (uint32_t bucket = 0; bucket < 256; ++bucket) {
        const uint32_t lower = bucket * 256;
        while (index < model.active.size() && model.active[index].end <= lower) ++index;
        require(index < model.active.size(), "v2 compact CDF hint exceeds active intervals");
        model.hint[bucket] = static_cast<uint16_t>(index);
    }
}

void normalize(Model& model, const Weights& weights, bool make_lookup) {
    struct Share { uint32_t symbol; uint64_t weight; uint64_t remainder; };
    uint64_t total_weight = 0;
    std::vector<Share> present;
    present.reserve(kSymbols);
    for (uint32_t symbol = 0; symbol < kSymbols; ++symbol) {
        const uint64_t weight = weights[symbol];
        require(weight < kWeightBound - total_weight, "v2 model weight total reaches 2^40");
        total_weight += weight;
        if (weight != 0) present.push_back({symbol, weight, 0});
    }
    require(total_weight != 0 && weights[kEscape] != 0, "v2 model weights lack escape");
    model.frequency.fill(0);
    const uint32_t remaining = kScale - static_cast<uint32_t>(present.size());
    uint32_t assigned = 0;
    for (Share& share : present) {
        // total_weight <2^40 and remaining <=2^16 imply weighted <2^56.
        const uint64_t weighted = uint64_t{remaining} * share.weight;
        const uint32_t frequency = 1 + static_cast<uint32_t>(weighted / total_weight);
        model.frequency[share.symbol] = frequency;
        assigned += frequency;
        share.remainder = weighted % total_weight;
    }
    require(assigned <= kScale, "v2 normalization exceeds scale");
    const uint32_t leftover = kScale - assigned;
    require(leftover < present.size(), "v2 normalization remainder invalid");
    std::sort(present.begin(), present.end(), [](const Share& a, const Share& b) {
        return a.remainder != b.remainder ? a.remainder > b.remainder : a.symbol < b.symbol;
    });
    for (uint32_t i = 0; i < leftover; ++i) ++model.frequency[present[i].symbol];
    finish_model(model, make_lookup);
}

void global_model(Model& model, const Counts& counts, bool make_lookup) {
    (void)count_total(counts);
    Weights weights{};
    for (uint32_t symbol = 0; symbol < kEscape; ++symbol) weights[symbol] = counts[symbol];
    weights[kEscape] = 1;
    normalize(model, weights, make_lookup);
}

void adaptive_model(Model& model, const Counts& previous, const Model& global,
                    EntropyV2Config config, bool make_lookup) {
    const uint64_t previous_total = count_total(previous);
    require(previous_total != 0 && previous_total <= config.token_chunk,
            "v2 adaptive history is empty or exceeds chunk");
    Weights weights{};
    for (uint32_t symbol = 0; symbol < kEscape; ++symbol) {
        if (config.prior_tokens == 0) {
            weights[symbol] = previous[symbol];
        } else {
            weights[symbol] = previous[symbol] * uint64_t{kScale} +
                              uint64_t{global.frequency[symbol]} * config.prior_tokens;
        }
    }
    weights[kEscape] = config.prior_tokens == 0 ? 1 :
        std::max(uint64_t{1}, uint64_t{global.frequency[kEscape]} * config.prior_tokens);
    normalize(model, weights, make_lookup);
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
        require(position_ < data_.size(), "truncated v2 entropy payload");
        return data_[position_++];
    }
    uint32_t var(uint32_t maximum) {
        uint32_t value = 0;
        for (uint32_t i = 0; i < 5; ++i) {
            const uint8_t part = byte();
            require(i != 4 || (part & 240) == 0, "v2 entropy integer overflow");
            value |= uint32_t{part & 127u} << (7 * i);
            if ((part & 128) == 0) {
                require((i == 0 || part != 0) && value <= maximum,
                        "noncanonical or excessive v2 entropy integer");
                return value;
            }
        }
        throw Invalid("unterminated v2 entropy integer");
    }
    std::size_t take(uint32_t count) {
        require(count <= data_.size() - position_, "v2 entropy chunk exceeds payload");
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
    for (uint32_t frequency : model.frequency) present += static_cast<uint32_t>(frequency != 0);
    put_var(output, present);
    uint32_t previous = 0;
    bool first = true;
    for (uint32_t symbol = 0; symbol < kSymbols; ++symbol) {
        if (model.frequency[symbol] == 0) continue;
        put_var(output, first ? symbol : symbol - previous);
        put_var(output, model.frequency[symbol]);
        first = false;
        previous = symbol;
    }
}

void read_model(Reader& reader, Model& model) {
    const uint32_t present = reader.var(kSymbols);
    require(present != 0, "empty v2 entropy model");
    model.frequency.fill(0);
    uint32_t previous = 0;
    for (uint32_t i = 0; i < present; ++i) {
        const uint32_t delta = reader.var(kSymbols - 1);
        require(i == 0 || delta != 0, "duplicate v2 entropy model symbol");
        const uint32_t symbol = i == 0 ? delta : previous + delta;
        require(symbol < kSymbols, "v2 entropy model symbol exceeds alphabet");
        const uint32_t frequency = reader.var(kScale);
        require(frequency != 0, "zero sparse v2 entropy frequency");
        model.frequency[symbol] = frequency;
        previous = symbol;
    }
    finish_model(model, false);
}

void rans_symbol(uint32_t& state, Bytes& emitted, const Model& model, uint32_t symbol) {
    const uint32_t frequency = model.frequency[symbol];
    require(frequency != 0, "encoding absent v2 entropy symbol");
    const uint64_t maximum = uint64_t{(kRansL >> kScaleBits) << 8} * frequency;
    while (state >= maximum) {
        emitted.push_back(static_cast<uint8_t>(state));
        state >>= 8;
    }
    const uint64_t next = (uint64_t{state / frequency} << kScaleBits) +
                          state % frequency + model.start[symbol];
    require(next >= kRansL && next < kStateLimit, "encoded v2 entropy state outside range");
    state = static_cast<uint32_t>(next);
}

void rans_bits9(uint32_t& state, Bytes& emitted, uint32_t value) {
    require(value < 512, "v2 bypass literal exceeds nine bits");
    const uint32_t maximum = (kRansL >> 9) << 8;
    while (state >= maximum) {
        emitted.push_back(static_cast<uint8_t>(state));
        state >>= 8;
    }
    const uint64_t next = (uint64_t{state} << 9) | value;
    require(next >= kRansL && next < kStateLimit, "encoded v2 bypass state outside range");
    state = static_cast<uint32_t>(next);
}

struct LaneTokens {
    uint32_t length = 0;
    std::vector<uint16_t> tokens;
    std::vector<uint8_t> contexts;
};

LaneTokens tokenize(const Bytes& input, uint32_t begin, uint32_t length,
                    uint32_t contexts, Histories& global) {
    LaneTokens lane;
    lane.length = length;
    lane.tokens.reserve(length);
    lane.contexts.reserve(length);
    std::array<uint8_t, 256> mtf;
    for (uint32_t i = 0; i < 256; ++i) mtf[i] = static_cast<uint8_t>(i);
    ContextState state;
    const auto emit = [&](uint32_t token) {
        const uint32_t context = context_id(state, contexts);
        lane.tokens.push_back(static_cast<uint16_t>(token));
        lane.contexts.push_back(static_cast<uint8_t>(context));
        ++global[context][token];
        advance_context(state, token, contexts);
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
        require(rank < 256, "v2 MTF permutation lost byte");
        if (rank == 0) {
            ++zero_run;
        } else {
            flush();
            emit(rank + 1);
            for (uint32_t j = rank; j != 0; --j) mtf[j] = mtf[j - 1];
            mtf[0] = value;
        }
    }
    flush();
    require(!lane.tokens.empty() && lane.tokens.size() <= length,
            "v2 MTF/RLE token count exceeds lane");
    return lane;
}

Bytes encode_chunk(const LaneTokens& lane, uint32_t begin, uint32_t count,
                   const std::array<const Model*, 32>& models) {
    uint32_t state = kRansL;
    Bytes emitted;
    emitted.reserve(std::size_t{count} * 2);
    for (uint32_t i = begin + count; i != begin; ) {
        --i;
        const uint32_t token = lane.tokens[i];
        const Model& model = *models[lane.contexts[i]];
        if (model.frequency[token] == 0) {
            rans_bits9(state, emitted, token);
            rans_symbol(state, emitted, model, kEscape);
        } else {
            rans_symbol(state, emitted, model, token);
        }
    }
    Bytes coded;
    coded.reserve(emitted.size() + 4);
    for (uint32_t shift = 0; shift < 32; shift += 8)
        coded.push_back(static_cast<uint8_t>(state >> shift));
    coded.insert(coded.end(), emitted.rbegin(), emitted.rend());
    require(coded.size() <= uint64_t{4} + uint64_t{4} * count,
            "v2 entropy coded chunk exceeds byte bound");
    return coded;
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
    uint32_t state = 0;
    const uint8_t* cursor = nullptr;
    const uint8_t* end = nullptr;
    uint32_t position = 0;
    ContextState context;
    uint64_t run = 0;
    uint64_t run_weight = 1;
    std::array<uint8_t, 256> mtf;
    Histories history{};
    std::array<Model, 32> local_models;
    std::array<const Model*, 32> models{};
    bool active = false;
};

void start_chunk(LaneDecoder& lane, const Bytes& payload) {
    const ChunkSpec& chunk = lane.spec->chunks[lane.chunk];
    lane.cursor = payload.data() + chunk.offset;
    lane.end = lane.cursor + chunk.bytes;
    lane.state = 0;
    for (uint32_t shift = 0; shift < 32; shift += 8)
        lane.state |= uint32_t{*lane.cursor++} << shift;
    require(lane.state >= kRansL && lane.state < kStateLimit, "invalid initial v2 entropy state");
    lane.tokens_remaining = chunk.tokens;
}

void renormalize(LaneDecoder& lane) {
    while (lane.state < kRansL) {
        require(lane.cursor != lane.end, "v2 entropy renormalization exceeds chunk");
        lane.state = (lane.state << 8) | *lane.cursor++;
    }
}

uint32_t decode_symbol(LaneDecoder& lane, const Model& model) {
    const uint32_t slot = lane.state & (kScale - 1);
    std::size_t index = model.hint[slot >> 8];
    require(index < model.active.size(), "v2 compact CDF initial interval invalid");
    // The hint is the first interval with end > bucket*256, hence its start
    // <= slot. Advancing maintains start <= slot; the final end is 65536 >
    // every possible slot, so the search is bounded by the active intervals.
    while (slot >= model.active[index].end) {
        ++index;
        require(index < model.active.size(), "v2 compact CDF search exceeds intervals");
    }
    const Active& interval = model.active[index];
    const uint32_t start = interval.end - interval.frequency;
    lane.state = interval.frequency * (lane.state >> kScaleBits) + slot - start;
    renormalize(lane);
    return interval.symbol;
}

uint32_t decode_bits9(LaneDecoder& lane) {
    const uint32_t value = lane.state & 511;
    lane.state >>= 9;
    renormalize(lane);
    return value;
}

void flush_run(LaneDecoder& lane, Bytes& output) {
    require(lane.run <= lane.spec->length - lane.position, "v2 zero run exceeds lane");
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
                "v2 zero-run accumulator exceeds lane");
        lane.run += increment;
        lane.run_weight <<= 1;
        return;
    }
    require(token <= 256, "v2 literal outside MTF alphabet");
    flush_run(lane, output);
    require(lane.position < lane.spec->length, "v2 MTF literal exceeds lane");
    const uint32_t rank = token - 1;
    const uint8_t value = lane.mtf[rank];
    output[lane.spec->begin + lane.position++] = value;
    for (uint32_t j = rank; j != 0; --j) lane.mtf[j] = lane.mtf[j - 1];
    lane.mtf[0] = value;
}

void finish_chunk(LaneDecoder& lane, const Bytes& payload, Bytes& output,
                  const std::array<Model, 32>& global, EntropyV2Config config) {
    require(lane.state == kRansL && lane.cursor == lane.end,
            "v2 chunk final state or byte consumption differs");
    ++lane.chunk;
    if (lane.chunk == lane.spec->chunks.size()) {
        flush_run(lane, output);
        require(lane.position == lane.spec->length, "v2 entropy output length differs");
        lane.active = false;
        return;
    }
    for (uint32_t context = 0; context < config.contexts; ++context) {
        if (count_total(lane.history[context]) == 0) {
            lane.models[context] = &global[context];
        } else {
            adaptive_model(lane.local_models[context], lane.history[context],
                           global[context], config, true);
            lane.models[context] = &lane.local_models[context];
        }
        lane.history[context].fill(0);
    }
    start_chunk(lane, payload);
}

void put_header(Bytes& output, uint32_t mode, EntropyV2Config config,
                uint32_t n, uint32_t lanes) {
    output.insert(output.end(), kMagic.begin(), kMagic.end());
    put_var(output, mode);
    put_var(output, config.token_chunk);
    put_var(output, config.contexts);
    put_var(output, config.prior_tokens);
    put_var(output, n);
    put_var(output, lanes);
}

}  // namespace

bool entropy_v2_encode(const std::vector<uint8_t>& bwt, EntropyV2Config config,
                       std::vector<uint8_t>& payload, std::string& error) {
    error.clear();
    try {
        validate_config(config);
        require(bwt.size() < EntropyV2FormatBound, "v2 entropy input exceeds format bound");
        const uint32_t n = static_cast<uint32_t>(bwt.size());
        const uint32_t lanes = std::min(uint32_t{4}, n);
        Histories global_counts{};
        std::array<LaneTokens, 4> tokens;
        for (uint32_t lane = 0; lane < lanes; ++lane) {
            const uint32_t begin = boundary(lane, n, lanes);
            tokens[lane] = tokenize(bwt, begin, boundary(lane + 1, n, lanes) - begin,
                                    config.contexts, global_counts);
        }
        std::array<Model, 32> global;
        for (uint32_t context = 0; context < config.contexts; ++context)
            global_model(global[context], global_counts[context], false);
        Bytes encoded;
        encoded.reserve(bwt.size() + 65536);
        put_header(encoded, 1, config, n, lanes);
        for (uint32_t context = 0; context < config.contexts; ++context)
            put_model(encoded, global[context]);
        for (uint32_t lane = 0; lane < lanes; ++lane) {
            const LaneTokens& tokenized = tokens[lane];
            const uint32_t count = static_cast<uint32_t>(tokenized.tokens.size());
            const uint32_t chunks = (count + config.token_chunk - 1) / config.token_chunk;
            put_var(encoded, tokenized.length);
            put_var(encoded, count);
            put_var(encoded, chunks);
            Histories previous{};
            std::array<Model, 32> local;
            for (uint32_t chunk = 0, begin = 0; chunk < chunks; ++chunk) {
                std::array<const Model*, 32> models{};
                for (uint32_t context = 0; context < config.contexts; ++context) {
                    if (chunk == 0 || count_total(previous[context]) == 0) {
                        models[context] = &global[context];
                    } else {
                        adaptive_model(local[context], previous[context], global[context], config, false);
                        models[context] = &local[context];
                    }
                    previous[context].fill(0);
                }
                const uint32_t chunk_tokens = std::min(config.token_chunk, count - begin);
                Bytes coded = encode_chunk(tokenized, begin, chunk_tokens, models);
                put_var(encoded, chunk_tokens);
                put_var(encoded, static_cast<uint32_t>(coded.size()));
                encoded.insert(encoded.end(), coded.begin(), coded.end());
                for (uint32_t i = begin; i < begin + chunk_tokens; ++i)
                    ++previous[tokenized.contexts[i]][tokenized.tokens[i]];
                begin += chunk_tokens;
            }
        }
        Bytes raw;
        raw.reserve(bwt.size() + 32);
        put_header(raw, 0, config, n, lanes);
        raw.insert(raw.end(), bwt.begin(), bwt.end());
        if (raw.size() <= encoded.size()) payload.swap(raw);
        else payload.swap(encoded);
        return true;
    } catch (const Invalid& invalid) {
        error = invalid.what();
    } catch (const std::bad_alloc&) {
        error = "allocation failed during v2 entropy encoding";
    } catch (const std::length_error&) {
        error = "allocation length invalid during v2 entropy encoding";
    }
    return false;
}

bool entropy_v2_decode(const std::vector<uint8_t>& payload, uint32_t expected_n,
                       std::vector<uint8_t>& output, std::string& error) {
    error.clear();
    try {
        require(std::addressof(payload) != std::addressof(output), "v2 input/output vectors alias");
        require(expected_n < EntropyV2FormatBound, "expected v2 entropy length exceeds bound");
        const uint64_t maximum_payload = uint64_t{4} * expected_n + 65536 +
            uint64_t{64} * ((uint64_t{expected_n} + 16383) / 16384 + 4);
        require(payload.size() <= maximum_payload, "v2 entropy payload exceeds conservative bound");
        Reader reader(payload);
        for (uint8_t byte : kMagic)
            require(reader.byte() == byte, "v2 entropy magic/version differs");
        const uint32_t mode = reader.var(1);
        EntropyV2Config config;
        config.token_chunk = reader.var(65536);
        config.contexts = reader.var(32);
        config.prior_tokens = reader.var(64);
        validate_config(config);
        const uint32_t n = reader.var(EntropyV2FormatBound - 1);
        require(n == expected_n, "v2 entropy wire and expected length differ");
        const uint32_t lanes = reader.var(4);
        require(lanes == std::min(uint32_t{4}, n), "v2 entropy lane count differs");
        if (mode == 0) {
            const std::size_t begin = reader.take(n);
            require(reader.finished(), "trailing bytes after v2 RAW payload");
            output.resize(n);
            if (n != 0) std::copy_n(payload.data() + begin, n, output.data());
            return true;
        }
        std::array<Model, 32> global;
        for (uint32_t context = 0; context < config.contexts; ++context)
            read_model(reader, global[context]);
        std::array<LaneSpec, 4> specifications;
        for (uint32_t lane = 0; lane < lanes; ++lane) {
            LaneSpec& spec = specifications[lane];
            spec.begin = boundary(lane, n, lanes);
            spec.length = reader.var(n);
            require(spec.length == boundary(lane + 1, n, lanes) - spec.begin,
                    "v2 lane length differs from balanced layout");
            spec.tokens = reader.var(spec.length);
            require(spec.tokens != 0, "nonempty v2 lane has no tokens");
            const uint32_t count = (spec.tokens + config.token_chunk - 1) / config.token_chunk;
            const uint32_t chunks = reader.var(count);
            require(chunks == count, "v2 chunk count differs from token count");
            spec.chunks.reserve(chunks);
            uint32_t remaining = spec.tokens;
            for (uint32_t i = 0; i < chunks; ++i) {
                ChunkSpec chunk;
                chunk.tokens = reader.var(config.token_chunk);
                require(chunk.tokens == std::min(config.token_chunk, remaining),
                        "v2 chunk token count differs from fixed chunking");
                chunk.bytes = reader.var(4 + 4 * chunk.tokens);
                require(chunk.bytes >= 4, "v2 chunk lacks flush state");
                chunk.offset = reader.take(chunk.bytes);
                spec.chunks.push_back(chunk);
                remaining -= chunk.tokens;
            }
            require(remaining == 0, "v2 lane token total differs");
        }
        require(reader.finished(), "trailing bytes after v2 entropy lanes");
        output.resize(n);
        if (n == 0) return true;
        for (uint32_t context = 0; context < config.contexts; ++context)
            finish_model(global[context], true);
        std::array<LaneDecoder, 4> decoders;
        for (uint32_t i = 0; i < lanes; ++i) {
            LaneDecoder& lane = decoders[i];
            lane.spec = &specifications[i];
            lane.active = true;
            for (uint32_t c = 0; c < 256; ++c) lane.mtf[c] = static_cast<uint8_t>(c);
            for (uint32_t context = 0; context < config.contexts; ++context)
                lane.models[context] = &global[context];
            start_chunk(lane, payload);
        }
        uint32_t active = lanes;
        while (active != 0) {
            for (uint32_t i = 0; i < lanes; ++i) {
                LaneDecoder& lane = decoders[i];
                if (!lane.active) continue;
                const uint32_t context = context_id(lane.context, config.contexts);
                const Model& model = *lane.models[context];
                uint32_t token = decode_symbol(lane, model);
                if (token == kEscape) {
                    token = decode_bits9(lane);
                    require(token < kEscape && model.frequency[token] == 0,
                            "invalid or noncanonical v2 escape literal");
                }
                require(token < kEscape, "v2 token exceeds MTF/RLE alphabet");
                ++lane.history[context][token];
                consume_token(lane, token, output);
                advance_context(lane.context, token, config.contexts);
                require(lane.tokens_remaining != 0, "v2 token counter underflow");
                --lane.tokens_remaining;
                if (lane.tokens_remaining == 0) {
                    finish_chunk(lane, payload, output, global, config);
                    if (!lane.active) --active;
                }
            }
        }
        return true;
    } catch (const Invalid& invalid) {
        error = invalid.what();
    } catch (const std::bad_alloc&) {
        error = "allocation failed during v2 entropy decoding";
    } catch (const std::length_error&) {
        error = "allocation length invalid during v2 entropy decoding";
    }
    return false;
}

}  // namespace crown2
