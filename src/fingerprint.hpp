#pragma once
#include "algorithm.hpp"
#include <openssl/hmac.h>
#include <array>
#include <bit>
#include <stdexcept>

namespace scan {
class FingerprintIndex {
    struct Record {U anchor;std::uint32_t len;std::array<unsigned char,32> mac;};
    std::vector<Record> records_;
    std::vector<unsigned char> key_;
    std::vector<U> keys_;
    std::vector<std::int32_t> heads_,next_;
    std::vector<std::uint32_t> slots_,ranks_;
    std::vector<U> occupied_;
    U id_mask_=0;
    unsigned id_bits_=0,tag_bits_=0;
    std::size_t mask_=0;
public:
    explicit FingerprintIndex(const Plan& p);
    ~FingerprintIndex(){if(!key_.empty())OPENSSL_cleanse(key_.data(),key_.size());}
    FingerprintIndex(const FingerprintIndex&)=delete;
    FingerprintIndex& operator=(const FingerprintIndex&)=delete;
    std::size_t size()const{return records_.size();}
    U anchor(std::size_t i)const{return records_[i].anchor;}
    std::size_t bytes()const;
    template<int Layout> inline int lookup(U h,U m)const{
        std::size_t k=m&mask_;
        if constexpr(Layout==2){
            const auto tag=std::uint32_t(m>>(64-tag_bits_));
            for(;;){
                auto word=k>>6;U bit=U(1)<<(k&63), flags=occupied_[word];
                if(!(flags&bit))return -1;
                auto slot=slots_[ranks_[word]+std::popcount(flags&(bit-1))];
                if((slot>>id_bits_)==tag&&records_[(slot&id_mask_)-1].anchor==h)return int(slot&id_mask_)-1;
                k=(k+1)&mask_;
            }
        }else if constexpr(Layout==1){
            std::uint32_t tag=std::uint32_t(m>>(64-tag_bits_)),slot=slots_[k];
            while(slot&&((slot>>id_bits_)!=tag||records_[(slot&id_mask_)-1].anchor!=h)){
                k=(k+1)&mask_;slot=slots_[k];
            }
            return int(slot&id_mask_)-1;
        }else{
            int id=heads_[k];
            while(id!=-1&&keys_[k]!=h){k=(k+1)&mask_;id=heads_[k];}
            return id;
        }
    }
    inline void verify(int id,std::span<const unsigned char> data,std::size_t i,Result& out)const{
        for(;id!=-1;id=next_[id]){
            const auto& r=records_[id];if(r.len>data.size()-i)continue;
            out.candidates++;unsigned char mac[32];unsigned len=0;
            if(!HMAC(EVP_sha256(),key_.data(),int(key_.size()),data.data()+i,r.len,mac,&len)||len!=32)throw std::runtime_error("HMAC failed");
            if(CRYPTO_memcmp(mac,r.mac.data(),32)==0){out.hits++;out.checksum+=U(i)*1000003+U(id);}
        }
    }
};
class BitFilter {
    std::vector<U> words_;
    unsigned probes_;
    template<bool Single> inline U mask(U m)const{
        unsigned b=m>>58;
        U v=U(1)<<b;
        if constexpr(!Single){unsigned step=((m>>32)&63)|1;for(unsigned i=1;i<probes_;i++)v|=U(1)<<((b+i*step)&63);}
        return v;
    }
public:
    BitFilter(const Plan& p,const FingerprintIndex& idx);
    template<bool Single> inline bool may_contain(U m)const{U bits=mask<Single>(m);return (words_[m&(words_.size()-1)]&bits)==bits;}
    std::size_t bytes()const{return words_.size()*sizeof(U);}
    bool single()const{return probes_==1;}
};
class RabinKarpAlgorithm : public ISearchAlgorithm{
protected:
    FingerprintIndex idx_;
    std::size_t w_;
    U base_,power_=1;
    int layout_;
    template<int Layout,int FilterMode> inline Result scan(std::span<const unsigned char> data,std::size_t begin,std::size_t end,const BitFilter* filter)const{
        Result r;
        if(data.size()<w_)return r;end=std::min(end,data.size()-w_+1);if(begin>=end)return r;
        const auto* d=data.data();U h=0;for(std::size_t j=0;j<w_;j++)h=h*base_+d[begin+j];
        for(std::size_t i=begin;;i++){
            U m=mix(h);
            bool go=true;
            if constexpr(FilterMode==1)go=filter->may_contain<true>(m);
            if constexpr(FilterMode==2)go=filter->may_contain<false>(m);
            if(go){auto id=idx_.lookup<Layout>(h,m);if(id!=-1)idx_.verify(id,data,i,r);}
            if(i+1==end)break;
            h=(h-U(d[i])*power_)*base_+d[i+w_];
        }
        return r;
    }
public:
    explicit RabinKarpAlgorithm(const Plan& p):idx_(p),w_(p.anchor),base_(p.opts.base),layout_(p.opts.index_layout=="bitmap"?2:p.opts.index_layout=="packed"?1:0){for(std::size_t j=1;j<w_;j++)power_*=base_;}
    Result search(std::span<const unsigned char> data,std::size_t begin,std::size_t end)const override{
        if(layout_==2)return scan<2,0>(data,begin,end,nullptr);
        return layout_==1?scan<1,0>(data,begin,end,nullptr):scan<0,0>(data,begin,end,nullptr);
    }
    std::size_t index_bytes()const override{return idx_.bytes();}
};
class FilteredRabinKarpAlgorithm final : public RabinKarpAlgorithm {
    BitFilter filter_;
public:
    explicit FilteredRabinKarpAlgorithm(const Plan& p):RabinKarpAlgorithm(p),filter_(p,idx_){}
    Result search(std::span<const unsigned char> data,std::size_t begin,std::size_t end)const override{
        if(layout_==2)return filter_.single()?scan<2,1>(data,begin,end,&filter_):scan<2,2>(data,begin,end,&filter_);
        if(layout_==1)return filter_.single()?scan<1,1>(data,begin,end,&filter_):scan<1,2>(data,begin,end,&filter_);
        return filter_.single()?scan<0,1>(data,begin,end,&filter_):scan<0,2>(data,begin,end,&filter_);
    }
    std::size_t index_bytes()const override{return idx_.bytes()+filter_.bytes();}
};
class WuManberAlgorithm final : public ISearchAlgorithm {
    FingerprintIndex idx_;
    std::vector<unsigned char> shifts_;
    std::size_t w_,q_;
    U base_;
    int layout_;
    template<std::size_t Q> static inline U block(const unsigned char* p){U x=0;for(std::size_t j=0;j<Q;j++)x|=U(p[j])<<(j*8);return x;}
    template<int Layout,std::size_t Q> Result scan(std::span<const unsigned char> data,std::size_t begin,std::size_t end)const{
        Result r;if(data.size()<w_)return r;end=std::min(end,data.size()-w_+1);if(begin>=end)return r;
        const auto* d=data.data();
        for(std::size_t i=begin;i<end;){
            unsigned shift=shifts_[mix(block<Q>(d+i+w_-Q))&(shifts_.size()-1)];
            if(shift){i+=std::min<std::size_t>(shift,end-i);continue;}
            U h=0;for(std::size_t j=0;j<w_;j++)h=h*base_+d[i+j];
            int id=idx_.lookup<Layout>(h,mix(h));if(id!=-1)idx_.verify(id,data,i,r);++i;
        }
        return r;
    }
    template<int Layout> Result dispatch(std::span<const unsigned char> d,std::size_t a,std::size_t b)const{
#define CASE(n) case n:return scan<Layout,n>(d,a,b)
        switch(q_){CASE(1);CASE(2);CASE(3);CASE(4);CASE(5);CASE(6);CASE(7);CASE(8);default:throw std::runtime_error("invalid WM block");}
#undef CASE
    }
public:
    explicit WuManberAlgorithm(const Plan& p);
    Result search(std::span<const unsigned char> data,std::size_t begin,std::size_t end)const override{
        if(layout_==2)return dispatch<2>(data,begin,end);
        return layout_==1?dispatch<1>(data,begin,end):dispatch<0>(data,begin,end);
    }
    std::size_t index_bytes()const override{return idx_.bytes()+shifts_.size();}
};
}
