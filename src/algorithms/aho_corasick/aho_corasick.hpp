#pragma once
#include "core/algorithm.hpp"
namespace scan {
std::unique_ptr<ISearchAlgorithm> make_ac(const Plan&, RegistryReader&);
}
