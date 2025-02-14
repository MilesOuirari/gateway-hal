#include "mapping_engine.hpp"

#include <nlohmann/json.hpp>
#include <fstream>
#include <sstream>
#include <thread>
#include <chrono>
#include <atomic>
#include <iomanip>
#include <ctime>
#include <stdexcept>

using json = nlohmann::json;

namespace hal {
namespace mapping {

struct MappingEngine::Impl {
    EngineConfig           cfg;
    ReadRegisters          read_fn;
    PublishMqtt            publish_fn;
    std::vector<MappingRule> rules;
    std::thread            poll_thread;
    std::atomic<bool>      running{false};

    static std::string iso8601_now() {
        auto now = std::chrono::system_clock::now();
        std::time_t t = std::chrono::system_clock::to_time_t(now);
        std::tm tm{};
        gmtime_r(&t, &tm);
        char buf[32];
        std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tm);
        return std::string(buf);
    }

    void poll_loop() {
        while (running.load()) {
            for (const auto& rule : rules) {
                std::vector<uint16_t> regs(rule.reg_count);
                if (!read_fn(rule.slave_id, rule.reg_addr,
                              rule.reg_count, regs.data()))
                    continue;

                double value = 0.0;
                if (rule.reg_count == 1) {
                    value = regs[0] * rule.scale + rule.offset;
                } else if (rule.reg_count == 2) {
                    /* 32-bit float: big-endian word order */
                    uint32_t raw = ((uint32_t)regs[0] << 16) | regs[1];
                    float    fv;
                    std::memcpy(&fv, &raw, sizeof(fv));
                    value = (double)fv * rule.scale + rule.offset;
                }

                json payload;
                payload["name"]      = rule.name;
                payload["value"]     = std::round(value * 1000.0) / 1000.0;
                payload["unit"]      = rule.unit;
                payload["timestamp"] = iso8601_now();

                publish_fn(rule.topic, payload.dump());
            }
            std::this_thread::sleep_for(
                std::chrono::milliseconds(cfg.poll_interval_ms));
        }
    }
};

MappingEngine::MappingEngine(EngineConfig cfg,
                             ReadRegisters read_fn,
                             PublishMqtt   publish_fn)
    : impl_(std::make_unique<Impl>())
{
    impl_->cfg        = std::move(cfg);
    impl_->read_fn    = std::move(read_fn);
    impl_->publish_fn = std::move(publish_fn);
}

MappingEngine::~MappingEngine()
{
    stop();
}

bool MappingEngine::load_config()
{
    std::ifstream f(impl_->cfg.config_file);
    if (!f.is_open()) return false;

    json doc;
    try { doc = json::parse(f); }
    catch (...) { return false; }

    impl_->rules.clear();

    for (const auto& item : doc["mappings"]) {
        MappingRule r;
        r.name             = item.value("name", "");
        r.slave_id         = item.value("slave_id", 1);
        r.reg_addr         = item.value("reg_addr", 0);
        r.reg_count        = item.value("reg_count", 1);
        r.is_input_register= item.value("input_register", false);
        r.scale            = item.value("scale", 1.0);
        r.offset           = item.value("offset", 0.0);
        r.unit             = item.value("unit", "");
        r.topic            = item.value("topic", "");
        r.qos              = item.value("qos", 0);
        r.retain           = item.value("retain", false);

        if (r.name.empty() || r.topic.empty()) continue;
        impl_->rules.push_back(std::move(r));
    }

    if (doc.contains("poll_interval_ms"))
        impl_->cfg.poll_interval_ms = doc["poll_interval_ms"];

    return !impl_->rules.empty();
}

void MappingEngine::start()
{
    if (impl_->running.load()) return;
    impl_->running.store(true);
    impl_->poll_thread = std::thread([this]{ impl_->poll_loop(); });
}

void MappingEngine::stop()
{
    impl_->running.store(false);
    if (impl_->poll_thread.joinable())
        impl_->poll_thread.join();
}

const std::vector<MappingRule>& MappingEngine::rules() const
{
    return impl_->rules;
}

} // namespace mapping
} // namespace hal
