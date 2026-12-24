#pragma once
#include "index/blocked_bloom.hpp"
#include <algorithm>
namespace scan {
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
    explicit RabinKarpAlgorithm(const Plan& p, RegistryReader& registry):idx_(p,registry),w_(p.anchor),base_(p.opts.base),layout_(p.opts.index_layout=="bitmap"?2:p.opts.index_layout=="packed"?1:0){for(std::size_t j=1;j<w_;j++)power_*=base_;}
    Result search(std::span<const unsigned char> data,std::size_t begin,std::size_t end)const override{
        if(layout_==2)return scan<2,0>(data,begin,end,nullptr);
        return layout_==1?scan<1,0>(data,begin,end,nullptr):scan<0,0>(data,begin,end,nullptr);
    }
    std::size_t index_bytes()const override{return idx_.bytes();}
};
class FilteredRabinKarpAlgorithm final : public RabinKarpAlgorithm {
    BitFilter filter_;
public:
    explicit FilteredRabinKarpAlgorithm(const Plan& p, RegistryReader& registry):RabinKarpAlgorithm(p,registry),filter_(p,idx_){}
    Result search(std::span<const unsigned char> data,std::size_t begin,std::size_t end)const override{
        if(layout_==2)return filter_.single()?scan<2,1>(data,begin,end,&filter_):scan<2,2>(data,begin,end,&filter_);
        if(layout_==1)return filter_.single()?scan<1,1>(data,begin,end,&filter_):scan<1,2>(data,begin,end,&filter_);
        return filter_.single()?scan<0,1>(data,begin,end,&filter_):scan<0,2>(data,begin,end,&filter_);
    }
    std::size_t index_bytes()const override{return idx_.bytes()+filter_.bytes();}
};
}
