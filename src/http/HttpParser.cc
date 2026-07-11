#include "HttpParser.hh"
#include <algorithm>
#include <cctype>
#include <cstring>

namespace lb::http{

static bool iequal(std::string_view a, std::string_view b){
    if(a.size() != b.size()) return false;
    for(size_t i = 0; i < a.size(); i++){
        if(std::tolower((unsigned char)a[i]) != std::tolower((unsigned char)b[i])) return false;
    }
    return true;
}

static std::string_view trim(std::string_view s){
    while(!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while(!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
    return s;
}

const std::string* Request::get(std::string_view name) const {
    for(auto& h : headers) if(iequal(h.name, name)) return &h.value;
    return nullptr;
}

bool Request::keep_alive() const {
    const std::string* c = get("Connection");
    if(c){
        if(iequal(trim(*c), "close")) return false;
        if(iequal(trim(*c), "keep-alive")) return true;
    }

    return version == "HTTP/1.1";
}

ParseResult parse_request(const char* data, size_t len, Request& out, size_t max_head){
    std::string_view buf(data, len);
    size_t end = buf.find("\r\n\r\n");
    if(end == std::string_view::npos){
        return len > max_head ? ParseResult::BadRequest : ParseResult::NeedMore;
    }
    out = Request{};
    out.head_len = end + 4;
    std::string_view head = buf.substr(0, end + 2);

    size_t eol = head.find("\r\n");
    std::string_view line = head.substr(0, eol);
    size_t s1 = line.find(' ');
    if(s1 == std::string_view::npos) return ParseResult::BadRequest;
    size_t s2 = line.find(' ', s1 + 1);
    if(s2 == std::string_view::npos) return ParseResult::BadRequest;
    out.method = std::string(line.substr(0, s1));
    out.target = std::string(line.substr(s1 + 1, s2 - s1 - 1));
    out.version = std::string(trim(line.substr(s2+1)));
    if(out.method.empty() || out.target.empty()) return ParseResult::BadRequest;

    size_t pos = eol + 2;
    while(pos < head.size()){
        size_t nl = head.find("\r\n", pos);
        if(nl == std::string_view::npos) break;
        if(nl == pos) break;
        std::string_view hline = head.substr(pos, nl - pos);
        size_t colon = hline.find(':');
        if(colon == std::string_view::npos) return ParseResult::BadRequest;
        Header h;
        h.name = std::string(trim(hline.substr(0, colon)));
        h.value = std::string(trim(hline.substr(colon+1)));
        if(h.name.empty()) return ParseResult::BadRequest;
        out.headers.push_back(std::move(h));
        pos = nl + 2;
    }
    return ParseResult::Complete;
}

bool is_smuggling(const Request& req){
    bool cl = false, te = false; int cl_count = 0;
    for(auto& h : req.headers){
        if(iequal(h.name, "Content-Length")) { cl = true; ++cl_count; }
        if(iequal(h.name, "Transfer-Encoding")) te = true;
    }
    if(cl && te) return true;
    if(cl_count > 1) return true;
    return false;
}

static bool is_hop_by_hop(std::string_view name, const std::vector<std::string>& conn_tokens){
    static const char* hbh[] = {
        "Connection", "Keep-Alive", "Proxy-Connection", "Proxy-Authenticate", "Proxy-Authorization", "TE", "Trailer", "Transfer-Encoding", "Upgrade"
    };
    for(auto* h : hbh) if(iequal(name, h)) return true;
    for(auto& t : conn_tokens) if(iequal(name, t)) return true;
    return false;
}

std::string rewrite_request(const Request& req, const std::string& client_ip, const std::string& host_override, bool keep_alive_upstream){
    std::vector<std::string> conn_tokens;
    if(const std::string* c = req.get("Connection")){
        std::string_view v(*c);
        size_t i = 0;
        while(i < v.size()){
            size_t comma = v.find(',', i);
            std::string_view tok = trim(v.substr(i, comma == std::string::npos ? v.size()-i : comma-i));
            if(!tok.empty()) conn_tokens.emplace_back(tok);
            if(comma == std::string_view::npos) break;
            i = comma + 1;
        }
    }

    std::string out;
    out.reserve(req.head_len + 64);
    out += req.method; out += ' '; out += req.target; out += " HTTP/1.1\r\n";

    bool wrote_host = false, wrote_xff = false;
    for(auto& h : req.headers){
        if(is_hop_by_hop(h.name, conn_tokens)) continue;
        if(iequal(h.name, "Host")){
            out += "Host: ";
            out += host_override.empty() ? h.value : host_override;
            out += "\r\n";
            wrote_host = true;
            continue;
        }
        if(iequal(h.name, "X-Forwarded-For")){
            out += "X-Forwarded-For: " + h.value + ", " + client_ip + "\r\n";
            wrote_xff = true;
            continue;
        }
        out += h.name; out += ": "; out += h.value; out += "\r\n";
    }
    if(!wrote_host && !host_override.empty()) out += "Host: " + host_override + "\r\n";
    if(!wrote_xff) out += "X-Forwarded-For: " + client_ip + "\r\n";
    out += keep_alive_upstream ? "Connection: keep-alive\r\n" : "Connection: close\r\n";
    out += "\r\n";
    return out;
}

}