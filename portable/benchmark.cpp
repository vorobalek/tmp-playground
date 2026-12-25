#include "core/algorithm.hpp"
#include "core/executor.hpp"
#include "io/registry.hpp"
#include "tuning/synthetic.hpp"
#include "tuning/tuner.hpp"
#include "algorithms/wu_manber/wu_manber.hpp"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <numeric>
#include <random>
#include <set>
#include <sstream>
#include <stdexcept>
#include <tuple>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#else
#include <sys/resource.h>
#endif

#ifndef BENCH_VARIANT
#define BENCH_VARIANT "local"
#endif

namespace {
using namespace scan;
using Clock=std::chrono::steady_clock;
double elapsed(Clock::time_point start){return std::chrono::duration<double>(Clock::now()-start).count();}
std::string quote(std::string_view s){
    std::ostringstream out;out<<'"';
    for(unsigned char c:s){if(c=='"'||c=='\\')out<<'\\'<<c;else if(c<32)out<<"\\u"<<std::hex<<std::setw(4)<<std::setfill('0')<<int(c)<<std::dec;else out<<c;}out<<'"';return out.str();
}
template<class T> std::string array(const std::vector<T>& a){std::ostringstream s;s<<std::setprecision(12)<<'[';for(std::size_t i=0;i<a.size();++i){if(i)s<<',';s<<a[i];}s<<']';return s.str();}
std::size_t num(std::string_view s,std::size_t lo,std::size_t hi){
    if(s.empty()||s.find_first_not_of("0123456789")!=s.npos)throw std::runtime_error("invalid number");
    auto n=std::stoull(std::string(s));if(n<lo||n>hi)throw std::runtime_error("number out of range");return std::size_t(n);
}
std::vector<std::string> split(const std::string& s){std::vector<std::string> r;std::istringstream in(s);std::string item;while(std::getline(in,item,',')){if(item.empty())throw std::runtime_error("empty list value");r.push_back(item);}if(r.empty())throw std::runtime_error("empty list");return r;}
std::vector<std::size_t> list(const std::string& s,std::size_t lo,std::size_t hi){std::vector<std::size_t> r;for(auto& v:split(s))r.push_back(num(v,lo,hi));return r;}
struct Settings{
    std::string mode="full";
    std::filesystem::path output="results";
    std::vector<std::size_t> sizes{10000,100000,1000000},cursors{1,2,4,8,16,32};
    std::set<std::string> profiles;
    std::size_t mib=128, repeats=3,warmup=1,max_workers=0,mem=2048,tune_mib=128,tune_trials=24,tune_repeats=5,tune_min_ms=200,sample_min_ms=100;
    bool help=false,scale=true,autotune=true,cache=true;
    static Settings parse(int argc,char** argv){
        Settings s;
        for(int i=1;i<argc;++i)if(std::string_view(argv[i])=="--mode"){
            if(++i==argc)throw std::runtime_error("missing mode");s.mode=argv[i];
        }
        if(s.mode=="quick"){s.sizes={10000,100000};s.mib=32;s.repeats=2;s.cursors={1,4,8,16};s.tune_mib=32;s.tune_trials=12;s.tune_min_ms=50;s.tune_repeats=3;s.sample_min_ms=20;}
        else if(s.mode=="smoke"){s.sizes={1000};s.mib=1;s.repeats=1;s.warmup=0;s.cursors={1,2};s.max_workers=2;s.tune_mib=1;s.tune_trials=3;s.tune_repeats=1;s.tune_min_ms=1;s.sample_min_ms=1;}
        else if(s.mode!="full")throw std::runtime_error("mode must be full, quick or smoke");
        for(int i=1;i<argc;++i){
            std::string k=argv[i];if(k=="--help"){s.help=true;continue;}if(k=="--no-tune-cache"){s.cache=false;continue;}if(k=="--no-scale"){s.scale=false;continue;}if(k=="--no-autotune"){s.autotune=false;continue;}
            if(++i==argc)throw std::runtime_error("missing value "+k);std::string v=argv[i];
            if(k=="--mode")continue;
            if(k=="--sizes")s.sizes=list(v,1,1000000);
            else if(k=="--cursors")s.cursors=list(v,1,32);
            else if(k=="--profiles"){for(auto& p:split(v))s.profiles.insert(p);}
            else if(k=="--mib")s.mib=num(v,1,256);
            else if(k=="--repeats")s.repeats=num(v,1,30);
            else if(k=="--warmup")s.warmup=num(v,0,10);
            else if(k=="--max-workers")s.max_workers=num(v,0,64);
            else if(k=="--memory-limit-mib")s.mem=num(v,64,32768);
            else if(k=="--tune-mib")s.tune_mib=num(v,1,256);
            else if(k=="--tune-trials")s.tune_trials=num(v,1,128);
            else if(k=="--sample-min-ms")s.sample_min_ms=num(v,0,2000);
            else if(k=="--tune-min-ms")s.tune_min_ms=num(v,1,2000);
            else if(k=="--tune-repeats")s.tune_repeats=num(v,1,15);
            else if(k=="--output")s.output=std::filesystem::path(v);
            else throw std::runtime_error("unknown benchmark option "+k);
        }
        return s;
    }
};
struct Memory{std::size_t working=0,private_bytes=0,peak=0;};
Memory memory(){
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS_EX m{};m.cb=sizeof(m);
    if(GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m),sizeof(m)))
        return {m.WorkingSetSize,m.PrivateUsage,m.PeakWorkingSetSize};
