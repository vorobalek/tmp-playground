#pragma once
#include "index/fingerprint_index.hpp"
#include "index/shift_filter.hpp"
#include <algorithm>

namespace scan {

class WuManberAlgorithm final : public ISearchAlgorithm {
    FingerprintIndex index_;
    ShiftFilter shifts_;
    std::size_t width_, block_width_;
    U base_;
    int layout_;

    template<std::size_t Q>
    static inline U block(const unsigned char* p) {
        U x = 0;
        for (std::size_t j = 0; j < Q; ++j) x |= U(p[j]) << (j * 8);
        return x;
    }

    template<int Layout, std::size_t Q, unsigned Bits, bool MultiProbe>
    Result scan(std::span<const unsigned char> data, std::size_t begin, std::size_t end) const {
        Result result;
        if (data.size() < width_) return result;
        end = std::min(end, data.size() - width_ + 1);
        if (begin >= end) return result;
        const auto* d = data.data();
        for (std::size_t i = begin; i < end;) {
            unsigned shift = shifts_.shift<Bits, MultiProbe>(mix(block<Q>(d + i + width_ - Q)));
            if (shift) {
                i += std::min<std::size_t>(shift, end - i);
                continue;
            }
            U h = 0;
            for (std::size_t j = 0; j < width_; ++j) h = h * base_ + d[i + j];
            int id = index_.lookup<Layout>(h, mix(h));
            if (id != -1) index_.verify(id, data, i, result);
            ++i;
        }
        return result;
    }

    template<int Layout, std::size_t Q>
    Result select_bits(std::span<const unsigned char> data, std::size_t a, std::size_t b) const {
#define SCAN_BITS(n) case n: return multi ? scan<Layout,Q,n,true>(data,a,b) : scan<Layout,Q,n,false>(data,a,b)
        const bool multi = shifts_.probes() > 1;
        switch (shifts_.bits()) {
            SCAN_BITS(1); SCAN_BITS(2); SCAN_BITS(4); SCAN_BITS(8);
            default: throw std::runtime_error("invalid shift bits");
        }
#undef SCAN_BITS
    }

    template<int Layout>
    Result dispatch(std::span<const unsigned char> data, std::size_t a, std::size_t b) const {
#define SCAN_BLOCK(n) case n: return select_bits<Layout,n>(data,a,b)
        switch (block_width_) {
            SCAN_BLOCK(1); SCAN_BLOCK(2); SCAN_BLOCK(3); SCAN_BLOCK(4);
            SCAN_BLOCK(5); SCAN_BLOCK(6); SCAN_BLOCK(7); SCAN_BLOCK(8);
            default: throw std::runtime_error("invalid WM block");
        }
#undef SCAN_BLOCK
    }

public:
    explicit WuManberAlgorithm(const Plan& p);
    Result search(std::span<const unsigned char> data, std::size_t a, std::size_t b) const override;
    std::size_t index_bytes() const override { return index_.bytes() + shifts_.bytes(); }
    Diagnostics diagnostics(std::span<const unsigned char> data) const override;
};

}
