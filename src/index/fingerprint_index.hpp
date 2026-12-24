#pragma once
#include "core/algorithm.hpp"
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
    explicit FingerprintIndex(const Plan& p, RegistryReader& registry);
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
}
