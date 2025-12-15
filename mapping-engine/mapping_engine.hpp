#pragma once

#include <string>
#include <vector>
#include <memory>
#include <functional>

namespace hal {
namespace mapping {

/* A single mapping rule: read register(s) from a Modbus slave,
   publish as JSON on an MQTT topic. */
struct MappingRule {
    std::string name;

    /* Source: Modbus register */
    uint8_t  slave_id;
    uint16_t reg_addr;
    uint16_t reg_count;
    bool     is_input_register = false; /* false = holding, true = input */
    double   scale             = 1.0;
    double   offset            = 0.0;
    std::string unit;

    /* Destination: MQTT topic */
    std::string topic;
    int         qos    = 0;
    bool        retain = false;
};

struct EngineConfig {
    std::string  config_file;   /* path to JSON config */
    uint32_t     poll_interval_ms = 1000;
};

/* Dependency-injected interfaces so the engine is testable without hardware */
using ReadRegisters = std::function<bool(uint8_t slave, uint16_t addr,
                                         uint16_t count, uint16_t *out)>;
using PublishMqtt   = std::function<bool(const std::string& topic,
                                          const std::string& payload)>;

class MappingEngine {
public:
    MappingEngine(EngineConfig cfg,
                  ReadRegisters read_fn,
                  PublishMqtt   publish_fn);
    ~MappingEngine();

    MappingEngine(const MappingEngine&)            = delete;
    MappingEngine& operator=(const MappingEngine&) = delete;

    bool load_config();
    void start();
    void stop();

    /* Returns currently loaded rules (for inspection / testing) */
    const std::vector<MappingRule>& rules() const;

    /* Human-readable error from the last failed load_config() call */
    std::string last_error() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace mapping
} // namespace hal
