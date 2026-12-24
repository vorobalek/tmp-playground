#include "config/config.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <unordered_set>

namespace scan {
std::size_t power2(std::size_t n) {
    if(n<=1)return 1;
    if(n>(std::size_t(1)<<(std::numeric_limits<std::size_t>::digits-1)))throw std::runtime_error("size overflow");
    return std::bit_ceil(n);
}
std::string Options::usage(){return R"(scanner --algorithm rk|rk-filter|wm|ac --secret-count N --input FILE [options]
  Registry protocol on stdin (see README); --plan displays resolved settings without reading data.
  --hyperthreading on|off --core-limit N (0=all) --no-affinity --allow-unknown-topology
  --anchor-bytes N --min-secret-bytes N --max-secret-bytes N --base ODD
  --index-layout packed|bitmap|flat --slots auto|N --target-load auto|F --id-bits auto|N
  --cache-l2-bytes N --cache-l3-bytes N --l2-budget-percent N --l3-budget-percent N
  --l2-load F --l3-load F --tight-load F --spill-load F
  --filter-bits-per-entry N --filter-probes N --filter-words auto|N
  --wm-block-bytes N --wm-slots auto|N --wm-shift-bits auto|1|2|4|8 --wm-probes N
  --wm-load F --wm-table-load F --cursors-per-thread auto|N (WM, 1..32)
  --calibrate (WM synthetic profile; requires --min-secret-bytes)
  --tune-mib N --tune-trials N --tune-repeats N --tune-tolerance-percent N
  --filter-table-load F
  --ac-layout compact|dense --ac-dense-depth N --index-memory-limit-mib N
  --repeats N --warmup N --diagnostics --help
)";}
Options Options::parse(int argc,char**argv){
    Options o;auto& seen=o.specified;
    for(int i=1;i<argc;i++){
        std::string k=argv[i];if(!seen.insert(k).second)throw std::runtime_error("duplicate option "+k);
        if(k=="--help"){o.help=true;continue;}if(k=="--plan"){o.plan=true;continue;}if(k=="--calibrate"){o.calibrate=true;continue;}if(k=="--diagnostics"){o.diagnostics=true;continue;}
        if(k=="--no-affinity"){o.affinity=false;continue;}if(k=="--allow-unknown-topology"){o.allow_unknown=true;continue;}
        if(i+1==argc)throw std::runtime_error("missing value "+k);
        std::string v=argv[++i];
        auto u=[&](){if(v=="auto")return std::size_t(0);if(v.empty()||v[0]=='-')throw std::runtime_error("invalid integer "+k);std::size_t used=0;auto n=std::stoull(v,&used);if(used!=v.size())throw std::runtime_error("invalid integer "+k);return std::size_t(n);};
        auto f=[&](){if(v=="auto")return 0.;std::size_t used=0;auto n=std::stod(v,&used);if(used!=v.size()||!std::isfinite(n))throw std::runtime_error("invalid number "+k);return n;};
#define NUM(flag,field) else if(k==flag)o.field=u()
#define FLOAT(flag,field) else if(k==flag)o.field=f()
        if(k=="--algorithm")o.algorithm=v;
        else if(k=="--input")o.input=v;
        else if(k=="--index-layout")o.index_layout=v;
        else if(k=="--ac-layout")o.ac_layout=v;
        else if(k=="--hyperthreading"){if(v!="on"&&v!="off")throw std::runtime_error("hyperthreading must be on/off");o.ht=v=="on";}
        NUM("--secret-count",count);NUM("--core-limit",core_limit);NUM("--anchor-bytes",anchor);NUM("--min-secret-bytes",shortest);
        NUM("--max-secret-bytes",max_secret);NUM("--base",base);NUM("--slots",slots);NUM("--id-bits",id_bits);
        NUM("--filter-bits-per-entry",filter_bits);NUM("--filter-probes",filter_probes);NUM("--filter-words",filter_words);
        NUM("--wm-block-bytes",wm_block);NUM("--wm-slots",wm_slots);NUM("--wm-shift-bits",wm_bits);NUM("--wm-probes",wm_probes);else if(k=="--cursors-per-thread"){o.cursor_auto=v=="auto";o.cursors_per_thread=o.cursor_auto?1:u();}
        NUM("--tune-mib",tune_mib);NUM("--tune-trials",tune_trials);NUM("--tune-repeats",tune_repeats);NUM("--tune-tolerance-percent",tune_tolerance_percent);NUM("--ac-dense-depth",ac_depth);
        NUM("--cache-l2-bytes",cache_l2);NUM("--cache-l3-bytes",cache_l3);NUM("--l2-budget-percent",l2_percent);NUM("--l3-budget-percent",l3_percent);
        NUM("--index-memory-limit-mib",mem_limit_mib);
        FLOAT("--target-load",target_load);FLOAT("--l2-load",l2_load);FLOAT("--l3-load",l3_load);FLOAT("--tight-load",tight_load);FLOAT("--spill-load",spill_load);FLOAT("--wm-load",wm_load);FLOAT("--filter-table-load",filter_table_load);FLOAT("--wm-table-load",wm_table_load);
        else if(k=="--repeats"||k=="--warmup"){auto n=u();if(n>1000)throw std::runtime_error("too many repeats");(k=="--repeats"?o.repeats:o.warmup)=int(n);}
        else throw std::runtime_error("unknown option "+k);
#undef NUM
#undef FLOAT
    }
    if(o.help)return o;
    if(o.calibrate&&!o.fixed("--algorithm"))o.algorithm="wm";
    if(o.calibrate&&(o.plan||o.algorithm!="wm"||!o.shortest||!o.input.empty()))throw std::runtime_error("calibrate requires WM, declared minimum length, and no --plan/--input");
    if(!o.tune_mib||o.tune_mib>256||!o.tune_trials||o.tune_trials>64||!o.tune_repeats||o.tune_repeats>15||o.tune_tolerance_percent>25)throw std::runtime_error("invalid calibration limits");
    if(o.algorithm!="rk"&&o.algorithm!="rk-filter"&&o.algorithm!="wm"&&o.algorithm!="ac")throw std::runtime_error("unknown algorithm");
    if(o.cursors_per_thread<1||o.cursors_per_thread>MaxCursorsPerThread)throw std::runtime_error("cursors-per-thread must be 1..32");
    if(o.algorithm!="wm"&&(o.cursors_per_thread!=1||o.cursor_auto))throw std::runtime_error("multiple cursors are currently supported only by Wu-Manber");
    if(o.index_layout!="packed"&&o.index_layout!="flat"&&o.index_layout!="bitmap")throw std::runtime_error("index-layout must be packed/bitmap/flat");
    if(o.ac_layout!="compact"&&o.ac_layout!="dense")throw std::runtime_error("ac-layout must be compact/dense");
    if(!o.count||o.count>10000000||!o.anchor||o.anchor>255||!o.max_secret||o.max_secret>1000000||o.shortest>o.max_secret||o.anchor>o.max_secret)
        throw std::runtime_error("invalid count or secret dimensions");
    if(o.base<3||!(o.base&1))throw std::runtime_error("base must be odd >=3");
    if(!o.filter_bits||o.filter_bits>1024||o.filter_probes<1||o.filter_probes>8||!o.wm_block||o.wm_block>8||(o.wm_bits!=0&&o.wm_bits!=1&&o.wm_bits!=2&&o.wm_bits!=4&&o.wm_bits!=8)||!o.wm_probes||o.wm_probes>8||!o.ac_depth||o.ac_depth>32)
        throw std::runtime_error("invalid filter, WM or AC parameter");
    auto load=[](double x){return x>0&&x<1;};
    if((o.target_load&&!load(o.target_load))||!load(o.l2_load)||!load(o.l3_load)||!load(o.tight_load)||!load(o.spill_load)||!load(o.wm_load)||!load(o.filter_table_load)||!load(o.wm_table_load)||
       o.l2_percent<1||o.l2_percent>100||o.l3_percent<1||o.l3_percent>100||o.mem_limit_mib<1||o.mem_limit_mib>1048576||!o.repeats)
        throw std::runtime_error("invalid load, cache budget or repeats");
    if(o.slots&&o.target_load)throw std::runtime_error("choose either slots or target-load");
    if(!o.plan&&!o.calibrate&&o.input.empty())throw std::runtime_error("--input required");
    return o;
}
Plan Plan::resolve(Options o,const Host& host){
    Plan p;p.opts=o;p.topology_known=host.topology_known;p.cache_detected=host.l2>0||host.l3>0;
    if(!o.ht&&!host.topology_known&&!o.allow_unknown)throw std::runtime_error("physical core topology unavailable; use --hyperthreading on or --allow-unknown-topology");
    p.cpus=o.ht?host.logical:host.cores;
    if(o.core_limit&&p.cpus.size()>o.core_limit)p.cpus.resize(o.core_limit);
    if(p.cpus.empty())throw std::runtime_error("no CPUs available");
    p.l2=o.cache_l2?o.cache_l2:(host.l2?host.l2:512*1024);
    p.l3=o.cache_l3?o.cache_l3:(host.l3?host.l3:16*1024*1024);
    p.anchor=o.shortest?std::min(o.shortest,o.anchor):o.anchor;
    if(o.algorithm=="ac")return p;
    p.id_bits=o.id_bits?o.id_bits:(o.count<=65535?16:std::max<unsigned>(20,std::bit_width(o.count)));
    if(p.id_bits<1||p.id_bits>31||o.count>((U(1)<<p.id_bits)-1))throw std::runtime_error("id-bits cannot represent count");
    const auto slot_bytes=o.index_layout=="flat"?12u:4u;
    auto table_bytes=[&](std::size_t slots){return o.index_layout=="bitmap"?((slots+63)/64)*12+o.count*4:slots*slot_bytes;};
    auto cap=[&](double load){return power2(std::max(o.count+1,std::size_t(std::ceil(o.count/load))));};
    const auto l2_budget=p.l2*o.l2_percent/100,l3_budget=p.l3*o.l3_percent/100;
    if(o.slots)p.slots=o.slots;
    else if(o.target_load)p.slots=cap(o.target_load);
    else if(o.algorithm=="rk-filter")p.slots=cap(o.filter_table_load);
    else if(o.algorithm=="wm")p.slots=cap(o.wm_table_load);
    else if(table_bytes(cap(o.l2_load))<=l2_budget)p.slots=cap(o.l2_load);
    else if(table_bytes(cap(o.l3_load))<=l3_budget)p.slots=cap(o.l3_load);
    else if(table_bytes(cap(o.tight_load))<=l3_budget)p.slots=cap(o.tight_load);
    else p.slots=cap(o.spill_load);
    if(!std::has_single_bit(p.slots)||p.slots<=o.count)throw std::runtime_error("slots must be power of two > count");
    if(o.algorithm=="rk-filter"){
        p.filter_words=o.filter_words?o.filter_words:power2((o.count*o.filter_bits+63)/64);
        if(!std::has_single_bit(p.filter_words))throw std::runtime_error("filter-words must be power of two");
    }
    if(o.algorithm=="wm"){
        p.wm_q=std::min(p.anchor,o.wm_block);
        p.wm_bits=o.wm_bits?o.wm_bits:(p.anchor-p.wm_q+1<=15?4:8);
        auto ideal=power2(std::size_t(std::ceil(o.count*(p.anchor-p.wm_q+1)/o.wm_load)));
        p.wm_slots=o.wm_slots?o.wm_slots:std::min(ideal,std::max<std::size_t>(1,std::bit_floor(l3_budget*8/p.wm_bits)));
        if(p.wm_slots>std::numeric_limits<std::size_t>::max()/8||!std::has_single_bit(p.wm_slots))throw std::runtime_error("wm-slots must be power of two");
    }
    auto budget=o.mem_limit_mib*1024*1024;
    if(p.slots>budget/slot_bytes||p.filter_words>budget/8||p.wm_bytes()>budget)throw std::runtime_error("index capacity exceeds configured memory limit");
    auto estimate=p.slots*slot_bytes+o.count*60+p.filter_words*8+p.wm_bytes();
    if(o.index_layout=="bitmap")estimate+=table_bytes(p.slots);
    if(estimate>budget)throw std::runtime_error("index exceeds configured memory limit");
    return p;
}
std::string Plan::json()const{
    std::size_t table=opts.index_layout=="bitmap"?((slots+63)/64)*12+opts.count*4:slots*(opts.index_layout=="packed"?4:12);
    std::ostringstream s;s<<"{\"algorithm\":\""<<opts.algorithm<<"\",\"index_layout\":\""<<opts.index_layout<<"\",\"ac_layout\":\""<<opts.ac_layout
    <<"\",\"count\":"<<opts.count<<",\"workers\":"<<cpus.size()<<",\"cursors_per_thread\":"<<opts.cursors_per_thread<<",\"cursor_auto\":"<<(opts.cursor_auto?"true":"false")<<",\"hyperthreading\":\""<<(opts.ht?"on":"off")<<"\",\"affinity\":"<<(opts.affinity?"true":"false")<<",\"topology_known\":"<<(topology_known?"true":"false")<<",\"cache_detected\":"<<(cache_detected?"true":"false")
    <<",\"hot_bytes\":"<<(opts.algorithm=="ac"?"null":std::to_string(table+filter_words*8+wm_bytes()))<<",\"table_bytes\":"<<(opts.algorithm=="ac"?"null":std::to_string(table))<<",\"primary_hot_bytes\":"<<(opts.algorithm=="ac"?"null":std::to_string(wm_slots?wm_bytes():filter_words?filter_words*8:opts.index_layout=="bitmap"?((slots+63)/64)*8:table))<<",\"l2_bytes\":"<<l2<<",\"l3_bytes\":"<<l3<<",\"anchor_bytes\":"<<anchor<<",\"base\":"<<opts.base<<",\"slots\":"<<slots<<",\"id_bits\":"<<id_bits<<",\"filter_words\":"<<filter_words<<",\"filter_probes\":"<<opts.filter_probes<<",\"wm_block_bytes\":"<<wm_q<<",\"wm_shift_bits\":"<<wm_bits<<",\"wm_probes\":"<<(wm_slots?opts.wm_probes:0)<<",\"wm_bytes\":"<<wm_bytes()<<",\"wm_slots\":"<<wm_slots<<",\"cpus\":[";
    for(std::size_t i=0;i<cpus.size();i++){if(i)s<<",";s<<cpus[i];}s<<"]}";return s.str();
}
}
