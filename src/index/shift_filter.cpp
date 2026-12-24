#include "index/shift_filter.hpp"
#include "io/registry.hpp"

namespace scan {

ShiftFilter::ShiftFilter(const Plan& plan, RegistryReader& registry)
    : storage_(plan.wm_bytes()), mask_(plan.wm_slots - 1),
      bits_(static_cast<unsigned>(plan.wm_bits)),
      probes_(static_cast<unsigned>(plan.opts.wm_probes)),
      maximum_(static_cast<unsigned>(plan.anchor - plan.wm_q + 1)) {
    registry.read_exact(storage_.data(), storage_.size());
    const unsigned levels = (1u << bits_) - 1;
    for (unsigned i = 0; i <= levels; ++i) {
        if (maximum_ <= levels) decode_[i] = std::min(i, maximum_);
        else if (levels == 1) decode_[i] = i ? maximum_ : 0;
        else decode_[i] = i ? 1 + (i - 1) * (maximum_ - 1) / (levels - 1) : 0;
    }
    if (maximum_ <= levels) {
        const unsigned per_byte = 8 / bits_;
        for (std::size_t k = 0; k < plan.wm_slots; ++k) {
            const auto c = (storage_[k / per_byte] >> ((k % per_byte) * bits_)) & levels;
            if (c > maximum_) throw std::runtime_error("invalid WM shift code");
        }
    }
}

unsigned ShiftFilter::shift_dynamic(U hash) const {
    const auto get = [&](std::size_t slot) {
        const unsigned per_byte = 8 / bits_;
        return (storage_[slot / per_byte] >> ((slot % per_byte) * bits_)) & ((1u << bits_) - 1);
    };
    unsigned value = get(hash & mask_);
    if (decode_[value] == maximum_) return maximum_;
    const U step = (hash >> 32) | 1;
    for (unsigned i = 1; i < probes_; ++i) {
        value = std::max(value, get((hash + i * step) & mask_));
        if (decode_[value] == maximum_) break;
    }
    return decode_[value];
}

}
