#include "algorithms/aho_corasick/aho_corasick.hpp"
#include "io/registry.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <limits>
#include <numeric>
#include <string>
namespace scan {
namespace {
template<int Words>
class AhoCorasickAlgorithm final:public ISearchAlgorithm{
    struct Node{std::array<U,Words> bits{};int first=0,fail=0;};
    struct Range{int lo,hi,depth;};
    std::vector<Node> nodes_;
    std::vector<int> table_,head_,next_,len_;
    std::array<int,256> map_;
    int alphabet_=0,stride_=0,rows_=0;
    std::size_t maxlen_=0;
    bool dense_;
    inline int step(int s,int c)const{
        if(c==alphabet_)return 0;
        const auto word=c/64;U b=U(1)<<(c%64);
        while(s>=rows_){
            const auto& n=nodes_[s];
            if(n.bits[word]&b){int v=n.first;for(int j=0;j<word;j++)v+=std::popcount(n.bits[j]);return v+std::popcount(n.bits[word]&(b-1));}
            s=n.fail;
        }
        return table_[std::size_t(s)*stride_+c];
    }
    template<bool Dense> Result search_impl(std::span<const unsigned char> data,std::size_t begin,std::size_t end)const{
        Result r;int state=0;
        auto stop=end+std::min(maxlen_-1,data.size()-end);
        for(std::size_t i=begin;i<stop;i++){
            int c=map_[data[i]];
            if constexpr(Dense)state=table_[std::size_t(state)*stride_+c];
            else state=step(state,c);
            for(int id=head_[state];id>=0;id=next_[id]){auto pos=i+1-std::size_t(len_[id]);if(pos<end){r.hits++;r.checksum+=U(pos)*1000003+U(id);}}
        }
        return r;
    }
public:
    AhoCorasickAlgorithm(const Plan& p,const std::vector<std::string>& patterns,const std::array<int,256>& map,int alphabet):
       next_(patterns.size()),len_(patterns.size()),map_(map),alphabet_(alphabet),stride_(alphabet+1),dense_(p.opts.ac_layout=="dense"){
        std::vector<int> ids(patterns.size());std::iota(ids.begin(),ids.end(),0);
        std::size_t cap=1;for(std::size_t i=0;i<patterns.size();i++){len_[i]=int(patterns[i].size());maxlen_=std::max(maxlen_,patterns[i].size());cap+=patterns[i].size();}
        if(cap>std::size_t(std::numeric_limits<int>::max()))throw std::runtime_error("too many AC states");
        auto budget=p.opts.mem_limit_mib*1024*1024;
        auto lower=cap*(sizeof(Node)+sizeof(Range)+sizeof(int))+(dense_?cap*stride_*4:0)+patterns.size()*8;
        if(lower>budget)throw std::runtime_error("AC estimated build memory exceeds limit");
        std::sort(ids.begin(),ids.end(),[&](int a,int b){return patterns[a]<patterns[b];});
        std::vector<Range> q{{0,int(ids.size()),0}};q.reserve(cap);nodes_.reserve(cap);nodes_.emplace_back();head_.reserve(cap);
        if(dense_)table_.reserve(cap*stride_);
        for(int state=0;state<int(q.size());state++){
            auto [i,end,depth]=q[state];int f=nodes_[state].fail;
            int h=state?head_[f]:-1;
            while(i<end&&len_[ids[i]]==depth){int id=ids[i++];next_[id]=h;h=id;}
            head_.push_back(h);
            bool row=dense_||std::size_t(depth)<p.opts.ac_depth;
            if(row){
                rows_++;if(std::size_t(rows_)*stride_*4+cap*(sizeof(Node)+sizeof(Range)+4)>budget)throw std::runtime_error("AC dense rows exceed limit");
                table_.resize(std::size_t(rows_)*stride_);
                if(state)std::copy_n(table_.data()+std::size_t(f)*stride_,stride_,table_.data()+std::size_t(state)*stride_);
            }
            nodes_[state].first=int(q.size());
            while(i<end){
                int first=i;unsigned char c=patterns[ids[i]][depth];while(i<end&&static_cast<unsigned char>(patterns[ids[i]][depth])==c)i++;
                int cl=map_[c],child=int(q.size()),fail=state?step(f,cl):0;
                nodes_[state].bits[cl/64]|=U(1)<<(cl%64);
                if(row)table_[std::size_t(state)*stride_+cl]=child;
                q.push_back({first,i,depth+1});Node n;n.fail=fail;nodes_.push_back(n);
            }
        }
        if(dense_)std::vector<Node>().swap(nodes_);
    }
    Result search(std::span<const unsigned char> data,std::size_t begin,std::size_t end)const override{return dense_?search_impl<true>(data,begin,end):search_impl<false>(data,begin,end);}
    std::size_t index_bytes()const override{return sizeof(map_)+nodes_.size()*sizeof(Node)+(table_.size()+head_.size()+next_.size()+len_.size())*4;}
};
}
std::unique_ptr<ISearchAlgorithm> make_ac(const Plan& p, RegistryReader& registry){
    registry.magic("ACS2");if(registry.read_u(4)!=p.opts.count)throw std::runtime_error("AC count mismatch");
    std::vector<std::string> patterns;patterns.reserve(p.opts.count);std::array<bool,256> used{};std::size_t pattern_bytes=0;
    for(std::size_t i=0;i<p.opts.count;i++){auto n=registry.read_u(4);if(!n||n>p.opts.max_secret)throw std::runtime_error("invalid AC pattern length");
        if((pattern_bytes+=n)>p.opts.mem_limit_mib*1024*1024)throw std::runtime_error("patterns exceed memory limit");
        std::string pat(n,'\0');registry.read_exact(pat.data(),n);for(unsigned char b:pat)used[b]=true;patterns.push_back(std::move(pat));}
    int alphabet=0;std::array<int,256> map{};for(int i=0;i<256;i++)if(used[i])map[i]=alphabet++;
    for(int i=0;i<256;i++)if(!used[i])map[i]=alphabet;
    if(alphabet<=64)return std::make_unique<AhoCorasickAlgorithm<1>>(p,patterns,map,alphabet);
    return std::make_unique<AhoCorasickAlgorithm<4>>(p,patterns,map,alphabet);
}
}
