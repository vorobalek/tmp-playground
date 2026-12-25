#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <unordered_set>

namespace scan {
using U = std::uint64_t;
inline constexpr std::size_t MaxCursorsPerThread = 32;
struct Host {
    std::vector<int> cores, logical;
    std::vector<std::vector<int>> l3_groups;
    std::size_t l2=0,l3=0;
    bool topology_known=false;
    static Host discover();
    void apply(const std::vector<int>& cpus) const;
};
struct Options {
    std::string algorithm="rk", index_layout="packed", ac_layout="compact", input;
    bool plan=false, ht=true, affinity=true, allow_unknown=false, help=false;
    std::size_t count=0, core_limit=0, anchor=16, shortest=0, max_secret=4096;
    U base=131;
    std::size_t slots=0,id_bits=0,filter_bits=16,filter_probes=1,filter_words=0;
    std::size_t wm_block=5,wm_slots=0,wm_bits=8,wm_probes=1,ac_depth=2;
    std::size_t cursors_per_thread=1;
    std::size_t cache_l2=0,cache_l3=0,l2_percent=75,l3_percent=65,mem_limit_mib=2048;
    double target_load=0,l2_load=.10,l3_load=.20,tight_load=.25,spill_load=.40,wm_load=.40,filter_table_load=.40,wm_table_load=.40;
    int repeats=1,warmup=0;
    bool diagnostics=false, calibrate=false, cursor_auto=false;
    std::size_t tune_mib=16, tune_trials=20, tune_repeats=3, tune_tolerance_percent=3;
    std::unordered_set<std::string> specified;
    bool fixed(const std::string& key) const { return specified.contains(key); }
    static Options parse(int argc,char**argv);
    static std::string usage();
};
struct Plan {
    Options opts;
    std::vector<int> cpus;
    std::size_t l2=0,l3=0,anchor=0,slots=0,id_bits=0,filter_words=0,wm_q=0,wm_slots=0,wm_bits=0;
    std::size_t wm_bytes() const { return wm_slots ? (wm_slots * wm_bits + 7) / 8 : 0; }
    bool topology_known=false,cache_detected=false;
    static Plan resolve(Options o,const Host& host);
    std::string json() const;
};
std::size_t power2(std::size_t n);
inline U mix(U x){x^=x>>30;x*=0xbf58476d1ce4e5b9ULL;x^=x>>27;x*=0x94d049bb133111ebULL;return x^(x>>31);}
}
