#include "tuning/tuner.hpp"
#include "tuning/synthetic.hpp"
#include "algorithms/wu_manber/wu_manber.hpp"
#include "io/registry.hpp"
#include <algorithm>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <optional>
#include <random>
#include <set>
#include <sstream>
#include <stdexcept>

namespace scan {
namespace {

using Clock=std::chrono::steady_clock;
struct Trial {
    Plan plan;
    double speed=0;
    std::size_t bytes=0;
    std::string stage;
};
bool same_matches(const Result& a,const Result& b){return a.hits==b.hits&&a.checksum==b.checksum;}

Trial measure(WuManberAlgorithm& algo,Plan p,std::span<const unsigned char> data,
              std::optional<Result>& reference,const std::string& stage){
    algo.set_cursors(p.opts.cursors_per_thread);
    const auto warm=execute(algo,data,p.cpus.size());
    if(!reference)reference=warm;
    else if(!same_matches(*reference,warm))throw std::runtime_error("calibration correctness mismatch");
    std::vector<double> rates;
    for(std::size_t i=0;i<p.opts.tune_repeats;++i){
        auto begin=Clock::now();
        const auto result=execute(algo,data,p.cpus.size());
        const auto sec=std::chrono::duration<double>(Clock::now()-begin).count();
        if(!same_matches(*reference,result))throw std::runtime_error("calibration correctness mismatch");
        rates.push_back(double(data.size())/1048576.0/std::max(sec,1e-9));
    }
    std::sort(rates.begin(),rates.end());
    const auto mid=rates.size()/2;
    const auto speed=rates.size()%2?rates[mid]:(rates[mid-1]+rates[mid])/2;
    return {std::move(p),speed,algo.index_bytes(),stage};
}

Trial choose(const std::vector<Trial>& trials,std::size_t tolerance){
    if(trials.empty())throw std::runtime_error("no tuning candidates");
    const auto best=std::max_element(trials.begin(),trials.end(),[](auto& a,auto& b){return a.speed<b.speed;})->speed;
    const auto threshold=best*(100-tolerance)/100.0;
    std::optional<Trial> selected;
    for(const auto& t:trials){
        if(t.speed<threshold)continue;
        // Among closely performing candidates, prefer the smaller index;
        // for equal memory, prefer fewer concurrent cursors and finally speed.
        if(!selected||t.bytes<selected->bytes||
          (t.bytes==selected->bytes&&(t.plan.opts.cursors_per_thread<selected->plan.opts.cursors_per_thread||
          (t.plan.opts.cursors_per_thread==selected->plan.opts.cursors_per_thread&&t.speed>selected->speed))))selected=t;
    }
    return *selected;
}

std::unique_ptr<ISearchAlgorithm> build(const Plan& p,const SyntheticCatalog& catalog){
    auto bytes=catalog.registry(p);
    RegistryReader reader{std::span<const unsigned char>(bytes)};
    return make_algorithm(p,reader);
}

std::vector<Trial> cursor_trials(WuManberAlgorithm& algo,Plan p,std::span<const unsigned char> data,
                                  std::optional<Result>& reference,const std::string& stage,bool locked){
    std::vector<std::size_t> counts;
    if(locked)counts={p.opts.cursors_per_thread};
    else{
        counts={1,2,4,8,16,32};
        if(std::find(counts.begin(),counts.end(),p.opts.cursors_per_thread)==counts.end())
            counts.push_back(p.opts.cursors_per_thread);
        std::mt19937 rng(9950);std::shuffle(counts.begin(),counts.end(),rng);
    }
    std::vector<Trial> out;
    for(auto count:counts){
        p.opts.cursors_per_thread=count;
        p.opts.cursor_auto=false;
        out.push_back(measure(algo,p,data,reference,stage));
    }
    return out;
}

std::string geometry(const Plan& p){
    std::ostringstream out;
    out<<p.anchor<<':'<<p.wm_q<<':'<<p.wm_bits<<':'<<p.wm_slots<<':'<<p.opts.wm_probes<<':'<<p.opts.index_layout<<':'<<p.slots<<':'<<p.id_bits;
    return out.str();
}

void emit_trial(std::ostream& out,const Trial& t){
    out<<"{\"stage\":\""<<t.stage<<"\",\"mib_s\":"<<t.speed<<",\"index_bytes\":"<<t.bytes<<",\"plan\":"<<t.plan.json()<<'}';
}

void emit_args(std::ostream& out,const Plan& p){
    std::vector<std::string> args;
    const auto put=[&](std::string key,auto value){args.push_back(std::move(key));args.push_back(std::to_string(value));};
    args={"--algorithm","wm","--index-layout",p.opts.index_layout,"--hyperthreading",p.opts.ht?"on":"off"};
    put("--secret-count",p.opts.count);put("--min-secret-bytes",p.opts.shortest);put("--max-secret-bytes",p.opts.max_secret);
    put("--anchor-bytes",p.anchor);put("--base",p.opts.base);put("--wm-block-bytes",p.wm_q);put("--wm-shift-bits",p.wm_bits);
    put("--wm-probes",p.opts.wm_probes);put("--wm-slots",p.wm_slots);put("--slots",p.slots);put("--id-bits",p.id_bits);
    put("--cursors-per-thread",p.opts.cursors_per_thread);put("--core-limit",p.cpus.size());put("--index-memory-limit-mib",p.opts.mem_limit_mib);
    if(!p.opts.affinity)args.push_back("--no-affinity");
    if(p.opts.allow_unknown)args.push_back("--allow-unknown-topology");
    out<<'[';for(std::size_t i=0;i<args.size();++i){if(i)out<<',';out<<'"'<<args[i]<<'"';}out<<']';
}

}

void tune_cursors(ISearchAlgorithm& algorithm,Plan& p,std::span<const unsigned char> input,std::ostream& log){
    auto& wm=dynamic_cast<WuManberAlgorithm&>(algorithm);
    const auto sample=input.first(std::min(input.size(),p.opts.tune_mib*1024*1024));
    if(sample.size()<p.anchor||sample.empty()){
        p.opts.cursors_per_thread=1;wm.set_cursors(1);return;
    }
    std::optional<Result> reference;
    auto trials=cursor_trials(wm,p,sample,reference,"runtime",false);
    const auto winner=choose(trials,p.opts.tune_tolerance_percent);
    p.opts.cursors_per_thread=winner.plan.opts.cursors_per_thread;
    wm.set_cursors(p.opts.cursors_per_thread);
    log<<"tune cursors="<<p.opts.cursors_per_thread<<" sample_bytes="<<sample.size()<<" mib_s="<<winner.speed<<" (untimed scan setup)\n";
}

Plan calibrate(const Options& options,const Host& host,std::ostream& output){
    Options seed=options;
    // Defaults are candidates, not assumptions about universal optimality.
    if(!seed.fixed("--index-layout"))seed.index_layout="bitmap";
    if(!seed.fixed("--wm-block-bytes"))seed.wm_block=4;
    if(!seed.fixed("--wm-shift-bits")||!seed.wm_bits)seed.wm_bits=2;
    const bool cursor_locked=seed.fixed("--cursors-per-thread")&&!seed.cursor_auto;
    if(!cursor_locked)seed.cursors_per_thread=1;
    seed.cursor_auto=false;
    const Plan seed_plan=Plan::resolve(seed,host);
    if(seed.affinity)host.apply(seed_plan.cpus);
    const SyntheticCatalog catalog(seed);
    const auto data=catalog.data();
    std::optional<Result> reference;
    std::vector<Trial> all;
    std::set<std::string> geometries;
    std::size_t built=0;
    {
        auto algo=build(seed_plan,catalog);
        auto& wm=dynamic_cast<WuManberAlgorithm&>(*algo);
        auto trials=cursor_trials(wm,seed_plan,data,reference,"initial-cursors",cursor_locked);
        all.insert(all.end(),trials.begin(),trials.end());
    }
    if(!reference||!reference->hits)throw std::runtime_error("synthetic calibration found no positive matches");
    ++built;geometries.insert(geometry(seed_plan));
    Trial current=choose(all,options.tune_tolerance_percent);
    // Coordinate search with a bounded count of distinct index builds. Manual
    // options are constraints, not dimensions to silently override.
    auto sweep=[&](const char* name,const std::vector<Options>& candidates){
        std::vector<Trial> group{current};
        for(auto candidate:candidates){
            if(built>=options.tune_trials)break;
            candidate.cursors_per_thread=current.plan.opts.cursors_per_thread;
            std::optional<Plan> p;
            try{p=Plan::resolve(candidate,host);}
            catch(const std::runtime_error&){continue;} // infeasible under declared memory/slot constraints
            if(!geometries.insert(geometry(*p)).second)continue;
            auto algo=build(*p,catalog);++built;
            auto t=measure(dynamic_cast<WuManberAlgorithm&>(*algo),*p,data,reference,name);
            all.push_back(t);group.push_back(std::move(t));
        }
        current=choose(group,options.tune_tolerance_percent);
    };
    auto variants=[&](auto values,auto member){
        std::vector<Options> out;
        for(auto value:values){auto o=current.plan.opts;o.*member=value;out.push_back(std::move(o));}
        return out;
    };
    if(!options.fixed("--anchor-bytes")){
        std::vector<std::size_t> widths;
        for(auto n:{8u,16u,24u,32u})widths.push_back(std::min<std::size_t>(options.shortest,n));
        sweep("anchor",variants(widths,&Options::anchor));
    }
    if(!options.fixed("--wm-block-bytes"))sweep("block",variants(std::vector<std::size_t>{3,4,5,6,8},&Options::wm_block));
    if(!options.fixed("--wm-shift-bits")||!options.wm_bits)sweep("bits",variants(std::vector<std::size_t>{1,2,4,8},&Options::wm_bits));
    if(!options.wm_slots&&!options.fixed("--l3-budget-percent"))sweep("cache-budget",variants(std::vector<std::size_t>{25,50,80},&Options::l3_percent));
    if(!options.fixed("--index-layout"))sweep("layout",variants(std::vector<std::string>{"packed","bitmap"},&Options::index_layout));
    if(!options.slots&&!options.target_load&&!options.fixed("--wm-table-load"))sweep("confirmation-load",variants(std::vector<double>{0.20,0.40,0.60},&Options::wm_table_load));
    if(!options.fixed("--wm-probes"))sweep("probes",variants(std::vector<std::size_t>{1,2},&Options::wm_probes));
    // Re-tune cursors on the selected geometry, as table working set changed.
    {
        auto algo=build(current.plan,catalog);
        auto& wm=dynamic_cast<WuManberAlgorithm&>(*algo);
        auto trials=cursor_trials(wm,current.plan,data,reference,"final-cursors",cursor_locked);
        all.insert(all.end(),trials.begin(),trials.end());
        current=choose(trials,options.tune_tolerance_percent);
    }
    const auto initial=std::find_if(all.begin(),all.end(),[&](const Trial& t){return t.stage=="initial-cursors"&&t.plan.opts.cursors_per_thread==seed_plan.opts.cursors_per_thread;});
    output<<std::setprecision(10)<<"{\"mode\":\"synthetic-calibration\",\"sample_bytes\":"<<data.size()
          <<",\"distinct_index_trials\":"<<built<<",\"reference_hits\":"<<reference->hits<<",\"baseline_mib_s\":"<<initial->speed
          <<",\"selected_mib_s\":"<<current.speed<<",\"index_bytes\":"<<current.bytes<<",\"plan\":"<<current.plan.json()<<",\"args\":";
    emit_args(output,current.plan);
    output<<",\"trials\":[";
    for(std::size_t i=0;i<all.size();++i){if(i)output<<',';emit_trial(output,all[i]);}
    output<<"]}\n";
    return current.plan;
}

}