#else
    rusage r{};if(!getrusage(RUSAGE_SELF,&r))return {0,0,std::size_t(r.ru_maxrss)*1024};
#endif
    return {};
}
struct Profile{std::string name;Options o;};
std::vector<Profile> profiles(Options o){
    std::vector<Profile> result;
    auto add=[&](std::string name,Options p){result.push_back({std::move(name),std::move(p)});};
    auto p=o;add("wm2",p);
    p.index_layout="packed";add("wm-packed",p);p.index_layout="flat";add("wm-flat",p);
    p=o;p.wm_block=5;add("wm-q5",p);p.wm_block=6;add("wm-q6",p);
    p=o;p.wm_bits=8;add("wm8",p);p.wm_bits=4;add("wm4",p);p.l3_percent=32;add("wm4-small",p);
    p=o;p.wm_probes=2;add("wm2-2",p);p.wm_probes=1;p.wm_bits=1;add("wm-bloom",p);p.wm_probes=2;add("wm-bloom-2",p);
    p=o;p.anchor=24;add("wm-anchor24",p);p.anchor=32;add("wm-anchor32",p);
    return result;
}
struct Placement{
    std::string label;
    bool ht;
    std::vector<int> cpus;
};
std::vector<int> order(const Host& host,bool ht,bool spread){
    auto allowed=ht?host.logical:host.cores;
    if(host.l3_groups.size()<2)return allowed;
    std::vector<std::vector<int>> groups;
    for(const auto& g:host.l3_groups){
        std::vector<int> group;for(int c:allowed)if(std::find(g.begin(),g.end(),c)!=g.end())group.push_back(c);
        if(!group.empty())groups.push_back(std::move(group));
    }
    std::vector<int> out;
    if(spread){
        for(std::size_t i=0;i<allowed.size();++i)for(const auto& g:groups)if(i<g.size())out.push_back(g[i]);
    }else for(const auto& g:groups)out.insert(out.end(),g.begin(),g.end());
    if(out.size()!=allowed.size()||std::set<int>(out.begin(),out.end()).size()!=allowed.size())return allowed;
    return out;
}
std::vector<Placement> placements(const Host& host,const Settings& s){
    std::vector<Placement> out;std::set<std::vector<int>> seen;
    for(bool ht:{false,true}){
        if(!ht&&!host.topology_known)continue;
        for(const std::string kind:{"default","spread-l3","compact-l3"}){
            if(kind!="default"&&host.l3_groups.size()<2)continue;
            auto cpus=kind=="default"?(ht?host.logical:host.cores):order(host,ht,kind=="spread-l3");
            auto cap=std::min(cpus.size(),s.max_workers?s.max_workers:cpus.size());
            std::set<std::size_t> counts{cap};
            for(std::size_t n=1;n<=cap;n*=2)counts.insert(n);
            for(auto n:counts){if(!n)continue;std::vector<int> subset(cpus.begin(),cpus.begin()+n),key=subset;std::sort(key.begin(),key.end());
                if(seen.insert(key).second)out.push_back({kind,ht,std::move(subset)});}
        }
    }
    return out;
}
struct Measurement{Plan plan;double speed=0,build=0,registry=0;std::size_t bytes=0;};
class Reporter{
    std::filesystem::path path_;
    std::ofstream csv_,json_;
    bool first_=true,closed_=false;
public:
    std::size_t rows=0,skips=0;
    Reporter(const Settings& s,const Host& host){
        std::filesystem::create_directories(s.output);
        path_=s.output/(std::string(BENCH_VARIANT)+".json");
        json_.open(path_,std::ios::trunc);csv_.open(s.output/(std::string(BENCH_VARIANT)+".csv"),std::ios::trunc);
        if(!json_||!csv_)throw std::runtime_error("cannot open result files");
        json_<<std::setprecision(12)<<"{\"variant\":"<<quote(BENCH_VARIANT)<<",\"compiler\":"<<quote(__VERSION__)<<",\"mode\":"<<quote(s.mode)<<",\"corpus_mib\":"<<s.mib<<",\"sample_min_ms\":"<<s.sample_min_ms<<",\"repeats\":"<<s.repeats<<",\"cores\":"<<array(host.cores)<<",\"logical\":"<<array(host.logical)<<",\"l2_bytes\":"<<host.l2<<",\"l3_bytes_per_group\":"<<host.l3<<",\"l3_groups\":[";
        for(std::size_t i=0;i<host.l3_groups.size();++i){if(i)json_<<',';json_<<array(host.l3_groups[i]);}
        json_<<"],\"results\":[\n";
        csv_<<"variant,count,stage,profile,algorithm,placement,ht,workers,cpus,cursors,anchor,q,bits,probes,slots,wm_slots,index_bytes,registry_seconds,build_seconds,median_mib_s,min_mib_s,max_mib_s,hits,checksum,working_set_bytes,private_bytes,process_peak_working_set_bytes,status,error\n";
        csv_<<std::setprecision(12);
    }
    void close(bool completed){if(closed_)return;json_<<"\n],\"completed\":"<<(completed?"true":"false")<<",\"measured\":"<<rows<<",\"skipped\":"<<skips<<"}\n";json_.flush();csv_.flush();closed_=true;}
    ~Reporter(){close(false);}
    void begin(){if(!first_)json_<<",\n";first_=false;}
    void skipped(const Profile& p,const std::string& stage,const std::string& msg){
        ++skips;begin();json_<<"{\"status\":\"skipped\",\"stage\":"<<quote(stage)<<",\"profile\":"<<quote(p.name)<<",\"count\":"<<p.o.count<<",\"error\":"<<quote(msg)<<'}';json_.flush();
        csv_<<BENCH_VARIANT<<','<<p.o.count<<','<<stage<<','<<p.name<<','<<p.o.algorithm<<std::string(22,',')<<"skipped,"<<quote(msg)<<'\n';csv_.flush();
        std::cout<<"SKIP "<<p.o.count<<' '<<p.name<<": "<<msg<<std::endl;
    }
    void record(const Profile& p,const std::string& stage,const std::string& placement,const Measurement& m,const std::vector<double>& seconds,const Result& r,Memory mem,double tune){
        ++rows;
        auto rates=seconds;for(auto& a:rates)a=double(m.plan.opts.tune_mib)/a;std::sort(rates.begin(),rates.end());
        auto& q=m.plan;begin();json_<<"{\"status\":\"ok\",\"stage\":"<<quote(stage)<<",\"profile\":"<<quote(p.name)<<",\"placement\":"<<quote(placement)<<",\"plan\":"<<q.json()<<",\"index_bytes\":"<<m.bytes<<",\"registry_seconds\":"<<m.registry<<",\"build_seconds\":"<<m.build<<",\"calibration_seconds\":"<<tune<<",\"median_mib_s\":"<<m.speed<<",\"min_mib_s\":"<<rates.front()<<",\"max_mib_s\":"<<rates.back()<<",\"sample_seconds\":"<<array(seconds)<<",\"hits\":"<<r.hits<<",\"checksum\":"<<r.checksum<<",\"candidates\":"<<r.candidates<<",\"working_set_bytes\":"<<mem.working<<",\"private_bytes\":"<<mem.private_bytes<<",\"process_peak_working_set_bytes\":"<<mem.peak<<'}';json_.flush();
        std::ostringstream cpus;for(int c:q.cpus)cpus<<c<<' ';
        csv_<<BENCH_VARIANT<<','<<q.opts.count<<','<<stage<<','<<p.name<<','<<q.opts.algorithm<<','<<placement<<','<<(q.opts.ht?"on":"off")<<','<<q.cpus.size()<<','<<quote(cpus.str())<<','<<q.opts.cursors_per_thread<<','<<q.anchor<<','<<q.wm_q<<','<<q.wm_bits<<','<<q.opts.wm_probes<<','<<q.slots<<','<<q.wm_slots<<','<<m.bytes<<','<<m.registry<<','<<m.build<<','<<m.speed<<','<<rates.front()<<','<<rates.back()<<','<<r.hits<<','<<r.checksum<<','<<mem.working<<','<<mem.private_bytes<<','<<mem.peak<<",ok,\n";csv_.flush();
        std::cout<<BENCH_VARIANT<<" count="<<q.opts.count<<" "<<stage<<"/"<<p.name<<" "<<placement<<" workers="<<q.cpus.size()<<" cursors="<<q.opts.cursors_per_thread<<" MiB/s="<<std::fixed<<std::setprecision(1)<<m.speed<<" index MiB="<<double(m.bytes)/1048576<<std::endl;
    }
};
bool memory_skip(const std::exception& e){auto s=std::string_view(e.what());return s.find("memory")!=s.npos||s.find("budget")!=s.npos||s.find("exceeds limit")!=s.npos;}
class Suite{
    const Settings& s_;
    Host host_;
    Reporter report_;
    std::vector<Placement> placements_;
    std::map<std::string, std::pair<Profile,Measurement>> best_;
    Plan with_placement(Plan p,const Placement& pl){p.cpus=pl.cpus;p.opts.ht=pl.ht;p.opts.core_limit=p.cpus.size();return p;}
    Measurement scan_case(const Profile& p,Plan q,const SyntheticCatalog& catalog,ISearchAlgorithm& algo,double build,double reg,const std::string& stage,const std::string& placement,double tune){
        host_.apply(q.cpus);
        Executor pool(q.cpus.size());
        dynamic_cast<WuManberAlgorithm&>(algo).set_cursors(q.opts.cursors_per_thread);
        auto expected=catalog.expected();Result r;std::vector<double> seconds;
        for(int i=-int(s_.warmup);i<int(s_.repeats);++i){
            auto started=Clock::now();std::size_t passes=0;double sec=0;
            do{
                r=pool.run(algo,catalog.data());
                if(r.hits!=expected.hits||r.checksum!=expected.checksum)throw std::runtime_error("independent expected hit/checksum mismatch: "+p.name);
                ++passes;sec=elapsed(started);
            }while(sec<double(s_.sample_min_ms)/1000);
            if(i>=0)seconds.push_back(std::max(sec/double(passes),1e-9));
        }
        auto sorted=seconds;std::sort(sorted.begin(),sorted.end());auto n=sorted.size();
        double median=n%2?sorted[n/2]:(sorted[n/2-1]+sorted[n/2])/2;
        q.opts.tune_mib=s_.mib;q.opts.sample_min_ms=s_.sample_min_ms;
        Measurement m{q,double(s_.mib)/median,build,reg,algo.index_bytes()};
        report_.record(p,stage,placement,m,seconds,r,memory(),tune);
        return m;
    }
    template<class Callback> void build(Profile p,Plan q,const SyntheticCatalog& catalog,const std::string& stage,Callback use){
        host_.apply(host_.logical);std::unique_ptr<ISearchAlgorithm> algo;double reg=0,build_time=0;
        try{
            auto started=Clock::now();auto raw=catalog.registry(q);reg=elapsed(started);
            RegistryReader reader{std::span<const unsigned char>(raw)};started=Clock::now();algo=make_algorithm(q,reader);build_time=elapsed(started);
        }catch(const std::bad_alloc&){report_.skipped(p,stage,"allocation failed");return;}
        catch(const std::exception& e){if(!memory_skip(e))throw;report_.skipped(p,stage,e.what());return;}
        use(*algo,build_time,reg);
    }
    void candidate(const Profile& p, Plan q,const SyntheticCatalog& catalog,const std::string& stage,double tune=0){
        build(p,q,catalog,stage,[&](ISearchAlgorithm& algo,double bt,double rt){
            auto cursors=stage=="profile"?s_.cursors:std::vector<std::size_t>{q.opts.cursors_per_thread};
            std::mt19937 rng(9950);std::shuffle(cursors.begin(),cursors.end(),rng);
            for(auto c:cursors){
                q.opts.cursors_per_thread=c;auto m=scan_case(p,q,catalog,algo,bt,rt,stage,"default",tune);
                auto it=best_.find(q.opts.algorithm);
                if(it==best_.end()||m.speed>it->second.second.speed)best_.insert_or_assign(q.opts.algorithm,std::make_pair(p,m));
            }
        });
    }
public:
    Suite(const Settings& s,Host host):s_(s),host_(std::move(host)),report_(s_,host_),placements_(placements(host_,s_)){}
    void run(){
        for(auto count:s_.sizes){
            best_.clear();Options base;base.count=count;base.shortest=32;base.mem_limit_mib=s_.mem;base.tune_mib=s_.mib;base.ht=!host_.topology_known;
            auto all=(base.ht?host_.logical:host_.cores).size();base.core_limit=std::min(all,s_.max_workers?s_.max_workers:all);
            host_.apply(host_.logical);
            std::cout<<"Generating "<<count<<" synthetic secrets and "<<s_.mib<<" MiB holdout..."<<std::endl;
            SyntheticCatalog catalog(base,934785,true);
            auto ps=profiles(base);std::mt19937 rng(9950);std::shuffle(ps.begin(),ps.end(),rng);
            for(const auto& requested:s_.profiles)if(std::none_of(ps.begin(),ps.end(),[&](auto& p){return p.name==requested;})&&requested!="wm-full-auto")throw std::runtime_error("unknown profile "+requested);
            for(auto p:ps){
                if(!s_.profiles.empty()&&!s_.profiles.contains(p.name))continue;
                if(s_.mode=="smoke"&&s_.profiles.empty()&&p.name!="wm2"&&p.name!="wm4"&&p.name!="wm-bloom")continue;
                Plan q;
                try{q=Plan::resolve(p.o,host_);}catch(const std::exception& e){if(!memory_skip(e))throw;report_.skipped(p,"profile",e.what());continue;}
                candidate(p,q,catalog,"profile");
            }
            if(s_.autotune&&(s_.profiles.empty()||s_.profiles.contains("wm-full-auto"))){
                auto o=base;o.algorithm="wm";o.tune_mib=s_.tune_mib;o.tune_trials=s_.tune_trials;o.tune_repeats=s_.tune_repeats;o.tune_min_ms=s_.tune_min_ms;o.tune_cache=(s_.output/"tuning-cache").string();o.no_tune_cache=!s_.cache;
                std::ostringstream trace;auto start=Clock::now();auto p=calibrate(o,host_,trace);auto sec=elapsed(start);
                std::ofstream f(s_.output/(std::string(BENCH_VARIANT)+"-tuning-"+std::to_string(count)+".json"));f<<trace.str();
                candidate({"wm-full-auto",p.opts},p,catalog,"calibrated",sec);
            }
            if(s_.scale)for(auto& [algorithm,winner]:best_){
                const auto& [profile,m]=winner;
                build(profile,m.plan,catalog,"scale",[&](ISearchAlgorithm& algo,double bt,double rt){
                    for(const auto& pl:placements_)scan_case(profile,with_placement(m.plan,pl),catalog,algo,bt,rt,"scale",pl.label,0);
                });
            }
        }
        host_.apply(host_.logical);
        if(!report_.rows)throw std::runtime_error("no benchmark cases completed");
        report_.close(true);
        std::cout<<"Completed "<<report_.rows<<" measurements, "<<report_.skips<<" memory skips. Output: "<<s_.output.string()<<std::endl;
    }
};
}
int main(int argc,char**argv){
    try{
        auto s=Settings::parse(argc,argv);
        if(s.help){std::cout<<"benchmark [--mode full|quick|smoke] [--sizes 10000,100000,1000000] [--mib 128]\n"
            "  --repeats 3 --warmup 1 --sample-min-ms 100 --cursors 1,2,4,8,16,32 --max-workers 0 (all)\n"
            "  --profiles NAME,NAME --memory-limit-mib 2048 --output results\n"
            "  --tune-mib 128 --tune-trials 24 --tune-repeats 5 --tune-min-ms 200 --no-tune-cache --no-scale --no-autotune\n";return 0;}
        Suite(s,Host::discover()).run();return 0;
    }catch(const std::exception& e){std::cerr<<"benchmark: "<<e.what()<<std::endl;return 1;}
}
