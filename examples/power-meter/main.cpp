#include "../../hal/modbus/modbus.h"
#include "../../hal/mqtt/mqtt_client.h"
#include "../../mapping-engine/mapping_engine.hpp"

#include <iostream>
#include <csignal>
#include <atomic>
#include <thread>

static std::atomic<bool> g_running{true};

static void sig_handler(int) { g_running.store(false); }

int main(int argc, char *argv[])
{
    if (argc < 3) {
        std::cerr << "Usage: power-meter <config.json> <modbus-device>\n";
        return 1;
    }
    const char *config_path = argv[1];
    const char *modbus_dev  = argv[2];

    std::signal(SIGINT,  sig_handler);
    std::signal(SIGTERM, sig_handler);

    /* Modbus RTU on RS485 */
    modbus_rtu_cfg_t rtu_cfg{};
    rtu_cfg.device     = modbus_dev;
    rtu_cfg.baud       = 9600;
    rtu_cfg.data_bits  = 8;
    rtu_cfg.parity     = 'N';
    rtu_cfg.stop_bits  = 1;
    rtu_cfg.timeout_ms = 500;

    modbus_ctx_t *mb = modbus_rtu_create(&rtu_cfg);
    if (!mb || modbus_connect(mb) != 0) {
        std::cerr << "Failed to open Modbus RTU on " << modbus_dev << "\n";
        return 1;
    }

    /* MQTT client with TLS */
    hal::mqtt::ClientConfig mqtt_cfg;
    mqtt_cfg.client_id  = "gateway-power-meter-01";
    mqtt_cfg.host       = "mqtt.example.com";
    mqtt_cfg.port       = 8883;
    mqtt_cfg.tls.ca_file = "/etc/ssl/certs/ca-certificates.crt";

    hal::mqtt::MqttClient mqtt(mqtt_cfg);
    if (!mqtt.connect()) {
        std::cerr << "MQTT connect failed\n";
        modbus_destroy(mb);
        return 1;
    }

    /* Mapping engine wires Modbus → MQTT using the JSON config */
    hal::mapping::EngineConfig eng_cfg;
    eng_cfg.config_file = config_path;

    hal::mapping::MappingEngine engine(
        eng_cfg,
        /* read_fn */
        [&](uint8_t slave, uint16_t addr, uint16_t count, uint16_t *out) -> bool {
            return modbus_read_input(mb, slave, addr, count, out) == MODBUS_OK;
        },
        /* publish_fn */
        [&](const std::string& topic, const std::string& payload) -> bool {
            return mqtt.publish(topic, payload, 0, false);
        });

    if (!engine.load_config()) {
        std::cerr << "Failed to load config: " << config_path << "\n";
        modbus_destroy(mb);
        return 1;
    }

    std::cout << "Gateway running. Loaded " << engine.rules().size()
              << " mapping rules. Press Ctrl-C to stop.\n";

    engine.start();

    /* Keep the MQTT loop alive in background */
    std::thread mqtt_thread([&]{ mqtt.loop_forever(); });

    while (g_running.load())
        std::this_thread::sleep_for(std::chrono::milliseconds(100));

    engine.stop();
    mqtt.loop_stop();
    if (mqtt_thread.joinable()) mqtt_thread.join();
    modbus_destroy(mb);

    std::cout << "Gateway stopped.\n";
    return 0;
}
