#include "tuning/profile_cache.hpp"
#include <openssl/sha.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <thread>
namespace scan {
namespace {
constexpr char Version[]="wm-race-v2";
#ifndef SCANNER_BUILD_ID
#define SCANNER_BUILD_ID "manual-wm-race-v2"
#endif
#ifndef SCANNER_BUILD_FLAVOR
#define SCANNER_BUILD_FLAVOR "default"
#endif
std::filesystem::path path(const Options& o,const std::string& key){return std::filesystem::path(o.tune_cache)/(key+".profile");}
}
std::string profile_key(const Options& o,const Host& h,const Plan& seed){
    // Only public configuration, aggregate catalog lengths and CPU information.
    // No samples, fingerprints, keys or secret values enter this digest.
    std::ostringstream s;s<<std::setprecision(17)<<Version<<'|'<<SCANNER_BUILD_ID<<'|'<<SCANNER_BUILD_FLAVOR<<'|';
#ifdef __VERSION__
    s<<__VERSION__;
#elif defined(_MSC_VER)
    s<<_MSC_VER;
#endif
#ifdef __AVX512F__
    s<<"|avx512";
#endif
#ifdef __AVX2__
    s<<"|avx2";
#endif
#ifndef NDEBUG
    s<<"|debug";
#endif
    s<<'|'<<h.cpu_model<<'|'<<seed.json()<<'|'<<o.shortest<<'|'<<o.max_secret<<'|'<<o.length_histogram
     <<'|'<<o.mem_limit_mib<<'|'<<o.wm_load<<'|'<<o.wm_table_load<<'|'<<o.target_load<<'|'<<o.l3_percent
     <<'|'<<o.tune_mib<<'|'<<o.tune_trials<<'|'<<o.tune_repeats<<'|'<<o.tune_min_ms<<'|'<<o.tune_tolerance_percent;
    for(auto& g:h.l3_groups){s<<"|l3:";for(int c:g)s<<c<<',';}
    std::vector<std::string> flags(o.specified.begin(),o.specified.end());std::sort(flags.begin(),flags.end());
    for(auto& f:flags)if(f!="--tune-cache"&&f!="--no-tune-cache")s<<'|'<<f;
    auto input=s.str();unsigned char digest[SHA256_DIGEST_LENGTH];SHA256(reinterpret_cast<const unsigned char*>(input.data()),input.size(),digest);
    std::ostringstream hex;for(auto byte:digest)hex<<std::hex<<std::setw(2)<<std::setfill('0')<<unsigned(byte);return hex.str();
}
std::optional<CachedProfile> read_profile(const Options& o,const Host& h,const Plan& seed,const std::string& key){
    if(o.no_tune_cache)return {};
    try{
        std::ifstream f(path(o,key));std::string v,k,layout;Options p=seed.opts;CachedProfile saved;
        if(!(f>>v>>k>>p.anchor>>p.wm_block>>p.wm_bits>>p.wm_probes>>p.wm_slots>>p.slots>>p.id_bits>>p.cursors_per_thread>>layout>>saved.baseline>>saved.selected>>saved.bytes>>saved.reference_hits)||v!=Version||k!=key)return {};
        std::string extra;if(f>>extra)return {};
        if(!std::isfinite(saved.baseline)||!std::isfinite(saved.selected)||saved.baseline<=0||saved.selected<=0||!saved.bytes||!saved.reference_hits)return {};
        if(!p.anchor||p.anchor>o.shortest||!p.wm_block||p.wm_block>8||p.wm_block>p.anchor||
           (p.wm_bits!=1&&p.wm_bits!=2&&p.wm_bits!=4&&p.wm_bits!=8)||!p.wm_probes||p.wm_probes>8||
           !p.wm_slots||!p.slots||!p.id_bits||!p.cursors_per_thread||p.cursors_per_thread>32||
           (layout!="bitmap"&&layout!="packed"&&layout!="flat"))return {};
        p.index_layout=layout;p.target_load=0;p.cursor_auto=false;
        saved.plan=Plan::resolve(p,h);
        // Explicit constraints are checked even on a malformed or tampered cache.
        auto& q=saved.plan;
        if((o.fixed("--anchor-bytes")&&q.anchor!=seed.anchor)||(o.fixed("--wm-block-bytes")&&q.wm_q!=seed.wm_q)||
           (o.fixed("--wm-shift-bits")&&o.wm_bits&&q.wm_bits!=seed.wm_bits)||(o.fixed("--wm-probes")&&q.opts.wm_probes!=seed.opts.wm_probes)||
           (o.wm_slots&&q.wm_slots!=seed.wm_slots)||(o.slots&&q.slots!=seed.slots)||((o.target_load||o.fixed("--wm-table-load"))&&q.slots!=seed.slots)||
           (o.fixed("--index-layout")&&q.opts.index_layout!=seed.opts.index_layout)||(o.id_bits&&q.id_bits!=seed.id_bits)||
           (o.fixed("--cursors-per-thread")&&!o.cursor_auto&&q.opts.cursors_per_thread!=seed.opts.cursors_per_thread))return {};
        return saved;
    }catch(...){return {};}
}
bool write_profile(const Options& o,const std::string& key,const CachedProfile& saved){
    if(o.no_tune_cache)return false;
    std::filesystem::path temp;
    try{
        std::filesystem::create_directories(o.tune_cache);
        auto target=path(o,key);temp=target;temp+=".tmp-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+"-"+std::to_string(std::hash<std::thread::id>{}(std::this_thread::get_id()));
        auto& p=saved.plan;
        {std::ofstream f(temp,std::ios::trunc);f<<std::setprecision(17)<<Version<<' '<<key<<' '<<p.anchor<<' '<<p.wm_q<<' '<<p.wm_bits<<' '<<p.opts.wm_probes<<' '<<p.wm_slots<<' '<<p.slots<<' '<<p.id_bits<<' '<<p.opts.cursors_per_thread<<' '<<p.opts.index_layout<<' '<<saved.baseline<<' '<<saved.selected<<' '<<saved.bytes<<' '<<saved.reference_hits<<'\n';f.close();if(!f)throw std::runtime_error("write profile");}
        std::error_code ec;std::filesystem::rename(temp,target,ec); // POSIX replace; on Windows existing winner can remain
        if(ec){std::filesystem::remove(temp);return false;}
        return true;
    }catch(...){std::error_code ec;if(!temp.empty())std::filesystem::remove(temp,ec);return false;}
}
}
