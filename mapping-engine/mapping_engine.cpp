#include "mapping_engine.hpp"

#include <nlohmann/json.hpp>
#include <fstream>
#include <sstream>
#include <thread>
#include <chrono>
#include <atomic>
#include <iomanip>
#include <ctime>
#include <cstring>
#include <cmath>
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
    std::string            last_error;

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

/* Validates a single mapping object against the schema rules in
   mapping-engine/config_schema.json. Returns empty string on success
   or a human-readable error describing the first violation. */
static std::string validate_rule(const json& item, size_t index)
{
    auto err = [&](const std::string& field, const std::string& reason) {
        return "mappings[" + std::to_string(index) + "]." + field + ": " + reason;
    };

    if (!item.contains("name") || !item["name"].is_string() ||
        item["name"].get<std::string>().empty())
        return err("name", "required non-empty string");

    if (!item.contains("topic") || !item["topic"].is_string() ||
        item["topic"].get<std::string>().empty())
        return err("topic", "required non-empty string");

    const std::string topic = item["topic"];
    if (topic.find('#') != std::string::npos || topic.find('+') != std::string::npos)
        return err("topic", "must not contain MQTT wildcards (# or +)");

    if (!item.contains("slave_id") || !item["slave_id"].is_number_integer())
        return err("slave_id", "required integer");
    int slave = item["slave_id"];
    if (slave < 1 || slave > 247)
        return err("slave_id", "must be in [1, 247]");

    if (!item.contains("reg_addr") || !item["reg_addr"].is_number_integer())
        return err("reg_addr", "required integer");
    int addr = item["reg_addr"];
    if (addr < 0 || addr > 65535)
        return err("reg_addr", "must be in [0, 65535]");

    if (!item.contains("reg_count") || !item["reg_count"].is_number_integer())
        return err("reg_count", "required integer");
    int count = item["reg_count"];
    if (count < 1 || count > 125)
        return err("reg_count", "must be in [1, 125]");

    if (item.contains("qos")) {
        int qos = item["qos"];
        if (qos < 0 || qos > 2)
            return err("qos", "must be 0, 1, or 2");
    }
    return {};
}

bool MappingEngine::load_config()
{
    std::ifstream f(impl_->cfg.config_file);
    if (!f.is_open()) {
        impl_->last_error = "config file not found: " + impl_->cfg.config_file;
        return false;
    }

    json doc;
    try {
        doc = json::parse(f);
    } catch (const std::exception& e) {
        impl_->last_error = std::string("JSON parse error: ") + e.what();
        return false;
    }

    if (!doc.contains("mappings") || !doc["mappings"].is_array() ||
        doc["mappings"].empty()) {
        impl_->last_error = "config must contain a non-empty 'mappings' array";
        return false;
    }

    impl_->rules.clear();
    impl_->rules.reserve(doc["mappings"].size());

    size_t idx = 0;
    for (const auto& item : doc["mappings"]) {
        std::string err = validate_rule(item, idx++);
        if (!err.empty()) {
            impl_->last_error = "schema validation failed: " + err;
            impl_->rules.clear();
            return false;
        }

        MappingRule r;
        r.name             = item.value("name", "");
        r.slave_id         = (uint8_t)item.value("slave_id", 1);
        r.reg_addr         = (uint16_t)item.value("reg_addr", 0);
        r.reg_count        = (uint16_t)item.value("reg_count", 1);
        r.is_input_register= item.value("input_register", false);
        r.scale            = item.value("scale", 1.0);
        r.offset           = item.value("offset", 0.0);
        r.unit             = item.value("unit", "");
        r.topic            = item.value("topic", "");
        r.qos              = item.value("qos", 0);
        r.retain           = item.value("retain", false);
        impl_->rules.push_back(std::move(r));
    }

    if (doc.contains("poll_interval_ms"))
        impl_->cfg.poll_interval_ms = doc["poll_interval_ms"];

    impl_->last_error.clear();
    return true;
}

std::string MappingEngine::last_error() const
{
    return impl_->last_error;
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
