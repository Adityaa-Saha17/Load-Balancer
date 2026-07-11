#include "Connection.hh"
#include "../http/HttpParser.hh"
#include "../common/Logger.hh"
#include <sys/socket.h>
#include <unistd.h>
#include <cerrno>
#include <cstdio>

namespace lb {

void FdTag::on_io(uint32_t ready) { conn->on_event(is_client, ready); }

Connection::Connection(int client_fd, net::Endpoint peer, ConnDeps* deps) : client_fd_(client_fd), peer_(std::move(peer)), req_buf_(64*1024), c2b_(64*1024), b2c_(64*1024), deps_(deps){
    client_ip_ = peer_.host;
    client_tag_.conn = this; client_tag_.is_client = true;
    backend_tag_.conn = this; backend_tag_.is_client = false;
    start_ = std::chrono::steady_clock::now();
}

Connection::~Connection(){
    if(client_fd_ >= 0) { deps_->loop->remove(client_fd_); ::close(client_fd_); }
    if(backend_fd_ >= 0){ deps_->loop->remove(backend_fd_); ::close(backend_fd_); }
}

void Connection::start(){
    net::set_nonblocking(client_fd_);
    net::set_tcp_nodelay(client_fd_);
    net::set_nosigpipe(client_fd_);
    deps_->loop->want(client_fd_, true, false, &client_tag_);
    deps_->metrics->conns_accepted.fetch_add(1);
    deps_->metrics->conns_active.fetch_add(1);
}

void Connection::on_event(bool is_client, uint32_t ready){
    if(state_ == State::Dead) return;
    switch(state_){
        case State::ReadRequest: if(is_client) handle_read_request(); break;
        case State::Connecting: if(!is_client) handle_connecting(ready); break;
        case State::Tunnel: tunnel(is_client, ready); break;
        case State::Dead: break;
    }
}

bool Connection::drain_read(int fd, Buffer& buf, bool& eof, std::atomic<uint64_t>& counter){
    while(1){
        if(buf.space() == 0) buf.compact();
        if(buf.space() == 0) break;
        ssize_t n = ::read(fd, buf.wptr(), buf.space());
        if(n > 0) { buf.advance((size_t)n); counter.fetch_add((uint64_t)n); }
        else if(n == 0) { eof = true; break; }
        else {
            if(errno == EAGAIN || errno == EWOULDBLOCK) break;
            if(errno == EINTR) continue;
            return false;
        }
    }
    return true;
}

bool Connection::flush_write(int fd, Buffer& buf){
    while(!buf.empty()){
        ssize_t n = ::write(fd, buf.rptr(), buf.pending());
        if(n > 0) buf.consume((size_t)n);
        else {
            if(errno == EAGAIN || errno == EWOULDBLOCK) break;
            if(errno == EINTR) continue;
            return false;
        }
    }
    return true;
}

void Connection::handle_read_request(){
    if(!drain_read(client_fd_, req_buf_, c2b_eof_, deps_->metrics->bytes_c2b)) { die(); return; }

    http::Request req;
    auto r = http::parse_request(req_buf_.rptr(), req_buf_.pending(), req);
    if(r == http::ParseResult::NeedMore){
        if(c2b_eof_) { die(); return; }
        return;
    }

    if(r == http::ParseResult::BadRequest){
        deps_->metrics->bad_requests.fetch_add(1);
        respond_error(400, "Bad Request"); return;
    }

    if(http::is_smuggling(req)){
        deps_->metrics->bad_requests.fetch_add(1);
        LB_WARN("request smuggling rejected", {"client", client_ip_}, {"target", req.target});
        respond_error(400, "Bad Request"); return;
    }
    deps_->metrics->requests_total.fetch_add(1);

    pick_ = deps_->pick(client_ip_);
    if(!pick_.backend){
        deps_->metrics->no_backend.fetch_add(1);
        respond_error(503, "Service Unavailable"); return;
    }
    slot_ = ConnSlot(pick_.backend);
    pick_.backend->total_requests.fetch_add(1);
    LB_DEBUG("routed", {"client", client_ip_}, {"backend", pick_.backend->id}, {"target", req.target});

    std::string head = http::rewrite_request(req, client_ip_, deps_->host_override, false);
    c2b_.head = c2b_.tail = 0;
    c2b_.append(head.data(), head.size());
    size_t body = req_buf_.pending() - req.head_len;
    if(body > 0) c2b_.append(req_buf_.rptr() + req.head_len, body);

    begin_connect();
}

void Connection::begin_connect(){
    backend_fd_ = net::start_connect(pick_.backend->ep);
    if(backend_fd_ < 0){
        deps_->metrics->backend_conn_errors.fetch_add(1);
        respond_error(502, "Bad Gateway"); return;
    }
    net::set_nosigpipe(backend_fd_);
    state_ = State::Connecting;
    deps_->loop->want(backend_fd_, false, true, &backend_tag_);
    deps_->loop->want(client_fd_, false, false, &client_tag_);
}

void Connection::handle_connecting(uint32_t ready){
    int err = net::socket_error(backend_fd_);
    if((ready & (ERRORF | HANGUP)) || err != 0){
        deps_->metrics->backend_conn_errors.fetch_add(1);
        LB_WARN("backend connect failed", {"backend", pick_.backend->id});
        respond_error(502, "Bad Gateway"); return;
    }
    if(ready & WRITABLE){
        state_ = State::Tunnel;
        if(!flush_write(backend_fd_, c2b_)) { die(); return; }
        update_interest();
    }
}

void Connection::tunnel(bool is_client, uint32_t ready){
    if(ready & ERRORF) { die(); return; }
    if(is_client){
        if(ready & READABLE) {
            if(!drain_read(client_fd_, c2b_, c2b_eof_, deps_->metrics->bytes_c2b)) { die(); return; }
            if(!flush_write(backend_fd_, c2b_)) { die(); return; }
        }
        if(ready & WRITABLE) { if(!flush_write(client_fd_, b2c_)) { die(); return; }}
        if(ready & HANGUP) c2b_eof_ = true;
    } else{
        if(ready & READABLE){
            if(!drain_read(backend_fd_, b2c_, b2c_eof_, deps_->metrics->bytes_b2c)) { die(); return; }
            if(!flush_write(client_fd_, b2c_)) { die(); return; }
        }
        if(ready & WRITABLE) { if(!flush_write(backend_fd_, c2b_)){ die(); return; } }
        if(ready & HANGUP) b2c_eof_ = true;
    }
    after_io();
}

void Connection::after_io(){
    if(state_ == State::Dead) return;
    if(c2b_eof_ && c2b_.empty() && !c2b_shut_){
        ::shutdown(backend_fd_, SHUT_WR);
        c2b_shut_ = true;
    }
    if(b2c_eof_ && b2c_.empty()) { die(); return; }
    update_interest();
}

void Connection::update_interest(){
    if(state_ != State::Tunnel) return;
    bool cr = !c2b_eof_ && c2b_.space() > 0;
    bool cw = b2c_.pending() > 0;
    bool br = !b2c_eof_ && b2c_.space() > 0;
    bool bw = c2b_.pending() > 0;
    deps_->loop->want(client_fd_, cr, cw, &client_tag_);
    deps_->loop->want(backend_fd_, br, bw, &backend_tag_);
}

void Connection::respond_error(int code, const char* reason){
    char buf[256];
    int n = std::snprintf(buf, sizeof(buf), "HTTP/1.1 %d %s\r\nContent-Length: 0\r\nConnection: close\r\n\r\n", code, reason);
    if(n > 0){ ssize_t w = ::write(client_fd_, buf, (size_t)n); (void)w; }
    die();
}

void Connection::die(){
    if(state_ == State::Dead) return;
    if(state_ == State::Tunnel || state_ == State::Connecting){
        double ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - start_
        ).count();
        deps_->metrics->observe_latency_ms(ms);
    }
    state_ = State::Dead;
    slot_.release();
    deps_->metrics->conns_active.fetch_sub(1);
    deps_->on_close(this);
}

}