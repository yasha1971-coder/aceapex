// Independent future H2.2c harness. No timing is supported outside ace-core.
#include "entropy_v3.hpp"
#include "core.hpp"
#include "baseline_entropy.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
#include <nmmintrin.h>
#include <unistd.h>
#include <linux/perf_event.h>
#include <sys/ioctl.h>
#include <sys/syscall.h>

namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;

namespace {
constexpr std::array<uint8_t, 8> Magic{'C','2','E','3','P','0','0','1'};
constexpr uint64_t FileLimit = 64u * 1024u * 1024u;
constexpr uint32_t TokenChunk=65536;
constexpr std::array<uint32_t, 2> Groups{16,256};
constexpr std::array<uint32_t, 2> Shifts{5,7};

void require(bool condition, const std::string& reason) {
    if (!condition) throw std::runtime_error(reason);
}

Bytes read_file(const fs::path& path) {
    const auto size = fs::file_size(path);
    require(size <= FileLimit, "file exceeds research bound");
    Bytes bytes(static_cast<size_t>(size));
    std::ifstream stream(path, std::ios::binary);
    require(bool(stream), "open input");
    stream.read(reinterpret_cast<char*>(bytes.data()), bytes.size());
    require(bool(stream) || bytes.empty(), "short input");
    return bytes;
}

void write_file(const fs::path& path, const Bytes& bytes) {
    require(!fs::exists(path), "refuse overwrite: " + path.string());
    std::ofstream stream(path, std::ios::binary);
    require(bool(stream), "open output");
    stream.write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    require(bool(stream), "write output");
}

uint32_t crc_feed(uint32_t crc, const uint8_t* data, size_t size) {
    while (size >= 8) {
        uint64_t word;
        std::memcpy(&word, data, sizeof(word));
        crc = static_cast<uint32_t>(_mm_crc32_u64(crc, word));
        data += 8;
        size -= 8;
    }
    while (size--) crc = _mm_crc32_u8(crc, *data++);
    return crc;
}

uint32_t crc32c(const Bytes& bytes) {
    return ~crc_feed(~uint32_t(0), bytes.data(), bytes.size());
}

void put32(Bytes& bytes, uint32_t value) {
    for (unsigned i=0; i<4; ++i) bytes.push_back(static_cast<uint8_t>(value >> (8*i)));
}

uint32_t get32(const Bytes& bytes, size_t offset) {
    require(offset <= bytes.size() && bytes.size()-offset >= 4, "short field");
    uint32_t value=0;
    for (unsigned i=0; i<4; ++i) value |= uint32_t(bytes[offset+i]) << (8*i);
    return value;
}

void set32(Bytes& bytes, size_t offset, uint32_t value) {
    require(offset <= bytes.size() && bytes.size()-offset >= 4, "short field to set");
    for (unsigned i=0; i<4; ++i) bytes[offset+i] = static_cast<uint8_t>(value >> (8*i));
}

uint32_t frame_crc(const Bytes& bytes) {
    require(bytes.size() >= 32, "short entropy frame");
    auto crc = crc_feed(~uint32_t(0), bytes.data(), 28);
    return ~crc_feed(crc, bytes.data()+32, bytes.size()-32);
}

struct Packet {
    uint32_t kind=0, n=0, raw=0, original_crc=0;
    Bytes payload;
};

Bytes serialize(const Packet& packet) {
    require(packet.kind<=1 && packet.n<crown2::EntropyV3FormatBound && packet.raw<=1,
            "invalid entropy packet metadata");
    require(packet.kind==1 || packet.raw==0, "own RAW mode belongs inside payload");
    require(packet.payload.size() <= FileLimit-32, "entropy payload too large");
    Bytes bytes(Magic.begin(), Magic.end());
    put32(bytes, packet.kind); put32(bytes, packet.n); put32(bytes, packet.raw);
    put32(bytes, static_cast<uint32_t>(packet.payload.size()));
    put32(bytes, packet.original_crc); put32(bytes, 0);
    bytes.insert(bytes.end(), packet.payload.begin(), packet.payload.end());
    set32(bytes,28,frame_crc(bytes));
    return bytes;
}

bool parse(const Bytes& bytes, Packet& packet) {
    if (bytes.size()<32 || bytes.size()>FileLimit ||
        !std::equal(Magic.begin(),Magic.end(),bytes.begin())) return false;
    const uint32_t kind=get32(bytes,8), n=get32(bytes,12), raw=get32(bytes,16);
    const uint32_t size=get32(bytes,20);
    if (kind>1 || n>=crown2::EntropyV3FormatBound || raw>1 || (kind==0 && raw) ||
        bytes.size()-32 != size || frame_crc(bytes)!=get32(bytes,28)) return false;
    if (kind==1 && ((raw && size!=n) || (!raw && (n==0 || size==0 || size>=n)))) return false;
    Packet result;
    result.kind=kind; result.n=n; result.raw=raw; result.original_crc=get32(bytes,24);
    result.payload.assign(bytes.begin()+32,bytes.end());
    packet=std::move(result);
    return true;
}

Packet encode_own(const Bytes& input, crown2::EntropyV3Config config) {
    Packet packet;
    packet.n=static_cast<uint32_t>(input.size());
    packet.original_crc=crc32c(input);
    std::string error;
    require(crown2::entropy_v3_encode(input,config,packet.payload,error),"own entropy encode: "+error);
    return packet;
}

Packet encode_reference(const Bytes& input) {
    crown2::BaselineEntropy image;
    std::string error;
    require(crown2::baseline_entropy_encode(input,image,error),"QLFC encode: "+error);
    Packet packet;
    packet.kind=1; packet.n=image.n; packet.raw=image.raw;
    packet.payload=std::move(image.payload); packet.original_crc=crc32c(input);
    return packet;
}

struct DecodeImage {
    uint32_t kind=0,n=0,original_crc=0;
    Bytes own_payload;
    crown2::BaselineEntropy reference;
};

DecodeImage make_image(Packet packet) {
    DecodeImage image;
    image.kind=packet.kind; image.n=packet.n; image.original_crc=packet.original_crc;
    if (packet.kind==0) image.own_payload=std::move(packet.payload);
    else {
        image.reference.n=packet.n; image.reference.raw=packet.raw;
        image.reference.payload=std::move(packet.payload);
    }
    return image;
}

bool decode(const DecodeImage& image, Bytes& output, std::string& error) {
    return image.kind==0
        ? crown2::entropy_v3_decode(image.own_payload,image.n,output,error)
        : crown2::baseline_entropy_decode(image.reference,output,error);
}

bool checked_decode(const Bytes& bytes, Bytes& output) {
    Packet packet;
    if (!parse(bytes,packet)) return false;
    auto image=make_image(std::move(packet));
    std::string error;
    return decode(image,output,error) && crc32c(output)==image.original_crc;
}

void negative_controls(const Bytes& bytes, bool own) {
    for (size_t offset : std::array<size_t,4>{0,12,bytes.size()/2,bytes.size()-1}) {
        auto bad=bytes; bad[offset]^=0x80; Packet parsed;
        require(!parse(bad,parsed),"corrupt entropy frame accepted before codec call");
    }
    auto bad=bytes;
    bad.pop_back(); Packet parsed;
    require(!parse(bad,parsed),"truncated entropy frame accepted");
    bad=bytes; set32(bad,12,crown2::EntropyV3FormatBound); set32(bad,28,frame_crc(bad));
    require(!parse(bad,parsed),"excessive decoded length accepted");
    if (own) {
        bad=bytes; bad[32]^=1; set32(bad,28,frame_crc(bad));
        Bytes output;
        require(!checked_decode(bad,output),"invalid own entropy magic accepted");
    }
    // Never call libbsc's length-less raw API with mutated QLFC bytes.
}

Bytes verify(const Bytes& input, const Packet& packet) {
    const auto bytes=serialize(packet);
    Bytes output;
    require(checked_decode(bytes,output) && output==input,"entropy roundtrip differs");
    negative_controls(bytes,packet.kind==0);
    return output;
}

uint32_t var(const Bytes& payload, size_t& position) {
    uint32_t value=0;
    for (unsigned i=0;i<5;++i) {
        require(position<payload.size(),"control helper truncated varint");
        auto byte=payload[position++];
        require(i!=4 || (byte&240)==0,"control helper integer overflow");
        value|=uint32_t(byte&127)<<(7*i);
        if (!(byte&128)) return value;
    }
    throw std::runtime_error("control helper overlong varint");
}

void check_own_header(const Packet& packet, crown2::EntropyV3Config config) {
    constexpr std::array<uint8_t,8> inner{'C','2','E','N','T','0','0','3'};
    require(packet.payload.size()>=inner.size() &&
            std::equal(inner.begin(),inner.end(),packet.payload.begin()),"wrong own inner version");
    size_t position=8;
    const auto mode=var(packet.payload,position);
    require(mode<=1,"wrong own inner mode");
    require(var(packet.payload,position)==TokenChunk,"wrong own inner chunk");
    require(var(packet.payload,position)==config.front_char_groups,"wrong own inner front groups");
    require(var(packet.payload,position)==config.update_shift,"wrong own inner update shift");
    require(var(packet.payload,position)==packet.n,"wrong own inner length");
    require(var(packet.payload,position)==std::min(packet.n,4u),"wrong own inner lanes");
}

struct FirstChunk {
    size_t lane_chunks=0, tokens=0, coded_bytes=0, state=0;
};

FirstChunk first_ans_chunk(const Bytes& payload) {
    require(payload.size()>8,"control helper short payload");
    size_t position=8;
    require(var(payload,position)==1,"required ANS path was not selected");
    (void)var(payload,position); // token_chunk
    (void)var(payload,position); // front_char_groups
    (void)var(payload,position); // update_shift
    (void)var(payload,position); // decoded length
    require(var(payload,position)>0,"control helper missing lanes");
    (void)var(payload,position); (void)var(payload,position);
    FirstChunk first;
    first.lane_chunks=position;
    require(var(payload,position)>0,"control helper missing chunks");
    first.tokens=position;
    require(var(payload,position)>0,"control helper empty first chunk");
    first.coded_bytes=position;
    require(var(payload,position)>=4 && payload.size()-position>=4,"control helper missing state");
    require((get32(payload,position)&0x80000000u)==0,"encoder emitted invalid state");
    first.state=position;
    return first;
}

Bytes rank_case(unsigned mode) {
    constexpr auto chunk=TokenChunk;
    const bool run_crossing=mode==1;
    const uint32_t lane_n=run_crossing ? chunk-2+4096+1 : 2*chunk+33;
    Bytes input;
    input.reserve(size_t(lane_n)*4);
    for (unsigned lane=0;lane<4;++lane) {
        std::array<uint8_t,256> mtf;
        for (unsigned c=0;c<256;++c) mtf[c]=static_cast<uint8_t>(c);
        for (uint32_t p=0;p<lane_n;++p) {
            uint32_t rank=1;
            if (run_crossing && p>=chunk-2 && p<chunk-2+4096) rank=0;
            // A surprise rank changes unary prefix/low-bit paths after a full
            // token chunk; per-bit models must carry their previous state.
            if ((run_crossing && p==lane_n-1) || (mode==0 && p==chunk)) rank=255;
            // The third token chunk contains a new RUN after long nonRUN
            // training. Mode 1 starts 12 RUN digits at token 65534, so the
            // run accumulator and digit/context histories cross the boundary.
            if (mode==2 && p==2*chunk) rank=0;
            const auto value=mtf[rank];
            input.push_back(value);
            for (uint32_t j=rank;j>0;--j) mtf[j]=mtf[j-1];
            mtf[0]=value;
        }
    }
    return input;
}

void inner_controls(const Packet& packet) {
    Bytes output;
    for (unsigned field : {1u,2u,3u,4u,5u}) {
        // chunk65536->65537, groups16->17 or256->257, shift5->4 or7->6,
        // decoded length differs, and lane_count differs. Refresh outer CRC:
        // each rejection must therefore come from the own format/parser.
        auto bad=packet;
        size_t position=8;
        for(unsigned skip=0;skip<field;++skip)(void)var(bad.payload,position);
        require(position<bad.payload.size(),"missing own header control field");
        bad.payload[position]^=1;
        require(!checked_decode(serialize(bad),output),"invalid own header field accepted");
    }
    auto bad=packet;
    bad.payload[8]=2;
    require(!checked_decode(serialize(bad),output),"unsupported inner mode accepted");
    bad=packet;
    bad.payload[8]|=0x80;
    bad.payload.insert(bad.payload.begin()+9,0);
    require(!checked_decode(serialize(bad),output),"noncanonical inner mode accepted");
    bad=packet;
    bad.payload.push_back(0);
    require(!checked_decode(serialize(bad),output),"trailing inner entropy byte accepted");
}

void ans_negative_controls(const Packet& packet, const FirstChunk& first) {
    Bytes output;
    auto bad=packet;
    bad.payload[first.state+3]|=0x80;
    require(!checked_decode(serialize(bad),output),"invalid high ANS state accepted");
    bad=packet;
    set32(bad.payload,first.state,0);
    require(!checked_decode(serialize(bad),output),"invalid low ANS state accepted");
    for (auto offset : {first.tokens,first.coded_bytes}) {
        bad=packet;
        bad.payload[offset]=0;
        require(!checked_decode(serialize(bad),output),"zero token/coded chunk length accepted");
    }
    bad=packet;
    bad.payload[first.lane_chunks]^=1;
    require(!checked_decode(serialize(bad),output),"wrong inner chunk count accepted");
    bad=packet;
    bad.payload.pop_back();
    require(!checked_decode(serialize(bad),output),"truncated inner coded data accepted");
    inner_controls(packet);
}

int selftest() {
    std::string model_error;
    const bool model_ok=crown2::entropy_v3_model_selftest(model_error);
    require(model_ok,"binary model selftest: "+model_error);
    require(crc32c(Bytes{'1','2','3','4','5','6','7','8','9'})==0xe3069283u,
            "CRC32C known-answer differs");
    std::vector<Bytes> cases{{},{0},{255},{0,1},Bytes(4096,65)};
    Bytes alphabet(4096);
    for (size_t i=0;i<alphabet.size();++i) alphabet[i]=static_cast<uint8_t>(i);
    cases.push_back(alphabet);
    uint32_t seed=0xc2021128u;
    for (size_t n : {3u,31u,257u,4099u,65537u}) {
        Bytes input(n);
        for (auto& c:input) {seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;c=static_cast<uint8_t>(seed);}
        cases.push_back(std::move(input));
    }
    unsigned tests=0, ans_controls=0;
    for (const auto& input:cases) {
        const auto packet=encode_reference(input);
        verify(input,packet);
        require(serialize(packet)==serialize(encode_reference(input)),"nondeterministic QLFC packet");
    }
    for (auto groups:Groups) for (auto shift:Shifts) {
        crown2::EntropyV3Config config{groups,shift};
        for (const auto& input:cases) {
            auto packet=encode_own(input,config);
            check_own_header(packet,config);
            verify(input,packet);
            // With no lanes/models/data, ANS and RAW have equal-size headers:
            // this is an actual complete-representation tie, resolved as RAW.
            if (input.empty()) require(packet.payload.at(8)==0,"empty RAW/ANS tie must choose RAW");
            inner_controls(packet);
            require(serialize(packet)==serialize(encode_own(input,config)),"nondeterministic entropy packet");
            ++tests;
        }
        for (unsigned mode:{0u,1u,2u}) {
            auto input=rank_case(mode);
            auto packet=encode_own(input,config);
            check_own_header(packet,config);
            verify(input,packet);
            const auto first=first_ans_chunk(packet.payload);
            ans_negative_controls(packet,first);
            require(serialize(packet)==serialize(encode_own(input,config)),"nondeterministic ANS control");
            ++ans_controls;
        }
    }
    std::cout<<"{\"event\":\"entropy_selftest_pass\",\"cases\":"<<tests
             <<",\"reference_cases\":"<<cases.size()
             <<",\"adaptive_ans_controls\":"<<ans_controls
             <<",\"model_selftest\":true,\"raw_tie_control\":true,\"negative_controls\":true}\n";
    return 0;
}

std::string stem(crown2::EntropyV3Config config) {
    return "own-g"+std::to_string(config.front_char_groups)+"-u"+std::to_string(config.update_shift);
}

int prepare(const fs::path& inputs, const fs::path& output) {
    require(!fs::exists(output),"fresh entropy output directory required");
    fs::create_directories(output);
    for (const char* piece : {"d2_text_en","d2_text_src","d2_x86","d2_table_sdf",
                              "d2_table_db","d2_image","d2_xml"}) {
        auto original=read_file(inputs/piece);
        crown2::Image image;
        std::string error;
        require(crown2::encode(original,1,image,error),"forward BWT: "+error);
        const auto directory=output/piece;
        fs::create_directory(directory);
        write_file(directory/"original.bin",original);
        write_file(directory/"bwt.bin",image.bwt);
        {
            std::ofstream metadata(directory/"bwt-metadata.json");
            require(bool(metadata),"open BWT side information");
            metadata<<"{\"n\":"<<image.n<<",\"primary\":"<<image.primary
                    <<",\"requested_k\":"<<image.requested_k<<",\"starts\":[";
            for(size_t i=0;i<image.starts.size();++i) {
                if(i)metadata<<',';
                metadata<<image.starts[i];
            }
            metadata<<"]}\n";
            require(bool(metadata),"write BWT side information");
        }
        auto reference=encode_reference(image.bwt);
        auto restored=verify(image.bwt,reference);
        require(serialize(reference)==serialize(encode_reference(image.bwt)),"nondeterministic main QLFC packet");
        auto check_image=image;check_image.bwt=restored;
        Bytes plain;
        require(crown2::decode(check_image,false,plain,error) && plain==original,
                "reference entropy plus own inverse differs");
        write_file(directory/"qlfc.packet",serialize(reference));
        write_file(directory/"qlfc.restored-bwt.bin",restored);
        write_file(directory/"qlfc.restored-original.bin",plain);
        for (auto groups:Groups) for (auto shift:Shifts) {
            crown2::EntropyV3Config config{groups,shift};
            auto packet=encode_own(image.bwt,config);
            check_own_header(packet,config);
            restored=verify(image.bwt,packet);
            require(serialize(packet)==serialize(encode_own(image.bwt,config)),"nondeterministic main entropy representation");
            check_image.bwt=restored;
            require(crown2::decode(check_image,false,plain,error) && plain==original,
                    "own entropy plus inverse differs");
            const auto name=stem(config);
            write_file(directory/(name+".packet"),serialize(packet));
            write_file(directory/(name+".restored-bwt.bin"),restored);
            write_file(directory/(name+".restored-original.bin"),plain);
        }
        std::cout<<"{\"event\":\"entropy_piece_prepared\",\"piece\":\""<<piece
                 <<"\",\"bytes\":"<<original.size()<<",\"representations\":5,\"roundtrip\":true}\n"<<std::flush;
    }
    return 0;
}

class Instructions {
    int fd_=-1;
public:
    Instructions() {
        perf_event_attr attr{};
        attr.type=PERF_TYPE_HARDWARE;attr.size=sizeof(attr);
        attr.config=PERF_COUNT_HW_INSTRUCTIONS;
        attr.disabled=1;attr.exclude_kernel=1;attr.exclude_hv=1;attr.pinned=1;
        fd_=static_cast<int>(syscall(__NR_perf_event_open,&attr,0,-1,-1,PERF_FLAG_FD_CLOEXEC));
        require(fd_>=0,"cloud instructions counter unavailable");
    }
    ~Instructions(){if(fd_>=0)close(fd_);}
    void start(){require(ioctl(fd_,PERF_EVENT_IOC_RESET,0)==0 && ioctl(fd_,PERF_EVENT_IOC_ENABLE,0)==0,"start instructions counter");}
    uint64_t stop(){
        require(ioctl(fd_,PERF_EVENT_IOC_DISABLE,0)==0,"stop instructions counter");
        uint64_t value=0;require(::read(fd_,&value,sizeof(value))==sizeof(value) && value>0,"read instructions counter");return value;
    }
};

int counter_positive_control() {
    char hostname[128]{};require(gethostname(hostname,sizeof(hostname)-1)==0,"hostname lookup");
    require(std::string(hostname)!="ace-core","instructions are cloud only");
    constexpr uint64_t iterations=uint64_t{1}<<20;
    constexpr uint64_t expected=iterations*(iterations-1)/2;
    static_assert(expected==549755289600ull);
    volatile uint64_t checksum=0;
    Instructions counter;
    counter.start();
    for(uint64_t i=0;i<iterations;++i) checksum=checksum+i;
    uint64_t instructions=0;
    std::exception_ptr stop_error;
    try { instructions=counter.stop(); }
    catch(...) { stop_error=std::current_exception(); }
    const uint64_t actual=checksum;
    require(actual==expected,"counter positive control checksum differs");
    if(stop_error) std::rethrow_exception(stop_error);
    std::cout<<"{\"event\":\"counter_positive_control\",\"known_answer\":true,\"instructions\":"
             <<instructions<<",\"iterations\":"<<iterations<<",\"checksum\":"<<actual<<"}\n";
    return 0;
}

int measure(const fs::path& packet_file, const fs::path& input_file,
            uint64_t repeats, bool timing) {
    require(repeats>0 && repeats<=1024,"invalid repeat count");
    char hostname[128]{};require(gethostname(hostname,sizeof(hostname)-1)==0,"hostname lookup");
    require(timing ? std::string(hostname)=="ace-core" : std::string(hostname)!="ace-core",
            "timing is ace-core only; instructions are cloud only");
    auto bytes=read_file(packet_file);
    Packet packet;require(parse(bytes,packet),"entropy packet CRC/length validation failed");
    require(packet.n>0,"zero-sized input is not a performance cell");
    auto expected=read_file(input_file);
    require(expected.size()==packet.n && crc32c(expected)==packet.original_crc,"wrong expected BWT");
    const bool raw=packet.kind==1 ? packet.raw!=0 : packet.payload.at(8)==0;
    auto image=make_image(std::move(packet));
    Bytes warm(image.n);std::string error;
    require(decode(image,warm,error) && warm==expected,"entropy warmup differs: "+error);
    uint64_t value=0;
    if (timing) {
        for (uint64_t i=0;i<repeats;++i) {
            Bytes out(image.n);
            const auto before=std::chrono::steady_clock::now();
            bool ok=decode(image,out,error);
            const auto after=std::chrono::steady_clock::now();
            require(ok && out==expected,"entropy timed roundtrip differs: "+error);
            value+=static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(after-before).count());
        }
    } else {
        Instructions counter;
        for (uint64_t i=0;i<repeats;++i) {
            Bytes out(image.n);counter.start();
            bool ok=decode(image,out,error);
            uint64_t instructions=0;
            std::exception_ptr stop_error;
            try { instructions=counter.stop(); }
            catch(...) { stop_error=std::current_exception(); }
            // The counter is stopped before checking bytes on every accepted
            // cell. A PMU failure must not hide an incorrect codec result.
            require(ok && out==expected,"entropy counted roundtrip differs: "+error);
            if(stop_error) std::rethrow_exception(stop_error);
            value+=instructions;
        }
    }
    std::cout<<"{\"event\":\"entropy_cell\",\"kind\":"<<image.kind
             <<",\"raw\":"<<(raw?"true":"false")<<",\"bytes\":"<<image.n
             <<",\"representation_bytes\":"<<bytes.size()<<",\"repeats\":"<<repeats
             <<",\"untimed_warmups\":1,\"roundtrip\":true,\""
             <<(timing?"entropy_ns":"instructions")<<"\":"<<value<<"}\n";
    return 0;
}
} // namespace

int main(int argc,char** argv) {
    try {
        if(argc==2 && std::string(argv[1])=="selftest")return selftest();
        if(argc==3 && std::string(argv[1])=="counter_positive_control" && std::string(argv[2])=="cloud")
            return counter_positive_control();
        if(argc==4 && std::string(argv[1])=="prepare")return prepare(argv[2],argv[3]);
        if(argc==6 && std::string(argv[1])=="bench" && std::string(argv[5])=="ace-core")
            return measure(argv[2],argv[3],std::stoull(argv[4]),true);
        if(argc==6 && std::string(argv[1])=="instructions" && std::string(argv[5])=="cloud")
            return measure(argv[2],argv[3],std::stoull(argv[4]),false);
        std::cerr<<"usage: entropy_v3_probe selftest | counter_positive_control cloud | prepare INPUTS FRESH_OUTPUT | bench PACKET BWT REPEATS ace-core | instructions PACKET BWT REPEATS cloud\n";
        return 2;
    } catch(const std::exception& error) {std::cerr<<"entropy_v3_probe: "<<error.what()<<'\n';return 1;}
}
