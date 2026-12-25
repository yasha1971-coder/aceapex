// Own complete H2.3 archive glue. BWT and inverse are permitted libsais calls;
// all entropy models and format code here are independently maintained.
#include "archive_h23.hpp"

#include "entropy_qf.hpp"
#include "entropy_v3.hpp"
#include "library_bwt.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <stdexcept>
#include <utility>

#if defined(__SSE4_2__) && !defined(AX_BWT_SCALAR)   // aceapex: SSE4.2 CRC32C, else the bytewise table (same values)
#include <nmmintrin.h>
#define AX_BWT_HW_CRC 1
#elif defined(__aarch64__) && !defined(AX_BWT_SCALAR) && (defined(__ARM_FEATURE_CRC32) || (defined(__linux__) && defined(__GNUC__) && !defined(__clang__)))
// BWT-ARM-1: the ARMv8 CRC32C instructions - always with __ARM_FEATURE_CRC32 (macOS arm64, -march=armv8.1-a and later); else on
// Linux with GCC chosen at run time (getauxval HWCAP_CRC32: TurboBench builds ARM with -march=armv8-a, where CRC is optional)
#include <arm_acle.h>
#define AX_BWT_ARM_CRC 1
#if !defined(__ARM_FEATURE_CRC32)
#include <sys/auxv.h>
#include <asm/hwcap.h>
#endif
#endif

