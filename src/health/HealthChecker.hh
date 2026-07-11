#pragma once
#include "../backend/Cluster.hh"
#include <atomic>
#include <functional>
#include <memory>
#include <thread>

namespace lb{

struct HealthConfig{
    int interval_ms = 2000;
    int timeout_ms = 1000;
    int rise = 2;
    int fall = 3;
    std::string http_path = "";
};

class HealthChecker {
    void run();
    bool probe(Backend& b);
    void apply(Backend& b, bool ok);

    HealthConfig cfg_;
    std::function<std::shared_ptr<Cluster>()> snapshot_;
    std::thread thread_;
    std::atomic<bool> running_{false};
public:
    HealthChecker(HealthConfig cfg, std::function<std::shared_ptr<Cluster>()> snapshot);
    ~HealthChecker();

    void start();
    void stop();

    void report(Backend* b, bool ok);
};

}