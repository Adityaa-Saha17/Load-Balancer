#pragma once
#include "../backend/Backend.hh"
#include <vector>
#include <memory>
#include <string>
#include <string_view>

namespace lb{

class Scheduler {
public:
    virtual ~Scheduler() = default;
    virtual Backend* pick(const std::vector<Backend*>& candidates, std::string_view key) = 0;
    virtual const char* name() const = 0;
};

std::unique_ptr<Scheduler> make_scheduler( const std::string& algo, const std::vector<std::unique_ptr<Backend>>& backends);

}