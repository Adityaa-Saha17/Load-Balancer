#pragma once
#include <cstdint>
#include <unordered_map>

namespace lb{

enum Ready : uint32_t {
    READABLE = 1u,
    WRITABLE = 2u,
    HANGUP = 4u,
    ERRORF = 8u,
};

struct IoHandler {
    virtual void on_io(uint32_t ready) = 0;
    virtual ~IoHandler() = default;
};

}