namespace crown2h23 {
namespace {

constexpr std::array<std::uint8_t,8> Magic{'C','2','B','W','T','0','0','1'};
constexpr std::uint32_t MaxIndexes=8;
constexpr std::uint32_t EntropySlack=64;
constexpr std::array<Filter,3> Filters{Filter::Plain,Filter::E8E9,Filter::Dictionary};
static_assert(ArchiveFormatBound==PreprocessBound);
static_assert(ArchiveFormatBound==QfFormatBound);
static_assert(ArchiveFormatBound==crown2::EntropyV3FormatBound);

class Invalid : public std::runtime_error {
public:
    explicit Invalid(const std::string& reason) : std::runtime_error(reason) {}
};

void require(bool condition,const char* reason) {
    if (!condition) throw Invalid(reason);
}

bool valid_entropy(Entropy entropy) {
    return entropy==Entropy::V3 || entropy==Entropy::QF ||
           entropy==Entropy::QF4 || entropy==Entropy::QF6 || entropy==Entropy::QFCdf;
}

bool valid_filter(Filter filter) {
    return filter==Filter::Plain || filter==Filter::E8E9 || filter==Filter::Dictionary;
}

std::uint32_t sampling(std::uint32_t n) {
    const std::uint32_t distance=(n+MaxIndexes-1)/MaxIndexes;
    std::uint32_t r=2;
    while (r<distance) r<<=1;
    return r;
}

#if defined(AX_BWT_HW_CRC)
constexpr std::size_t CrcSegment = 2048;
constexpr std::uint32_t CrcPolynomial = 0x82f63b78u;
using CrcBasis = std::array<std::uint32_t,32>;
using CrcShift = std::array<std::array<std::uint32_t,256>,4>;

constexpr std::uint32_t apply_crc_basis(const CrcBasis& basis,std::uint32_t value) {
    std::uint32_t result = 0;
    for (unsigned bit=0;bit<32;++bit) {
        if ((value >> bit) & 1u) result ^= basis[bit];
    }
    return result;
}

constexpr CrcBasis crc_segment_basis() {
    CrcBasis basis{};
    for (unsigned bit=0;bit<32;++bit) {
        std::uint32_t state = 1u << bit;
        for (std::size_t i=0;i<8*CrcSegment;++i)
            state = (state >> 1) ^ (CrcPolynomial & (0u - (state & 1u)));
        basis[bit] = state;
    }
    return basis;
}

constexpr CrcShift crc_shift_table(const CrcBasis& basis) {
    CrcShift table{};
    for (unsigned byte=0;byte<4;++byte)
        for (unsigned value=0;value<256;++value)
            table[byte][value] = apply_crc_basis(basis,value << (8*byte));
    return table;
}

constexpr auto CrcSegmentBasis = crc_segment_basis();
constexpr auto CrcShiftOne = crc_shift_table(CrcSegmentBasis);
constexpr auto CrcShiftTwo = [] {
    CrcBasis twice{};
    for (unsigned bit=0;bit<32;++bit)
        twice[bit] = apply_crc_basis(CrcSegmentBasis,CrcSegmentBasis[bit]);
    return crc_shift_table(twice);
}();

std::uint32_t shift_crc(const CrcShift& table,std::uint32_t crc) {
    return table[0][crc & 255] ^ table[1][(crc >> 8) & 255] ^
           table[2][(crc >> 16) & 255] ^ table[3][crc >> 24];
}

std::uint32_t crc_word(std::uint32_t crc,const std::uint8_t* data) {
    std::uint64_t word;
    std::memcpy(&word,data,sizeof(word));
    return static_cast<std::uint32_t>(_mm_crc32_u64(crc,word));
}

std::uint32_t crc32c(const std::uint8_t* data,std::size_t n) {
    std::uint32_t crc=~std::uint32_t{0};
    while (n>=3*CrcSegment) {
        std::uint32_t middle = 0, last = 0;
        for (std::size_t i=0;i<CrcSegment;i+=8) {
            crc = crc_word(crc,data+i);
            middle = crc_word(middle,data+CrcSegment+i);
            last = crc_word(last,data+2*CrcSegment+i);
        }
        // The middle and last chains start at zero. Advance each earlier
        // CRC by the number of bytes still following it before combining.
        crc = shift_crc(CrcShiftTwo,crc) ^ shift_crc(CrcShiftOne,middle) ^ last;
        data+=3*CrcSegment;
        n-=3*CrcSegment;
    }
    while (n>=8) {
        crc=crc_word(crc,data);
        data+=8;
        n-=8;
    }
    while (n!=0) {crc=_mm_crc32_u8(crc,*data++);--n;}
    return ~crc;
}
#else
// aceapex (BWT-1): hosts without SSE4.2 - the same CRC-32C (polynomial CrcPolynomial, reflected), one byte at a time
#if defined(AX_BWT_ARM_CRC)
#if defined(__ARM_FEATURE_CRC32)
std::uint32_t crc32c_arm(const std::uint8_t* data,std::size_t n) {
#else
__attribute__((target("+crc"))) std::uint32_t crc32c_arm(const std::uint8_t* data,std::size_t n) {
#endif
    std::uint32_t crc=~std::uint32_t{0};
    while (n>=8) { std::uint64_t w; std::memcpy(&w,data,8); crc=__crc32cd(crc,w); data+=8; n-=8; }
    while (n!=0) { crc=__crc32cb(crc,*data++); --n; }
    return ~crc;
}
bool arm_crc_available() {
#if defined(__ARM_FEATURE_CRC32)
    return true;
#else
    static const bool yes=(getauxval(AT_HWCAP)&HWCAP_CRC32)!=0; return yes;
#endif
}
#endif
std::uint32_t crc32c_table(const std::uint8_t* data,std::size_t n);
std::uint32_t crc32c(const std::uint8_t* data,std::size_t n) {
#if defined(AX_BWT_ARM_CRC)
    if (arm_crc_available()) return crc32c_arm(data,n);   // BWT-ARM-1: the same values as the table
#endif
    return crc32c_table(data,n);
}
std::uint32_t crc32c_table(const std::uint8_t* data,std::size_t n) {
    static const std::array<std::uint32_t,256> table = [] {
        std::array<std::uint32_t,256> t{};
        for (std::uint32_t i=0;i<256;++i) { std::uint32_t c=i; for (int k=0;k<8;++k) c=(c>>1)^(0x82f63b78u&(0u-(c&1u))); t[i]=c; }
        return t; }();
    std::uint32_t crc=~std::uint32_t{0};
    while (n!=0) { crc=(crc>>8)^table[(crc^*data++)&255u]; --n; }
    return ~crc;
}
#endif

std::uint32_t crc32c(const Bytes& bytes) {
    return crc32c(bytes.data(),bytes.size());
}

std::uint32_t get32(const Bytes& bytes,std::size_t offset) {
    require(offset<=bytes.size() && bytes.size()-offset>=4,"truncated full archive uint32");
    std::uint32_t value=0;
    for (std::uint32_t i=0;i<4;++i) value|=std::uint32_t{bytes[offset+i]}<<(8*i);
    return value;
}

void set32(Bytes& bytes,std::size_t offset,std::uint32_t value) {
    require(offset<=bytes.size() && bytes.size()-offset>=4,"full archive uint32 write exceeds frame");
    for (std::uint32_t i=0;i<4;++i) bytes[offset+i]=static_cast<std::uint8_t>(value>>(8*i));
}

void put32(Bytes& bytes,std::uint32_t value) {
    for (std::uint32_t i=0;i<4;++i) bytes.push_back(static_cast<std::uint8_t>(value>>(8*i)));
}

std::uint32_t header_crc(const Bytes& frame) {
    require(frame.size()>=ArchiveHeaderBytes,"full archive lacks header");
    std::array<std::uint8_t,ArchiveHeaderBytes> header;
    std::copy_n(frame.begin(),ArchiveHeaderBytes,header.begin());
    std::fill(header.begin()+48,header.begin()+52,0);
    return crc32c(header.data(),header.size());
}

bool entropy_encode(const Bytes& bwt,Entropy entropy,Bytes& payload,std::string& error) {
    if (entropy==Entropy::V3)
        return crown2::entropy_v3_encode(bwt,crown2::EntropyV3Config{256,5},payload,error);
    if (entropy==Entropy::QF) return qf_encode(bwt,payload,error);
    if (entropy==Entropy::QFCdf)
        return qf_encode_variant(bwt,QfRankSuffix::Categorical,payload,error);
    return qf_encode_variant(bwt,entropy==Entropy::QF4 ? QfRankSuffix::UniformFrom4 :
                                                     QfRankSuffix::UniformFrom6,payload,error);
}

bool entropy_decode(const Bytes& payload,Entropy entropy,std::uint32_t n,
                    Bytes& output,std::string& error) {
    if (entropy==Entropy::V3) return crown2::entropy_v3_decode(payload,n,output,error);
    if (entropy==Entropy::QF) return qf_decode(payload,n,output,error);
    if (entropy==Entropy::QFCdf)
        return qf_decode_variant(payload,n,QfRankSuffix::Categorical,output,error);
    return qf_decode_variant(payload,n,entropy==Entropy::QF4 ? QfRankSuffix::UniformFrom4 :
                                                           QfRankSuffix::UniformFrom6,output,error);
}

// TRINITY-BWTENC-1: candidate() split in two - prepare (preprocess + libsais forward, independent of the entropy coder) and finish
// (entropy encode + frame) - so the two entropy coders of enc_block share one preprocess and one BWT per filter. Same bytes.
bool prepare(const Bytes& original,Filter filter,crown2h23::Bytes& preprocessed,crown2::LibraryBwtImage& image,
             std::uint32_t& m,CandidateStats& stats,bool skip_identity=false) {
    stats.filter=filter;
    stats.state=CandidateState::Inapplicable;
    stats.trans_n=0;
    stats.packet_bytes=0;
    std::string detail;
    const bool transformed=transform(original,filter,preprocessed,detail);
    if (!transformed) {
        if (filter==Filter::Dictionary && detail.empty()) return false;
        if (filter==Filter::Dictionary && detail=="preprocess output exceeds format bound") {
            stats.state=CandidateState::OutputCap;
            return false;
        }
        throw Invalid("full archive preprocessing failed: "+detail);
    }
    if (preprocessed.size()>=ArchiveFormatBound) {
        stats.state=CandidateState::OutputCap;
        return false;
    }
    // TRINITY-BWTENC-1: an E8E9 transform that changed nothing gives the Plain candidate's frame with a higher filter id, which
    // the tie rule never picks over Plain - skip its BWT and entropy encodes (same archive bytes)
    if (skip_identity && preprocessed==original) return false;
    m=static_cast<std::uint32_t>(preprocessed.size());
    const auto r=sampling(m);
    const bool bwt_ok=crown2::library_bwt_encode(preprocessed,r,image,detail);
    if (!bwt_ok) throw Invalid("full archive libsais forward failed: "+detail);
    require(image.n==m && image.r==r && image.bwt.size()==m && image.indexes.size()<=MaxIndexes,
            "full archive libsais forward metadata differs");
    return true;
}

bool finish(const Bytes& original,Entropy entropy,Filter filter,std::uint32_t original_crc,
            const crown2::LibraryBwtImage& image,std::uint32_t m,Bytes& frame,CandidateStats& stats) {
    std::string detail;
    const auto r=image.r;
    Bytes payload;
    const bool entropy_ok=entropy_encode(image.bwt,entropy,payload,detail);
    if (!entropy_ok) throw Invalid("full archive entropy encode failed: "+detail);
    require(payload.size()>=8 && payload.size()<=std::size_t{m}+EntropySlack,
            "full archive entropy payload exceeds RAW fallback bound");
    const std::size_t frame_n=ArchiveHeaderBytes+4*image.indexes.size()+payload.size();
    require(frame_n<=std::numeric_limits<std::uint32_t>::max(),"full archive size exceeds uint32");
    Bytes encoded(ArchiveHeaderBytes,0);
    encoded.reserve(frame_n);
    std::copy(Magic.begin(),Magic.end(),encoded.begin());
    for (const auto index:image.indexes) {
        require(index>0 && static_cast<std::uint32_t>(index)<=m,
                "full archive forward auxiliary index is out of range");
        put32(encoded,static_cast<std::uint32_t>(index));
    }
    encoded.insert(encoded.end(),payload.begin(),payload.end());
    set32(encoded,8,static_cast<std::uint32_t>(original.size()));
    set32(encoded,12,m);
    set32(encoded,16,static_cast<std::uint32_t>(frame_n));
    set32(encoded,20,static_cast<std::uint32_t>(payload.size()));
    set32(encoded,24,r);
    set32(encoded,28,static_cast<std::uint32_t>(image.indexes.size()));
    set32(encoded,32,static_cast<std::uint32_t>(filter));
    set32(encoded,36,static_cast<std::uint32_t>(entropy));
    set32(encoded,40,original_crc);
    set32(encoded,44,crc32c(encoded.data()+ArchiveHeaderBytes,encoded.size()-ArchiveHeaderBytes));
    set32(encoded,48,header_crc(encoded));
    require(encoded.size()==frame_n,"full archive internal frame accounting differs");
    stats.state=CandidateState::Encoded;
    stats.trans_n=m;
    stats.packet_bytes=static_cast<std::uint32_t>(frame_n);
    frame.swap(encoded);
    return true;
}

bool candidate(const Bytes& original,Entropy entropy,Filter filter,
               std::uint32_t original_crc,Bytes& frame,CandidateStats& stats) {
    Bytes preprocessed; crown2::LibraryBwtImage image; std::uint32_t m=0;
    if (!prepare(original,filter,preprocessed,image,m,stats)) return false;
    return finish(original,entropy,filter,original_crc,image,m,frame,stats);
}

void check_encode(const Bytes& input,Entropy entropy,const Bytes& frame) {
    require(std::addressof(input)!=std::addressof(frame),"full archive input/frame vectors alias");
    require(input.size()<ArchiveFormatBound,"full archive original exceeds the strict format bound");
    require(valid_entropy(entropy),"unsupported full archive entropy ID");
}

} // namespace

bool encode(const Bytes& input,Entropy entropy,Bytes& frame,
            ArchiveChoice& choice,std::string& error) {
    error.clear();
    try {
        check_encode(input,entropy,frame);
        const auto original_crc=crc32c(input);
        ArchiveChoice selected;
        selected.entropy=entropy;
        selected.orig_n=static_cast<std::uint32_t>(input.size());
        Bytes best;
        bool have_best=false;
        for (const auto filter:Filters) {
            CandidateStats stats;
            Bytes encoded;
            const bool applicable=candidate(input,entropy,filter,original_crc,encoded,stats);
            selected.candidates.push_back(stats);
            if (!applicable) continue;
            if (!have_best || encoded.size()<best.size() ||
                (encoded.size()==best.size() && static_cast<std::uint32_t>(filter)<
                                                     static_cast<std::uint32_t>(selected.filter))) {
                have_best=true;
                selected.filter=filter;
                selected.trans_n=stats.trans_n;
                selected.packet_bytes=stats.packet_bytes;
                best.swap(encoded);
            }
        }
        require(have_best,"full archive encoder has no representable candidate");
        frame.swap(best);
        choice=std::move(selected);
        return true;
    } catch (const Invalid& invalid) {error=invalid.what();}
      catch (const std::bad_alloc&) {error="full archive encode allocation failed";}
      catch (const std::length_error&) {error="full archive encode allocation length invalid";}
    return false;
}

// TRINITY-BWTENC-1: both entropy coders over one preprocess + one BWT per filter; each coder's selection exactly as encode()
bool encode_pair(const Bytes& input,const Entropy* ent,int ne,Bytes* frames,ArchiveChoice* choices,std::string& error) {
    error.clear();
    struct CacheScope { ~CacheScope() { qf_transform_cache_clear(); } } cache_scope;   // BWTENC-2: the QF transforms of this block only
    try {
        for (int e=0;e<ne;++e) check_encode(input,ent[e],frames[e]);
        const auto original_crc=crc32c(input);
        std::vector<ArchiveChoice> sel(ne); std::vector<Bytes> best(ne); std::vector<bool> have(ne,false);
        for (int e=0;e<ne;++e) { sel[e].entropy=ent[e]; sel[e].orig_n=static_cast<std::uint32_t>(input.size()); }
        for (const auto filter:Filters) {
            CandidateStats base; Bytes preprocessed; crown2::LibraryBwtImage image; std::uint32_t m=0;
            const bool applicable=prepare(input,filter,preprocessed,image,m,base,filter==Filter::E8E9);
            for (int e=0;e<ne;++e) {
                CandidateStats stats=base; Bytes encoded;
                const bool ok=applicable && finish(input,ent[e],filter,original_crc,image,m,encoded,stats);
                sel[e].candidates.push_back(stats);
                if (!ok) continue;
                if (!have[e] || encoded.size()<best[e].size() ||
                    (encoded.size()==best[e].size() && static_cast<std::uint32_t>(filter)<static_cast<std::uint32_t>(sel[e].filter))) {
                    have[e]=true; sel[e].filter=filter; sel[e].trans_n=stats.trans_n; sel[e].packet_bytes=stats.packet_bytes; best[e].swap(encoded);
                }
            }
        }
        for (int e=0;e<ne;++e) { require(have[e],"full archive encoder has no representable candidate"); frames[e].swap(best[e]); choices[e]=std::move(sel[e]); }
        return true;
    } catch (const Invalid& invalid) {error=invalid.what();}
      catch (const std::bad_alloc&) {error="full archive encode allocation failed";}
      catch (const std::length_error&) {error="full archive encode allocation length invalid";}
    return false;
}

bool encode_forced_for_control(const Bytes& input,Entropy entropy,Filter filter,
                               Bytes& frame,ArchiveChoice& choice,std::string& error) {
    error.clear();
    try {
        check_encode(input,entropy,frame);
        require(valid_filter(filter),"unsupported forced full archive filter ID");
        ArchiveChoice selected;
        selected.entropy=entropy;
        selected.filter=filter;
        selected.orig_n=static_cast<std::uint32_t>(input.size());
        CandidateStats stats;
        Bytes encoded;
        const bool applicable=candidate(input,entropy,filter,crc32c(input),encoded,stats);
        selected.candidates.push_back(stats);
        if (!applicable) {
            choice=std::move(selected);
            return false;
        }
        selected.trans_n=stats.trans_n;
        selected.packet_bytes=stats.packet_bytes;
        frame.swap(encoded);
        choice=std::move(selected);
        return true;
    } catch (const Invalid& invalid) {error=invalid.what();}
      catch (const std::bad_alloc&) {error="forced full archive allocation failed";}
      catch (const std::length_error&) {error="forced full archive allocation length invalid";}
    return false;
}

bool decode(const Bytes& frame,std::uint32_t expected_n,Bytes& output,std::string& error) {
    error.clear();
    try {
        require(std::addressof(frame)!=std::addressof(output),"full archive frame/output vectors alias");
        require(expected_n<ArchiveFormatBound,"full archive expected output exceeds the strict format bound");
        require(frame.size()>=ArchiveHeaderBytes &&
                frame.size()<=std::size_t{ArchiveHeaderBytes}+4*MaxIndexes+ArchiveFormatBound+EntropySlack,
                "full archive input length exceeds bounded framing");
        require(std::equal(Magic.begin(),Magic.end(),frame.begin()),"full archive magic/version differs");
        require(header_crc(frame)==get32(frame,48),"full archive header CRC differs");
        const auto n=get32(frame,8),m=get32(frame,12),frame_n=get32(frame,16),entropy_n=get32(frame,20);
        const auto r=get32(frame,24),count=get32(frame,28),filter_id=get32(frame,32),entropy_id=get32(frame,36);
        const auto original_crc=get32(frame,40),body_crc=get32(frame,44);
        require(n==expected_n && n<ArchiveFormatBound && m<ArchiveFormatBound,
                "full archive protected original/transformed length differs or exceeds bound");
        require(frame_n==frame.size() && count<=MaxIndexes && entropy_n>=8 &&
                entropy_n<=std::uint64_t{m}+EntropySlack &&
                std::uint64_t{ArchiveHeaderBytes}+4*std::uint64_t{count}+entropy_n==frame.size(),
                "full archive exact length/index/payload accounting differs");
        require(get32(frame,52)==0 && get32(frame,56)==0 && get32(frame,60)==0,
                "full archive reserved header fields are nonzero");
        require(filter_id<=static_cast<std::uint32_t>(Filter::Dictionary) &&
                entropy_id<=static_cast<std::uint32_t>(Entropy::QFCdf),
                "unsupported full archive filter/entropy ID");
        const auto filter=static_cast<Filter>(filter_id);
        const auto entropy=static_cast<Entropy>(entropy_id);
        require(filter==Filter::Dictionary || m==n,"length-preserving full archive filter changed size");
        require(r==sampling(m) && r>=2 && (r&(r-1))==0,
                "full archive sampling rate is not the fixed canonical value");
        const auto expected_count=m==0 ? 0u : 1+(m-1)/r;
        require(count==expected_count,"full archive auxiliary index count differs from transformed length/rate");
        require(crc32c(frame.data()+ArchiveHeaderBytes,frame.size()-ArchiveHeaderBytes)==body_crc,
                "full archive body CRC differs");
        std::array<std::int32_t,MaxIndexes> indexes;
        for (std::uint32_t i=0;i<count;++i) {
            const auto index=get32(frame,ArchiveHeaderBytes+4*i);
            require(index>=1 && index<=m,"full archive auxiliary index is outside 1..transformed_n");
            for (std::uint32_t j=0;j<i;++j)
                require(static_cast<std::uint32_t>(indexes[j])!=index,"full archive auxiliary indexes are duplicated");
            indexes[i]=static_cast<std::int32_t>(index);
        }
        // No payload/model/vector allocation has happened before all framing,
        // integrity and auxiliary-index checks above.
        const std::size_t payload_start=ArchiveHeaderBytes+4*std::size_t{count};
        Bytes payload(frame.begin()+payload_start,frame.end());
        crown2::LibraryBwtImage image;
        image.n=m;
        image.r=r;
        image.indexes.assign(indexes.begin(),indexes.begin()+count);
        Bytes intermediate;
        Bytes& working=filter==Filter::Plain ? output : intermediate;
        std::string detail;
        const bool entropy_ok=entropy_decode(payload,entropy,m,working,detail);
        if (!entropy_ok) throw Invalid("full archive entropy decode failed: "+detail);
        require(working.size()==m,"full archive entropy output length differs");
        const bool inverse_ok=crown2::library_bwt_decode_inplace(image,working,detail);
        if (!inverse_ok) throw Invalid("full archive libsais inverse failed: "+detail);
        if (filter!=Filter::Plain) {
            const bool filter_ok=untransform(working,filter,n,output,detail);
            if (!filter_ok) throw Invalid("full archive preprocessing inverse failed: "+detail);
        }
        require(output.size()==n && crc32c(output)==original_crc,"full archive restored original CRC/length differs");
        return true;
    } catch (const Invalid& invalid) {error=invalid.what();}
      catch (const std::bad_alloc&) {error="full archive decode allocation failed";}
      catch (const std::length_error&) {error="full archive decode allocation length invalid";}
    return false;
}

} // namespace crown2h23
