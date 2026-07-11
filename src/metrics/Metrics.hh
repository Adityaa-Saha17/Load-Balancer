#pragma once
#include <atomic>
#include <string>
#include <array>
#include <cstdint>

namespace lb{

class Metrics {
public:
    std::atomic<uint64_t> conns_accepted{0};
    std::atomic<uint64_t> conns_active{0};
    std::atomic<uint64_t> requests_total{0};
    std::atomic<uint64_t> bad_requests{0};
    std::atomic<uint64_t> no_backend{0};
    std::atomic<uint64_t> backend_conn_errors{0};
    std::atomic<uint64_t> bytes_c2b{0};
    std::atomic<uint64_t> bytes_b2c{0};

    static constexpr int NB = 8;
    std::array<std::atomic<uint64_t>, NB> latency_buckets{};

    void observe_latency_ms(double ms){
        static const double bounds[NB] = {1, 5, 10, 50, 100, 500, 1000, 1e18};
        for(int i = 0; i < NB; i++) if(ms <= bounds[i]) { latency_buckets[i].fetch_add(1); break; }
    }

    std::string render() const;
};

}