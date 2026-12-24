#pragma once
#include "algorithm.hpp"
namespace scan {
std::unique_ptr<ISearchAlgorithm> make_ac(const Plan&);
}
