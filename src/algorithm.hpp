#pragma once
#include "config.hpp"
#include <memory>
#include <span>
#include <vector>
namespace scan {
struct Result {
    U hits=0,candidates=0,checksum=0;
    void merge(Result r){hits+=r.hits;candidates+=r.candidates;checksum+=r.checksum;}
};
class ISearchAlgorithm {
public:
    virtual ~ISearchAlgorithm()=default;
    virtual Result search(std::span<const unsigned char> data,std::size_t begin,std::size_t end)const=0;
    virtual std::size_t index_bytes()const=0;
};
std::unique_ptr<ISearchAlgorithm> make_algorithm(const Plan& p);
Result execute(const ISearchAlgorithm& algo,std::span<const unsigned char> data,std::size_t workers);
}
