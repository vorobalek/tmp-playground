#pragma once
#include "config/config.hpp"
#include <algorithm>
#include <array>
#include <bit>

namespace scan {
class RegistryReader;

// Immutable min-shift buckets: exact when enough bits, rounded DOWN otherwise.
// Taking the maximum over independently populated buckets stays conservative.
class ShiftFilter {
    std::vector<unsigned char> storage_;
    std::size_t mask_;
    unsigned bits_, probes_, maximum_;
    std::array<unsigned char, 256> decode_{};
    template<unsigned Bits>
    unsigned code(std::size_t slot) const {
        constexpr unsigned per_byte = 8 / Bits;
        return (storage_[slot / per_byte] >> ((slot % per_byte) * Bits))
               & ((1u << Bits) - 1u);
    }

public:
    explicit ShiftFilter(const Plan& plan, RegistryReader& registry);
    std::size_t bytes() const { return storage_.size(); }
    unsigned bits() const { return bits_; }
    unsigned probes() const { return probes_; }

    template<unsigned Bits, bool MultiProbe>
    inline unsigned shift(U hash) const {
        unsigned value = code<Bits>(hash & mask_);
        if constexpr (MultiProbe) {
            if (decode_[value] == maximum_) return maximum_;
            const U step = (hash >> 32) | 1;
            for (unsigned i = 1; i < probes_; ++i) {
                value = std::max(value, code<Bits>((hash + i * step) & mask_));
                if (decode_[value] == maximum_) break;
            }
        }
        if constexpr (Bits == 8) return value;
        if constexpr (Bits == 1) return value ? maximum_ : 0;
        return decode_[value];
    }

    unsigned shift_dynamic(U hash) const;
};

}
