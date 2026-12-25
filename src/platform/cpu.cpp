#include "config/config.hpp"
#include <algorithm>
#include <climits>
#include <map>
#include <stdexcept>
#include <thread>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <sched.h>
#include <filesystem>
#include <fstream>
#endif
namespace scan {
#ifdef _WIN32
Host Host::discover(){
    Host h;
    if(GetActiveProcessorGroupCount()!=1)throw std::runtime_error("Windows >1 processor group not supported");
    DWORD_PTR mask=0,system=0;if(!GetProcessAffinityMask(GetCurrentProcess(),&mask,&system))throw std::runtime_error("GetProcessAffinityMask failed");
    DWORD size=0;GetLogicalProcessorInformationEx(RelationAll,nullptr,&size);
    if(size){
        std::vector<unsigned char> buffer(size);
        if(GetLogicalProcessorInformationEx(RelationAll,reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer.data()),&size)){
            std::vector<int> siblings;
            for(DWORD pos=0;pos<size;){
                auto* p=reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer.data()+pos);
                if(!p->Size||p->Size>size-pos)throw std::runtime_error("invalid topology");
                if(p->Relationship==RelationProcessorCore){
                    auto m=p->Processor.GroupMask[0].Mask&mask;
                    bool first=true;
                    for(int i=0;i<int(sizeof(m)*CHAR_BIT);i++)if(m&(DWORD_PTR(1)<<i)){if(first){h.cores.push_back(i);first=false;}else siblings.push_back(i);}
                }
                if(p->Relationship==RelationCache){
                    auto& c=p->Cache;
                    if(c.Level==2||c.Level==3){auto& n=c.Level==2?h.l2:h.l3;n=n?std::min(n,std::size_t(c.CacheSize)):c.CacheSize;}
                    if(c.Level==3){std::vector<int> group;auto m=c.GroupMask.Mask&mask;
                        for(int i=0;i<int(sizeof(m)*CHAR_BIT);++i)if(m&(DWORD_PTR(1)<<i))group.push_back(i);
                        if(!group.empty())h.l3_groups.push_back(std::move(group));}
                }
                pos+=p->Size;
            }
            h.logical=h.cores;h.logical.insert(h.logical.end(),siblings.begin(),siblings.end());h.topology_known=!h.cores.empty();
        }
    }
    if(h.logical.empty()){for(int i=0;i<int(sizeof(mask)*CHAR_BIT);i++)if(mask&(DWORD_PTR(1)<<i))h.logical.push_back(i);h.cores=h.logical;}
    return h;
}
void Host::apply(const std::vector<int>& cpus)const{DWORD_PTR mask=0;for(int c:cpus)mask|=DWORD_PTR(1)<<c;if(!SetProcessAffinityMask(GetCurrentProcess(),mask))throw std::runtime_error("SetProcessAffinityMask failed");}
#else
namespace {
std::string read(const std::filesystem::path& p){std::ifstream f(p);std::string s;f>>s;return s;}
std::size_t size_bytes(std::string s){if(s.empty())return 0;char c=s.back();std::size_t mul=c=='K'?1024:c=='M'?1024*1024:1;if(mul!=1)s.pop_back();try{return std::stoull(s)*mul;}catch(...){return 0;}}
}
Host Host::discover(){
    Host h;cpu_set_t allowed;CPU_ZERO(&allowed);
    if(sched_getaffinity(0,sizeof(allowed),&allowed))throw std::runtime_error("sched_getaffinity failed");
    std::map<std::string,std::vector<int>> groups;bool known=true;
    std::vector<int> visible;
    for(int c=0;c<CPU_SETSIZE;c++)if(CPU_ISSET(c,&allowed)){
        visible.push_back(c);auto root=std::filesystem::path("/sys/devices/system/cpu")/("cpu"+std::to_string(c));
        auto pkg=read(root/"topology/physical_package_id"),core=read(root/"topology/core_id");
        if(pkg.empty()||core.empty()){known=false;groups["unknown/"+std::to_string(c)].push_back(c);}
        else groups[pkg+"/"+core].push_back(c);
        if(visible.size()==1){
            std::error_code ec;
            for(auto const& e:std::filesystem::directory_iterator(root/"cache",ec)){
                auto level=read(e.path()/"level"),type=read(e.path()/"type");
                if(type=="Instruction")continue;
                if(level=="2")h.l2=std::max(h.l2,size_bytes(read(e.path()/"size")));
                if(level=="3")h.l3=std::max(h.l3,size_bytes(read(e.path()/"size")));
            }
        }
    }
    h.topology_known=known&&!visible.empty();std::vector<int> siblings;
    for(auto& g:groups){h.cores.push_back(g.second.front());siblings.insert(siblings.end(),g.second.begin()+1,g.second.end());}
    std::sort(h.cores.begin(),h.cores.end());std::sort(siblings.begin(),siblings.end());
    h.logical=h.cores;h.logical.insert(h.logical.end(),siblings.begin(),siblings.end());
    if(!h.topology_known){h.cores=visible;h.logical=visible;}
    return h;
}
void Host::apply(const std::vector<int>& cpus)const{cpu_set_t mask;CPU_ZERO(&mask);for(int c:cpus)CPU_SET(c,&mask);if(sched_setaffinity(0,sizeof(mask),&mask))throw std::runtime_error("sched_setaffinity failed");}
#endif
}
