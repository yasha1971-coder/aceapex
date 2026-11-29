// Future H2.3 complete-archive probe. Build/run only after its main calibration.
// S0 does not link or execute this source, the own archive or the QF model.
#include "archive_h23.hpp"
#include "baseline_archive.hpp"
#include "entropy_qf.hpp"
#include "entropy_v3.hpp"
#include "library_bwt.hpp"
#include "preprocess.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include <nmmintrin.h>
#include <unistd.h>
#include <sched.h>
#include <linux/perf_event.h>
#include <sys/ioctl.h>
#include <sys/resource.h>
#include <sys/syscall.h>

namespace fs = std::filesystem;
using Bytes = crown2h23::Bytes;
using Filter = crown2h23::Filter;
using Entropy = crown2h23::Entropy;
using CandidateState = crown2h23::CandidateState;
using Choice = crown2h23::ArchiveChoice;
using std::size_t;

namespace {
constexpr uint32_t Bound = uint32_t{1} << 24;
constexpr uint64_t FileLimit = uint64_t{Bound} + 4096;
constexpr uint64_t ByteBudget = uint64_t{64} << 20;
constexpr std::array<uint8_t,8> Magic{'C','2','B','W','T','0','0','1'};
constexpr std::array<const char*,7> Pieces{
    "d2_text_en","d2_text_src","d2_x86","d2_table_sdf",
    "d2_table_db","d2_image","d2_xml"};
constexpr std::array<Entropy,2> Entropies{Entropy::V3,Entropy::QF};
constexpr std::array<Entropy,4> H24Entropies{Entropy::V3,Entropy::QF,Entropy::QF4,Entropy::QF6};
constexpr std::array<Filter,3> Filters{Filter::Plain,Filter::E8E9,Filter::Dictionary};

void require(bool condition, const std::string& reason) {
    if (!condition) throw std::runtime_error(reason);
}

std::string hostname() {
    char value[128]{};
    require(gethostname(value,sizeof(value)-1)==0,"hostname lookup");
    return value;
}

void cloud_only() {
    require(hostname().rfind("crown2-bwt-",0)==0,"method/bytes/instructions require the owned cloud VM");
}

void cpu_zero(bool timing) {
    cpu_set_t affinity;
    CPU_ZERO(&affinity);
    require(sched_getaffinity(0,sizeof(affinity),&affinity)==0 &&
            CPU_ISSET(0,&affinity) && CPU_COUNT(&affinity)==1,"native cell must be pinned to CPU0");
    if (timing) {
        errno=0;
        const int priority=getpriority(PRIO_PROCESS,0);
        require(errno==0 && priority==0,"ace-core native cell must have nice0");
    }
}

Bytes read_file(const fs::path& path, bool original=false) {
    require(fs::is_regular_file(path) && !fs::is_symlink(path),"regular nonsymlink input required");
    const auto n=fs::file_size(path);
    require(original ? n<Bound : n<=FileLimit,"archive/input file exceeds research bound");
    Bytes data(static_cast<size_t>(n));
    std::ifstream stream(path,std::ios::binary);
    require(bool(stream),"open input");
    if (!data.empty()) stream.read(reinterpret_cast<char*>(data.data()),static_cast<std::streamsize>(data.size()));
    require(bool(stream),"short input read");
    return data;
}

void write_file(const fs::path& path, const Bytes& data) {
    require(!fs::exists(path),"refuse output overwrite");
    std::ofstream stream(path,std::ios::binary);
    require(bool(stream),"open output");
    if (!data.empty()) stream.write(reinterpret_cast<const char*>(data.data()),static_cast<std::streamsize>(data.size()));
    require(bool(stream),"write output");
}

uint32_t get32(const Bytes& data, size_t offset) {
    require(offset<=data.size() && data.size()-offset>=4,"missing uint32 field");
    uint32_t result=0;
    for (unsigned i=0;i<4;++i) result|=uint32_t{data[offset+i]}<<(8*i);
    return result;
}

void set32(Bytes& data, size_t offset, uint32_t value) {
    require(offset<=data.size() && data.size()-offset>=4,"missing mutable uint32 field");
    for (unsigned i=0;i<4;++i) data[offset+i]=static_cast<uint8_t>(value>>(8*i));
}

uint32_t crc_feed(uint32_t crc, const uint8_t* data, size_t n) {
    while (n>=8) {
        uint64_t word;
        std::memcpy(&word,data,sizeof(word));
        crc=static_cast<uint32_t>(_mm_crc32_u64(crc,word));
        data+=8;n-=8;
    }
    while (n--) crc=_mm_crc32_u8(crc,*data++);
    return crc;
}

uint32_t crc32c(const Bytes& data) { return ~crc_feed(~uint32_t{0},data.data(),data.size()); }

void refresh_header(Bytes& frame) {
    require(frame.size()>=64,"control frame lacks header");
    set32(frame,48,0);
    set32(frame,48,~crc_feed(~uint32_t{0},frame.data(),64));
}

void refresh_all(Bytes& frame) {
    require(frame.size()>=64,"control frame lacks body start");
    set32(frame,44,~crc_feed(~uint32_t{0},frame.data()+64,frame.size()-64));
    refresh_header(frame);
}

size_t entropy_offset(const Bytes& frame) {
    require(frame.size()>=64 && get32(frame,16)==frame.size(),"bad control frame size");
    const uint32_t count=get32(frame,28);
    require(count<=256 && uint64_t{64}+uint64_t{4}*count<=frame.size(),"bad control index count");
    const size_t start=64+size_t{4}*count;
    require(get32(frame,20)==frame.size()-start,"bad control entropy size");
    return start;
}

Bytes entropy_payload(const Bytes& frame) {
    const auto start=entropy_offset(frame);
    return Bytes(frame.begin()+start,frame.end());
}

Bytes with_payload(const Bytes& original, const Bytes& payload) {
    const auto start=entropy_offset(original);
    require(payload.size()<=FileLimit-start,"control payload exceeds file bound");
    Bytes frame(original.begin(),original.begin()+start);
    frame.insert(frame.end(),payload.begin(),payload.end());
    set32(frame,16,static_cast<uint32_t>(frame.size()));
    set32(frame,20,static_cast<uint32_t>(payload.size()));
    refresh_all(frame);
    return frame;
}

void reject_frame(const Bytes& frame, uint32_t n) {
    Bytes output;
    std::string error;
    require(!crown2h23::decode(frame,n,output,error) && !error.empty(),"invalid own full archive accepted");
}

void archive_negatives(const Bytes& frame, uint32_t n) {
    require(frame.size()>=64,"method archive lacks fixed header");
    auto bad=frame;
    bad[0]^=1;refresh_all(bad);reject_frame(bad,n);
    for (const auto field : std::array<std::pair<size_t,uint32_t>,10>{{
        {8,n^1u},{12,Bound},{16,static_cast<uint32_t>(frame.size()+1)},
        {20,0},{24,1},{28,257},{32,99},{36,99},{52,1},{56,1}}}) {
        bad=frame;set32(bad,field.first,field.second);refresh_all(bad);reject_frame(bad,n);
    }
    bad=frame;set32(bad,60,1);refresh_all(bad);reject_frame(bad,n);
    bad=frame;set32(bad,40,get32(bad,40)^1);refresh_header(bad);reject_frame(bad,n);
    bad=frame;set32(bad,44,get32(bad,44)^1);refresh_header(bad);reject_frame(bad,n);
    bad=frame;bad[48]^=1;reject_frame(bad,n);
    bad=frame;bad.resize(63);reject_frame(bad,n);
    bad=frame;bad.pop_back();reject_frame(bad,n);
    auto payload=entropy_payload(frame);
    require(payload.size()>=9,"method entropy payload lacks magic/mode");
    payload[0]^=1;reject_frame(with_payload(frame,payload),n);
    payload=entropy_payload(frame);payload.push_back(0);
    reject_frame(with_payload(frame,payload),n);
    reject_frame(frame,n^1u);
    reject_frame(frame,Bound);
    const uint32_t count=get32(frame,28);
    if (count!=0) {
        bad=frame;set32(bad,64,0);refresh_all(bad);reject_frame(bad,n);
    }
    if (count>1) {
        bad=frame;set32(bad,68,get32(bad,64));refresh_all(bad);reject_frame(bad,n);
    }
    bad=frame;
    const Bytes before=bad;
    std::string error;
    require(!crown2h23::decode(bad,n,bad,error) && !error.empty() && bad==before,
            "own full archive alias accepted or input modified");
}

class Cursor {
    const Bytes& data;
    size_t at=8;
public:
    explicit Cursor(const Bytes& bytes) : data(bytes) { require(bytes.size()>=8,"control payload missing magic"); }
    size_t position() const { return at; }
    void skip(size_t n) { require(n<=data.size()-at,"control cursor overrun");at+=n; }
    uint32_t var() {
        uint32_t result=0;
        for (uint32_t i=0;i<5;++i) {
            require(at<data.size(),"control varint truncated");
            const uint8_t part=data[at++];
            require(i!=4 || part<16,"control varint overflow");
            result|=uint32_t{part&127u}<<(7*i);
            if (part<128) {require(i==0 || part!=0,"control varint noncanonical");return result;}
        }
        throw std::runtime_error("unterminated control varint");
    }
};

struct FirstChunk {
    size_t alphabet_count=0,alphabet_begin=0,runs=0,chunks=0,chunk_runs=0,coded_bytes=0,state=0;
    uint32_t alphabet=0,total_runs=0,chunk_count=0;
};

FirstChunk first_ans_chunk(const Bytes& payload, Entropy entropy) {
    Cursor cursor(payload);
    require(cursor.var()==1,"ANS control silently fell back to RAW");
    FirstChunk result;
    if (entropy==Entropy::V3) {
        require(cursor.var()==65536 && cursor.var()==256 && cursor.var()==5,
                "full V3 method configuration differs");
        (void)cursor.var();require(cursor.var()>0,"full V3 control has no lanes");
        (void)cursor.var();result.runs=cursor.position();result.total_runs=cursor.var();
    } else {
        (void)cursor.var();require(cursor.var()>0 && cursor.var()==65536,"QF control lane/chunk header differs");
        (void)cursor.var();result.alphabet_count=cursor.position();result.alphabet=cursor.var();
        require(result.alphabet>0 && result.alphabet<=256,"QF control alphabet invalid");
        result.alphabet_begin=cursor.position();cursor.skip(result.alphabet);
        result.runs=cursor.position();result.total_runs=cursor.var();
    }
    result.chunks=cursor.position();result.chunk_count=cursor.var();
    result.chunk_runs=cursor.position();require(cursor.var()>0,"ANS control has no chunk tokens/runs");
    result.coded_bytes=cursor.position();const uint32_t n=cursor.var();
    require(n>=4,"ANS control lacks state");result.state=cursor.position();cursor.skip(n);
    require(result.chunk_count>0 && result.total_runs>0,"ANS control has no runs/chunks");
    return result;
}

void full_ans_controls(Entropy entropy) {
    const Bytes original(32768,65);
    Bytes frame,decoded;
    Choice choice;
    std::string error;
    require(crown2h23::encode_forced_for_control(original,entropy,Filter::Plain,frame,choice,error),
            "full ANS positive control encode failed: "+error);
    require(crown2h23::decode(frame,static_cast<uint32_t>(original.size()),decoded,error) && decoded==original,
            "full ANS positive control differs");
    const auto payload=entropy_payload(frame);
    const auto first=first_ans_chunk(payload,entropy);
    for (const auto offset : {first.runs,first.chunks,first.chunk_runs,first.coded_bytes}) {
        auto bad=payload;bad[offset]=0;
        reject_frame(with_payload(frame,bad),static_cast<uint32_t>(original.size()));
    }
    auto bad=payload;set32(bad,first.state,0);
    reject_frame(with_payload(frame,bad),static_cast<uint32_t>(original.size()));
    bad=payload;bad[first.state+3]|=128;
    reject_frame(with_payload(frame,bad),static_cast<uint32_t>(original.size()));
    bad=payload;bad.pop_back();
    reject_frame(with_payload(frame,bad),static_cast<uint32_t>(original.size()));
    if (entropy!=Entropy::V3) {
        bad=payload;
        bad[7]=static_cast<uint8_t>(entropy==Entropy::QF4 ? '3' : '2');
        reject_frame(with_payload(frame,bad),static_cast<uint32_t>(original.size()));
    }
    archive_negatives(frame,static_cast<uint32_t>(original.size()));
}

void full_raw_controls(Entropy entropy) {
    const Bytes empty;
    Bytes frame,decoded;
    Choice choice;
    std::string error;
    require(crown2h23::encode_forced_for_control(empty,entropy,Filter::Plain,frame,choice,error),
            "empty full RAW control encode failed: "+error);
    const auto payload=entropy_payload(frame);
    require(payload.size()>8 && payload[8]==0,"empty RAW tie did not select RAW");
    require(crown2h23::decode(frame,0,decoded,error) && decoded.empty(),"empty full RAW control differs");
    archive_negatives(frame,0);
}

crown2h23::QfRankSuffix suffix(Entropy entropy) {
    require(entropy==Entropy::QF || entropy==Entropy::QF4 || entropy==Entropy::QF6,
            "non-QF suffix method control");
    return entropy==Entropy::QF4 ? crown2h23::QfRankSuffix::UniformFrom4 :
           entropy==Entropy::QF6 ? crown2h23::QfRankSuffix::UniformFrom6 :
                                 crown2h23::QfRankSuffix::Adaptive;
}

void qf_ans_controls(Entropy entropy=Entropy::QF, bool h24=false) {
    constexpr uint32_t LaneBytes=65536+33;
    const std::vector<uint32_t> alphabets=h24 ? std::vector<uint32_t>{2,17,65,256} :
                                              std::vector<uint32_t>{2,256};
    for (uint32_t alphabet : alphabets) {
        Bytes input(size_t{4}*LaneBytes);
        for (uint32_t lane=0;lane<4;++lane)
            for (uint32_t i=0;i<LaneBytes;++i)
                input[size_t{lane}*LaneBytes+i]=static_cast<uint8_t>(i%alphabet);
        Bytes payload,again,decoded;
        std::string error;
        const bool encoded=entropy==Entropy::QF ? crown2h23::qf_encode(input,payload,error) :
            crown2h23::qf_encode_variant(input,suffix(entropy),payload,error);
        require(encoded,"QF cross-chunk encode failed: "+error);
        const auto first=first_ans_chunk(payload,entropy);
        require(first.chunk_count==2 && first.total_runs==LaneBytes && first.alphabet==alphabet,
                "QF control does not exercise run-chunk boundary/rank alphabet");
        const bool restored=entropy==Entropy::QF ?
            crown2h23::qf_decode(payload,static_cast<uint32_t>(input.size()),decoded,error) :
            crown2h23::qf_decode_variant(payload,static_cast<uint32_t>(input.size()),suffix(entropy),decoded,error);
        require(restored && decoded==input,
                "QF cross-chunk/rank255 roundtrip differs");
        const bool repeated=entropy==Entropy::QF ? crown2h23::qf_encode(input,again,error) :
            crown2h23::qf_encode_variant(input,suffix(entropy),again,error);
        require(repeated && again==payload,"QF ANS control nondeterministic");
        auto reject=[&](const Bytes& bad) {
            const bool accepted=entropy==Entropy::QF ?
                crown2h23::qf_decode(bad,static_cast<uint32_t>(input.size()),decoded,error) :
                crown2h23::qf_decode_variant(bad,static_cast<uint32_t>(input.size()),suffix(entropy),decoded,error);
            require(!accepted && !error.empty(),
                    "malformed actual QF ANS payload accepted");
        };
        auto bad=payload;set32(bad,first.state,0);reject(bad);
        bad=payload;bad[first.state+3]|=128;reject(bad);
        for (auto offset : {first.alphabet_count,first.runs,first.chunks,first.chunk_runs,first.coded_bytes}) {
            bad=payload;bad[offset]=0;reject(bad);
        }
        bad=payload;bad[first.alphabet_begin+1]=bad[first.alphabet_begin];reject(bad);
        bad=payload;bad.pop_back();reject(bad);
        bad=payload;bad.push_back(0);reject(bad);
        const bool wrong_length=entropy==Entropy::QF ?
            crown2h23::qf_decode(payload,static_cast<uint32_t>(input.size()+1),decoded,error) :
            crown2h23::qf_decode_variant(payload,static_cast<uint32_t>(input.size()+1),suffix(entropy),decoded,error);
        require(!wrong_length,
                "QF wrong expected length accepted");
        if (entropy!=Entropy::QF) {
            require(!crown2h23::qf_decode(payload,static_cast<uint32_t>(input.size()),decoded,error),
                    "new QF variant accepted by legacy entropy decoder");
            const auto other=entropy==Entropy::QF4 ? crown2h23::QfRankSuffix::UniformFrom6 :
                                                   crown2h23::QfRankSuffix::UniformFrom4;
            require(!crown2h23::qf_decode_variant(payload,static_cast<uint32_t>(input.size()),other,decoded,error),
                    "QF threshold/header mismatch accepted");
        }
    }
}

void baseline_negatives(const Bytes& packet, uint32_t n) {
    Bytes decoded;
    std::string error;
    require(packet.size()>=28,"full bsc method header missing");
    for (size_t offset : std::array<size_t,4>{0,12,packet.size()/2,packet.size()-1}) {
        auto bad=packet;bad[offset]^=128;
        require(!crown2::baseline_archive_decode(bad,n,decoded,error),"corrupted full bsc archive accepted");
    }
    auto bad=packet;bad.pop_back();
    require(!crown2::baseline_archive_decode(bad,n,decoded,error),"truncated full bsc archive accepted");
    bad=packet;bad.push_back(0);
    require(!crown2::baseline_archive_decode(bad,n,decoded,error),"trailing full bsc data accepted");
    require(!crown2::baseline_archive_decode(packet,n+1,decoded,error),"wrong full bsc output length accepted");
    bad=packet;
    require(!crown2::baseline_archive_decode(bad,n,bad,error),"full bsc alias accepted");
}

Bytes baseline_packet(const Bytes& input, bool negatives) {
    require(!input.empty(),"bsc 0e0 cells require nonempty input");
    Bytes packet,again,decoded;
    std::string error;
    require(crown2::baseline_archive_encode(input,packet,error),"strict full bsc 0e0 encode failed: "+error);
    require(crown2::baseline_archive_encode(input,again,error) && again==packet,"full bsc encode nondeterministic");
    require(crown2::baseline_archive_decode(packet,static_cast<uint32_t>(input.size()),decoded,error) && decoded==input,
            "strict full bsc 0e0 roundtrip differs: "+error);
    if (negatives) baseline_negatives(packet,static_cast<uint32_t>(input.size()));
    return packet;
}

std::vector<Bytes> method_inputs() {
    std::vector<Bytes> cases{{},{0},{255},{0,1},Bytes(4096,65)};
    Bytes alphabet(4096);
    for (size_t i=0;i<alphabet.size();++i) alphabet[i]=static_cast<uint8_t>(i);
    cases.push_back(std::move(alphabet));
    Bytes periodic(8193);
    for (size_t i=0;i<periodic.size();++i) periodic[i]=static_cast<uint8_t>("ABC"[i%3]);
    cases.push_back(std::move(periodic));
    uint32_t seed=0xc2031129u;
    for (size_t n : {3u,31u,257u,4099u,65537u,1048576u}) {
        Bytes input(n);
        for (auto& c:input) {seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;c=static_cast<uint8_t>(seed);}
        cases.push_back(std::move(input));
    }
    return cases;
}

void validate_choice(const Bytes& input, Entropy entropy, const Bytes& frame, const Choice& choice) {
    require(choice.entropy==entropy && choice.orig_n==input.size() && choice.packet_bytes==frame.size() &&
            choice.trans_n==get32(frame,12) && static_cast<uint32_t>(choice.filter)==get32(frame,32) &&
            static_cast<uint32_t>(choice.entropy)==get32(frame,36),"choice/header identity differs");
    require(choice.candidates.size()==3,"auto encoder did not record all three filters");
    bool found=false;
    uint32_t best=std::numeric_limits<uint32_t>::max(),best_filter=99;
    for (size_t i=0;i<3;++i) {
        const auto& candidate=choice.candidates[i];
        require(static_cast<uint32_t>(candidate.filter)==i,"candidate order/filter differs");
        if (candidate.state==CandidateState::Encoded) {
            require(candidate.packet_bytes>=64 && candidate.trans_n<Bound,"invalid encoded candidate statistics");
            if (!found || candidate.packet_bytes<best ||
                (candidate.packet_bytes==best && i<best_filter)) {
                found=true;best=candidate.packet_bytes;best_filter=static_cast<uint32_t>(i);
            }
        } else require((candidate.state==CandidateState::Inapplicable || candidate.state==CandidateState::OutputCap) &&
                       candidate.filter==Filter::Dictionary && candidate.packet_bytes==0 && candidate.trans_n==0,
                       "skipped candidate has wrong status or fake byte result");
    }
    require(found && best==frame.size() && best_filter==static_cast<uint32_t>(choice.filter),
            "encoder choice is not exact complete-frame minimum with fixed tie rule");
}

int selftest(bool h24=false) {
    cloud_only();
    std::string error;
    require(crown2h23::preprocess_selftest(error),"preprocess known/negative controls: "+error);
    require(crown2h23::qf_model_selftest(error),"QF model known controls: "+error);
    require(crown2::entropy_v3_model_selftest(error),"V3 model known controls: "+error);
    crown2::LibraryBwtImage known;
    const Bytes banana{'b','a','n','a','n','a'};
    require(crown2::library_bwt_encode(banana,8,known,error) &&
            known.bwt==Bytes({'a','n','n','b','a','a'}) && known.indexes==std::vector<int32_t>({4}),
            "libsais banana known answer differs");
    Bytes restored=known.bwt;
    require(crown2::library_bwt_decode_inplace(known,restored,error) && restored==banana,
            "libsais banana known inverse differs");
    const auto fixtures=method_inputs();
    require(fixtures.size()==13,"wrong main method fixture count");
    const std::vector<Entropy> methods=h24 ? std::vector<Entropy>(H24Entropies.begin(),H24Entropies.end()) :
                                           std::vector<Entropy>(Entropies.begin(),Entropies.end());
    uint32_t cases=0,forced=0,skipped=0;
    for (const auto& original:fixtures) for (const auto entropy:methods) {
        Bytes frame,again,decoded;
        Choice choice,second;
        require(crown2h23::encode(original,entropy,frame,choice,error),"full own method encode failed: "+error);
        validate_choice(original,entropy,frame,choice);
        require(crown2h23::decode(frame,static_cast<uint32_t>(original.size()),decoded,error) && decoded==original,
                "full own method roundtrip differs: "+error);
        require(crown2h23::encode(original,entropy,again,second,error) && again==frame,
                "full own method encode nondeterministic");
        archive_negatives(frame,static_cast<uint32_t>(original.size()));
        ++cases;
        for (size_t index=0;index<Filters.size();++index) {
            const auto filter=Filters[index];
            Bytes candidate;
            Choice selected;
            const bool applicable=crown2h23::encode_forced_for_control(original,entropy,filter,candidate,selected,error);
            const auto& stat=choice.candidates[index];
            if (stat.state!=CandidateState::Encoded) {
                require(!applicable && error.empty(),"skipped filter unexpectedly encoded or reported error");
                ++skipped;continue;
            }
            require(applicable && candidate.size()==stat.packet_bytes && selected.filter==filter &&
                    selected.entropy==entropy && selected.orig_n==original.size() &&
                    selected.packet_bytes==candidate.size() && selected.trans_n==stat.trans_n &&
                    get32(candidate,12)==stat.trans_n && get32(candidate,32)==static_cast<uint32_t>(filter) &&
                    get32(candidate,36)==static_cast<uint32_t>(entropy),
                    "forced filter does not match recorded auto candidate");
            require(crown2h23::decode(candidate,static_cast<uint32_t>(original.size()),decoded,error) && decoded==original,
                    "forced filter/entropy roundtrip differs: "+error);
            if (filter==choice.filter) require(candidate==frame,"winning forced frame differs from automatic frame");
            archive_negatives(candidate,static_cast<uint32_t>(original.size()));
            ++forced;
        }
    }
    for (const auto entropy:methods) {full_ans_controls(entropy);full_raw_controls(entropy);}
    qf_ans_controls();
    if (h24) {qf_ans_controls(Entropy::QF4,true);qf_ans_controls(Entropy::QF6,true);}
    (void)baseline_packet(Bytes(4096,65),true);
    Bytes periodic(8193),text(65536);
    const std::string phrase="dictionary transform compression repeated records words words words ";
    for (size_t i=0;i<periodic.size();++i) periodic[i]=static_cast<uint8_t>("ABC"[i%3]);
    for (size_t i=0;i<text.size();++i) text[i]=static_cast<uint8_t>(phrase[i%phrase.size()]);
    (void)baseline_packet(periodic,true);(void)baseline_packet(text,true);
    Bytes store_input(31),stored;
    for (size_t i=0;i<store_input.size();++i) store_input[i]=static_cast<uint8_t>(i);
    require(crown2::baseline_archive_store_control(store_input,stored,error) && stored.size()==store_input.size()+28 &&
            crown2::baseline_archive_decode(stored,static_cast<uint32_t>(store_input.size()),restored,error) && restored==store_input,
            "explicit reference store method control failed: "+error);
    baseline_negatives(stored,static_cast<uint32_t>(store_input.size()));
    const auto expected_cases=methods.size()*fixtures.size();
    const auto attempts=expected_cases*Filters.size();
    require(cases==expected_cases && forced+skipped==attempts,"method case accounting differs");
    std::cout<<"{\"event\":\""<<(h24?"h24_selftest_pass":"h23_selftest_pass")<<"\",\"fixtures\":13,\"cases\":"<<cases
             <<",\"forced_filter_attempts\":"<<attempts<<",\"forced_filter_encodes\":"<<forced<<",\"forced_filter_skips\":"<<skipped
             <<",\"baseline_cases\":3,\"store_controls\":1,\"full_ans_controls\":"<<methods.size()
             <<",\"full_raw_controls\":"<<methods.size()<<",\"qf_ans_controls\":"<<(h24?10:2)
             <<",\"preprocess_selftest\":true,\"qf_model_selftest\":true,\"v3_model_selftest\":true,\"bwt_known_answer\":true"
             <<",\"candidate_selection\":true,\"negative_controls\":true";
    if (h24) std::cout<<",\"legacy_formats\":true,\"uniform_rank_suffix_controls\":true";
    std::cout<<"}\n";
    return 0;
}

const char* own_role(Entropy entropy) {
    if (entropy==Entropy::V3) return "own-v3";
    if (entropy==Entropy::QF) return "own-qf";
    if (entropy==Entropy::QF4) return "own-qf4";
    require(entropy==Entropy::QF6,"unknown own entropy role");
    return "own-qf6";
}

const char* filter_name(Filter filter) {
    if (filter==Filter::Plain) return "plain";
    if (filter==Filter::E8E9) return "e8e9";
    require(filter==Filter::Dictionary,"unknown candidate filter name");
    return "dict";
}

void write_skip(const fs::path& path, Entropy entropy, const crown2h23::CandidateStats& stat) {
    require(stat.state!=CandidateState::Encoded && stat.packet_bytes==0 && stat.trans_n==0,
            "skip writer received an archive result");
    require(!fs::exists(path),"refuse skip output overwrite");
    std::ofstream stream(path,std::ios::binary);
    require(bool(stream),"open skip output");
    stream<<"{\"filter\":"<<static_cast<uint32_t>(stat.filter)<<",\"entropy\":"<<static_cast<uint32_t>(entropy)
          <<",\"state\":"<<static_cast<uint32_t>(stat.state)<<",\"trans_n\":null,\"packet_bytes\":null}\n";
    require(bool(stream),"write skip output");
}

void candidate_event(const char* piece, Entropy entropy, uint32_t n,
                     const crown2h23::CandidateStats& stat) {
    std::cout<<"{\"event\":\"h23_candidate_prepared\",\"piece\":\""<<piece<<"\",\"codec\":\""<<own_role(entropy)
             <<"\",\"filter\":"<<static_cast<uint32_t>(stat.filter)<<",\"state\":"<<static_cast<uint32_t>(stat.state)
             <<",\"original_bytes\":"<<n<<",\"trans_n\":";
    if (stat.state==CandidateState::Encoded) std::cout<<stat.trans_n;else std::cout<<"null";
    std::cout<<",\"packet_bytes\":";
    if (stat.state==CandidateState::Encoded) std::cout<<stat.packet_bytes;else std::cout<<"null";
    std::cout<<",\"roundtrip\":"<<(stat.state==CandidateState::Encoded?"true":"null")<<"}\n"<<std::flush;
}

void write_choice(const fs::path& path, const Choice& choice) {
    require(!fs::exists(path),"refuse choice overwrite");
    std::ofstream stream(path,std::ios::binary);
    require(bool(stream),"open choice output");
    stream<<"{\"filter\":"<<static_cast<uint32_t>(choice.filter)<<",\"entropy\":"<<static_cast<uint32_t>(choice.entropy)
          <<",\"orig_n\":"<<choice.orig_n<<",\"trans_n\":"<<choice.trans_n<<",\"packet_bytes\":"<<choice.packet_bytes
          <<",\"candidates\":[";
    for (size_t i=0;i<choice.candidates.size();++i) {
        if (i) stream<<',';
        const auto& value=choice.candidates[i];
        stream<<"{\"filter\":"<<static_cast<uint32_t>(value.filter)<<",\"state\":"<<static_cast<uint32_t>(value.state)
              <<",\"trans_n\":";
        if (value.state==CandidateState::Encoded) stream<<value.trans_n;else stream<<"null";
        stream<<",\"packet_bytes\":";
        if (value.state==CandidateState::Encoded) stream<<value.packet_bytes;else stream<<"null";
        stream<<'}';
    }
    stream<<"]}\n";
    require(bool(stream),"write choice output");
}

int prepare(const fs::path& inputs, const fs::path& output, bool h24=false) {
    cloud_only();
    require(!fs::exists(output),"fresh H23 output directory required");
    fs::create_directories(output);
    const std::vector<Entropy> methods=h24 ? std::vector<Entropy>(H24Entropies.begin(),H24Entropies.end()) :
                                           std::vector<Entropy>(Entropies.begin(),Entropies.end());
    for (const char* piece:Pieces) {
        const Bytes original=read_file(inputs/piece,true);
        require(original.size()==4194304 || original.size()==8388608,"unexpected DEV-2 original length");
        const auto directory=output/piece;
        fs::create_directory(directory);
        const auto candidates=directory/"candidates";
        fs::create_directory(candidates);
        write_file(directory/"original.bin",original);
        const auto reference=baseline_packet(original,false);
        Bytes restored;
        std::string error;
        require(crown2::baseline_archive_decode(reference,static_cast<uint32_t>(original.size()),restored,error) && restored==original,
                "saved full reference restoration differs: "+error);
        write_file(directory/"bsc.packet",reference);
        write_file(directory/"bsc.restored.bin",restored);
        for (const auto entropy:methods) {
            Bytes frame,again;
            Choice choice,second;
            require(crown2h23::encode(original,entropy,frame,choice,error),"main own complete encode failed: "+error);
            validate_choice(original,entropy,frame,choice);
            require(crown2h23::decode(frame,static_cast<uint32_t>(original.size()),restored,error) && restored==original,
                    "main own complete restoration differs: "+error);
            require(crown2h23::encode(original,entropy,again,second,error) && again==frame,
                    "main complete own encode nondeterministic");
            const std::string stem=own_role(entropy);
            write_file(directory/(stem+".packet"),frame);
            write_file(directory/(stem+".restored.bin"),restored);
            write_choice(directory/(stem+".choice.json"),choice);
            // These are independent method/evidence re-encodes after the
            // production encoder has made its own complete-frame choice.
            for (size_t i=0;i<Filters.size();++i) {
                const auto filter=Filters[i];
                const auto& stat=choice.candidates[i];
                Bytes candidate;
                Choice forced;
                const bool encoded=crown2h23::encode_forced_for_control(original,entropy,filter,candidate,forced,error);
                require(forced.candidates.size()==1 && forced.candidates.front().filter==filter &&
                        forced.candidates.front().state==stat.state,"forced candidate state differs from automatic record");
                const std::string name=stem+"-"+filter_name(filter);
                if (stat.state!=CandidateState::Encoded) {
                    require(!encoded && error.empty(),"skipped main candidate encoded or failed unexpectedly");
                    write_skip(candidates/(name+".skipped.json"),entropy,stat);
                } else {
                    require(encoded && candidate.size()==stat.packet_bytes && forced.trans_n==stat.trans_n &&
                            forced.filter==filter && forced.entropy==entropy && forced.orig_n==original.size() &&
                            forced.packet_bytes==candidate.size() && get32(candidate,12)==stat.trans_n &&
                            get32(candidate,32)==static_cast<uint32_t>(filter) &&
                            get32(candidate,36)==static_cast<uint32_t>(entropy),
                            "main actual candidate bytes/identity differ");
                    require(crown2h23::decode(candidate,static_cast<uint32_t>(original.size()),restored,error) &&
                            restored==original,"main forced candidate roundtrip differs: "+error);
                    if (filter==choice.filter) require(candidate==frame,"selected frame differs from retained winning candidate");
                    write_file(candidates/(name+".packet"),candidate);
                }
                candidate_event(piece,entropy,static_cast<uint32_t>(original.size()),stat);
            }
        }
        std::cout<<"{\"event\":\"h23_piece_prepared\",\"piece\":\""<<piece<<"\",\"original_bytes\":"<<original.size()
                 <<",\"representations\":"<<(methods.size()+1)<<",\"roundtrip\":true}\n"<<std::flush;
    }
    return 0;
}

class Instructions {
    int fd=-1;
public:
    Instructions() {
        perf_event_attr attr{};
        attr.type=PERF_TYPE_HARDWARE;attr.size=sizeof(attr);attr.config=PERF_COUNT_HW_INSTRUCTIONS;
        attr.disabled=1;attr.exclude_kernel=1;attr.exclude_hv=1;attr.pinned=1;
        fd=static_cast<int>(syscall(__NR_perf_event_open,&attr,0,-1,-1,PERF_FLAG_FD_CLOEXEC));
        require(fd>=0,"cloud instructions counter unavailable");
    }
    ~Instructions() { if (fd>=0) close(fd); }
    void start() {
        require(ioctl(fd,PERF_EVENT_IOC_RESET,0)==0 && ioctl(fd,PERF_EVENT_IOC_ENABLE,0)==0,
                "start instructions counter");
    }
    uint64_t stop() {
        require(ioctl(fd,PERF_EVENT_IOC_DISABLE,0)==0,"stop instructions counter");
        uint64_t result=0;
        require(::read(fd,&result,sizeof(result))==sizeof(result) && result>0,"read instructions counter");
        return result;
    }
};

int counter_positive_control() {
    cloud_only();cpu_zero(false);
    constexpr uint64_t iterations=uint64_t{1}<<20;
    constexpr uint64_t expected=iterations*(iterations-1)/2;
    static_assert(expected==549755289600ull);
    volatile uint64_t checksum=0;
    Instructions counter;
    counter.start();
    for (uint64_t i=0;i<iterations;++i) checksum=checksum+i;
    uint64_t instructions=0;
    std::exception_ptr stop_error;
    try {instructions=counter.stop();} catch (...) {stop_error=std::current_exception();}
    const uint64_t actual=checksum;
    require(actual==expected,"counter positive control checksum differs");
    if (stop_error) std::rethrow_exception(stop_error);
    std::cout<<"{\"event\":\"counter_positive_control\",\"known_answer\":true,\"iterations\":"<<iterations
             <<",\"checksum\":"<<actual<<",\"instructions\":"<<instructions<<"}\n";
    return 0;
}

void validate_role(const std::string& role, const Bytes& packet) {
    require(role=="own-v3" || role=="own-qf" || role=="own-qf4" || role=="own-qf6" || role=="bsc",
            "unsupported native codec role");
    const bool own=packet.size()>=Magic.size() && std::equal(Magic.begin(),Magic.end(),packet.begin());
    if (role=="bsc") require(!own && packet.size()>=28,"reference role has no full bsc archive");
    else {
        require(own && packet.size()>=64,"own role has no own complete archive magic");
        const uint32_t entropy=role=="own-v3" ? 0 : role=="own-qf" ? 1 : role=="own-qf4" ? 2 : 3;
        require(get32(packet,36)==entropy,"own role disagrees with protected entropy ID");
    }
}

bool decode_role(const std::string& role, const Bytes& packet, uint32_t n,
                 Bytes& output, std::string& error) {
    return role=="bsc" ? crown2::baseline_archive_decode(packet,n,output,error) :
                        crown2h23::decode(packet,n,output,error);
}

int measure(const fs::path& packet_file, const fs::path& input_file,
            uint64_t repeats, const std::string& role, bool timing) {
    if (timing) require(hostname()=="ace-core","speed timing is ace-core only");else cloud_only();
    cpu_zero(timing);
    require(repeats>0 && repeats<=1024,"invalid repeat count");
    const Bytes packet=read_file(packet_file);
    const Bytes original=read_file(input_file,true);
    require(!original.empty() && uint64_t{original.size()}*repeats==ByteBudget,
            "cell must decode exactly 64MiB of nonempty original bytes");
    validate_role(role,packet);
    Bytes output(original.size());
    std::string error;
    require(decode_role(role,packet,static_cast<uint32_t>(original.size()),output,error) && output==original,
            "full archive warmup differs: "+error);
    uint64_t total=0;
    if (timing) {
        for (uint64_t i=0;i<repeats;++i) {
            const auto before=std::chrono::steady_clock::now();
            const bool decoded=decode_role(role,packet,static_cast<uint32_t>(original.size()),output,error);
            const auto after=std::chrono::steady_clock::now();
            require(decoded && output==original,"full archive timed roundtrip differs: "+error);
            const auto elapsed=std::chrono::duration_cast<std::chrono::nanoseconds>(after-before).count();
            require(elapsed>0 && static_cast<uint64_t>(elapsed)<=std::numeric_limits<uint64_t>::max()-total,
                    "invalid/overflowed archive timing");
            total+=static_cast<uint64_t>(elapsed);
        }
    } else {
        Instructions counter;
        for (uint64_t i=0;i<repeats;++i) {
            counter.start();
            const bool decoded=decode_role(role,packet,static_cast<uint32_t>(original.size()),output,error);
            uint64_t value=0;
            std::exception_ptr stop_error;
            try {value=counter.stop();} catch (...) {stop_error=std::current_exception();}
            require(decoded && output==original,"full archive counted roundtrip differs: "+error);
            if (stop_error) std::rethrow_exception(stop_error);
            require(value<=std::numeric_limits<uint64_t>::max()-total,"archive instruction sum overflow");
            total+=value;
        }
    }
    std::cout<<"{\"event\":\""<<(timing?"archive_bench_complete":"archive_instructions_complete")
             <<"\",\"codec\":\""<<role<<"\",\"original_bytes\":"<<original.size()<<",\"repeats\":"<<repeats
             <<",\"decoded_bytes\":"<<ByteBudget<<",\"archive_bytes\":"<<packet.size()
             <<",\"untimed_warmups\":1,\"roundtrip\":true,\""<<(timing?"archive_ns":"instructions")<<"\":"<<total<<"}\n";
    return 0;
}

uint64_t repeats_argument(const char* text) {
    require(text!=nullptr && *text!='\0',"empty repeat argument");
    uint64_t value=0;
    for (const char* p=text;*p!='\0';++p) {
        require(*p>='0' && *p<='9' && value<=1024,"invalid repeat argument");
        value=value*10+static_cast<uint32_t>(*p-'0');
    }
    require(value>0 && value<=1024,"repeat argument exceeds bound");
    return value;
}
}  // namespace

