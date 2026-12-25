#pragma once
#include "config/config.hpp"
#include <optional>
namespace scan {
struct CachedProfile {
    Plan plan;
    double baseline=0,selected=0;
    std::size_t bytes=0,reference_hits=0;
};
std::string profile_key(const Options&,const Host&,const Plan&);
std::optional<CachedProfile> read_profile(const Options&,const Host&,const Plan&,const std::string& key);
bool write_profile(const Options&,const std::string& key,const CachedProfile&);
}
