#pragma once
#include <unistd.h>
#include <utility>

namespace lb{

class FdGuard{
    int fd_;
public:
    FdGuard() : fd_(-1) {}
    explicit FdGuard(int fd) : fd_(fd) {}
    ~FdGuard() {
        reset();
    }

    FdGuard(const FdGuard&) = delete;
    FdGuard& operator = (const FdGuard&) = delete;

    FdGuard(FdGuard&& o) noexcept : fd_(o.fd_) { o.fd_ = -1; }
    FdGuard& operator = (FdGuard&& o) noexcept {
        if(this != &o) { reset(); fd_ = o.fd_; o.fd_ = -1; }
        return *this;
    }

    int get() const { return fd_; }
    bool valid() const { return fd_ >= 0; }

    int release() { int f = fd_; fd_ = -1; return f; }

    void reset(int fd = -1){
        if(fd_ >= 0) ::close(fd_);
        fd_ = fd;
    }
};

}