#include "Scheduler.hh"
#include <atomic>
#include <mutex>
#include <random>
#include <map>
#include <cstdint>

namespace lb{
namespace{

uint32_t fnv1a(std::string_view s){
    uint32_t h = 2166136261u;
    for(unsigned char c : s) {
        h ^= c;
        h *= 16777619u;
    }
    return h;
}

class RoundRobin : public Scheduler {
    std::atomic<size_t> counter_{0};
public:
    Backend* pick(const std::vector<Backend*>& c, std::string_view) override {
        if(c.empty()) return nullptr;
        return c[counter_.fetch_add(1, std::memory_order_relaxed) % c.size()];
    }
    const char* name() const override { return "round_robin"; }
};

class WeightedRR : public Scheduler {
    std::mutex mu_;
public:
    Backend* pick(const std::vector<Backend*>& c, std::string_view) override {
        if(c.empty()) return nullptr;
        std::lock_guard<std::mutex> lk(mu_);
        int total = 0; Backend* best = nullptr;
        for(Backend* b : c){
            int w = b->weight > 0 ? b->weight : 1;
            b->current_weight += w;
            total += w;
            if(!best || b->current_weight > best->current_weight) best = b;
        }
        if(best) best->current_weight -= total;
        return best;
    }
    const char* name() const override { return "weighted"; }
};

class LeastConn : public Scheduler {
public:
    Backend* pick(const std::vector<Backend*>& c, std::string_view) override {
        Backend* best = nullptr; int low = INT32_MAX;
        for(Backend* b : c){
            int a = b->active_conns.load(std::memory_order_relaxed);
            if(a < low) { low = a; best = b; }
        }
        return best;
    }
    const char* name() const override { return "least_conn";}
};

class P2C : public Scheduler {
    std::mt19937 rng_{std::random_device{}()};
    std::mutex mu_;
public:
    Backend* pick(const std::vector<Backend*>& c, std::string_view) override {
        if(c.empty()) return nullptr;
        if(c.size() == 1) return c[0];
        size_t i, j;
        {
            std::lock_guard<std::mutex> lk(mu_);
            std::uniform_int_distribution<size_t> d(0, c.size()-1);
            i = d(rng_);
            do{
                j = d(rng_);
            } while(j == i);
        }
        return (c[i]->active_conns.load() <= c[j]->active_conns.load()) ? c[i] : c[j];
    }
    const char* name() const override { return "p2c"; }
};

class ConsistentHash : public Scheduler {
    std::map<uint32_t, Backend*> ring_;
    const char* name_;
public:
    ConsistentHash(const std::vector<std::unique_ptr<Backend>>& backends, const char* nm, int vnodes = 160) : name_(nm) {
        for(auto& up : backends){
            for(int v = 0; v < vnodes; v++){
                ring_[fnv1a(up->id + "#" + std::to_string(v))] = up.get();
            }
        }
    }

    Backend* pick(const std::vector<Backend*>& c, std::string_view key) override {
        if(ring_.empty() || c.empty()) return nullptr;
        uint32_t h = fnv1a(key);
        auto it = ring_.lower_bound(h);
        for(size_t steps = 0; steps <= ring_.size(); ++steps){
            if(it == ring_.end()) it = ring_.begin();
            Backend* b = it->second;
            if(b->healthy.load(std::memory_order_relaxed)) return b;
            ++it;
        }
        return c[0];
    }
    const char* name() const override { return name_; }
};

}

std::unique_ptr<Scheduler> make_scheduler(const std::string& algo, const std::vector<std::unique_ptr<Backend>>& backends){
    if(algo == "weighted") return std::make_unique<WeightedRR>();
    if(algo == "least_conn") return std::make_unique<LeastConn>();
    if(algo == "p2c") return std::make_unique<P2C>();
    if(algo == "consistent_hash") return std::make_unique<ConsistentHash>(backends, "consistent_hash");
    if(algo == "ip_hash") return std::make_unique<ConsistentHash>(backends, "ip_hash");
    return std::make_unique<RoundRobin>();
}

}