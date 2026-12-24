#pragma once
#include "config/config.hpp"
#include <memory>
#include <span>
#include <vector>
namespace scan {
class RegistryReader;
struct Result {
    U hits=0,candidates=0,checksum=0;
    void merge(Result r){hits+=r.hits;candidates+=r.candidates;checksum+=r.checksum;}
};
struct Diagnostics { U steps=0,zero_steps=0,positions=0; };
class ISearchAlgorithm {
public:
    virtual ~ISearchAlgorithm()=default;
    virtual Result search(std::span<const unsigned char> data,std::size_t begin,std::size_t end)const=0;
    virtual std::size_t index_bytes()const=0;
    virtual Diagnostics diagnostics(std::span<const unsigned char>, std::size_t workers)const{return {};}
};
std::unique_ptr<ISearchAlgorithm> make_algorithm(const Plan& p, RegistryReader& registry);
Result execute(const ISearchAlgorithm& algo,std::span<const unsigned char> data,std::size_t workers);
}
