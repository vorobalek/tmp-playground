#include <memory>
#include <openssl/hmac.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <vector>
#include <thread>
#ifdef _WIN32
#include <io.h>
#include <fcntl.h>
#endif

using U = uint64_t;
constexpr size_t W=16, COUNT=10000, CAP=32768;
constexpr U B=131;
constexpr char KEY[]="benchmark-only-hmac-key-v1";
struct Record { U anchor; uint32_t len; std::array<unsigned char,32> mac; };
struct Result { U candidates=0,hits=0,checksum=0; };
U mix(U x) {
    x ^= x>>30; x *= 0xbf58476d1ce4e5b9ULL;
    x ^= x>>27; x *= 0x94d049bb133111ebULL;
    return x^(x>>31);
}
std::vector<unsigned char> bytes(const char* path) {
    std::ifstream f(path,std::ios::binary|std::ios::ate);
    if (!f) throw std::runtime_error("open failed");
    auto n=f.tellg(); if(n<0) throw std::runtime_error("file size failed");
    std::vector<unsigned char> b((size_t)n);
    f.seekg(0); if(!f.read(reinterpret_cast<char*>(b.data()),n)) throw std::runtime_error("read failed");
    return b;
}
U le(const unsigned char* p,size_t n) {
    U v=0; for(size_t i=0;i<n;i++) v|=U(p[i])<<(8*i); return v;
}
struct Index {
    std::vector<U> keys,anchors;
    std::vector<int> heads,next,packed_next;
    std::vector<Record> rec;
    std::vector<uint32_t> slots;
    explicit Index(const std::vector<unsigned char>& raw,bool packed) {
        rec.reserve(COUNT);
        if(packed){slots.resize(CAP);anchors.resize(COUNT);packed_next.resize(COUNT);}
        else{keys.resize(CAP);heads.assign(CAP,-1);next.resize(COUNT);}
        if(raw.size()!=COUNT*44) throw std::runtime_error("index size");
        for(size_t i=0;i<COUNT;i++) {
            const auto* p=raw.data()+i*44;
            Record r{le(p,8),uint32_t(le(p+8,4)),{}};
            if(r.len<W) throw std::runtime_error("invalid length");
            std::memcpy(r.mac.data(),p+12,32);
            rec.push_back(r);
            size_t k=mix(r.anchor)&(CAP-1);
            if(!packed){
            while(heads[k]!=-1 && keys[k]!=r.anchor) k=(k+1)&(CAP-1);
            keys[k]=r.anchor; next[i]=heads[k]; heads[k]=int(i);
            continue;}
            anchors[i]=r.anchor;
            U m=mix(r.anchor); uint32_t tag=uint32_t(m>>48);
            k=m&(CAP-1);
            uint32_t slot=slots[k];
            while(slot && ((slot>>16)!=tag || anchors[(slot&65535)-1]!=r.anchor)) {
                k=(k+1)&(CAP-1); slot=slots[k];
            }
            packed_next[i]=int(slot&65535)-1; slots[k]=(tag<<16)|uint32_t(i+1);
        }
    }
};
template<bool Packed>
Result scan_range(const std::vector<unsigned char>& data,const Index& idx,size_t begin,size_t end) {
    Result result;
    if(begin==end) return result;
    const auto* d=data.data(); const auto* keys=idx.keys.data(); const auto* heads=idx.heads.data();
    U power=1,h=0;
    for(size_t i=1;i<W;i++) power*=B;
    for(size_t i=0;i<W;i++) h=h*B+d[begin+i];
    const size_t last=end-1;
    const auto* slots=idx.slots.data(); const auto* anchors=idx.anchors.data();
    const auto* next=Packed?idx.packed_next.data():idx.next.data();
    for(size_t i=begin;;i++) {
        U m=mix(h); size_t k=m&(CAP-1);
        int id;
        if constexpr(Packed) {
            uint32_t tag=uint32_t(m>>48), slot=slots[k];
            while(slot && ((slot>>16)!=tag || anchors[(slot&65535)-1]!=h)) {
                k=(k+1)&(CAP-1);slot=slots[k];
            }
            id=int(slot&65535)-1;
        } else {
            id=heads[k];
            while(id!=-1 && keys[k]!=h) {k=(k+1)&(CAP-1);id=heads[k];}
        }
        for(;id!=-1;id=next[id]) {
            const Record& r=idx.rec[id];
            if(r.len>data.size()-i) continue;
            result.candidates++;
            unsigned char mac[32]; unsigned int len=0;
            if(!HMAC(EVP_sha256(),KEY,sizeof(KEY)-1,d+i,r.len,mac,&len)||len!=32)
                throw std::runtime_error("HMAC failed");
            if(CRYPTO_memcmp(mac,r.mac.data(),32)==0) {result.hits++; result.checksum+=U(i)*1000003+U(id);}
        }
        if(i==last) break;
        h=(h-U(d[i])*power)*B+d[i+W];
    }
    return result;
}
template<bool Packed>
Result scan(const std::vector<unsigned char>& data,const Index& idx,size_t workers) {
    size_t total=data.size()<W?0:data.size()-W+1;
    if(!total) return {};
    if(workers==1) return scan_range<Packed>(data,idx,0,total);
    std::vector<Result> results(workers); std::vector<std::thread> threads;
    auto work=[&](size_t w){ results[w]=scan_range<Packed>(data,idx,total*w/workers,total*(w+1)/workers); };
    for(size_t w=1;w<workers;w++) threads.emplace_back(work,w);
    work(0);
    for(auto& t:threads)t.join();
    Result sum;
    for(auto r:results){sum.candidates+=r.candidates;sum.hits+=r.hits;sum.checksum+=r.checksum;}
    return sum;
}
#include "ac.hpp"
template<bool Packed>
Result ac_scan(const std::vector<unsigned char>& data,const AC& idx,size_t workers) {
    size_t total=data.size()<W?0:data.size()-W+1;
    if(!total) return {};
    if(workers==1) return ac_range<Packed>(data,idx,0,total);
    std::vector<Result> results(workers); std::vector<std::thread> threads;
    auto work=[&](size_t w){ results[w]=ac_range<Packed>(data,idx,total*w/workers,total*(w+1)/workers); };
    for(size_t w=1;w<workers;w++) threads.emplace_back(work,w);
    work(0);
    for(auto& t:threads)t.join();
    Result sum;
    for(auto r:results){sum.candidates+=r.candidates;sum.hits+=r.hits;sum.checksum+=r.checksum;}
    return sum;
}
int main(int argc,char**argv) {
    if(argc!=7) return 2;
    auto data=bytes(argv[1]);
#ifdef _WIN32
    _setmode(_fileno(stdin),_O_BINARY);
#endif
    std::vector<unsigned char> raw(COUNT*44);
    if(!std::cin.read(reinterpret_cast<char*>(raw.data()),raw.size())) return 2;

    int repeats=std::stoi(argv[3]),warm=std::stoi(argv[4]);
    int workers=std::stoi(argv[5]); bool packed=std::string(argv[6])=="packed";
    std::string mode=argv[6];
    bool ac=mode=="dense"||mode=="compact";
    if(repeats<1||warm<0||workers<1||(!ac&&mode!="flat"&&!packed)) return 2;
    auto start=std::chrono::steady_clock::now();
    std::unique_ptr<Index> rk;std::unique_ptr<AC> autom;
    if(ac)autom=std::make_unique<AC>(raw,mode=="dense");
    else rk=std::make_unique<Index>(raw,packed);
    double build=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
    size_t size=ac?autom->size():COUNT*(sizeof(Record)+4)+(packed?4*CAP+8*COUNT:12*CAP);
    std::cout<<"index "<<build<<" "<<size<<std::endl;
    for(int i=-warm;i<repeats;i++) {
        auto t=std::chrono::steady_clock::now(); auto r=ac?
            (mode=="compact"?ac_scan<true>(data,*autom,workers):ac_scan<false>(data,*autom,workers)):
            (packed?scan<true>(data,*rk,workers):scan<false>(data,*rk,workers));
        double sec=std::chrono::duration<double>(std::chrono::steady_clock::now()-t).count();
        std::cout << (i<0?"warmup":"sample") << " " << sec << " " << r.candidates << " " << r.hits << " " << r.checksum << "\n";
    }
}
