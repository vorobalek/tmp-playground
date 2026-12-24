#pragma once
#include <algorithm>
#include <cstddef>

namespace scan {

struct Range {
    std::size_t begin;
    std::size_t end;
};

// Disjoint, balanced ownership of starting offsets. Reading beyond a range
// is allowed by the algorithm, but a match is owned only by its start.
inline Range partition(std::size_t begin, std::size_t end,
                       std::size_t parts, std::size_t part) {
    const auto size = end - begin;
    const auto chunk = size / parts;
    const auto remainder = size % parts;
    const auto lo = begin + chunk * part + std::min(part, remainder);
    const auto hi = begin + chunk * (part + 1) + std::min(part + 1, remainder);
    return {lo, hi};
}

}
