#pragma once
#include "../backend/Cluster.hh"
#include "../health/HealthChecker.hh"
#include <string>
#include <vector>
#include <cstring>

namespace lb{

struct Config {
    std::string listen_host = "0.0.0.0";
    uint16_t listen_port = 8080;
    int backlog = 1024;
    bool reuseport = false;
    std::string host_override;


    std::string admin_host = "127.0.0.1";
    uint16_t admin_port = 9000;

    std::string algorithm = "round_robin";

    HealthConfig health;

    std::vector<BackendSpec> backends;

    std::string log_level = "info";

    static Config load(const std::string& path, std::string* err);
};

}