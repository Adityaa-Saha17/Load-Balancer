#pragma once
#include "../common/FdGuard.hh"
#include <cstdint>
#include <string>

namespace lb::net{

struct Endpoint{
    std::string host;
    uint16_t port;
};

bool set_nonblocking(int fd);

bool set_blocking(int fd);

bool set_io_timeouts(int fd, int ms);

bool set_tcp_nodelay(int fd);

bool set_nosigpipe(int fd);

FdGuard make_listener(const Endpoint& ep, int backlog, bool reuseport = false);

int accept_one(int listen_fd, Endpoint* peer = nullptr);

int start_connect(const Endpoint& ep);

int socket_error(int fd);

}