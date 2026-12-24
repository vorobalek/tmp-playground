#pragma once
#include "index/fingerprint_index.hpp"
namespace scan {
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
}
