#pragma once
#include "core/algorithm.hpp"
#include <iosfwd>

namespace scan {

// Measures cursor variants on the already constructed index. Mutates the
// algorithm only between scans, when no worker is running.
void tune_cursors(ISearchAlgorithm& algorithm, Plan& plan,
                  std::span<const unsigned char> input, std::ostream& log);

// Full synthetic, native calibration. Output contains options/metrics only,
// no fingerprints, raw catalog contents, or keys.
void calibrate(const Options& options, const Host& host, std::ostream& output);

}
