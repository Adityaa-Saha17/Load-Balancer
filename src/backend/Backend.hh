#pragma once
#include "../net/Socket.hh"
#include <atomic>
#include <string>

namespace lb {

struct Backend {
    net::Endpoint ep;
    int weight = 1;
    std::string id;

    std::atomic<int> active_conns{0};
    std::atomic<uint64_t> total_requests{0};

    std::atomic<bool> healthy{true};
    std::atomic<int> consecutive_fail{0};
    std::atomic<int> consecutive_ok{0};

    int current_weight = 0;

    explicit Backend(net::Endpoint e, int w = 1) : ep(std::move(e)), weight(w), id(ep.host + ":" + std::to_string(ep.port)) {}

    Backend(const Backend&) = delete;
    Backend& operator=(const Backend&) = delete;
};

class ConnSlot {
    Backend* b_;
public:
    explicit ConnSlot(Backend* b) : b_(b) {
        if(b_) b_->active_conns.fetch_add(1, std::memory_order_relaxed);
    }
    ~ConnSlot() { release(); }
    ConnSlot(const ConnSlot&) = delete;
    ConnSlot& operator=(const ConnSlot&) = delete;
    ConnSlot(ConnSlot&& o) noexcept : b_(o.b_) { o.b_ = nullptr; }
    ConnSlot& operator=(ConnSlot&& o) noexcept {
        if(this != &o) { release(); b_ = o.b_; o.b_ = nullptr; }
        return *this;
    }
    void release() { if(b_) { b_->active_conns.fetch_sub(1, std::memory_order_relaxed); b_ = nullptr; } }
    Backend* get() const { return b_; }
};

}