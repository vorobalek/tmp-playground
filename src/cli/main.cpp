#include "core/algorithm.hpp"
#include "core/executor.hpp"
#include "io/registry.hpp"
#include "tuning/tuner.hpp"
#include <chrono>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#ifdef _WIN32
#include <io.h>
#include <fcntl.h>
#else
#include <sys/resource.h>
#endif
using namespace scan;
namespace {
std::vector<unsigned char> file(const std::string& name){
    std::ifstream f(name,std::ios::binary|std::ios::ate);if(!f)throw std::runtime_error("cannot open input");
    auto n=f.tellg();if(n<0)throw std::runtime_error("input size unavailable");
    std::vector<unsigned char>b(static_cast<std::size_t>(n));f.seekg(0);if(n&&!f.read(reinterpret_cast<char*>(b.data()),n))throw std::runtime_error("input read failed");return b;
}
}
int main(int argc,char**argv){
    try{
        auto opts=Options::parse(argc,argv);if(opts.help){std::cout<<Options::usage();return 0;}
        auto host=Host::discover();if(opts.calibrate){calibrate(opts,host,std::cout);return 0;}auto p=Plan::resolve(opts,host);
        if(opts.plan){std::cout<<p.json()<<"\n";return 0;}
        if(opts.affinity)host.apply(p.cpus);
#ifdef _WIN32
        _setmode(_fileno(stdin),_O_BINARY);
#endif
        auto data=file(opts.input);auto t=std::chrono::steady_clock::now();
        RegistryReader reader(std::cin);auto algo=make_algorithm(p,reader);
        auto build=std::chrono::duration<double>(std::chrono::steady_clock::now()-t).count();
        Executor pool(p.cpus.size());
        if(opts.cursor_auto)tune_cursors(*algo,p,data,std::cerr,pool);
        std::cout<<"plan "<<p.json()<<"\n"<<std::setprecision(12)<<"index "<<build<<" "<<algo->index_bytes()<<"\n"<<std::flush;
        for(int i=-opts.warmup;i<opts.repeats;i++){
            auto a=std::chrono::steady_clock::now();auto r=pool.run(*algo,data);
            std::size_t passes=1;double seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-a).count();
            while(!data.empty()&&seconds<double(opts.sample_min_ms)/1000){
                auto other=pool.run(*algo,data);
                if(other.hits!=r.hits||other.checksum!=r.checksum)throw std::runtime_error("repeat correctness mismatch");
                ++passes;seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-a).count();
            }
            seconds/=passes;
            std::cout<<(i<0?"warmup":"sample")<<" "<<seconds<<" "<<r.candidates<<" "<<r.hits<<" "<<r.checksum<<"\n";
        }
        if(opts.diagnostics){
            auto d=algo->diagnostics(data,p.cpus.size());
            std::cout<<"diagnostic "<<d.steps<<" "<<d.zero_steps<<" "<<d.positions<<"\n";
#ifndef _WIN32
            rusage u{};if(getrusage(RUSAGE_SELF,&u)==0)std::cout<<"peak_rss_kib "<<u.ru_maxrss<<"\n";
#endif
        }
    }catch(const std::exception& e){std::cerr<<"scanner: "<<e.what()<<"\n";return 1;}
}
