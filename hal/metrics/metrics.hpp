#pragma once

#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace hal::metrics {

/**
 * Lightweight Prometheus-compatible metrics registry with embedded HTTP
 * exposition endpoint. No external HTTP framework — single TCP listener
 * thread serving GET /metrics in text/plain; version=0.0.4 format.
 *
 * Intended for sub-RPi-class hardware where pulling in Prometheus-cpp
 * or cpprestsdk would be excessive.
 */

class Counter {
public:
    void inc(uint64_t n = 1) { value_.fetch_add(n, std::memory_order_relaxed); }
    uint64_t value() const   { return value_.load(std::memory_order_relaxed); }
private:
    std::atomic<uint64_t> value_{0};
};

class Gauge {
public:
    void set(double v) {
        std::lock_guard<std::mutex> lk(mu_);
        value_ = v;
    }
    double value() const {
        std::lock_guard<std::mutex> lk(mu_);
        return value_;
    }
private:
    mutable std::mutex mu_;
    double value_ = 0.0;
};

struct MetricDescriptor {
    std::string name;
    std::string help;
    std::string type;          /* "counter" or "gauge" */
    std::map<std::string, std::string> labels;
};

class Registry {
public:
    static Registry& instance();

    Counter& counter(const std::string& name,
                     const std::string& help,
                     std::map<std::string, std::string> labels = {});

    Gauge& gauge(const std::string& name,
                 const std::string& help,
                 std::map<std::string, std::string> labels = {});

    /* Render all metrics in Prometheus text exposition format */
    std::string render() const;

private:
    Registry() = default;

    struct Entry {
        MetricDescriptor desc;
        std::shared_ptr<Counter> counter;
        std::shared_ptr<Gauge>   gauge;
    };

    mutable std::mutex mu_;
    std::vector<Entry> entries_;

    static std::string key_of(const std::string& name,
                              const std::map<std::string,std::string>& labels);
};

/**
 * HTTP server exposing the registry. Single endpoint: GET /metrics.
 * Blocking listener runs on its own thread; bind to localhost by default.
 */
class HttpServer {
public:
    HttpServer(std::string bind_addr, uint16_t port);
    ~HttpServer();

    HttpServer(const HttpServer&)            = delete;
    HttpServer& operator=(const HttpServer&) = delete;

    bool start();
    void stop();
    bool is_running() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hal::metrics
