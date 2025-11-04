#include "logger.hpp"

#include <iostream>
#include <iomanip>
#include <ctime>
#include <cstdio>

namespace hal::log {

Logger& Logger::instance()
{
    static Logger inst;
    return inst;
}

void Logger::set_level(Level lvl) { min_level_ = lvl; }

void Logger::set_output(std::ostream& os)
{
    std::lock_guard<std::mutex> lk(mu_);
    out_ = &os;
}

void Logger::set_service(std::string name)
{
    std::lock_guard<std::mutex> lk(mu_);
    service_ = std::move(name);
}

const char* Logger::level_name(Level lvl)
{
    switch (lvl) {
        case Level::Trace: return "trace";
        case Level::Debug: return "debug";
        case Level::Info:  return "info";
        case Level::Warn:  return "warn";
        case Level::Error: return "error";
        case Level::Fatal: return "fatal";
    }
    return "info";
}

std::string Logger::iso8601_now()
{
    using namespace std::chrono;
    auto now = system_clock::now();
    auto ms  = duration_cast<milliseconds>(now.time_since_epoch()) % 1000;
    std::time_t t = system_clock::to_time_t(now);
    std::tm tm{};
    gmtime_r(&t, &tm);
    char buf[40];
    std::snprintf(buf, sizeof(buf),
                  "%04d-%02d-%02dT%02d:%02d:%02d.%03lldZ",
                  tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
                  tm.tm_hour, tm.tm_min, tm.tm_sec,
                  (long long)ms.count());
    return std::string(buf);
}

static std::string escape_json(std::string_view s)
{
    std::string out;
    out.reserve(s.size() + 2);
    for (char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:
                if ((unsigned char)c < 0x20) {
                    char esc[8];
                    std::snprintf(esc, sizeof(esc), "\\u%04x", c);
                    out += esc;
                } else {
                    out += c;
                }
        }
    }
    return out;
}

void Logger::emit(const LogEvent& ev)
{
    if (!enabled(ev.level())) return;

    std::lock_guard<std::mutex> lk(mu_);
    std::ostream& os = out_ ? *out_ : std::cout;

    os << "{\"ts\":\"" << iso8601_now() << "\""
       << ",\"level\":\"" << level_name(ev.level()) << "\""
       << ",\"service\":\"" << escape_json(service_) << "\""
       << ",\"msg\":\"" << escape_json(ev.message()) << "\"";

    for (const auto& [k, v] : ev.fields()) {
        os << ",\"" << escape_json(k) << "\":";
        std::visit([&os](auto&& arg) {
            using T = std::decay_t<decltype(arg)>;
            if constexpr (std::is_same_v<T, std::string>)
                os << "\"" << escape_json(arg) << "\"";
            else if constexpr (std::is_same_v<T, bool>)
                os << (arg ? "true" : "false");
            else
                os << arg;
        }, v);
    }

    os << "}\n";
    os.flush();
}

} // namespace hal::log
