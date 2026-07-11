#include "core/Server.hh"
#include "common/Logger.hh"
#include <string>

int main(int argc, char** argv){
    std::string cfg = argc > 1 ? argv[1] : "config.toml";
    lb::Server server(cfg);
    return server.run();
}