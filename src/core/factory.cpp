#include "core/algorithm.hpp"
#include "algorithms/rabin_karp/rabin_karp.hpp"
#include "algorithms/wu_manber/wu_manber.hpp"
#include "algorithms/aho_corasick/aho_corasick.hpp"
#include "io/registry.hpp"
namespace scan {
std::unique_ptr<ISearchAlgorithm> make_algorithm(const Plan& p, RegistryReader& registry){
    std::unique_ptr<ISearchAlgorithm> a;
    if(p.opts.algorithm=="rk")a=std::make_unique<RabinKarpAlgorithm>(p,registry);
    else if(p.opts.algorithm=="rk-filter")a=std::make_unique<FilteredRabinKarpAlgorithm>(p,registry);
    else if(p.opts.algorithm=="wm")a=std::make_unique<WuManberAlgorithm>(p,registry);
    else if(p.opts.algorithm=="ac")a=make_ac(p,registry);
    else throw std::runtime_error("unsupported algorithm");
    registry.check_eof();return a;
}
}
