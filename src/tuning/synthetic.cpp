#include "tuning/synthetic.hpp"
#include <openssl/hmac.h>
#include <algorithm>
#include <limits>
#include <random>
#include <stdexcept>
#include <sstream>
#include <map>

namespace scan {
namespace {
constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-";
constexpr unsigned char fake_key[] = "scanner-public-synthetic-calibration-key-v1";
constexpr char corpus_alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_{}();= \n./\"";
void put(std::vector<unsigned char>& out, U value, std::size_t n) {
    for (std::size_t i=0;i<n;++i) out.push_back(static_cast<unsigned char>(value>>(i*8)));
}
}

std::vector<std::pair<std::size_t,std::size_t>> parse_length_histogram(const Options& o){
    if(o.length_histogram.empty())return {};
    std::map<std::size_t,std::size_t> values;
    auto number=[](const std::string& s){if(s.empty()||s.find_first_not_of("0123456789")!=s.npos)throw std::runtime_error("invalid length histogram");return std::size_t(std::stoull(s));};
    std::size_t total=0;std::istringstream in(o.length_histogram);std::string item;
    while(std::getline(in,item,',')){
        auto colon=item.find(':');if(colon==item.npos)throw std::runtime_error("invalid length histogram");
        auto len=number(item.substr(0,colon)),n=number(item.substr(colon+1));
        if(!len||len>255||len>o.max_secret||!n||n>o.count-total)throw std::runtime_error("invalid length histogram dimensions");
        total+=n;values[len]+=n;
    }
    if(total!=o.count||values.begin()->first!=o.shortest)throw std::runtime_error("histogram must match count and declared minimum length");
    return {values.begin(),values.end()};
}
std::size_t SyntheticCatalog::length(std::size_t id) const { return lengths_.empty()?(mixed_ ? std::min(max_length_,length_+(id%3)*8) : length_):lengths_[id]; }

void SyntheticCatalog::token(std::size_t id, std::array<unsigned char,MaxLength>& out) const {
    U state = mix(U(id) + 0x123456789abcdef0ULL);
    for (std::size_t i=0;i<length(id);++i) {
        if (i%10==0) state=mix(state+0x9e3779b97f4a7c15ULL);
        out[i]=alphabet[(state>>((i%10)*6))&63];
    }
}

SyntheticCatalog::SyntheticCatalog(const Options& options, U corpus_seed, bool mixed_lengths)
    : count_(options.count),
      length_(std::min(options.max_secret,std::max({std::size_t(32),std::min(options.shortest,MaxLength),options.fixed("--anchor-bytes")?std::min(options.anchor,options.shortest):std::size_t(0)}))),
      max_length_(std::min(MaxLength,options.max_secret)), mixed_(mixed_lengths), tags_(count_), data_(options.tune_mib*1024*1024) {
    auto hist=parse_length_histogram(options);
    if(!hist.empty()){length_=hist.front().first;lengths_.reserve(count_);for(auto [n,c]:hist)lengths_.insert(lengths_.end(),c,static_cast<std::uint16_t>(n));std::mt19937 gen(9950);std::shuffle(lengths_.begin(),lengths_.end(),gen);}
    std::array<unsigned char,MaxLength> pattern{};
    for (std::size_t i=0;i<count_;++i) {
        token(i,pattern);
        unsigned len=0;
        if(!HMAC(EVP_sha256(),fake_key,sizeof(fake_key)-1,pattern.data(),length(i),tags_[i].data(),&len)||len!=32)
            throw std::runtime_error("synthetic HMAC failed");
    }
    std::mt19937_64 rng(corpus_seed);
    for (std::size_t i=0;i<data_.size();) {
        U random=rng();
        for (unsigned j=0;j<8&&i<data_.size();++j,++i)
            data_[i]=corpus_alphabet[(random>>(8*j)&255)%(sizeof(corpus_alphabet)-1)];
    }
    // Controlled positive matches at distributed offsets. The candidate
    // scans must all agree on hit count and checksum, including short/duplicate
    // synthetic patterns and overlaps.
    const auto injections=std::min<std::size_t>(64,count_);
    for (std::size_t i=0;i<injections;++i) {
        const auto id=i*(count_/injections);
        token(id,pattern);
        const auto offset=(data_.size()-length(id))*i/injections;
        std::copy_n(pattern.begin(),length(id),data_.begin()+offset);
        ++expected_.hits; expected_.checksum+=U(offset)*1000003+id;
    }
}

std::vector<unsigned char> SyntheticCatalog::registry(const Plan& p) const {
    if (p.opts.count!=count_||p.anchor>length_)
        throw std::runtime_error("synthetic registry plan mismatch");
    std::vector<unsigned char> out;
    out.reserve(128+count_*44+p.wm_bytes());
    out.insert(out.end(),{'R','K','S','3'});
    put(out,count_,4);put(out,p.anchor,4);put(out,p.opts.base,8);
    put(out,p.wm_q,4);put(out,p.wm_slots,8);put(out,p.wm_bits,4);put(out,p.wm_slots?p.opts.wm_probes:0,4);
    put(out,sizeof(fake_key)-1,4);out.insert(out.end(),fake_key,fake_key+sizeof(fake_key)-1);

    const unsigned maximum=p.wm_slots?static_cast<unsigned>(p.anchor-p.wm_q+1):0;
    const unsigned bits=static_cast<unsigned>(p.wm_bits),levels=(1u<<bits)-1,per_byte=8/bits;
    std::array<unsigned,256> decode{},encode{};
    for(unsigned i=0;i<=levels;++i){
        if(maximum<=levels)decode[i]=std::min(i,maximum);
        else if(levels==1)decode[i]=i?maximum:0;
        else decode[i]=i?1+(i-1)*(maximum-1)/(levels-1):0;
    }
    for(unsigned step=0;step<=maximum;++step)
        for(unsigned c=0;c<=levels&& (maximum>levels||c<=maximum);++c)
            if(decode[c]<=step)encode[step]=c;
    unsigned initial=0;
    for(unsigned j=0;j<per_byte;++j)initial|=encode[maximum]<<(j*bits);
    std::vector<unsigned char> shift(p.wm_bytes(),static_cast<unsigned char>(initial));
    const auto mask=p.wm_slots-1;
    std::array<unsigned char,MaxLength> pattern{};
    for(std::size_t i=0;i<count_;++i){
        token(i,pattern);
        U anchor=0;
        for(std::size_t j=0;j<p.anchor;++j)anchor=anchor*p.opts.base+pattern[j];
        put(out,anchor,8);put(out,length(i),4);
        out.insert(out.end(),tags_[i].begin(),tags_[i].end());
        for(unsigned j=0;j<maximum;++j){
            U q=0;
            for(std::size_t k=0;k<p.wm_q;++k)q|=U(pattern[j+k])<<(k*8);
            const U hash=mix(q),stride=(hash>>32)|1;
            const auto code=encode[maximum-1-j];
            for(std::size_t probe=0;probe<p.opts.wm_probes;++probe){
                const auto slot=(hash+probe*stride)&mask;
                const auto byte=slot/per_byte,offset=(slot%per_byte)*bits;
                auto old=shift[byte];
                if(code<((old>>offset)&levels))
                    shift[byte]=static_cast<unsigned char>((old&~(levels<<offset))|(code<<offset));
            }
        }
    }
    out.insert(out.end(),shift.begin(),shift.end());
    return out;
}

}
