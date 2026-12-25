#define NOMINMAX
#include <windows.h>
#include <cpuid.h>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

// This launcher itself targets original x86-64, so it can report an
// unsupported CPU before starting either optimized executable.
namespace {
std::wstring quote(const std::wstring& s){
    std::wstring r=L"\"";std::size_t slashes=0;
    for(wchar_t c:s){if(c==L'\\'){++slashes;continue;}if(c==L'"')r.append(slashes*2+1,L'\\');else r.append(slashes,L'\\');slashes=0;r+=c;}
    r.append(slashes*2,L'\\');return r+L'"';
}
int run(const std::filesystem::path& root,const std::wstring& exe,const std::vector<std::wstring>& args){
    auto app=root/exe;std::wstring line=quote(app.wstring());
    for(auto& a:args)line+=L" "+quote(a);
    STARTUPINFOW si{};si.cb=sizeof(si);PROCESS_INFORMATION pi{};
    if(!CreateProcessW(app.c_str(),line.data(),nullptr,nullptr,FALSE,0,nullptr,root.c_str(),&si,&pi)){
        std::wcerr<<L"Cannot launch "<<app<<L" (Win32 "<<GetLastError()<<L")\n";return 1;}
    CloseHandle(pi.hThread);WaitForSingleObject(pi.hProcess,INFINITE);DWORD code=1;GetExitCodeProcess(pi.hProcess,&code);CloseHandle(pi.hProcess);return static_cast<int>(code);
}
bool v3(){
    __builtin_cpu_init();
    return __builtin_cpu_supports("avx2")&&__builtin_cpu_supports("bmi")&&__builtin_cpu_supports("bmi2")&&
        __builtin_cpu_supports("fma")&&__builtin_cpu_supports("f16c")&&__builtin_cpu_supports("lzcnt")&&
        __builtin_cpu_supports("movbe")&&__builtin_cpu_supports("popcnt");
}
bool zen5(){
    unsigned a,b,c,d;
    if(!__get_cpuid(0,&a,&b,&c,&d)||b!=0x68747541u||d!=0x69746e65u||c!=0x444d4163u)return false; // AuthenticAMD
    if(!__get_cpuid(1,&a,&b,&c,&d))return false;
    auto family=(a>>8)&15;if(family==15)family+=(a>>20)&255;
    return family==0x1a && v3() && __builtin_cpu_supports("avx512f") && __builtin_cpu_supports("avx512bw") && __builtin_cpu_supports("avx512vl");
}
}
int wmain(int argc,wchar_t** argv){
    std::vector<wchar_t> module(32768);
    DWORD n=GetModuleFileNameW(nullptr,module.data(),static_cast<DWORD>(module.size()));
    if(!n||n>=module.size()){std::cerr<<"Cannot locate benchmark directory\n";return 1;}
    auto root=std::filesystem::path(std::wstring(module.data(),n)).parent_path();
    std::wstring only=L"both";std::vector<std::wstring> args;bool help=false;
    for(int i=1;i<argc;++i){
        std::wstring a=argv[i];if(a==L"--only"){if(++i==argc){std::cerr<<"--only requires avx2, zen5 or both\n";return 1;}only=argv[i];}
        else{if(a==L"--help")help=true;args.push_back(a);}
    }
    if(only!=L"both"&&only!=L"avx2"&&only!=L"zen5"){std::cerr<<"Invalid --only\n";return 1;}
    if(help){std::cout<<"Launcher: --only avx2|zen5|both (default both)\n";std::cout.flush();}
    if(!v3()){std::cerr<<"This archive requires an x86-64-v3 (AVX2) CPU and OS support.\n";return 1;}
    if(only!=L"zen5"){
        std::cout<<"=== x86-64-v3 / AVX2 ==="<<std::endl;
        int code=run(root,L"benchmark-avx2.exe",args);if(code)return code;
    }
    if(help)return 0;
    if(only!=L"avx2"){
        if(!zen5()){
            std::cout<<"Zen 5 run skipped: AMD family 1Ah with OS-enabled AVX-512 required.\n";
            return only==L"zen5"?1:0;
        }
        std::cout<<"=== AMD Zen 5 ==="<<std::endl;
        int code=run(root,L"benchmark-zen5.exe",args);if(code)return code;
    }
    std::cout<<"Finished. Inspect results/ (or --output)."<<std::endl;
    return 0;
}
