#pragma once
#include "core/algorithm.hpp"
#include <memory>
namespace scan {
// Synchronous, reusable worker pool. One caller at a time. Construct after
// applying the desired CPU mask; workers inherit it and are joined on destruction.
class Executor {
    class State;
    std::unique_ptr<State> state_;
public:
    explicit Executor(std::size_t workers);
    ~Executor();
    Executor(const Executor&)=delete;
    Executor& operator=(const Executor&)=delete;
    Result run(const ISearchAlgorithm& algorithm,std::span<const unsigned char> data);
};
}
