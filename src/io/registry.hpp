#pragma once
#include "config/config.hpp"
#include <array>
#include <cstring>
#include <iostream>
#include <span>
#include <stdexcept>

namespace scan {

class RegistryReader {
    std::istream* stream_;
    std::span<const unsigned char> memory_;
    std::size_t offset_ = 0;
public:
    explicit RegistryReader(std::istream& stream) : stream_(&stream) {}
    explicit RegistryReader(std::span<const unsigned char> bytes) : stream_(nullptr), memory_(bytes) {}

    void read_exact(void* p, std::size_t n) {
        if (stream_) {
            if (!stream_->read(static_cast<char*>(p), n)) throw std::runtime_error("truncated registry");
        } else {
            if (n > memory_.size() - offset_) throw std::runtime_error("truncated registry");
            if (n) std::memcpy(p, memory_.data() + offset_, n);
            offset_ += n;
        }
    }
    U read_u(std::size_t n) {
        if (n > 8) throw std::runtime_error("invalid integer width");
        std::array<unsigned char,8> b{};
        read_exact(b.data(), n);
        U value=0;
        for (std::size_t i=0;i<n;i++) value |= U(b[i]) << (i*8);
        return value;
    }
    void magic(const char* expected) {
        char b[4];
        read_exact(b,4);
        if (std::memcmp(b,expected,4)!=0) throw std::runtime_error("registry protocol mismatch");
    }
    void check_eof() {
        if (stream_ ? stream_->peek()!=EOF : offset_!=memory_.size())
            throw std::runtime_error("unexpected bytes after registry");
    }
};

}
