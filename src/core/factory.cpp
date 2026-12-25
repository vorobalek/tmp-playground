#include "core/algorithm.hpp"
#include "algorithms/wu_manber/wu_manber.hpp"
#include "io/registry.hpp"
namespace scan {
std::unique_ptr<ISearchAlgorithm> make_algorithm(const Plan& p, RegistryReader& registry){
    auto a=std::make_unique<WuManberAlgorithm>(p,registry);
    registry.check_eof();return a;
}
}
