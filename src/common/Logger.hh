#pragma once
#include <string>
#include <sstream>
#include <mutex>
#include <cstdio>
#include <ctime>
#include <initializer_list>
#include <utility>

namespace lb{

enum class LogLevel { Debug, Info, Warn, Error };

class Logger {
    Logger() = default;
    LogLevel level_ = LogLevel::Info;
    std::mutex mu_;

    static const char* level_name(LogLevel l){
        switch(l){
            case LogLevel::Debug: return "debug";
            case LogLevel::Info: return "info";
            case LogLevel::Warn: return "warn";
            case LogLevel::Error: return "error";
        }
        return "?";
    }

    static std::string iso_now(){
        std::time_t t = std::time(nullptr);
        std::tm tm{}; gmtime_r(&t, &tm);
        char buf[32];
        std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tm);
        return buf;
    }

    static std::string escape(const std::string& s){
        std::string out; out.reserve(s.size() + 8);
        for(char c : s){
            switch(c){
                case '"' : out += "\\\""; break;
                case '\\': out += "\\\\"; break;
                case '\n': out += "\\n"; break;
                case '\r': out += "\\r"; break;
                case '\t': out += "\\t"; break;
                default : out += c;
            }
        }
        return out;
    }
public:
    static Logger& instance() { static Logger l; return l; }

    void set_level(LogLevel lvl) { level_ = lvl; }
    LogLevel level() const { return level_; }

    void log(LogLevel lvl, const std::string& msg, std::initializer_list<std::pair<const char*, std::string>> fields = {}) {
        if(static_cast<int>(lvl) < static_cast<int>(level_)) return;
        std::ostringstream os;
        os << '{' << "\"ts\":\"" << iso_now() << "\"," << "\"level\":\"" << level_name(lvl) << "\"," << "\"msg\":\"" << escape(msg) << "\"";
        for(auto& f : fields){
            os << ",\"" << f.first << "\":\"" << escape(f.second) << "\"";
        }
        os << "}\n";
        std::string line = os.str();
        std::lock_guard<std::mutex> lk(mu_);
        ::fwrite(line.data(), 1, line.size(), stderr);
    }
};

inline std::string kv(long v) { return std::to_string(v); }

#define LB_LOG(lvl, msg, ...) ::lb::Logger::instance().log(lvl, msg, {__VA_ARGS__})
#define LB_INFO(msg, ...) LB_LOG(::lb::LogLevel::Info, msg, ##__VA_ARGS__)
#define LB_WARN(msg, ...)  LB_LOG(::lb::LogLevel::Warn,  msg, ##__VA_ARGS__)
#define LB_ERROR(msg, ...) LB_LOG(::lb::LogLevel::Error, msg, ##__VA_ARGS__)
#define LB_DEBUG(msg, ...) LB_LOG(::lb::LogLevel::Debug, msg, ##__VA_ARGS__)

}