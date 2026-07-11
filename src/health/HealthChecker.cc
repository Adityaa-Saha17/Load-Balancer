#include "HealthChecker.hh"
#include "../common/Logger.hh"
#include "../net/Socket.hh"
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <cerrno>
#include <chrono>
#include <poll.h>
#include <cstring>

namespace lb{

HealthChecker::HealthChecker(HealthConfig cfg, std::function<std::shared_ptr<Cluster>()> snapshot) : cfg_(cfg), snapshot_(std::move(snapshot)) {}

HealthChecker::~HealthChecker() { stop(); }

void HealthChecker::start(){
    if(running_.exchange(true)) return;
    thread_ = std::thread([this]{ run(); });
}

void HealthChecker::stop(){
    if(!running_.exchange(false)) return;
    if(thread_.joinable()) thread_.join();
}

void HealthChecker::run(){
    LB_INFO("health checker started", {"interval_ms", std::to_string(cfg_.interval_ms)}, {"path", cfg_.http_path.empty() ? "<tcp>" : cfg_.http_path});
    while(running_.load()){
        auto cluster = snapshot_ ? snapshot_() : nullptr;
        if(cluster){
            for(auto& b : cluster->backends()){
                if(!running_.load()) break;
                apply(*b, probe(*b));
            }
        }
        int slept = 0;
        while(running_.load() && slept < cfg_.interval_ms){
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            slept += 50;
        }
    }
}

bool HealthChecker::probe(Backend& b){
    int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if(fd < 0) return false;
    int flags = ::fcntl(fd, F_GETFL, 0);
    ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    net::set_nosigpipe(fd);

    sockaddr_in addr{}; addr.sin_family = AF_INET; addr.sin_port = htons(b.ep.port);
    if(::inet_pton(AF_INET, b.ep.host.c_str(), &addr.sin_addr) != 1) { ::close(fd); return false; }

    int rc = ::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
    if(rc != 0 && errno != EINPROGRESS) { ::close(fd); return false; }

    struct pollfd pfd{}; pfd.fd = fd; pfd.events = POLLOUT;
    bool ok = false;

    if(::poll(&pfd, 1, cfg_.timeout_ms) == 1){
        int err = 0; socklen_t len = sizeof(err);
        ::getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len);
        ok = (err == 0);
    }

    if(ok && !cfg_.http_path.empty()){
        std::string req = "GET " + cfg_.http_path + "HTTP/1.0\r\nHost: health\r\n\r\n";
        ::send(fd, req.data(), req.size(), 0);
        pfd.events = POLLIN;
        ok = false;
        if(::poll(&pfd, 1, cfg_.timeout_ms) == 1){
            char buf[256] = {0};
            ssize_t n = ::recv(fd, buf, sizeof(buf) - 1, 0);
            if(n > 12 && std::strncmp(buf, "HTTP/1.", 7) == 0){
                int code = std::atoi(buf + 9);
                ok = (code >= 200 && code < 400);
            }
        }
    }
    ::close(fd);
    return ok;
}

void HealthChecker::report(Backend* b, bool ok) { if(b) apply(*b, ok); }

void HealthChecker::apply(Backend& b, bool ok){
    bool was = b.healthy.load(std::memory_order_relaxed);
    if(ok){
        b.consecutive_fail.store(0, std::memory_order_relaxed);
        int up = b.consecutive_ok.fetch_add(1, std::memory_order_relaxed) + 1;
        if(!was && up >= cfg_.rise){
            b.healthy.store(true, std::memory_order_relaxed);
            LB_INFO("backend healthy", {"backend", b.id});
        }
    } else{
        b.consecutive_ok.store(0, std::memory_order_relaxed);
        int down = b.consecutive_fail.fetch_add(1, std::memory_order_relaxed) + 1;
        if(was && down >= cfg_.fall){
            b.healthy.store(false, std::memory_order_relaxed);
            LB_WARN("backend ejected", {"backend", b.id}, {"fails", std::to_string(down)});
        }
    }
}

}