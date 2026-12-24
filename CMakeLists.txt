cmake_minimum_required(VERSION 3.20)
project(scanner LANGUAGES CXX)
find_package(OpenSSL REQUIRED COMPONENTS Crypto)
find_package(Threads REQUIRED)
add_executable(scanner
    src/cli/main.cpp
    src/config/config.cpp
    src/platform/cpu.cpp
    src/core/executor.cpp
    src/core/factory.cpp
    src/tuning/tuner.cpp
    src/tuning/synthetic.cpp
    src/index/fingerprint_index.cpp
    src/index/blocked_bloom.cpp
    src/index/shift_filter.cpp
    src/algorithms/wu_manber/wu_manber.cpp
    src/algorithms/aho_corasick/aho_corasick.cpp
)
target_include_directories(scanner PRIVATE src)
target_compile_features(scanner PRIVATE cxx_std_20)
target_link_libraries(scanner PRIVATE OpenSSL::Crypto Threads::Threads)
option(SCANNER_NATIVE "Tune compiler to the build CPU" ON)
if(SCANNER_NATIVE AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(scanner PRIVATE -march=native)
endif()
