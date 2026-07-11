#pragma once
#include "Backend.hh"
#include "../scheduler/Scheduler.hh"
#include <memory>
#include <vector>
#include <string>
#include <string_view>

namespace lb{

struct BackendSpec { net::Endpoint ep; int weight = 1; };

class Cluster {
    std::vector<std::unique_ptr<Backend>> backends_;
    std::unique_ptr<Scheduler> scheduler_;
    std::string algo_;
public:
    Cluster(const std::vector<BackendSpec>& specs, const std::string& algo){
        for(auto& s : specs){
            backends_.push_back(std::make_unique<Backend>(s.ep, s.weight));
        }
        scheduler_ = make_scheduler(algo, backends_);
        algo_ = scheduler_->name();
    }

    Backend* pick(std::string_view key){
        std::vector<Backend*> healthy;
        healthy.reserve(backends_.size());
        for(auto& b : backends_){
            if(b->healthy.load(std::memory_order_relaxed)) healthy.push_back(b.get());
        }
        if(healthy.empty()) return nullptr;
        return scheduler_->pick(healthy, key);
    }

    const std::vector<std::unique_ptr<Backend>>& backends()  const { return backends_; }
    const std::string& algo() const { return algo_; }
};

}