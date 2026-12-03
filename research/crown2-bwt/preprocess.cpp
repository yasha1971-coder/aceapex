// MIT adaptation of xqbpb/fast/evolve_fast.cpp; see LICENSE_XQBPB and
// PREPROCESS_SOURCES.md. Transform semantics are retained; parsing is bounded.
#include "preprocess.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <map>
#include <new>
#include <set>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace crown2h23 {
using std::size_t;
namespace {

class Invalid : public std::runtime_error {
public:
    explicit Invalid(const char* text) : std::runtime_error(text) {}
};

void require(bool condition, const char* text) {
    if (!condition) throw Invalid(text);
}

void capacity(const Bytes& output, size_t count) {
    require(output.size() < PreprocessBound &&
            count <= size_t{PreprocessBound - 1} - output.size(),
            "preprocess output exceeds format bound");
}

void put(Bytes& output, uint8_t value) {
    capacity(output, 1);
    output.push_back(value);
}

void append(Bytes& output, const Bytes& input, size_t start, size_t count) {
    require(start <= input.size() && count <= input.size() - start,
            "preprocess internal input range invalid");
    capacity(output, count);
    if (count != 0)
        output.insert(output.end(), input.begin() + start, input.begin() + start + count);
}

void put_word(Bytes& output, const std::string& word) {
    capacity(output, word.size() + 1);
    output.insert(output.end(), word.begin(), word.end());
    output.push_back('\n');
}

void put_var(Bytes& output, uint32_t value) {
    while (value >= 128) {
        put(output, static_cast<uint8_t>(value | 128));
        value >>= 7;
    }
    put(output, static_cast<uint8_t>(value));
}

bool is_letter(uint8_t c) {
    return static_cast<uint8_t>((c | 32) - 'a') < 26;
}

template<class Function>
void for_runs(const Bytes& input, Function function) {
    for (size_t i = 0; i < input.size();) {
        if (!is_letter(input[i])) { ++i; continue; }
        size_t j = i;
        while (j < input.size() && is_letter(input[j])) ++j;
        function(i, j - i);
        i = j;
    }
}

std::map<std::string, uint32_t> count_words(const Bytes& input) {
    std::map<std::string, uint32_t> counts;
    for_runs(input, [&](size_t start, size_t count) {
        if (count >= 2 && count <= 32)
            ++counts[std::string(reinterpret_cast<const char*>(input.data() + start), count)];
    });
    return counts;
}

// Exact pinned transform: opcode position i (not i+5), signed25-bit wrap,
// and a five-byte skip even when the displacement is outside that range.
void e8e9(Bytes& data, bool forward) {
    for (size_t i = 0; i + 5 <= data.size();) {
        if ((data[i] & 0xfe) != 0xe8) { ++i; continue; }
        uint32_t value = uint32_t{data[i + 1]} | uint32_t{data[i + 2]} << 8 |
                         uint32_t{data[i + 3]} << 16 | uint32_t{data[i + 4]} << 24;
        const uint32_t top = value >> 24;
        if (top == 0 || top == 0xff) {
            value = (forward ? value + static_cast<uint32_t>(i) :
                               value - static_cast<uint32_t>(i)) & 0x1ffffffu;
            if ((value & 0x1000000u) != 0) value |= 0xfe000000u;
            for (uint32_t j = 0; j < 4; ++j)
                data[i + 1 + j] = static_cast<uint8_t>(value >> (8 * j));
        }
        i += 5;
    }
}

bool absent_encode(const Bytes& input, Bytes& output) {
    std::array<bool, 256> seen{};
    for (uint8_t value : input) seen[value] = true;
    Bytes unused;
    for (uint32_t value = 0; value < 256; ++value)
        if (!seen[value]) unused.push_back(static_cast<uint8_t>(value));
    if (unused.size() < 2) return false;
    const size_t two_leads = std::max<size_t>(1, unused.size() / 4);
    const size_t one_cap = unused.size() - two_leads;
    const size_t two_cap = two_leads * 256;
    const auto counts = count_words(input);
    using Rank = std::pair<int64_t, std::string>;
    std::vector<Rank> first, second;
    for (const auto& entry : counts)
        if (entry.second >= 4)
            first.emplace_back(-(int64_t{entry.second} * static_cast<int64_t>(entry.first.size() - 1)), entry.first);
    std::sort(first.begin(), first.end());
    std::vector<std::string> one, two;
    std::set<std::string> used;
    for (const auto& entry : first) {
        if (one.size() >= one_cap) break;
        one.push_back(entry.second);
        used.insert(entry.second);
    }
    for (const auto& entry : counts)
        if (entry.second >= 4 && entry.first.size() >= 3 && used.count(entry.first) == 0)
            second.emplace_back(-(int64_t{entry.second} * static_cast<int64_t>(entry.first.size() - 2)), entry.first);
    std::sort(second.begin(), second.end());
    for (const auto& entry : second) {
        if (two.size() >= two_cap) break;
        two.push_back(entry.second);
    }
    std::unordered_map<std::string, std::pair<uint8_t, int32_t>> codes;
    for (size_t k = 0; k < one.size(); ++k) codes[one[k]] = {unused[k], -1};
    for (size_t k = 0; k < two.size(); ++k)
        codes[two[k]] = {unused[one_cap + k / 256], static_cast<int32_t>(k % 256)};
    output.assign(32, 0);
    for (uint8_t value : unused) output[value >> 3] |= uint8_t(1u << (value & 7));
    put(output, static_cast<uint8_t>(two_leads));
    put_var(output, static_cast<uint32_t>(one.size()));
    put_var(output, static_cast<uint32_t>(two.size()));
    for (const auto& word : one) put_word(output, word);
    for (const auto& word : two) put_word(output, word);
    size_t last = 0;
    for_runs(input, [&](size_t start, size_t count) {
        append(output, input, last, start - last);
        last = start + count;
        const auto found = count >= 2 && count <= 32 ?
            codes.find(std::string(reinterpret_cast<const char*>(input.data() + start), count)) : codes.end();
        if (found == codes.end()) append(output, input, start, count);
        else {
            put(output, found->second.first);
            if (found->second.second >= 0) put(output, static_cast<uint8_t>(found->second.second));
        }
    });
    append(output, input, last, input.size() - last);
    return true;
}

bool escape_encode(const Bytes& input, Bytes& output) {
    std::array<uint32_t, 256> frequency{};
    for (uint8_t value : input) ++frequency[value];
    uint32_t escape = 0;
    for (uint32_t value = 1; value < 256; ++value)
        if (frequency[value] < frequency[escape]) escape = value;
    constexpr size_t Cap = 8160;  // min(DX_DMAX8192, mixed-scheme capacity).
    constexpr size_t OneCap = 224;
    const auto counts = count_words(input);
    using Rank = std::pair<int64_t, std::string>;
    std::vector<Rank> first, second;
    for (const auto& entry : counts) if (entry.second >= 16) {
        const int64_t length = static_cast<int64_t>(entry.first.size());
        if (length > 2) first.emplace_back(-int64_t{entry.second} * (length - 2), entry.first);
        if (length > 3) second.emplace_back(-int64_t{entry.second} * (length - 3), entry.first);
    }
    std::sort(first.begin(), first.end());
    std::sort(second.begin(), second.end());
    std::vector<std::string> words;
    std::set<std::string> used;
    for (const auto& entry : first) {
        if (words.size() >= OneCap) break;
        words.push_back(entry.second);
        used.insert(entry.second);
    }
    for (const auto& entry : second) {
        if (words.size() >= Cap) break;
        if (used.count(entry.second) == 0) words.push_back(entry.second);
    }
    if (words.empty()) return false;
    std::unordered_map<std::string, size_t> codes;
    for (size_t k = 0; k < words.size(); ++k) codes[words[k]] = k;
    output.clear();
    put(output, 3);
    put(output, static_cast<uint8_t>(escape));
    put_var(output, static_cast<uint32_t>(words.size()));
    for (const auto& word : words) put_word(output, word);
    auto literal = [&](uint8_t value) {
        put(output, value);
        if (value == escape) put(output, 255);
    };
    auto code = [&](size_t index) {
        put(output, static_cast<uint8_t>(escape));
        if (index < OneCap) put(output, static_cast<uint8_t>(index));
        else {
            put(output, static_cast<uint8_t>(OneCap + (index - OneCap) / 256));
            put(output, static_cast<uint8_t>((index - OneCap) % 256));
        }
    };
    size_t last = 0;
    for_runs(input, [&](size_t start, size_t count) {
        for (size_t i = last; i < start; ++i) literal(input[i]);
        last = start + count;
        const auto found = count >= 2 && count <= 32 ?
            codes.find(std::string(reinterpret_cast<const char*>(input.data() + start), count)) : codes.end();
        if (found == codes.end()) {
            for (size_t i = start; i < start + count; ++i) literal(input[i]);
        } else code(found->second);
    });
    for (size_t i = last; i < input.size(); ++i) literal(input[i]);
    return true;
}

class Reader {
    const Bytes& data;
    size_t position = 0;
public:
    explicit Reader(const Bytes& input) : data(input) {}
    size_t remaining() const { return data.size() - position; }
    bool finished() const { return position == data.size(); }
    uint8_t byte() {
        require(position < data.size(), "truncated dictionary payload");
        return data[position++];
    }
    uint32_t var(uint32_t cap) {
        uint32_t value = 0;
        for (uint32_t i = 0; i < 5; ++i) {
            const uint32_t part = byte();
            require(i != 4 || part < 16, "dictionary varint exceeds uint32");
            value |= (part & 127) << (7 * i);
            if (part < 128) {
                require(i == 0 || part != 0, "noncanonical dictionary varint");
                require(value <= cap, "dictionary varint exceeds field bound");
                return value;
            }
        }
        throw Invalid("unterminated dictionary varint");
    }
    std::string word(size_t minimum) {
        std::string result;
        for (;;) {
            const uint8_t value = byte();
            if (value == '\n') break;
            require(is_letter(value) && result.size() < 32, "invalid dictionary word");
            result.push_back(static_cast<char>(value));
        }
        require(result.size() >= minimum, "dictionary word is too short");
        return result;
    }
};

void decoded_byte(Bytes& output, uint32_t expected_n, uint8_t value) {
    require(output.size() < expected_n, "dictionary expansion exceeds expected output");
    output.push_back(value);
}

void decoded_word(Bytes& output, uint32_t expected_n, const std::string& word) {
    require(output.size() <= expected_n && word.size() <= expected_n - output.size(),
            "dictionary word exceeds expected output");
    output.insert(output.end(), word.begin(), word.end());
}

void prepare_output(Reader& reader, uint32_t expected_n, Bytes& output) {
    require(uint64_t{expected_n} <= uint64_t{reader.remaining()} * 32,
            "dictionary expected output exceeds remaining-byte expansion bound");
    output.clear();
    output.reserve(expected_n);
}

void absent_decode(Reader& reader, uint32_t expected_n, Bytes& output) {
    std::array<uint8_t, 32> bitmap;
    for (auto& byte : bitmap) byte = reader.byte();
    Bytes unused;
    for (uint32_t value = 0; value < 256; ++value)
        if (((bitmap[value >> 3] >> (value & 7)) & 1) != 0)
            unused.push_back(static_cast<uint8_t>(value));
    require(unused.size() >= 2, "absent-byte dictionary lacks code bytes");
    const uint32_t leads = reader.byte();
    require(leads == std::max<size_t>(1, unused.size() / 4),
            "noncanonical absent-byte dictionary lead count");
    const uint32_t one_cap = static_cast<uint32_t>(unused.size()) - leads;
    const uint32_t two_cap = leads * 256;
    const uint32_t one_count = reader.var(one_cap), two_count = reader.var(two_cap);
    require(uint64_t{one_count} + two_count <= reader.remaining() / 3,
            "dictionary word counts exceed header bytes");
    std::vector<std::string> one, two;
    std::set<std::string> unique;
    auto words = [&](uint32_t count, size_t minimum, std::vector<std::string>& output_words) {
        output_words.reserve(count);
        for (uint32_t i = 0; i < count; ++i) {
            auto word = reader.word(minimum);
            require(unique.insert(word).second, "duplicate dictionary word");
            for (uint8_t value : word)
                require(((bitmap[value >> 3] >> (value & 7)) & 1) == 0,
                        "dictionary code byte occurs in an original word");
            output_words.push_back(std::move(word));
        }
    };
    words(one_count, 2, one);
    words(two_count, 3, two);
    std::array<int32_t, 256> index;
    index.fill(-1);
    for (size_t k = 0; k < unused.size(); ++k) index[unused[k]] = static_cast<int32_t>(k);
    prepare_output(reader, expected_n, output);
    while (!reader.finished()) {
        const uint8_t value = reader.byte();
        const int32_t k = index[value];
        if (k < 0) decoded_byte(output, expected_n, value);
        else if (static_cast<uint32_t>(k) < one_cap) {
            require(static_cast<size_t>(k) < one.size(), "undefined one-byte dictionary code");
            decoded_word(output, expected_n, one[static_cast<size_t>(k)]);
        } else {
            const size_t j = (static_cast<size_t>(k) - one_cap) * 256 + reader.byte();
            require(j < two.size(), "undefined two-byte dictionary code");
            decoded_word(output, expected_n, two[j]);
        }
    }
    require(output.size() == expected_n, "dictionary output length differs");
}

void escape_decode(Reader& reader, uint32_t expected_n, Bytes& output) {
    require(reader.byte() == 3, "unsupported escape-dictionary scheme");
    const uint8_t escape = reader.byte();
    const uint32_t count = reader.var(8160);
    require(count != 0 && count <= reader.remaining() / 4,
            "escape dictionary count exceeds header bytes");
    std::vector<std::string> words;
    words.reserve(count);
    std::set<std::string> unique;
    for (uint32_t i = 0; i < count; ++i) {
        auto word = reader.word(i < 224 ? 3 : 4);
        require(unique.insert(word).second, "duplicate escape-dictionary word");
        words.push_back(std::move(word));
    }
    prepare_output(reader, expected_n, output);
    while (!reader.finished()) {
        const uint8_t value = reader.byte();
        if (value != escape) { decoded_byte(output, expected_n, value); continue; }
        const uint32_t first = reader.byte();
        if (first == 255) { decoded_byte(output, expected_n, escape); continue; }
        const uint32_t index = first < 224 ? first : 224 + (first - 224) * 256 + reader.byte();
        require(index < words.size(), "undefined escape-dictionary code");
        decoded_word(output, expected_n, words[index]);
    }
    require(output.size() == expected_n, "escape dictionary output length differs");
}

}  // namespace

