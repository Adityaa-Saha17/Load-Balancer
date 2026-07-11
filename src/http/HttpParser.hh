#pragma once
#include <string>
#include <vector>
#include <string_view>
#include <optional>
#include <cstdint>

namespace lb::http{

struct Header { std::string name, value; };

struct Request {
    std::string method, target, version;
    std::vector<Header> headers;
    size_t head_len = 0;

    const std::string* get(std::string_view name) const;
    bool keep_alive() const;
};

enum class ParseResult { NeedMore, Complete, BadRequest};

ParseResult parse_request(const char* data, size_t len, Request& out, size_t maxHead = 64*1024);

bool is_smuggling(const Request& req);

std::string rewrite_request(const Request& req, const std::string& client_ip, const std::string& host_override, bool keep_alive_upstream);

}