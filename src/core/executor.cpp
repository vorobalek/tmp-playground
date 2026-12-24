#include "core/algorithm.hpp"
#include <exception>
#include <thread>
namespace scan {
Result execute(const ISearchAlgorithm& algo,std::span<const unsigned char> data,std::size_t workers){
    if(data.empty())return {};
    workers=std::min(workers,data.size());
    if(workers==1)return algo.search(data,0,data.size());
    std::vector<Result> results(workers);std::vector<std::exception_ptr> errors(workers);
    std::vector<std::jthread> threads;threads.reserve(workers-1);
    const auto n=data.size();
    auto work=[&](std::size_t w){try{auto lo=n/workers*w+std::min(w,n%workers),hi=n/workers*(w+1)+std::min(w+1,n%workers);results[w]=algo.search(data,lo,hi);}catch(...){errors[w]=std::current_exception();}};
    for(std::size_t i=1;i<workers;i++)threads.emplace_back(work,i);
    work(0);for(auto& t:threads)t.join();
    Result r;for(std::size_t i=0;i<workers;i++){if(errors[i])std::rethrow_exception(errors[i]);r.merge(results[i]);}return r;
}
}
