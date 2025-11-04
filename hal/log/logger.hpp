#pragma once

#include <string>
#include <string_view>
#include <sstream>
#include <chrono>
#include <mutex>
#include <ostream>
#include <unordered_map>
#include <variant>

namespace hal::log {

enum class Level : int {
    Trace = 0,
    Debug = 1,
    Info  = 2,
    Warn  = 3,
    Error = 4,
    Fatal = 5,
};

using FieldValue = std::variant<std::string, long long, double, bool>;

class LogEvent {
public:
    LogEvent(Level lvl, std::string_view msg) : level_(lvl), message_(msg) {}

    LogEvent& with(std::string key, std::string value)
    { fields_.emplace(std::move(key), std::move(value)); return *this; }

    LogEvent& with(std::string key, long long value)
    { fields_.emplace(std::move(key), value); return *this; }

    LogEvent& with(std::string key, int value)
    { fields_.emplace(std::move(key), (long long)value); return *this; }

    LogEvent& with(std::string key, double value)
    { fields_.emplace(std::move(key), value); return *this; }

    LogEvent& with(std::string key, bool value)
    { fields_.emplace(std::move(key), value); return *this; }

    Level level() const { return level_; }
    std::string_view message() const { return message_; }
    const std::unordered_map<std::string, FieldValue>& fields() const { return fields_; }

private:
    Level level_;
    std::string message_;
    std::unordered_map<std::string, FieldValue> fields_;
};

/**
 * Thread-safe JSON-line logger. One log record per output line.
 * Designed to feed log aggregators (Loki, Fluentd, journald with JSON parser).
 */
class Logger {
public:
    static Logger& instance();

    void set_level(Level lvl);
    void set_output(std::ostream& os);

    /* Static service name embedded in every record */
    void set_service(std::string name);

    void emit(const LogEvent& ev);

    bool enabled(Level lvl) const { return (int)lvl >= (int)min_level_; }

private:
    Logger() = default;
    Level min_level_ = Level::Info;
    std::string service_ = "gateway-hal";
    std::ostream* out_ = nullptr;
    std::mutex mu_;

    static const char* level_name(Level lvl);
    static std::string iso8601_now();
};

/* Convenience helpers — usage:
       LOG_INFO("modbus_read").with("slave", 1).with("count", 4); */

inline LogEvent make(Level lvl, std::string_view msg) { return LogEvent(lvl, msg); }

#define LOG_TRACE(msg) ::hal::log::Emitter(::hal::log::Level::Trace, msg)
#define LOG_DEBUG(msg) ::hal::log::Emitter(::hal::log::Level::Debug, msg)
#define LOG_INFO(msg)  ::hal::log::Emitter(::hal::log::Level::Info,  msg)
#define LOG_WARN(msg)  ::hal::log::Emitter(::hal::log::Level::Warn,  msg)
#define LOG_ERROR(msg) ::hal::log::Emitter(::hal::log::Level::Error, msg)
#define LOG_FATAL(msg) ::hal::log::Emitter(::hal::log::Level::Fatal, msg)

/* RAII emitter — auto-emits on scope exit so call sites read naturally */
class Emitter {
public:
    Emitter(Level lvl, std::string_view msg) : ev_(lvl, msg) {}
    ~Emitter() { Logger::instance().emit(ev_); }

    template <typename V>
    Emitter& with(std::string key, V value) {
        ev_.with(std::move(key), std::move(value));
        return *this;
    }
private:
    LogEvent ev_;
};

} // namespace hal::log
