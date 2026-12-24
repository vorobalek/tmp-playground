#pragma once
#include "config/config.hpp"
#include <array>
#include <iostream>
#include <stdexcept>
#include <vector>
namespace scan {
inline void read_exact(void* p,std::size_t n){if(!std::cin.read(static_cast<char*>(p),n))throw std::runtime_error("truncated registry");}
inline U read_u(std::size_t n){std::array<unsigned char,8>b{};read_exact(b.data(),n);U r=0;for(std::size_t i=0;i<n;i++)r|=U(b[i])<<(i*8);return r;}
inline void magic(const char* expected){char b[4];read_exact(b,4);for(int i=0;i<4;i++)if(b[i]!=expected[i])throw std::runtime_error("registry protocol mismatch");}
inline void check_eof(){if(std::cin.peek()!=EOF)throw std::runtime_error("unexpected bytes after registry");}
}
