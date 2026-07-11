#include "Server.hh"
#include "../common/Logger.hh"
#include <sys/socket.h>
#include <sys/event.h>
#include <signal.h>
#include <unistd.h>
#include <cstring>
#include <cerrno>

namespace lb{

static LogLevel parse_level(const std::string& s){
    if(s == "debug") return LogLevel::Debug;
    if(s == "warn") return LogLevel::Warn;
    if(s == "error") return LogLevel::Error;
    return LogLevel::Info;
}

Server::Server(std::string config_path) : config_path_(std::move(config_path)){
    lh_.s = this; ah_.s = this;
}

Pick Server::pick(std::string_view key){
    std::shared_ptr<Cluster> c;
    { std::lock_guard<std::mutex> lk(cfg_mu_); c = cluster_; }
    return Pick{c, c ? c->pick(key) : nullptr};
}

bool Server::setup(){
    if(!loop_.valid()) { LB_ERROR("kqueue() failed"); return false; }
    std::string err;
    Config cfg = Config::load(config_path_, &err);
    if(!err.empty()) { LB_ERROR("config error", {"err", err}); return false; }
    Logger::instance().set_level(parse_level(cfg.log_level));

    config_ = std::make_shared<Config>(cfg);
    cluster_ = std::make_shared<Cluster>(cfg.backends, cfg.algorithm);

    listener_ = net::make_listener({cfg.listen_host, cfg.listen_port}, cfg.backlog, cfg.reuseport);
    if(!listener_.valid()) return false;
    net::set_nonblocking(listener_.get());
    loop_.watch_read(listener_.get(), &lh_);

    admin_ = net::make_listener({cfg.admin_host, cfg.admin_port}, 16, false);
    if(admin_.valid()){
        net::set_nonblocking(admin_.get());
        loop_.watch_read(admin_.get(), &ah_);
    }

    signal(SIGPIPE, SIG_IGN);
    for(int sig : {SIGHUP, SIGINT, SIGTERM}) { signal(sig, SIG_IGN); loop_.watch_signal(sig, nullptr); }

    deps_.loop = &loop_;
    deps_.metrics = &metrics_;
    deps_.host_override = cfg.host_override;
    deps_.pick = [this](std::string_view k){ return pick(k); };
    deps_.on_close = [this](Connection* c){ to_close_.push_back(c); };

    health_ = std::make_unique<HealthChecker>(cfg.health, [this]{
        std::lock_guard<std::mutex> lk(cfg_mu_); return cluster_;
    });
    health_->start();

    LB_INFO(
        "load balancer up (kqueue)",
        {"listen", cfg.listen_host + ":" + std::to_string(cfg.listen_port)},
        {"admin", cfg.admin_host + ":" + std::to_string(cfg.admin_port)},
        {"algo", cfg.algorithm},
        {"backends", std::to_string(cfg.backends.size())}
    );
    return true;
}

void Server::on_accept(){
    while(1){
        net::Endpoint peer;
        int fd = net::accept_one(listener_.get(), &peer);
        if(fd < 0) break;
        if(draining_) { ::close(fd); continue; }
        auto conn = std::make_unique<Connection>(fd, peer, &deps_);
        Connection* raw = conn.get();
        conns_.emplace(raw, std::move(conn));
        raw->start();
    }
}

void Server::on_admin(){
    while(1){
        int fd = net::accept_one(admin_.get());
        if(fd < 0) break;
        auto ac = std::make_unique<AdminConn>(fd, this);
        AdminConn* raw = ac.get();
        admin_conns_.emplace(raw, std::move(ac));
        raw->start();
    }
}

Server::AdminConn::~AdminConn(){
    if(fd >= 0) { srv->loop_.remove(fd); ::close(fd); }
}

void Server::AdminConn::start(){
    net::set_nonblocking(fd);
    net::set_nosigpipe(fd);
    srv->loop_.want(fd, true, false, this);
}

void Server::AdminConn::finish(){
    if(st == St::Done) return;
    st = St::Done;
    srv->admin_finished(this);
}

void Server::AdminConn::on_io(uint32_t ready){
    if(st == St::Done) return;
    if(ready & ERRORF) { finish(); return; } 

    static constexpr size_t MAX_REQ = 8 * 1024;

    if(st == St::Read){
        bool eof = (ready & HANGUP) != 0;
        char buf[2048];
        while(1){
            ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
            if(n > 0){ in.append(buf, (size_t)n); if(in.size() > MAX_REQ) break; }
            else if(n == 0) { eof = true; break; }
            else if(errno == EINTR) continue;
            else break;
        }
        bool complete = in.find("\r\n\r\n") != std::string::npos || in.size() > MAX_REQ;
        if(!complete){
            if(eof) finish();
            return;
        }
        out = srv->admin_response(in);
        st = St::Write;
        srv->loop_.want(fd, false, true, this);
    }

    if(st == St::Write){
        while(sent < out.size()){
            ssize_t n = ::send(fd, out.data() + sent, out.size() - sent, 0);
            if(n > 0) { sent += (size_t)n; continue;}
            if(n < 0 && errno == EINTR) continue;
            if(n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return;
            finish(); return;
        }
        finish();
    }
}

std::string Server::admin_response(const std::string& req){
    std::string body, status = "200 OK";
    if(req.compare(0, 12, "GET /metrics") == 0) body = metrics_.render();
    else if(req.compare(0, 12, "GET /healthz") == 0) body = "ok\n";
    else { status = "404 Not Found"; body = "not found\n"; }
    return "HTTP/1.1 " + status + "\r\nContent-Type: text/plain" + "\r\nContent-Length: " + std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
}

void Server::admin_finished(AdminConn* c){
    admin_done_.push_back(c);
}

void Server::sweep_admin(){
    auto deadline = std::chrono::steady_clock::now() - std::chrono::seconds(5);
    for(auto& [raw, ac] : admin_conns_){
        if(ac->st != AdminConn::St::Done && ac->started < deadline) ac->finish();
    }
}

void Server::on_signal(int signo){
    if(signo == SIGHUP) reload();
    else begin_drain();
}

void Server::reload(){
    std::string err;
    Config cfg = Config::load(config_path_, &err);
    if(!err.empty()) { LB_WARN("reload ignored (config error)", {"err", err}); return; }
    auto new_cfg = std::make_shared<Config>(cfg);
    auto new_cluster = std::make_shared<Cluster>(cfg.backends, cfg.algorithm);
    {
        std::lock_guard<std::mutex> lk(cfg_mu_);
        config_ = new_cfg;
        cluster_ = new_cluster;
    }
    Logger::instance().set_level(parse_level(cfg.log_level));
    deps_.host_override = cfg.host_override;
    LB_INFO("config reloaded", {"algo", cfg.algorithm}, {"backends", std::to_string(cfg.backends.size())});
}

void Server::begin_drain(){
    if(draining_) {
        running_.store(false); return;
    }
    draining_ = true;
    drain_deadline_ = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    listener_.reset();
    LB_INFO("draining", {"active", std::to_string(conns_.size())});
    if(conns_.empty()) running_.store(false);
}

void Server::reap_closed(){
    for(Connection* c : to_close_) conns_.erase(c);
    to_close_.clear();
    for(AdminConn* c : admin_done_) admin_conns_.erase(c);
    admin_done_.clear();
}

int Server::run(){
    if(!setup()) return 1;
    constexpr int MAXEV = 1024;
    struct kevent evs[MAXEV];
    while(running_.load()){
        int n = loop_.wait(evs, MAXEV, 1000);
        for(int i = 0; i < n; i++){
            const struct kevent& ev = evs[i];
            if(ev.filter == EVFILT_SIGNAL) { on_signal((int)ev.ident); continue; }
            uint32_t ready = 0;
            if(ev.filter == EVFILT_READ) ready |= READABLE;
            if(ev.filter == EVFILT_WRITE) ready |= WRITABLE;
            if(ev.flags & EV_EOF) ready |= HANGUP;
            if(ev.flags & EV_ERROR) ready |= ERRORF;
            if(auto* h = static_cast<IoHandler*>(ev.udata)) h->on_io(ready);
        }
        sweep_admin();
        reap_closed();
        if(draining_){
            if(conns_.empty() || std::chrono::steady_clock::now() >= drain_deadline_){
                if(!conns_.empty()) LB_WARN("drain timeout, force closing", {"remaining", std::to_string(conns_.size())});
                running_.store(false);
            }
        }
    }
    if(health_) health_->stop();
    conns_.clear();
    admin_conns_.clear();
    LB_INFO("shutdown complete");
    return 0;
}

}