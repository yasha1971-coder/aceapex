// Registered H2.3 S0 bytes/method probe. No clocks, counters or timing CLI.
#include "baseline_archive.hpp"
#include "library_bwt.hpp"
#include "preprocess.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using Bytes = std::vector<std::uint8_t>;

namespace {

constexpr std::uint32_t Bound = std::uint32_t{1} << 28;
constexpr std::uint32_t SilesiaBytes = 211947520;
constexpr std::size_t SilesiaStored = 50266774;
constexpr std::array<const char*,7> Pieces{
    "d2_text_en","d2_text_src","d2_x86","d2_table_sdf",
    "d2_table_db","d2_image","d2_xml"};
constexpr std::array<crown2h23::Filter,3> Filters{
    crown2h23::Filter::Plain,crown2h23::Filter::E8E9,crown2h23::Filter::Dictionary};
constexpr std::array<const char*,3> FilterNames{"plain","e8e9","dict"};

void require(bool condition,const std::string& reason) {
    if (!condition) throw std::runtime_error(reason);
}

Bytes read_file(const fs::path& path) {
    require(fs::is_regular_file(path) && !fs::is_symlink(path),"input must be a regular nonsymlink file");
    const auto n = fs::file_size(path);
    require(n<Bound,"S0 input exceeds strict 2^28 bound");
    Bytes bytes(static_cast<std::size_t>(n));
    std::ifstream stream(path,std::ios::binary);
    require(bool(stream),"open S0 input");
    if (!bytes.empty()) stream.read(reinterpret_cast<char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
    require(bool(stream),"short S0 input read");
    return bytes;
}

void write_file(const fs::path& path,const Bytes& bytes) {
    require(!fs::exists(path),"refuse overwrite of S0 artifact");
    std::ofstream stream(path,std::ios::binary);
    require(bool(stream),"open S0 output");
    if (!bytes.empty()) stream.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
    require(bool(stream),"write S0 output");
}

std::uint32_t sampling(std::uint32_t n,std::uint32_t target) {
    require(target>=1 && target<=256,"invalid S0 sampling target");
    const auto distance = (n+target-1)/target;
    std::uint32_t r=2;
    while (r<distance) r<<=1;
    return r;
}

bool same_image(const crown2::LibraryBwtImage& a,const crown2::LibraryBwtImage& b) {
    return a.n==b.n && a.r==b.r && a.bwt==b.bwt && a.indexes==b.indexes;
}

void bwt_case(const Bytes& original,std::uint32_t target) {
    std::string error;
    const auto r = sampling(static_cast<std::uint32_t>(original.size()),target);
    crown2::LibraryBwtImage image,again;
    require(crown2::library_bwt_encode(original,r,image,error),"libsais forward: "+error);
    require(crown2::library_bwt_encode(original,r,again,error) && same_image(image,again),
            "nondeterministic libsais auxiliary representation");
    Bytes restored=image.bwt;
    require(crown2::library_bwt_decode_inplace(image,restored,error) && restored==original,
            "libsais inverse roundtrip: "+error);
    auto invalid=image;
    invalid.r=1;
    restored=image.bwt;
    require(!crown2::library_bwt_decode_inplace(invalid,restored,error),"invalid libsais rate accepted");
    restored=image.bwt;
    restored.push_back(0);
    require(!crown2::library_bwt_decode_inplace(image,restored,error),"wrong libsais working length accepted");
    if (!image.indexes.empty()) {
        invalid=image;
        invalid.indexes[0]=static_cast<std::int32_t>(image.n)+1;
        restored=image.bwt;
        require(!crown2::library_bwt_decode_inplace(invalid,restored,error),"out-of-range libsais index accepted");
        invalid=image;
        invalid.indexes.pop_back();
        restored=image.bwt;
        require(!crown2::library_bwt_decode_inplace(invalid,restored,error),"wrong libsais index count accepted");
    }
    if (image.indexes.size()>1) {
        invalid=image;
        invalid.indexes[1]=invalid.indexes[0];
        restored=image.bwt;
        require(!crown2::library_bwt_decode_inplace(invalid,restored,error),"duplicate libsais indexes accepted");
    }
}

void baseline_negative_controls(const Bytes& packet,std::uint32_t n) {
    std::string error;
    Bytes restored;
    require(packet.size()>=28,"missing full bsc header in method control");
    for (std::size_t offset : std::array<std::size_t,4>{0,12,packet.size()/2,packet.size()-1}) {
        auto bad=packet;
        bad[offset]^=0x80;
        require(!crown2::baseline_archive_decode(bad,n,restored,error),"corrupted full bsc archive accepted");
    }
    auto bad=packet;
    bad.pop_back();
    require(!crown2::baseline_archive_decode(bad,n,restored,error),"truncated full bsc archive accepted");
    bad=packet;
    bad.push_back(0);
    require(!crown2::baseline_archive_decode(bad,n,restored,error),"trailing full bsc bytes accepted");
    require(!crown2::baseline_archive_decode(packet,n+1,restored,error),"wrong full bsc expected output accepted");
    require(!crown2::baseline_archive_decode(packet,Bound,restored,error),"oversized full bsc output accepted");
    bad=packet;
    require(!crown2::baseline_archive_decode(bad,n,bad,error),"aliased full bsc packet/output accepted");
}

Bytes baseline_packet(const Bytes& original,bool check_negative) {
    std::string error;
    Bytes packet,again,restored;
    const bool encoded=crown2::baseline_archive_encode(original,packet,error);
    require(encoded,"strict full bsc 0e0 encode: "+error);
    const bool encoded_again=crown2::baseline_archive_encode(original,again,error);
    require(encoded_again && packet==again,
            "nondeterministic strict full bsc 0e0 archive");
    const bool decoded=crown2::baseline_archive_decode(packet,static_cast<std::uint32_t>(original.size()),restored,error);
    require(decoded && restored==original,"strict full bsc 0e0 roundtrip: "+error);
    if (check_negative) baseline_negative_controls(packet,static_cast<std::uint32_t>(original.size()));
    return packet;
}

std::vector<Bytes> method_inputs() {
    std::vector<Bytes> cases{{},{0},{255},{0,1},Bytes(4096,65)};
    Bytes alphabet(4096);
    for (std::size_t i=0;i<alphabet.size();++i) alphabet[i]=static_cast<std::uint8_t>(i);
    cases.push_back(std::move(alphabet));
    Bytes periodic(8193);
    for (std::size_t i=0;i<periodic.size();++i) periodic[i]=static_cast<std::uint8_t>("ABC"[i%3]);
    cases.push_back(std::move(periodic));
    std::uint32_t seed=0xc2031129u;
    for (std::size_t n : {3u,31u,257u,4099u,65537u,1048576u}) {
        Bytes input(n);
        for (auto& c:input) {seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;c=static_cast<std::uint8_t>(seed);}
        cases.push_back(std::move(input));
    }
    return cases;
}

int selftest() {
    std::string preprocess_error;
    const bool preprocess_known=crown2h23::preprocess_selftest(preprocess_error);
    require(preprocess_known,"preprocessor known/negative controls: "+preprocess_error);
    const auto cases=method_inputs();
    require(cases.size()==13,"wrong fixed S0 fixture count");
    unsigned bwt_cases=0,filter_cases=0,filter_roundtrips=0,dictionary_skips=0;
    std::string error;
    for (const auto& input:cases) {
        for (auto target : {1u,8u,256u}) {bwt_case(input,target);++bwt_cases;}
        for (const auto filter:Filters) {
            Bytes transformed,again,restored;
            ++filter_cases;
            const bool applicable=crown2h23::transform(input,filter,transformed,error);
            if (!applicable) {
                require(filter==crown2h23::Filter::Dictionary && error.empty(),
                        "non-dictionary or malformed method transform failed: "+error);
                ++dictionary_skips;
                continue;
            }
            require(crown2h23::transform(input,filter,again,error) && transformed==again,
                    "nondeterministic method preprocessor");
            require(crown2h23::untransform(transformed,filter,static_cast<std::uint32_t>(input.size()),restored,error)
                    && restored==input,"preprocessor method roundtrip: "+error);
            require(!crown2h23::untransform(transformed,filter,static_cast<std::uint32_t>(input.size())+1,restored,error),
                    "preprocessor accepted wrong expected output length");
            require(!crown2h23::untransform(transformed,filter,crown2h23::PreprocessBound,restored,error),
                    "preprocessor accepted oversized expected output length");
            ++filter_roundtrips;
        }
    }
    const Bytes banana{'b','a','n','a','n','a'};
    crown2::LibraryBwtImage known;
    require(crown2::library_bwt_encode(banana,8,known,error) &&
            known.bwt==Bytes({'a','n','n','b','a','a'}) && known.indexes==std::vector<std::int32_t>({4}),
            "libsais banana known answer differs");
    bwt_case(banana,1);++bwt_cases;
    const Bytes baseline1(4096,65);
    Bytes baseline2(8193);
    for (std::size_t i=0;i<baseline2.size();++i) baseline2[i]=static_cast<std::uint8_t>("ABC"[i%3]);
    Bytes baseline3(65536);
    const std::string sentence="dictionary transform compression repeated records words words words ";
    for (std::size_t i=0;i<baseline3.size();++i) baseline3[i]=static_cast<std::uint8_t>(sentence[i%sentence.size()]);
    (void)baseline_packet(baseline1,true);
    (void)baseline_packet(baseline2,true);
    (void)baseline_packet(baseline3,true);
    Bytes control_input(31),stored,restored;
    for (std::size_t i=0;i<control_input.size();++i) control_input[i]=static_cast<std::uint8_t>(i);
    require(crown2::baseline_archive_store_control(control_input,stored,error) &&
            stored.size()==control_input.size()+28 &&
            crown2::baseline_archive_decode(stored,static_cast<std::uint32_t>(control_input.size()),restored,error)
            && restored==control_input,"explicit full bsc store method control: "+error);
    baseline_negative_controls(stored,static_cast<std::uint32_t>(control_input.size()));
    std::cout<<"{\"event\":\"h23_s0_selftest_pass\",\"bwt_cases\":"<<bwt_cases
             <<",\"filter_cases\":"<<filter_cases<<",\"filter_roundtrips\":"<<filter_roundtrips
             <<",\"dictionary_skips\":"<<dictionary_skips
             <<",\"baseline_cases\":3,\"store_controls\":1,\"negative_controls\":true,\"bwt_known_answer\":true,\"preprocess_selftest\":true}\n";
    return 0;
}

int prepare(const fs::path& inputs,const fs::path& output) {
    require(!fs::exists(output),"fresh S0 output directory required");
    fs::create_directories(output);
    for (const auto* name:Pieces) {
        const auto original=read_file(inputs/name);
        require(original.size()==4194304 || original.size()==8388608,"unexpected DEV-2 piece size");
        const auto dir=output/name;
        fs::create_directory(dir);
        std::string error;
        const auto packet=baseline_packet(original,false);
        Bytes restored;
        require(crown2::baseline_archive_decode(packet,static_cast<std::uint32_t>(original.size()),restored,error)
                && restored==original,"saved full bsc DEV-2 restoration: "+error);
        write_file(dir/"bsc.packet",packet);
        write_file(dir/"bsc.restored.bin",restored);
        std::cout<<"{\"event\":\"h23_s0_piece_prepared\",\"piece\":\""<<name
                 <<"\",\"bytes\":"<<original.size()<<",\"bsc_bytes\":"<<packet.size()<<",\"filters\":[";
        for (std::size_t f=0;f<Filters.size();++f) {
            if (f) std::cout<<',';
            Bytes transformed,again;
            const bool applicable=crown2h23::transform(original,Filters[f],transformed,error);
            std::cout<<"{\"filter\":\""<<FilterNames[f]<<"\",\"applicable\":"<<(applicable?"true":"false");
            if (!applicable) {
                require(Filters[f]==crown2h23::Filter::Dictionary && error.empty(),
                        "DEV-2 preprocessor failure: "+error);
                const auto path=dir/(std::string(FilterNames[f])+".skipped.json");
                require(!fs::exists(path),"refuse overwrite of skipped transform receipt");
                std::ofstream stream(path);
                stream<<"{\"applicable\":false,\"reason\":\"dictionary inapplicable\"}\n";
                require(bool(stream),"write skipped transform receipt");
            } else {
                require(transformed.size()<crown2h23::PreprocessBound,"transformed DEV-2 block exceeds format bound");
                require(crown2h23::transform(original,Filters[f],again,error) && transformed==again,
                        "nondeterministic DEV-2 transform");
                require(crown2h23::untransform(transformed,Filters[f],static_cast<std::uint32_t>(original.size()),restored,error)
                        && restored==original,"DEV-2 preprocessing roundtrip: "+error);
                write_file(dir/(std::string(FilterNames[f])+".transformed.bin"),transformed);
                write_file(dir/(std::string(FilterNames[f])+".restored.bin"),restored);
                std::cout<<",\"transformed_bytes\":"<<transformed.size()<<",\"roundtrip\":true";
            }
            std::cout<<'}';
        }
        std::cout<<"],\"roundtrip\":true}\n"<<std::flush;
    }
    const auto original=read_file(inputs/"reference_silesia");
    require(original.size()==SilesiaBytes,"wrong reference-only Silesia byte length");
    const auto packet=baseline_packet(original,false);
    require(packet.size()==SilesiaStored,"reference-only full bsc Silesia bytes differ from 50,266,774");
    std::string error;
    Bytes restored;
    require(crown2::baseline_archive_decode(packet,SilesiaBytes,restored,error) && restored==original,
            "reference-only full bsc Silesia roundtrip: "+error);
    const auto dir=output/"reference_silesia";
    fs::create_directory(dir);
    write_file(dir/"bsc.packet",packet);
    write_file(dir/"bsc.restored.bin",restored);
    std::cout<<"{\"event\":\"h23_s0_reference_silesia_pass\",\"bytes\":"<<SilesiaBytes
             <<",\"bsc_bytes\":"<<packet.size()<<",\"roundtrip\":true,\"candidate_evaluated\":false}\n";
    return 0;
}

} // namespace

int main(int argc,char** argv) {
    try {
        if (argc==2 && std::string(argv[1])=="selftest") return selftest();
        if (argc==4 && std::string(argv[1])=="prepare") return prepare(argv[2],argv[3]);
        throw std::runtime_error("usage: h23_s0_probe selftest | prepare INPUTS FRESH_OUTPUT");
    } catch (const std::exception& error) {
        std::cerr<<"h23_s0_probe: "<<error.what()<<'\n';
        return 1;
    }
}
