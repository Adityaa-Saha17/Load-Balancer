#pragma once
#include <sys/event.h>
#include <sys/types.h>
#include <unistd.h>
#include <ctime>
#include <cstdint>

namespace lb{

class EventLoop{
    int kq_ = -1;
public:
    EventLoop() { kq_ = ::kqueue(); }
    ~EventLoop() { if(kq_ >= 0) ::close(kq_); }
    EventLoop(const EventLoop&) = delete;
    EventLoop& operator = (const EventLoop&) = delete;

    bool valid() const { return kq_ >= 0; }
    int fd() const { return kq_; }

    void want(int fd, bool readable, bool writable, void* udata){
        struct kevent ch[2];
        EV_SET(&ch[0], fd, EVFILT_READ, EV_ADD | (readable ? EV_ENABLE : EV_DISABLE), 0, 0, udata);
        EV_SET(&ch[1], fd, EVFILT_WRITE, EV_ADD | (writable ? EV_ENABLE : EV_DISABLE), 0, 0, udata);
        ::kevent(kq_, ch, 2, nullptr, 0, nullptr);
    }

    void watch_read(int fd, void* udata){
        struct kevent ch;
        EV_SET(&ch, fd, EVFILT_READ, EV_ADD | EV_ENABLE, 0, 0, udata);
        ::kevent(kq_, &ch, 1, nullptr, 0, nullptr);
    }

    void watch_signal(int signo, void* udata){
        struct kevent ch;
        EV_SET(&ch, signo, EVFILT_SIGNAL, EV_ADD | EV_ENABLE, 0, 0, udata);
        ::kevent(kq_, &ch, 1, nullptr, 0, nullptr);
    }

    void remove(int fd){
        struct kevent ch[2];
        EV_SET(&ch[0], fd, EVFILT_READ, EV_DELETE, 0, 0, nullptr);
        EV_SET(&ch[1], fd, EVFILT_WRITE, EV_DELETE, 0, 0, nullptr);
        ::kevent(kq_, ch, 2, nullptr, 0, nullptr);
    }

    int wait(struct kevent* evs, int maxevents, int timeout_ms){
        struct timespec ts, *pts = nullptr;
        if(timeout_ms >= 0) { ts.tv_sec = timeout_ms / 1000; ts.tv_nsec = (long)(timeout_ms % 1000) * 1000000L; pts = &ts; }
        return ::kevent(kq_, nullptr, 0, evs, maxevents, pts);
    }
};

}