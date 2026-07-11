#pragma once
#include "EventLoop.hh"
#include "IoHandler.hh"
#include "../backend/Cluster.hh"
#include "../metrics/Metrics.hh"
#include "../net/Socket.hh"
#include <vector>
#include <cstring>
#include <functional>
#include <memory>
#include <chrono>
#include <atomic>

namespace lb{

class Connection;

struct FdTag : IoHandler{
    Connection* conn = nullptr;
    bool is_client = false;
    void on_io(uint32_t ready) override;
};

struct Pick { std::shared_ptr<Cluster> cluster; Backend* backend; };

struct ConnDeps {
    EventLoop* loop = nullptr;
    Metrics* metrics = nullptr;
    std::function<Pick(std::string_view key)> pick;
    std::function<void(Connection*)> on_close;
    std::string host_override;
};

struct Buffer {
    std::vector<char> d;
    size_t head = 0, tail = 0;
    explicit Buffer(size_t cap = 65536) { d.resize(cap); }
    size_t pending() const { return tail - head; }
    size_t space() const { return d.size() - tail; }
    bool empty() const { return head == tail; }
    char* wptr() { return d.data() + tail; }
    const char* rptr() const { return d.data() + head; }
    void advance(size_t n) { tail += n; }
    void consume(size_t n) { head += n; if(head == tail) { head = tail = 0; } }
    void compact() { if(head > 0) { std::memmove(d.data(), d.data() + head, tail - head); tail -= head; head = 0; } }
    void append(const char* p, size_t n){
        if(space() < n) compact();
        if(space() < n) d.resize(tail + n);
        std::memcpy(d.data() + tail, p, n); tail += n;
    }
};

class Connection {
    enum class State { ReadRequest, Connecting, Tunnel, Dead };

    void handle_read_request();
    void begin_connect();
    void handle_connecting(uint32_t ready);
    void tunnel(bool is_client, uint32_t ready);
    void after_io();
    void update_interest();
    void respond_error(int code, const char* reason);
    void die();

    bool drain_read(int fd, Buffer& buf, bool& eof, std::atomic<uint64_t>& counter);
    bool flush_write(int fd, Buffer& buf);

    int client_fd_, backend_fd_ = -1;
    FdTag client_tag_, backend_tag_;
    net::Endpoint peer_;
    std::string client_ip_;

    State state_ = State::ReadRequest;
    Buffer req_buf_;
    Buffer c2b_;
    Buffer b2c_;
    bool c2b_eof_ = false, b2c_eof_ = false;
    bool c2b_shut_ = false;

    Pick pick_;
    ConnSlot slot_{nullptr};
    ConnDeps* deps_;
    std::chrono::steady_clock::time_point start_;
public:
    Connection(int client_fd, net::Endpoint peer, ConnDeps* deps);
    ~Connection();

    void start();
    void on_event(bool is_client, uint32_t ready);
};

}