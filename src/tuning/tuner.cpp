#include "tuning/tuner.hpp"
#include "tuning/synthetic.hpp"
#include "tuning/profile_cache.hpp"
#include "algorithms/wu_manber/wu_manber.hpp"
#include "io/registry.hpp"
#include <algorithm>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <map>
#include <numeric>
#include <random>
#include <set>
#include <sstream>
#include <stdexcept>

namespace scan {
namespace {
using Clock=std::chrono::steady_clock;
using Sample=std::vector<std::span<const unsigned char>>;
struct Trial{
    Plan plan;
    double speed=0,minimum=0,maximum=0;
    std::size_t bytes=0,passes=0;
    std::string stage;
    std::vector<double> rates;
};
bool same(const Result& a,const Result& b){return a.hits==b.hits&&a.checksum==b.checksum;}
Result scan_all(Executor& pool,const ISearchAlgorithm& algo,const Sample& sample){
    Result r;for(auto s:sample)r.merge(pool.run(algo,s));return r;
}
std::size_t sample_bytes(const Sample& s){std::size_t n=0;for(auto part:s)n+=part.size();return n;}
Sample representative(std::span<const unsigned char> data,std::size_t limit){
    if(data.size()<=limit)return {data};
    auto n=limit/3;return {data.first(n),data.subspan((data.size()-n)/2,n),data.last(limit-2*n)};
}
void batch(Trial& t,WuManberAlgorithm& algo,Executor& pool,const Sample& sample,const Result& reference,std::size_t ms){
    algo.set_cursors(t.plan.opts.cursors_per_thread);
    // Warm every configuration after a switch; the timed interval uses the
    // persistent pool and repeats full scans, not individual timer microcalls.
    if(!same(scan_all(pool,algo,sample),reference))throw std::runtime_error("calibration correctness mismatch (warmup)");
    const auto begin=Clock::now();std::size_t passes=0;double seconds=0;
    do{
        if(!same(scan_all(pool,algo,sample),reference))throw std::runtime_error("calibration correctness mismatch");
        ++passes;seconds=std::chrono::duration<double>(Clock::now()-begin).count();
    }while(seconds<double(ms)/1000.0);
    t.passes+=passes;t.rates.push_back(double(sample_bytes(sample))*double(passes)/1048576.0/std::max(seconds,1e-9));
    t.bytes=algo.index_bytes();
    auto rates=t.rates;std::sort(rates.begin(),rates.end());auto mid=rates.size()/2;
    t.speed=rates.size()%2?rates[mid]:(rates[mid-1]+rates[mid])/2;
    t.minimum=rates.front();t.maximum=rates.back();
}
std::string geometry(const Plan& p){
    std::ostringstream out;out<<p.anchor<<':'<<p.wm_q<<':'<<p.wm_bits<<':'<<p.wm_slots<<':'<<p.opts.wm_probes<<':'<<p.opts.index_layout<<':'<<p.slots<<':'<<p.id_bits;return out.str();
}
std::string identity(const Plan& p){return geometry(p)+":"+std::to_string(p.opts.cursors_per_thread);}
std::unique_ptr<ISearchAlgorithm> build(const Plan& p,const SyntheticCatalog& catalog){
    auto raw=catalog.registry(p);RegistryReader r{std::span<const unsigned char>(raw)};return make_algorithm(p,r);
}
Trial choose(const std::vector<Trial>& trials,std::size_t tolerance){
    if(trials.empty())throw std::runtime_error("no tuning candidates");
    const auto best=std::max_element(trials.begin(),trials.end(),[](auto& a,auto& b){return a.speed<b.speed;})->speed;
    const auto threshold=best*(100-tolerance)/100.0;
    const Trial* selected=nullptr;
    for(const auto& t:trials){
        if(t.speed<threshold)continue;
        if(!selected||t.bytes<selected->bytes||(t.bytes==selected->bytes&&
           (t.plan.opts.cursors_per_thread<selected->plan.opts.cursors_per_thread||
           (t.plan.opts.cursors_per_thread==selected->plan.opts.cursors_per_thread&&t.speed>selected->speed))))selected=&t;
    }
    return *selected;
}
std::vector<Plan> survivors(std::vector<Trial> rounds,std::size_t keep){
    std::sort(rounds.begin(),rounds.end(),[](auto& a,auto& b){return a.speed>b.speed;});
    keep=std::min(keep,rounds.size());
    std::vector<Plan> out;for(std::size_t i=0;i<keep;++i)out.push_back(rounds[i].plan);
    // Retain a small bounded number of candidates whose observed ranges
    // overlap the cutoff; do not eliminate them based on a noisy median alone.
    for(std::size_t i=keep;i<rounds.size()&&out.size()<keep+std::max<std::size_t>(1,keep/4);++i)
        if(rounds[i].maximum>=rounds[keep-1].minimum)out.push_back(rounds[i].plan);
    return out;
}
std::vector<std::size_t> cursors(const Plan& p,bool locked){
    if(locked)return {p.opts.cursors_per_thread};
    std::vector<std::size_t> c{1,2,4,8,16,32};
    if(std::find(c.begin(),c.end(),p.opts.cursors_per_thread)==c.end())c.push_back(p.opts.cursors_per_thread);
    return c;
}
std::vector<Plan> geometries(const Options& options,const Plan& seed,const Host& host,std::mt19937& rng){
    auto s=seed.opts;
    auto o=options;
    std::vector<Plan> out{seed};std::set<std::string> seen{geometry(seed)};
    auto add=[&](Options candidate){
        if(out.size()>=o.tune_trials)return;
        try {auto p=Plan::resolve(candidate,host);if(seen.insert(geometry(p)).second)out.push_back(std::move(p));}
        catch(const std::runtime_error&){} // infeasible under index-memory limit
    };
    auto anchors=o.fixed("--anchor-bytes")?std::vector<std::size_t>{s.anchor}:std::vector<std::size_t>{8,16,24,32};
    auto blocks=o.fixed("--wm-block-bytes")?std::vector<std::size_t>{s.wm_block}:std::vector<std::size_t>{3,4,5,6,8};
    auto bits=o.fixed("--wm-shift-bits")&&o.wm_bits?std::vector<std::size_t>{s.wm_bits}:std::vector<std::size_t>{1,2,4,8};
    auto budgets=o.wm_slots||o.fixed("--l3-budget-percent")?std::vector<std::size_t>{s.l3_percent}:std::vector<std::size_t>{25,50,65,90};
    auto layouts=o.fixed("--index-layout")?std::vector<std::string>{s.index_layout}:std::vector<std::string>{"bitmap","packed","flat"};
    auto loads=o.slots||o.target_load||o.fixed("--wm-table-load")?std::vector<double>{s.wm_table_load}:std::vector<double>{.20,.40,.60};
    auto probes=o.fixed("--wm-probes")?std::vector<std::size_t>{s.wm_probes}:std::vector<std::size_t>{1,2};
    auto candidate=[&](std::size_t a,std::size_t q,std::size_t b,std::size_t budget,const std::string& layout,double load,std::size_t probe){
        auto p=s;p.anchor=a;p.wm_block=q;p.wm_bits=b;p.l3_percent=budget;p.index_layout=layout;p.wm_table_load=load;p.wm_probes=probe;add(p);
    };
    // Compare all anchors against the conservative seed, then useful joint
    // anchor/block proposals. Reserve the rest of the budget for joint sampling.
    for(auto a:anchors)candidate(a,s.wm_block,s.wm_bits,s.l3_percent,s.index_layout,s.wm_table_load,s.wm_probes);
    for(auto q:blocks)candidate(anchors.back(),q,s.wm_bits,s.l3_percent,s.index_layout,s.wm_table_load,s.wm_probes);
    for(auto q:blocks)if(q==5||q==6)candidate(s.anchor,q,s.wm_bits,s.l3_percent,s.index_layout,s.wm_table_load,s.wm_probes);
    // Randomized cross-product enumeration without replacement; deduplicate
    // resolved geometries (cache caps and clamped anchors can make flags equivalent).
    struct Cell{std::size_t a,q,b,c,l,t,p;};
    std::vector<Cell> cells;
    for(auto a:anchors)for(auto q:blocks)for(auto b:bits)for(auto c:budgets)
    for(std::size_t l=0;l<layouts.size();++l)for(std::size_t t=0;t<loads.size();++t)for(auto p:probes)
        cells.push_back({a,q,b,c,l,t,p});
    std::shuffle(cells.begin(),cells.end(),rng);
    for(auto c:cells){if(out.size()>=o.tune_trials)break;candidate(c.a,c.q,c.b,c.c,layouts[c.l],loads[c.t],c.p);}
    return out;
}
std::vector<Trial> race(const std::vector<Plan>& plans,const SyntheticCatalog& catalog,Executor& pool,
                        const Sample& sample,const Result& reference,std::size_t ms,std::size_t repeats,
                        const std::string& stage,std::mt19937& rng){
    std::map<std::string,std::vector<Trial>> group;
    for(auto& p:plans)group[geometry(p)].push_back({p,0,0,0,0,0,stage,{}});
    std::vector<std::string> order;for(auto& [g,v]:group)order.push_back(g);
    std::shuffle(order.begin(),order.end(),rng);std::vector<Trial> results;
    // Only one immutable index is alive at a time; cursor sweeps share it.
    for(auto& g:order){
        auto& trials=group.at(g);auto algo=build(trials.front().plan,catalog);
        auto& wm=dynamic_cast<WuManberAlgorithm&>(*algo);
        std::vector<std::size_t> round(trials.size());std::iota(round.begin(),round.end(),0);
        for(std::size_t i=0;i<repeats;++i){std::shuffle(round.begin(),round.end(),rng);for(auto j:round)batch(trials[j],wm,pool,sample,reference,ms);}
        results.insert(results.end(),trials.begin(),trials.end());
    }
    return results;
}
void emit_trial(std::ostream& out,const Trial& t){
    out<<"{\"stage\":\""<<t.stage<<"\",\"mib_s\":"<<t.speed<<",\"min_mib_s\":"<<t.minimum<<",\"max_mib_s\":"<<t.maximum<<",\"passes\":"<<t.passes<<",\"index_bytes\":"<<t.bytes<<",\"rates\":[";
    for(std::size_t i=0;i<t.rates.size();++i){if(i)out<<',';out<<t.rates[i];}out<<"],\"plan\":"<<t.plan.json()<<'}';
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
void emit(std::ostream& out,const CachedProfile& r,const std::vector<Trial>& trials,std::size_t built,std::size_t sample,std::size_t combos,bool cached,bool saved){
    out<<std::setprecision(10)<<"{\"mode\":\"synthetic-calibration\",\"strategy\":\"successive-halving-v2\",\"cache_hit\":"<<(cached?"true":"false")<<",\"cache_saved\":"<<(saved?"true":"false")
       <<",\"sample_bytes\":"<<sample<<",\"distinct_index_trials\":"<<built<<",\"candidate_combinations\":"<<combos<<",\"reference_hits\":"<<r.reference_hits
       <<",\"baseline_mib_s\":"<<r.baseline<<",\"selected_mib_s\":"<<r.selected<<",\"index_bytes\":"<<r.bytes<<",\"plan\":"<<r.plan.json()<<",\"args\":";
    emit_args(out,r.plan);out<<",\"trials\":[";
    for(std::size_t i=0;i<trials.size();++i){if(i)out<<',';emit_trial(out,trials[i]);}out<<"]}\n";
}
}
void tune_cursors(ISearchAlgorithm& algorithm,Plan& p,std::span<const unsigned char> input,std::ostream& log,Executor& pool){
    auto& wm=dynamic_cast<WuManberAlgorithm&>(algorithm);
    if(input.size()<p.anchor){p.opts.cursors_per_thread=1;wm.set_cursors(1);return;}
    auto sample=representative(input,p.opts.tune_mib*1048576);
    wm.set_cursors(1);auto ref=scan_all(pool,algorithm,sample);
    std::mt19937 rng(9950);std::vector<Trial> trials;
    for(auto c:cursors(p,false)){auto q=p;q.opts.cursors_per_thread=c;trials.push_back({q});}
    std::shuffle(trials.begin(),trials.end(),rng);
    auto ms=p.opts.tune_min_ms;
    for(auto& t:trials)batch(t,wm,pool,sample,ref,std::max<std::size_t>(1,ms/10));
    auto selected=survivors(trials,3);trials.clear();for(auto& q:selected)trials.push_back({q});
    for(std::size_t k=0;k<p.opts.tune_repeats;++k){std::shuffle(trials.begin(),trials.end(),rng);for(auto& t:trials)batch(t,wm,pool,sample,ref,ms);}
    auto winner=choose(trials,p.opts.tune_tolerance_percent);p.opts.cursors_per_thread=winner.plan.opts.cursors_per_thread;wm.set_cursors(p.opts.cursors_per_thread);
    log<<"tune cursors="<<p.opts.cursors_per_thread<<" sample_bytes="<<sample_bytes(sample)<<" mib_s="<<winner.speed<<" (untimed scan setup)\n";
}
Plan calibrate(const Options& options,const Host& host,std::ostream& output){
    Options seed=options;parse_length_histogram(options);
    if(!seed.fixed("--index-layout"))seed.index_layout="bitmap";
    if(!seed.fixed("--wm-block-bytes"))seed.wm_block=4;
    if(!seed.fixed("--wm-shift-bits")||!seed.wm_bits)seed.wm_bits=2;
    const bool locked=seed.fixed("--cursors-per-thread")&&!seed.cursor_auto;
    if(!locked)seed.cursors_per_thread=1;
    seed.cursor_auto=false;
    const Plan seed_plan=Plan::resolve(seed,host);
    const auto key=profile_key(options,host,seed_plan);
    if(auto cached=read_profile(options,host,seed_plan,key)){
        emit(output,*cached,{},0,options.tune_mib*1048576,0,true,false);return cached->plan;
    }
    if(seed.affinity)host.apply(seed_plan.cpus);
    Executor pool(seed_plan.cpus.size());
    std::mt19937 rng(9950);
    auto geoms=geometries(options,seed_plan,host,rng);
    std::vector<Plan> plans;
    for(auto& p:geoms)for(auto c:cursors(p,locked)){auto q=p;q.opts.cursors_per_thread=c;plans.push_back(q);}
    const auto combos=plans.size();std::vector<Trial> all;auto ms=options.tune_min_ms;
    {
        SyntheticCatalog catalog(seed,73456,true);Sample sample{catalog.data()};
        Result reference;
        {auto baseline=build(seed_plan,catalog);reference=scan_all(pool,*baseline,sample);}
        if(!reference.hits)throw std::runtime_error("synthetic calibration found no positive matches");
        auto first=race(plans,catalog,pool,sample,reference,std::max<std::size_t>(1,ms/10),1,"screen",rng);
        all.insert(all.end(),first.begin(),first.end());plans=survivors(first,std::max<std::size_t>(1,(first.size()+3)/4));
        auto second=race(plans,catalog,pool,sample,reference,std::max<std::size_t>(1,ms/2),2,"semifinal",rng);
        all.insert(all.end(),second.begin(),second.end());plans=survivors(second,std::min<std::size_t>(4,std::max<std::size_t>(1,(second.size()+3)/4)));
    }
    // Independent synthetic input with identical length distribution.
    // Always include the original baseline in the final same-duration race.
    if(std::none_of(plans.begin(),plans.end(),[&](auto& p){return identity(p)==identity(seed_plan);}))plans.push_back(seed_plan);
    SyntheticCatalog holdout(seed,712367,true);Sample sample{holdout.data()};Result reference;
    {auto baseline=build(seed_plan,holdout);reference=scan_all(pool,*baseline,sample);}
    if(!reference.hits)throw std::runtime_error("holdout found no matches");
    auto finals=race(plans,holdout,pool,sample,reference,ms,options.tune_repeats,"holdout-final",rng);
    // Re-measure uncertain close finalists, bounded to three variants. Combine
    // both independent randomized final series rather than cherry-picking peaks.
    if(options.tune_repeats>=3&&finals.size()>1){
        auto ranking=finals;std::sort(ranking.begin(),ranking.end(),[](auto& a,auto& b){return a.speed>b.speed;});
        std::vector<Plan> retry{ranking[0].plan};
        for(std::size_t i=1;i<ranking.size()&&retry.size()<3;++i)if(ranking[i].maximum>=ranking[0].minimum*(100-options.tune_tolerance_percent)/100.0)retry.push_back(ranking[i].plan);
        if(retry.size()>1){
            auto extra=race(retry,holdout,pool,sample,reference,ms,2,"holdout-recheck",rng);
            all.insert(all.end(),extra.begin(),extra.end());
            for(auto& r:extra)for(auto& f:finals)if(identity(r.plan)==identity(f.plan)){
                f.rates.insert(f.rates.end(),r.rates.begin(),r.rates.end());f.passes+=r.passes;
                auto rates=f.rates;std::sort(rates.begin(),rates.end());auto m=rates.size()/2;
                f.speed=rates.size()%2?rates[m]:(rates[m-1]+rates[m])/2;f.minimum=rates.front();f.maximum=rates.back();
            }
        }
    }
    all.insert(all.end(),finals.begin(),finals.end());auto winner=choose(finals,options.tune_tolerance_percent);
    auto baseline=std::find_if(finals.begin(),finals.end(),[&](auto& t){return identity(t.plan)==identity(seed_plan);});
    CachedProfile result{winner.plan,baseline->speed,winner.speed,winner.bytes,std::size_t(reference.hits)};
    bool saved=write_profile(options,key,result);
    emit(output,result,all,geoms.size(),sample_bytes(sample),combos,false,saved);return result.plan;
}
}