int main(int argc, char** argv) {
    try {
        if (argc==2 && std::string(argv[1])=="selftest") return selftest();
        if (argc==2 && std::string(argv[1])=="selftest_h24") return selftest(true);
        if (argc==3 && std::string(argv[1])=="counter_positive_control" && std::string(argv[2])=="cloud")
            return counter_positive_control();
        if (argc==4 && std::string(argv[1])=="prepare") return prepare(argv[2],argv[3]);
        if (argc==4 && std::string(argv[1])=="prepare_h24") return prepare(argv[2],argv[3],true);
        if (argc==7 && std::string(argv[1])=="bench" && std::string(argv[6])=="ace-core")
            return measure(argv[2],argv[3],repeats_argument(argv[4]),argv[5],true);
        if (argc==7 && std::string(argv[1])=="instructions" && std::string(argv[6])=="cloud")
            return measure(argv[2],argv[3],repeats_argument(argv[4]),argv[5],false);
        std::cerr<<"usage: h23_probe selftest | selftest_h24 | prepare INPUTS FRESH_OUTPUT | prepare_h24 INPUTS FRESH_OUTPUT | counter_positive_control cloud | "
                   "bench PACKET ORIGINAL REPEATS ROLE ace-core | instructions PACKET ORIGINAL REPEATS ROLE cloud\n";
        return 2;
    } catch (const std::exception& error) {
        std::cerr<<"h23_probe: "<<error.what()<<'\n';return 1;
    }
}
