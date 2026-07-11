#include "../src/net/Socket.hh"
#include "../src/common/Logger.hh"
#include <sys/socket.h>
#include <csignal>
#include <unistd.h>
#include <cstring>
#include <string>

using namespace lb;

int main(int argc, char** argv){
    uint16_t port = argc > 1 ? (uint16_t)std::atoi(argv[1]) : 9101;
    std::string name = argc > 2 ? argv[2] : ("backend:" + std::to_string(port));
    ::signal(SIGPIPE, SIG_IGN);
    auto l = net::make_listener({"0.0.0.0", port}, 128);
    if(!l.valid()) return 1;
    LB_INFO("test backend up", {"name", name}, {"port", std::to_string(port)});

    while(true){
        int fd = net::accept_one(l.get());
        if(fd < 0) continue;
        net::set_nosigpipe(fd);
        char buf[4096]; ssize_t n = ::recv(fd, buf, sizeof(buf)-1, 0);
        std::string xff = "(none)", path = "/";
        if(n > 0){
            buf[n] = 0;
            char* p = std::strstr(buf, "X-Forwarded-For:");
            if(p){
                p += 16;
                while(*p == ' ') p++;
                char* e = std::strpbrk(p, "\r\n");
                if(e) xff.assign(p, e - p);
            }
            char* sp = std::strchr(buf, ' ');
            if(sp){
                char* sp2 = std::strchr(sp+1, ' ');
                if(sp2) path.assign(sp+1, sp2-sp-1);
            }
        }
        std::string body = "Served by " + name + "\nPath: " + path + "\nX-Forwarded-For: " + xff + "\n";
        std::string resp = "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nContent-Length: " + std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
        ssize_t w = ::send(fd, resp.data(), resp.size(), 0); (void)w;
        ::close(fd);
    }
}