#include "Socket.hh"
#include "../common/Logger.hh"
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <unistd.h>
#include <cstring>
#include <cerrno>

namespace lb::net{

bool set_nonblocking(int fd){
    int flags = ::fcntl(fd, F_GETFL, 0);
    if(flags < 0) return false;
    return ::fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}

bool set_blocking(int fd){
    int flags = ::fcntl(fd, F_GETFL, 0);
    if(flags < 0) return false;
    return ::fcntl(fd, F_SETFL, flags & ~O_NONBLOCK) == 0;
}

bool set_io_timeouts(int fd, int ms){
    timeval tv{ ms/1000, (ms%1000) * 1000};
    return ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) == 0 && ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv)) == 0;
}

bool set_tcp_nodelay(int fd){
    int one = 1;
    return ::setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one)) == 0;
}

bool set_nosigpipe(int fd){
#ifdef SO_NOSIGPIPE
    int one = 1;
    return ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one)) == 0;
#else
    (void)fd; return true;
#endif
}

static bool fill_addr(const Endpoint& ep, sockaddr_in& addr){
    std::memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(ep.port);
    if(ep.host.empty() || ep.host == "0.0.0.0" || ep.host == "*"){
        addr.sin_addr.s_addr = INADDR_ANY;
        return true;
    }
    return ::inet_pton(AF_INET, ep.host.c_str(), &addr.sin_addr) == 1;
}

FdGuard make_listener(const Endpoint& ep, int backlog, bool reuseport){
    int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if(fd < 0) { LB_ERROR("socket() failed", {"errno", std::strerror(errno)}); return FdGuard{}; }
    FdGuard guard(fd);

    int one = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    if(reuseport){
        ::setsockopt(fd, SOL_SOCKET, SO_REUSEPORT, &one, sizeof(one));
    }

    sockaddr_in addr;
    if(!fill_addr(ep, addr)){ LB_ERROR("bad bind address", {"host", ep.host}); return FdGuard{}; }

    if(::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0){
        LB_ERROR("bind() failed", {"port", std::to_string(ep.port)}, {"errno", std::strerror(errno)});
        return FdGuard{};
    }

    if(::listen(fd, backlog) != 0){
        LB_ERROR("listen() failed", {"errno", std::strerror(errno)});
        return FdGuard{};
    }
    return guard;
}

int accept_one(int listen_fd, Endpoint* peer){
    sockaddr_in addr; socklen_t len = sizeof(addr);
    int fd = ::accept(listen_fd, reinterpret_cast<sockaddr*>(&addr), &len);
    if(fd < 0) return -1;
    if(peer){
        char buf[INET_ADDRSTRLEN] = {0};
        ::inet_ntop(AF_INET, &addr.sin_addr, buf, sizeof(buf));
        peer->host = buf;
        peer->port = ntohs(addr.sin_port);
    }
    return fd;
}

int start_connect(const Endpoint& ep){
    int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if(fd < 0) return -1;
    if(!set_nonblocking(fd)) { ::close(fd); return -1; }
    set_tcp_nodelay(fd);

    sockaddr_in addr;
    if(!fill_addr(ep, addr)) { ::close(fd); return -1; }

    int rc = ::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
    if(rc == 0 || errno == EINPROGRESS) return fd;
    ::close(fd);
    return -1;
}

int socket_error(int fd){
    int err = 0; socklen_t len = sizeof(err);
    if(::getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) != 0) return errno;
    return err;
}

}