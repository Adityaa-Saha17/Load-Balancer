#pragma once
#include "EventLoop.hh"
#include "IoHandler.hh"
#include "Connection.hh"
#include "../config/Config.hh"
#include "../metrics/Metrics.hh"
#include "../health/HealthChecker.hh"
#include <memory>
#include <mutex>
#include <atomic>
#include <unordered_map>
#include <vector>
#include <chrono>

namespace lb{
    
class Server{
    struct ListenerH : IoHandler { Server * s; void on_io(uint32_t) override { s->on_accept(); } };
    struct AdminH : IoHandler { Server *s; void on_io(uint32_t) override { s->on_admin(); } };

    struct AdminConn : IoHandler {
        enum class St { Read, Write, Done };
        AdminConn(int f, Server* s) : fd(f), srv(s) {}
        ~AdminConn() override;
        void start();
        void on_io(uint32_t ready) override;
        void finish();
        
        int fd;
        Server* srv;
        St st = St::Read;
        std::string in, out;
        size_t sent = 0;
        std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
    };

    bool setup();
    void on_accept();
    void on_admin();
    std::string admin_response(const std::string& req);
    void admin_finished(AdminConn* c);
    void sweep_admin();
    void on_signal(int signo);
    void reload();
    Pick pick(std::string_view key);
    void begin_drain();
    void reap_closed();

    std::string config_path_;
    EventLoop loop_;
    Metrics metrics_;

    std::mutex cfg_mu_;
    std::shared_ptr<Config> config_;
    std::shared_ptr<Cluster> cluster_;
    std::unique_ptr<HealthChecker> health_;

    FdGuard listener_, admin_;
    ListenerH lh_; AdminH ah_;
    ConnDeps deps_;

    std::unordered_map<Connection*, std::unique_ptr<Connection>> conns_;
    std::vector<Connection*> to_close_;

    std::unordered_map<AdminConn*, std::unique_ptr<AdminConn>> admin_conns_;
    std::vector<AdminConn*> admin_done_;

    std::atomic<bool> running_{true};
    bool draining_ = false;
    std::chrono::steady_clock::time_point drain_deadline_;
public:
    explicit Server(std::string config_path);
    int run();
};

}