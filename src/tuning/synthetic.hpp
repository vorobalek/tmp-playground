#pragma once
#include "config/config.hpp"
#include <array>
#include <span>

namespace scan {

class SyntheticCatalog {
    static constexpr std::size_t MaxLength = 255;
    std::size_t count_, length_;
    std::vector<std::array<unsigned char,32>> tags_;
    std::vector<unsigned char> data_;

    void token(std::size_t id, std::array<unsigned char,MaxLength>& out) const;
public:
    explicit SyntheticCatalog(const Options& options);
    std::span<const unsigned char> data() const { return data_; }
    std::vector<unsigned char> registry(const Plan& plan) const;
};

}
