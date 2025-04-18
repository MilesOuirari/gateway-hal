#define CATCH_CONFIG_MAIN
#include <catch2/catch.hpp>

#include "../mapping-engine/mapping_engine.hpp"

#include <fstream>
#include <filesystem>

static const char *kTestConfig = "/tmp/test_mapping_config.json";

static void write_test_config()
{
    std::ofstream f(kTestConfig);
    f << R"({
  "poll_interval_ms": 100,
  "mappings": [
    {
      "name": "voltage_l1",
      "slave_id": 1,
      "reg_addr": 0,
      "reg_count": 1,
      "scale": 0.1,
      "unit": "V",
      "topic": "test/voltage",
      "qos": 0
    }
  ]
})";
}

TEST_CASE("Load config from JSON", "[mapping_engine]")
{
    write_test_config();

    std::vector<std::string> published_topics;
    std::vector<std::string> published_payloads;

    hal::mapping::EngineConfig cfg;
    cfg.config_file = kTestConfig;

    hal::mapping::MappingEngine engine(
        cfg,
        [](uint8_t, uint16_t, uint16_t count, uint16_t *out) -> bool {
            for (uint16_t i = 0; i < count; i++) out[i] = 2300; /* 230.0 V */
            return true;
        },
        [&](const std::string& t, const std::string& p) -> bool {
            published_topics.push_back(t);
            published_payloads.push_back(p);
            return true;
        });

    REQUIRE(engine.load_config());
    REQUIRE(engine.rules().size() == 1);
    REQUIRE(engine.rules()[0].name == "voltage_l1");
    REQUIRE(engine.rules()[0].scale == Approx(0.1));
    REQUIRE(engine.rules()[0].topic == "test/voltage");
}

TEST_CASE("Poll publishes correct values", "[mapping_engine]")
{
    write_test_config();

    std::vector<std::string> payloads;

    hal::mapping::EngineConfig cfg;
    cfg.config_file      = kTestConfig;
    cfg.poll_interval_ms = 50;

    hal::mapping::MappingEngine engine(
        cfg,
        [](uint8_t, uint16_t, uint16_t count, uint16_t *out) -> bool {
            for (uint16_t i = 0; i < count; i++) out[i] = 2300;
            return true;
        },
        [&](const std::string&, const std::string& p) -> bool {
            payloads.push_back(p);
            return true;
        });

    REQUIRE(engine.load_config());
    engine.start();
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    engine.stop();

    REQUIRE(payloads.size() >= 1);
    REQUIRE(payloads[0].find("\"value\":230.0") != std::string::npos);
    REQUIRE(payloads[0].find("\"unit\":\"V\"") != std::string::npos);
}
