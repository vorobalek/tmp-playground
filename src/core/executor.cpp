#include "core/executor.hpp"
#include "core/partition.hpp"
#include <condition_variable>
#include <algorithm>
#include <exception>
#include <mutex>
#include <stdexcept>
#include <thread>

namespace scan {
class Executor::State {
    std::size_t workers_;
    std::mutex mu_;
    std::condition_variable ready_,done_;
    bool stopping_=false;
    std::size_t generation_=0,pending_=0,active_=0;
    const ISearchAlgorithm* algo_=nullptr;
    std::span<const unsigned char> data_;
    std::vector<Result> results_;
    std::vector<std::exception_ptr> errors_;
    std::vector<std::jthread> threads_;
    void search(std::size_t i){
        try {
            if(i<active_){auto r=partition(0,data_.size(),active_,i);results_[i]=algo_->search(data_,r.begin,r.end);}
        }catch(...){errors_[i]=std::current_exception();}
    }
    void worker(std::size_t i){
        std::size_t seen=0;
        std::unique_lock lock(mu_);
        for(;;){
            ready_.wait(lock,[&]{return stopping_||generation_!=seen;});
            if(stopping_)return;
            seen=generation_;
            lock.unlock();search(i);lock.lock();
            if(--pending_==0)done_.notify_one();
        }
    }
    void stop(){
        {std::lock_guard lock(mu_);stopping_=true;}
        ready_.notify_all();
        threads_.clear(); // joins while state remains alive
    }
public:
    explicit State(std::size_t workers):workers_(workers),results_(workers),errors_(workers){
        if(!workers)throw std::invalid_argument("zero workers");
        threads_.reserve(workers-1);
        try{for(std::size_t i=1;i<workers;++i)threads_.emplace_back([this,i]{worker(i);});}
        catch(...){stop();throw;}
    }
    ~State(){stop();}
    Result run(const ISearchAlgorithm& algo,std::span<const unsigned char> data){
        if(data.empty())return {};
        if(workers_==1)return algo.search(data,0,data.size());
        {
            std::lock_guard lock(mu_);
            algo_=&algo;data_=data;active_=std::min(workers_,data.size());pending_=workers_-1;
            std::fill(results_.begin(),results_.end(),Result{});
            std::fill(errors_.begin(),errors_.end(),nullptr);
            ++generation_;
        }
        ready_.notify_all();search(0);
        std::unique_lock lock(mu_);done_.wait(lock,[&]{return pending_==0;});
        Result out;
        for(std::size_t i=0;i<active_;++i){if(errors_[i])std::rethrow_exception(errors_[i]);out.merge(results_[i]);}
        return out;
    }
};
Executor::Executor(std::size_t workers):state_(std::make_unique<State>(workers)){}
Executor::~Executor()=default;
Result Executor::run(const ISearchAlgorithm& algo,std::span<const unsigned char> data){return state_->run(algo,data);}
Result execute(const ISearchAlgorithm& algo,std::span<const unsigned char> data,std::size_t workers){
    if(data.empty())return {};
    Executor pool(std::min(workers,data.size()));return pool.run(algo,data);
}
}
