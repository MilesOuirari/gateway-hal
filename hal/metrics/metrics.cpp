#include "metrics.hpp"

#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <cstring>
#include <sstream>
#include <thread>
#include <atomic>

namespace hal::metrics {

/* ─── Registry ───────────────────────────────────────────────────────── */

Registry& Registry::instance()
{
    static Registry r;
    return r;
}

std::string Registry::key_of(const std::string& name,
                             const std::map<std::string,std::string>& labels)
{
    std::string k = name;
    for (const auto& [l, v] : labels) {
        k += '|';
        k += l;
        k += '=';
        k += v;
    }
    return k;
}

Counter& Registry::counter(const std::string& name,
                           const std::string& help,
                           std::map<std::string,std::string> labels)
{
    std::lock_guard<std::mutex> lk(mu_);
    std::string key = key_of(name, labels);
    for (auto& e : entries_) {
        if (e.counter && key_of(e.desc.name, e.desc.labels) == key)
            return *e.counter;
    }
    Entry e;
    e.desc = { name, help, "counter", std::move(labels) };
    e.counter = std::make_shared<Counter>();
    entries_.push_back(std::move(e));
    return *entries_.back().counter;
}

Gauge& Registry::gauge(const std::string& name,
                       const std::string& help,
                       std::map<std::string,std::string> labels)
{
    std::lock_guard<std::mutex> lk(mu_);
    std::string key = key_of(name, labels);
    for (auto& e : entries_) {
        if (e.gauge && key_of(e.desc.name, e.desc.labels) == key)
            return *e.gauge;
    }
    Entry e;
    e.desc = { name, help, "gauge", std::move(labels) };
    e.gauge = std::make_shared<Gauge>();
    entries_.push_back(std::move(e));
    return *entries_.back().gauge;
}

static std::string format_labels(const std::map<std::string,std::string>& labels)
{
    if (labels.empty()) return "";
    std::ostringstream os;
    os << '{';
    bool first = true;
    for (const auto& [k, v] : labels) {
        if (!first) os << ',';
        os << k << "=\"" << v << "\"";
        first = false;
    }
    os << '}';
    return os.str();
}

std::string Registry::render() const
{
    std::lock_guard<std::mutex> lk(mu_);
    std::ostringstream os;
    std::string current_name;

    for (const auto& e : entries_) {
        if (e.desc.name != current_name) {
            os << "# HELP " << e.desc.name << ' ' << e.desc.help << '\n';
            os << "# TYPE " << e.desc.name << ' ' << e.desc.type << '\n';
            current_name = e.desc.name;
        }
        os << e.desc.name << format_labels(e.desc.labels) << ' ';
        if (e.counter) os << e.counter->value();
        else if (e.gauge) os << e.gauge->value();
        os << '\n';
    }
    return os.str();
}

/* ─── HTTP server ────────────────────────────────────────────────────── */

struct HttpServer::Impl {
    std::string bind_addr;
    uint16_t    port;
    int         listen_fd = -1;
    std::thread thr;
    std::atomic<bool> running{false};
};

HttpServer::HttpServer(std::string bind_addr, uint16_t port)
    : impl_(std::make_unique<Impl>())
{
    impl_->bind_addr = std::move(bind_addr);
    impl_->port = port;
}

HttpServer::~HttpServer() { stop(); }

bool HttpServer::is_running() const { return impl_->running.load(); }

bool HttpServer::start()
{
    impl_->listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (impl_->listen_fd < 0) return false;

    int reuse = 1;
    setsockopt(impl_->listen_fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port   = htons(impl_->port);
    if (inet_pton(AF_INET, impl_->bind_addr.c_str(), &addr.sin_addr) <= 0) {
        close(impl_->listen_fd);
        return false;
    }

    if (bind(impl_->listen_fd, (sockaddr*)&addr, sizeof(addr)) < 0) {
        close(impl_->listen_fd);
        return false;
    }
    if (listen(impl_->listen_fd, 8) < 0) {
        close(impl_->listen_fd);
        return false;
    }

    impl_->running.store(true);
    impl_->thr = std::thread([this]() {
        while (impl_->running.load()) {
            pollfd pfd{ impl_->listen_fd, POLLIN, 0 };
            int n = poll(&pfd, 1, 200);
            if (n <= 0) continue;

            int client = accept(impl_->listen_fd, nullptr, nullptr);
            if (client < 0) continue;

            char buf[1024];
            ssize_t r = recv(client, buf, sizeof(buf) - 1, 0);
            (void)r;

            std::string body = Registry::instance().render();
            std::string resp =
                "HTTP/1.1 200 OK\r\n"
                "Content-Type: text/plain; version=0.0.4; charset=utf-8\r\n"
                "Content-Length: " + std::to_string(body.size()) + "\r\n"
                "Connection: close\r\n"
                "\r\n" + body;
            send(client, resp.data(), resp.size(), 0);
            close(client);
        }
    });
    return true;
}

void HttpServer::stop()
{
    impl_->running.store(false);
    if (impl_->listen_fd >= 0) {
        shutdown(impl_->listen_fd, SHUT_RDWR);
        close(impl_->listen_fd);
        impl_->listen_fd = -1;
    }
    if (impl_->thr.joinable()) impl_->thr.join();
}

} // namespace hal::metrics
