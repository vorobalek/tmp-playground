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
    src/tuning/profile_cache.cpp
    src/tuning/synthetic.cpp
    src/index/fingerprint_index.cpp
    src/index/shift_filter.cpp
    src/algorithms/wu_manber/wu_manber.cpp
)
target_include_directories(scanner PRIVATE src)
target_compile_features(scanner PRIVATE cxx_std_20)
file(GLOB_RECURSE SCANNER_HASH_FILES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/src/*.hpp")
set(SCANNER_HASH_INPUT "")
foreach(hash_file IN LISTS SCANNER_HASH_FILES)
    file(SHA256 "${hash_file}" file_hash)
    string(APPEND SCANNER_HASH_INPUT "${file_hash}")
endforeach()
string(SHA256 SCANNER_BUILD_HASH "${SCANNER_HASH_INPUT}")
target_compile_definitions(scanner PRIVATE SCANNER_BUILD_ID="${SCANNER_BUILD_HASH}")
target_link_libraries(scanner PRIVATE OpenSSL::Crypto Threads::Threads)
option(SCANNER_NATIVE "Tune compiler to the build CPU" ON)
if(SCANNER_NATIVE AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(scanner PRIVATE -march=native)
endif()
