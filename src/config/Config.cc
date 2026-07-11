#include "Config.hh"
#include <fstream>
#include <sstream>
#include <cctype>

namespace lb{

namespace{

std::string trim(const std::string& s){
    size_t a = s.find_first_not_of(" \t\r\n");
    if(a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

std::string unquote(std::string v){
    v = trim(v);
    if(v.size() >= 2 && (v.front() == '"' || v.front() == '\'') && v.back() == v.front()) return v.substr(1, v.size() - 2);
    return v;
}

bool to_bool(const std::string& v) { return v == "true" || v == "1"; }

}

Config Config::load(const std::string& path, std::string* err){
    Config cfg;
    std::ifstream in(path);
    if(!in){ if(err) *err = "cannot open config: " + path; return cfg; }

    std::string line, section;
    BackendSpec* cur_backend = nullptr;

    while(std::getline(in, line)){
        size_t hash = line.find('#');
        if (hash != std::string::npos) line = line.substr(0, hash);
        line = trim(line);
        if(line.empty()) continue;

        if(line.front() == '['){
            if(line.substr(0, 2) == "[[" && line.substr(line.size() - 2) == "]]"){
                section = trim(line.substr(2, line.size() - 4));
                if(section == "backends"){ cfg.backends.push_back(BackendSpec{}); cur_backend = &cfg.backends.back(); }
            } else {
                section = trim(line.substr(1, line.size() - 2));
                cur_backend = nullptr;
            }
            continue;
        }
        size_t eq = line.find('=');
        if(eq == std::string::npos) continue;
        std::string key = trim(line.substr(0, eq));
        std::string val = trim(line.substr(eq+1));

        if(section == "server"){
            if(key == "host") cfg.listen_host = unquote(val);
            else if(key == "port") cfg.listen_port = (uint16_t)std::stoi(val);
            else if(key == "backlog") cfg.backlog = std::stoi(val);
            else if(key == "reuseport") cfg.reuseport = to_bool(val);
            else if(key == "host_override") cfg.host_override = unquote(val);
        }
        else if(section == "admin"){
            if(key == "host") cfg.admin_host = unquote(val);
            else if(key == "port") cfg.admin_port = (uint16_t)std::stoi(val);
        }
        else if(section == "lb"){
            if(key == "algorithm") cfg.algorithm = unquote(val);
        }
        else if(section == "health"){
            if(key == "interval_ms") cfg.health.interval_ms = std::stoi(val);
            else if(key == "timeout_ms") cfg.health.timeout_ms = std::stoi(val);
            else if(key == "rise") cfg.health.rise = std::stoi(val);
            else if(key == "fall") cfg.health.fall = std::stoi(val);
            else if(key == "http_path") cfg.health.http_path = unquote(val);
        }
        else if(section == "logging"){
            if(key == "level") cfg.log_level = unquote(val);
        }
        else if(section == "backends" && cur_backend){
            if(key == "host") cur_backend->ep.host = unquote(val);
            else if(key == "port") cur_backend->ep.port = (uint16_t)std::stoi(val);
            else if(key == "weight") cur_backend->weight = std::stoi(val);
        }
    }
    if(cfg.backends.empty() && err) *err = "no [[backends]] defined";
    return cfg;
}

}