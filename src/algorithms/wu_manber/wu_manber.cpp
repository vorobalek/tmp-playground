#include "algorithms/wu_manber/wu_manber.hpp"

namespace scan {

WuManberAlgorithm::WuManberAlgorithm(const Plan& p)
    : index_(p), shifts_(p), width_(p.anchor), block_width_(p.wm_q),
      base_(p.opts.base), layout_(p.opts.index_layout == "bitmap" ? 2 : p.opts.index_layout == "packed" ? 1 : 0) {}

Result WuManberAlgorithm::search(std::span<const unsigned char> data, std::size_t a, std::size_t b) const {
    if (layout_ == 2) return dispatch<2>(data, a, b);
    return layout_ == 1 ? dispatch<1>(data, a, b) : dispatch<0>(data, a, b);
}

Diagnostics WuManberAlgorithm::diagnostics(std::span<const unsigned char> data) const {
    Diagnostics result;
    if (data.size() < width_) return result;
    const auto end = data.size() - width_ + 1;
    for (std::size_t i = 0; i < end;) {
        U block = 0;
        const auto* p = data.data() + i + width_ - block_width_;
        for (std::size_t j = 0; j < block_width_; ++j) block |= U(p[j]) << (j * 8);
        const auto shift = shifts_.shift_dynamic(mix(block));
        ++result.steps;
        if (!shift) ++result.zero_steps;
        i += std::min<std::size_t>(std::max(1u, shift), end - i);
    }
    result.positions = end;
    return result;
}

}
