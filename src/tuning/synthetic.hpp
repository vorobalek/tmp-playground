#pragma once
#include "core/algorithm.hpp"
#include <array>
#include <span>

namespace scan {
std::vector<std::pair<std::size_t,std::size_t>> parse_length_histogram(const Options& options);

class SyntheticCatalog {
    static constexpr std::size_t MaxLength = 255;
    std::size_t count_, length_, max_length_;
    std::vector<std::uint16_t> lengths_;
    bool mixed_;
    Result expected_;
    std::size_t length(std::size_t id) const;
    std::vector<std::array<unsigned char,32>> tags_;
    std::vector<unsigned char> data_;

    void token(std::size_t id, std::array<unsigned char,MaxLength>& out) const;
public:
    explicit SyntheticCatalog(const Options& options, U corpus_seed=73456, bool mixed_lengths=false);
    Result expected() const { return expected_; }
    std::span<const unsigned char> data() const { return data_; }
    std::vector<unsigned char> registry(const Plan& plan) const;
};

}