bool transform(const Bytes& input, Filter filter, Bytes& output, std::string& error) {
    error.clear();
    try {
        require(&input != &output, "preprocess input/output vectors alias");
        require(input.size() < PreprocessBound, "preprocess input exceeds format bound");
        Bytes encoded;
        if (filter == Filter::Plain || filter == Filter::E8E9) {
            encoded = input;
            if (filter == Filter::E8E9) e8e9(encoded, true);
        } else if (filter == Filter::Dictionary) {
            Bytes payload;
            if (absent_encode(input, payload)) put(encoded, 0);
            else if (escape_encode(input, payload)) put(encoded, 1);
            else return false;
            append(encoded, payload, 0, payload.size());
        } else throw Invalid("unsupported preprocess filter");
        require(encoded.size() < PreprocessBound, "preprocess output exceeds format bound");
        output.swap(encoded);
        return true;
    } catch (const Invalid& invalid) { error = invalid.what(); }
      catch (const std::bad_alloc&) { error = "preprocess allocation failed"; }
      catch (const std::length_error&) { error = "preprocess allocation length invalid"; }
    return false;
}

bool untransform(const Bytes& input, Filter filter, uint32_t expected_n,
                 Bytes& output, std::string& error) {
    error.clear();
    try {
        require(&input != &output, "unpreprocess input/output vectors alias");
        require(input.size() < PreprocessBound && expected_n < PreprocessBound,
                "unpreprocess input/output exceeds format bound");
        if (filter == Filter::Plain || filter == Filter::E8E9) {
            require(input.size() == expected_n, "plain/E8E9 expected length differs");
            output.assign(input.begin(), input.end());
            if (filter == Filter::E8E9) e8e9(output, false);
        } else if (filter == Filter::Dictionary) {
            Reader reader(input);
            const uint8_t kind = reader.byte();
            if (kind == 0) absent_decode(reader, expected_n, output);
            else if (kind == 1) escape_decode(reader, expected_n, output);
            else throw Invalid("unsupported dictionary subtype");
            require(reader.finished(), "trailing dictionary bytes");
        } else throw Invalid("unsupported unpreprocess filter");
        return true;
    } catch (const Invalid& invalid) { error = invalid.what(); }
      catch (const std::bad_alloc&) { error = "unpreprocess allocation failed"; }
      catch (const std::length_error&) { error = "unpreprocess allocation length invalid"; }
    return false;
}

