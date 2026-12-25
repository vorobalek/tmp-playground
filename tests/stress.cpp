#include "algorithms/wu_manber/wu_manber.hpp"
#include "core/executor.hpp"
#include "io/registry.hpp"
#include "tuning/synthetic.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <vector>

#ifdef SCANNER_STRESS_ASAN
#include <sanitizer/lsan_interface.h>
// The GCC/Clang ASan runtime exports this allocator interface. Unlike RSS,
// this measures live user allocations, excluding the free-block quarantine.
extern "C" std::size_t __sanitizer_get_current_allocated_bytes();
#endif

namespace {
using namespace scan;
constexpr std::size_t KiB = 1024;
constexpr std::size_t allowed_growth = 64 * KiB;
constexpr std::array<std::size_t,6> cursors{1,2,4,8,16,32};

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
void check(const Result& actual, const Result& expected) {
    require(actual.hits == expected.hits && actual.checksum == expected.checksum,
            "scan result/checksum mismatch");
}
std::unique_ptr<ISearchAlgorithm> build(const Plan& plan, std::span<const unsigned char> bytes) {
    RegistryReader reader(bytes);
    return make_algorithm(plan, reader);
}
struct Process {
    std::size_t rss_kib = 0, threads = 0;
};
Process process_info() {
    Process result;
    auto* f = std::fopen("/proc/self/status", "r");
    if (!f) throw std::runtime_error("cannot read /proc/self/status");
    char line[256];
    while (std::fgets(line, sizeof(line), f)) {
        if (std::strncmp(line, "VmRSS:", 6) == 0) std::sscanf(line+6, "%zu", &result.rss_kib);
        if (std::strncmp(line, "Threads:", 8) == 0) std::sscanf(line+8, "%zu", &result.threads);
    }
    std::fclose(f);
    require(result.threads != 0 && result.rss_kib != 0, "missing Linux process metrics");
    return result;
}
struct Monitor {
    Process first = process_info(), last = first;
    std::size_t peak_rss = first.rss_kib, baseline = 0, maximum = 0;
    explicit Monitor() {
#ifdef SCANNER_STRESS_ASAN
        baseline = maximum = __sanitizer_get_current_allocated_bytes();
#endif
    }
    void sample() {
        last = process_info();
        peak_rss = std::max(peak_rss, last.rss_kib);
#ifdef SCANNER_STRESS_ASAN
        maximum = std::max(maximum, __sanitizer_get_current_allocated_bytes());
        require(maximum - baseline <= allowed_growth, "live heap grew by more than 64 KiB after warmup");
        require(last.threads == first.threads, "thread count changed while reusing pool");
#endif
    }
    void report(const char* test, std::size_t iterations) {
        sample();
        std::cout << "STRESS " << test << " iterations=" << iterations
                  
#ifdef SCANNER_STRESS_ASAN
                  << " live_heap_start_bytes=" << baseline << " live_heap_max_bytes=" << maximum
                  << " live_heap_growth_bytes=" << maximum-baseline
#else
                  << " live_heap_tracking=disabled"
#endif
                  << " rss_start_kib=" << first.rss_kib << " rss_end_kib=" << last.rss_kib
                  << " rss_max_sample_kib=" << peak_rss
                  << " threads_start=" << first.threads << " threads_end=" << last.threads
                  << std::endl;
    }
};

Options options(std::size_t count) {
    Options o;
    o.count=count;
    o.shortest=24;
    o.max_secret=64;
    o.anchor=24;
    o.tune_mib=1;
    o.affinity=false;
    return o;
}

struct Fixture {
    Plan plan;
    std::vector<unsigned char> registry;
};
void invalid_registry(const Fixture& f) {
    // Fail after the confirmation index has been allocated, and again when a
    // complete index is rejected due to trailing data. Both must unwind safely.
    auto malformed=std::span<const unsigned char>(f.registry).first(f.registry.size()-1);
    bool rejected=false;
    try { auto a=build(f.plan, malformed); }
    catch (const std::runtime_error&) { rejected=true; }
    require(rejected,"truncated registry was accepted");
    auto extra=f.registry;
    extra.push_back(0);
    try { auto a=build(f.plan, extra); }
    catch (const std::runtime_error&) { return; }
    throw std::runtime_error("trailing registry bytes were accepted");
}

void rebuild(std::size_t iterations) {
    auto o=options(256);
    auto host=Host::discover();
    SyntheticCatalog catalog(o, 38761, true);
    std::vector<Fixture> fixtures;
    for (auto layout : {"flat", "packed", "bitmap"}) {
        for (auto bits : {1u,2u,4u,8u}) {
            auto v=o;
            v.index_layout=layout;
            v.wm_bits=bits;
            v.wm_block=bits==8?8:4;
            v.wm_probes=bits==1?2:1;
            v.cursors_per_thread=bits;
            auto plan=Plan::resolve(v,host);
            fixtures.push_back({plan,catalog.registry(plan)});
        }
    }
    Executor pool(4);
    // Every generated corpus starts with one known ID 0 secret. The next
    // injected secret is >8 KiB away, so the prefix has exactly one hit.
    auto prefix=catalog.data().first(8*KiB);
    Result expected_prefix{1,0,0};
    for (auto& f:fixtures) {
        auto a=build(f.plan,f.registry);
        check(pool.run(*a,catalog.data()),catalog.expected());
        check(pool.run(*a,prefix),expected_prefix);
        invalid_registry(f);
    }
    Monitor monitor;
    for (std::size_t i=0;i<iterations;++i) {
        const auto& f=fixtures[i%fixtures.size()];
        {
            auto index=build(f.plan,f.registry);
            check(pool.run(*index,prefix),expected_prefix);
        } // destroy the entire index in the same long-lived process
        if (i%100==0) invalid_registry(f);
        if ((i+1)%100==0) monitor.sample();
    }
    monitor.report("rebuild",iterations);
}

void reuse(std::size_t iterations, std::size_t count) {
    auto o=options(count);
    auto host=Host::discover();
    o.wm_block=5;
    auto plan=Plan::resolve(o, host);
    SyntheticCatalog catalog(o, 91017, true);
    auto bytes=catalog.registry(plan);
    auto index=build(plan,bytes);
    auto& wm=dynamic_cast<WuManberAlgorithm&>(*index);
    Executor pool(4);
    auto data=catalog.data();
    auto prefix=data.first(8*KiB);
    Result expected_prefix{1,0,0};
    auto scan_once=[&](std::size_t i) {
        // Changes happen only after run() returns: the pool must not retain
        // work from the previous generation. Include empty and tiny tasks.
        wm.set_cursors(cursors[i%cursors.size()]);
        if (i%10==0) check(pool.run(wm,data),catalog.expected());
        else if (i%10==1) check(pool.run(wm,{}),{});
        else if (i%10==2) check(pool.run(wm,data.first(1)),{});
        else check(pool.run(wm,prefix),expected_prefix);
    };
    for (std::size_t i=0;i<120;++i) scan_once(i);
    Monitor monitor;
    for (std::size_t i=0;i<iterations;++i) {
        scan_once(i);
        if ((i+1)%100==0) monitor.sample();
    }
    monitor.report("reuse",iterations);
    std::cout << "STRESS reuse_catalog=" << count << " index_bytes=" << index->index_bytes() << std::endl;
}

// Deliberately throw in either caller or worker shard, then run again on the
// same pool. No actual data race is introduced by this test.
class ThrowingAlgorithm final : public ISearchAlgorithm {
    bool caller_;
public:
    explicit ThrowingAlgorithm(bool caller):caller_(caller) {}
    Result search(std::span<const unsigned char>, std::size_t begin, std::size_t end) const override {
        if (caller_==(begin==0)) throw std::runtime_error("injected worker failure");
        return {end-begin,0,0};
    }
    std::size_t index_bytes() const override { return 0; }
};

void lifecycle(std::size_t repeats) {
    auto o=options(128);
    auto host=Host::discover();
    auto plan=Plan::resolve(o,host);
    SyntheticCatalog catalog(o, 115, true);
    auto bytes=catalog.registry(plan);
    auto index=build(plan,bytes);
    auto data=catalog.data();
    auto prefix=data.first(8*KiB);
    const auto before=process_info().threads;
    for (std::size_t i=0;i<repeats;++i) {
        Executor pool(2+i%5);
        // Independent pool in another thread, sharing the same immutable index.
        // Separate caller/worker pools may execute concurrently.
        std::exception_ptr error;
        std::jthread other([&]{
            try {
                Executor independent(2);
                check(independent.run(*index,prefix),{1,0,0});
                check(independent.run(*index,data),catalog.expected());
            } catch (...) { error=std::current_exception(); }
        });
        for (bool caller : {true,false}) {
            ThrowingAlgorithm fail(caller);
            bool caught=false;
            try { pool.run(fail,prefix); }
            catch (const std::runtime_error& e) {
                require(std::string_view(e.what())=="injected worker failure","unexpected exception");
                caught=true;
            }
            require(caught,"pool did not propagate exception");
            check(pool.run(*index,prefix),{1,0,0});
            check(pool.run(*index,{}),{});
            check(pool.run(*index,data.first(1)),{});
        }
        other.join();
        if (error) std::rethrow_exception(error);
    }
    // /proc task teardown may lag briefly behind pthread_join.
    auto after=process_info().threads;
    for (int i=0;after!=before && i<100;++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        after=process_info().threads;
    }
    require(after==before,"pool threads survived destruction");
    std::cout << "STRESS lifecycle iterations=" << repeats
              << " threads_before=" << before << " threads_after=" << after << std::endl;
}
}

int main(int argc,char** argv) {
    try {
        if (argc!=3) throw std::runtime_error("usage: stress rebuild|reuse|race ITERATIONS");
        std::string_view mode=argv[1];
        std::size_t iterations=std::stoull(argv[2]);
        require(iterations>0 && iterations<=100000,"invalid iterations");
        if (mode=="rebuild") rebuild(iterations);
        else if (mode=="reuse") { reuse(iterations,100000); lifecycle(100); }
        else if (mode=="race") {
            rebuild(std::max<std::size_t>(1,iterations/4));
            reuse(iterations,10000);
            lifecycle(200);
        } else throw std::runtime_error("unknown stress mode");
#ifdef SCANNER_STRESS_ASAN
        // Check explicitly now AND let LSan check again on normal exit after
        // all local fixtures, index owners and worker threads are destroyed.
        require(__lsan_do_recoverable_leak_check()==0,"LeakSanitizer reported a leak");
        std::cout << "STRESS LeakSanitizer explicit check passed" << std::endl;
#endif
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "STRESS FAILED: " << e.what() << std::endl;
        return 1;
    }
}
