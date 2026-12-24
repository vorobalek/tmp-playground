#include "index/fingerprint_index.hpp"
#include "io/registry.hpp"
#include <limits>
namespace scan {
FingerprintIndex::FingerprintIndex(const Plan& p, RegistryReader& registry){
    registry.magic("RKS3");
    if(registry.read_u(4)!=p.opts.count||registry.read_u(4)!=p.anchor||registry.read_u(8)!=p.opts.base||registry.read_u(4)!=p.wm_q||registry.read_u(8)!=p.wm_slots||registry.read_u(4)!=p.wm_bits||registry.read_u(4)!=(p.wm_slots?p.opts.wm_probes:0))
        throw std::runtime_error("registry dimensions don't match plan");
    auto keylen=registry.read_u(4);if(keylen<16||keylen>1024)throw std::runtime_error("HMAC key length");
    key_.resize(keylen);registry.read_exact(key_.data(),keylen);
    records_.reserve(p.opts.count);next_.resize(p.opts.count);
    mask_=p.slots-1;id_bits_=unsigned(p.id_bits);tag_bits_=32-id_bits_;id_mask_=(U(1)<<id_bits_)-1;
    bool packed=p.opts.index_layout!="flat";
    if(packed)slots_.resize(p.slots);else{keys_.resize(p.slots);heads_.assign(p.slots,-1);}
    for(std::size_t i=0;i<p.opts.count;i++){
        Record r;r.anchor=registry.read_u(8);r.len=std::uint32_t(registry.read_u(4));
        if(r.len<p.anchor||r.len>p.opts.max_secret)throw std::runtime_error("invalid length in registry");
        registry.read_exact(r.mac.data(),r.mac.size());records_.push_back(r);
        U m=mix(r.anchor);std::size_t k=m&mask_;
        if(packed){
            auto tag=std::uint32_t(m>>(64-tag_bits_)),slot=slots_[k];
            while(slot&&((slot>>id_bits_)!=tag||records_[(slot&id_mask_)-1].anchor!=r.anchor)){k=(k+1)&mask_;slot=slots_[k];}
            next_[i]=int(slot&id_mask_)-1;slots_[k]=(tag<<id_bits_)|std::uint32_t(i+1);
        }else{
            while(heads_[k]!=-1&&keys_[k]!=r.anchor)k=(k+1)&mask_;
            keys_[k]=r.anchor;next_[i]=heads_[k];heads_[k]=int(i);
        }
    }
    if(p.opts.index_layout=="bitmap"){
        occupied_.resize((p.slots+63)/64);ranks_.resize(occupied_.size());
        std::vector<std::uint32_t> compact;compact.reserve(p.opts.count);
        for(std::size_t w=0;w<occupied_.size();w++){
            ranks_[w]=static_cast<std::uint32_t>(compact.size());
            for(std::size_t b=0;b<64&&w*64+b<slots_.size();b++){
                auto slot=slots_[w*64+b];
                if(slot){occupied_[w]|=U(1)<<b;compact.push_back(slot);}
            }
        }
        slots_.swap(compact);
    }
}
std::size_t FingerprintIndex::bytes()const{return records_.size()*sizeof(Record)+key_.size()+keys_.size()*sizeof(U)+(heads_.size()+next_.size()+slots_.size()+ranks_.size())*4+occupied_.size()*8;}
}