bool preprocess_selftest(std::string& error) {
    error.clear();
    try {
        std::string detail;
        Bytes coded, decoded;
        const std::array<std::pair<Bytes, Bytes>, 4> e8_answers{{
            {{0x90,0xe8,0,0,0,0,0x90}, {0x90,0xe8,1,0,0,0,0x90}},
            {{0x90,0xe9,0xff,0xff,0xff,0}, {0x90,0xe9,0,0,0,0xff}},
            {{0x90,0xe8,0,0,0,0xff}, {0x90,0xe8,1,0,0,0xff}},
            {{0xe8,0xe8,0,0,1,0x90}, {0xe8,0xe8,0,0,1,0x90}}
        }};
        for (const auto& answer : e8_answers) {
            require(transform(answer.first, Filter::E8E9, coded, detail) && coded == answer.second,
                    "E8E9 known forward answer differs");
            require(untransform(answer.second, Filter::E8E9,
                                static_cast<uint32_t>(answer.first.size()), decoded, detail) &&
                    decoded == answer.first, "E8E9 known inverse answer differs");
        }
        for (size_t n = 0; n < 5; ++n) {
            const Bytes truncated(n, 0xe8);
            require(transform(truncated, Filter::E8E9, coded, detail) && coded == truncated,
                    "E8E9 short input changed");
        }
        Bytes text;
        const std::string phrase = "alpha beta Gamma ";
        for (unsigned i = 0; i < 256; ++i) text.insert(text.end(), phrase.begin(), phrase.end());
        require(transform(text, Filter::Dictionary, coded, detail) && coded.size() < text.size() &&
                coded.front() == 0, "absent-byte dictionary positive control failed");
        const Bytes absent = coded;
        require(untransform(absent, Filter::Dictionary, static_cast<uint32_t>(text.size()), decoded, detail) &&
                decoded == text, "absent-byte dictionary roundtrip differs");
        require(transform(text, Filter::Dictionary, coded, detail) && coded == absent,
                "absent-byte dictionary is nondeterministic");
        Bytes alphabet;
        for (uint32_t value = 0; value < 256; ++value) alphabet.push_back(static_cast<uint8_t>(value));
        Bytes binary = alphabet;
        binary.insert(binary.end(), text.begin(), text.end());
        require(transform(binary, Filter::Dictionary, coded, detail) && coded.size() > 4 &&
                coded[0] == 1 && coded[1] == 3 && coded[2] == 0 && coded[3] == 3,
                "escape dictionary known header differs");
        const Bytes escaped = coded;
        require(untransform(escaped, Filter::Dictionary, static_cast<uint32_t>(binary.size()), decoded, detail) &&
                decoded == binary, "escape dictionary roundtrip differs");
        require(transform(binary, Filter::Dictionary, coded, detail) && coded == escaped,
                "escape dictionary is nondeterministic");
        coded.assign(1, 17);
        require(!transform(alphabet, Filter::Dictionary, coded, detail) && detail.empty() && coded == Bytes{17},
                "dictionary inapplicability is not distinct from error");
        const Bytes empty;
        require(transform(empty, Filter::Dictionary, coded, detail) && coded.size() == 36 &&
                untransform(coded, Filter::Dictionary, 0, decoded, detail) && decoded.empty(),
                "empty dictionary grammar differs");
        auto reject = [&](const Bytes& bytes, uint32_t n) {
            require(!untransform(bytes, Filter::Dictionary, n, decoded, detail) && !detail.empty(),
                    "malformed dictionary was accepted");
        };
        auto bad = absent;
        bad[0] = 2; reject(bad, static_cast<uint32_t>(text.size()));
        reject(Bytes{0}, static_cast<uint32_t>(text.size()));
        bad = absent;
        bad[33] = 0; reject(bad, static_cast<uint32_t>(text.size()));
        bad = absent;
        require(bad.size() > 36 && bad[34] < 128, "absent control header layout differs");
        bad[34] |= 128;
        bad.insert(bad.begin() + 35, 0); reject(bad, static_cast<uint32_t>(text.size()));
        bad = absent;
        bad[36] = '!'; reject(bad, static_cast<uint32_t>(text.size()));
        bad = absent;
        bad.pop_back(); reject(bad, static_cast<uint32_t>(text.size()));
        bad = absent;
        bad.push_back(0); reject(bad, static_cast<uint32_t>(text.size()));
        reject(absent, 0);
        bad = escaped;
        bad[1] = 2; reject(bad, static_cast<uint32_t>(binary.size()));
        bad = escaped;
        bad.back() = 0; reject(bad, static_cast<uint32_t>(binary.size()));
        reject(Bytes{1,3,0,2,'G','a','m','m','a','\n','G','a','m','m','a','\n'}, 1);
        Bytes aliased = text;
        require(!transform(aliased, Filter::Plain, aliased, detail) && !detail.empty() && aliased == text,
                "preprocess alias was accepted");
        require(!untransform(aliased, Filter::Plain, static_cast<uint32_t>(text.size()), aliased, detail) &&
                !detail.empty() && aliased == text, "unpreprocess alias was accepted");
        require(!transform(text, static_cast<Filter>(99), coded, detail) && !detail.empty(),
                "unknown preprocess filter was accepted");
        require(!untransform(text, Filter::Plain, static_cast<uint32_t>(text.size() - 1), decoded, detail) &&
                !detail.empty(), "wrong plain expected size was accepted");
        return true;
    } catch (const Invalid& invalid) { error = invalid.what(); }
      catch (const std::bad_alloc&) { error = "preprocess selftest allocation failed"; }
      catch (const std::length_error&) { error = "preprocess selftest allocation length invalid"; }
    return false;
}

}  // namespace crown2h23
