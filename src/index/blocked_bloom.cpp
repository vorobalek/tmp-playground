#include "index/blocked_bloom.hpp"
namespace scan {
BitFilter::BitFilter(const Plan& p,const FingerprintIndex& idx):words_(p.filter_words),probes_(unsigned(p.opts.filter_probes)){
    for(std::size_t i=0;i<idx.size();i++){U m=mix(idx.anchor(i));words_[m&(words_.size()-1)]|=probes_==1?mask<true>(m):mask<false>(m);}
}
}
