#pragma once
#include "core/partition.hpp"
#include "index/fingerprint_index.hpp"
#include "index/shift_filter.hpp"
#include <algorithm>
#include <array>

namespace scan {

class WuManberAlgorithm final : public ISearchAlgorithm {
    FingerprintIndex index_;
    ShiftFilter shifts_;
    std::size_t width_, block_width_, cursors_;
    U base_;
    int layout_;

    template<std::size_t Q>
    static inline U block(const unsigned char* p) {
        U x = 0;
        for (std::size_t j = 0; j < Q; ++j) x |= U(p[j]) << (j * 8);
        return x;
    }

    template<int Layout>
    inline void confirm(std::span<const unsigned char> data, std::size_t pos, Result& result) const {
        U h = 0;
        const auto* d = data.data() + pos;
        for (std::size_t j = 0; j < width_; ++j) h = h * base_ + d[j];
        const int id = index_.lookup<Layout>(h, mix(h));
        if (id != -1) index_.verify(id, data, pos, result);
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
            confirm<Layout>(data, i, result);
            ++i;
        }
        return result;
    }

    template<int Layout, std::size_t Q, unsigned Bits, bool MultiProbe>
    Result scan_interleaved(std::span<const unsigned char> data,
                            std::size_t begin, std::size_t end) const {
        Result result;
        if (data.size() < width_) return result;
        end = std::min(end, data.size() - width_ + 1);
        if (begin >= end) return result;
        auto active = std::min(cursors_, end - begin);
        if (active == 1) return scan<Layout,Q,Bits,MultiProbe>(data, begin, end);

        // All per-worker state is on the stack; the shift and confirmation
        // indexes remain immutable and shared by every worker and cursor.
        std::array<Range, MaxCursorsPerThread> ranges;
        std::array<U, MaxCursorsPerThread> hashes;
        std::array<unsigned, MaxCursorsPerThread> shifts;
        for (std::size_t i = 0; i < active; ++i)
            ranges[i] = partition(begin, end, active, i);
        const auto* d = data.data() + width_ - Q;

        while (active > 1) {
            // Stage the independent requests so the CPU can overlap random
            // table reads instead of stalling on a single cursor's next offset.
            for (std::size_t i = 0; i < active; ++i)
                hashes[i] = mix(block<Q>(d + ranges[i].begin));
            for (std::size_t i = 0; i < active; ++i)
                shifts[i] = shifts_.shift<Bits, MultiProbe>(hashes[i]);

            bool finished = false;
            for (std::size_t i = 0; i < active; ++i) {
                auto& range = ranges[i];
                unsigned step = shifts[i];
                if (!step) {
                    confirm<Layout>(data, range.begin, result);
                    step = 1;
                }
                range.begin += std::min<std::size_t>(step, range.end - range.begin);
                finished |= range.begin == range.end;
            }

            // Real repositories can have very different match densities.
            // Compact completed cursors only when necessary; keep scanning
            // remaining ranges independently rather than waiting at a barrier.
            if (finished) {
                std::size_t next = 0;
                for (std::size_t i = 0; i < active; ++i)
                    if (ranges[i].begin < ranges[i].end) ranges[next++] = ranges[i];
                active = next;
            }
        }
        if (active == 1) result.merge(scan<Layout,Q,Bits,MultiProbe>(data, ranges[0].begin, ranges[0].end));
        return result;
    }

    template<int Layout, std::size_t Q, unsigned Bits, bool MultiProbe>
    Result select_cursors(std::span<const unsigned char> data, std::size_t a, std::size_t b) const {
        if (cursors_ == 1) return scan<Layout,Q,Bits,MultiProbe>(data, a, b);
        return scan_interleaved<Layout,Q,Bits,MultiProbe>(data, a, b);
    }

    template<int Layout, std::size_t Q>
    Result select_bits(std::span<const unsigned char> data, std::size_t a, std::size_t b) const {
#define SCAN_BITS(n) case n: return multi ? select_cursors<Layout,Q,n,true>(data,a,b) : select_cursors<Layout,Q,n,false>(data,a,b)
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
    explicit WuManberAlgorithm(const Plan& p, RegistryReader& registry);
    void set_cursors(std::size_t n) { if(n<1||n>MaxCursorsPerThread)throw std::runtime_error("invalid cursor count"); cursors_=n; }
    Result search(std::span<const unsigned char> data, std::size_t a, std::size_t b) const override;
    std::size_t index_bytes() const override { return index_.bytes() + shifts_.bytes(); }
    Diagnostics diagnostics(std::span<const unsigned char> data, std::size_t workers) const override;
};

}
