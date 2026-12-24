#include "algorithm.hpp"
#include "fingerprint.hpp"
#include "ac.hpp"
#include "io.hpp"
namespace scan {
std::unique_ptr<ISearchAlgorithm> make_algorithm(const Plan& p){
    std::unique_ptr<ISearchAlgorithm> a;
    if(p.opts.algorithm=="rk")a=std::make_unique<RabinKarpAlgorithm>(p);
    else if(p.opts.algorithm=="rk-filter")a=std::make_unique<FilteredRabinKarpAlgorithm>(p);
    else if(p.opts.algorithm=="wm")a=std::make_unique<WuManberAlgorithm>(p);
    else if(p.opts.algorithm=="ac")a=make_ac(p);
    else throw std::runtime_error("unsupported algorithm");
    check_eof();return a;
}
}
