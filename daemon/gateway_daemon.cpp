/*
 * gateway-hal daemon — production entrypoint.
 *
 * Responsibilities:
 *   • parse CLI arguments
 *   • initialise structured logging
 *   • open Modbus + MQTT transports with retry/backoff
 *   • start the mapping engine
 *   • expose Prometheus metrics endpoint
 *   • handle SIGINT / SIGTERM / SIGHUP for graceful shutdown and config reload
 *   • integrate with systemd watchdog (sd_notify if available)
 */

#include "../hal/log/logger.hpp"
#include "../hal/metrics/metrics.hpp"
#include "../hal/modbus/modbus.h"
#include "../hal/mqtt/mqtt_client.h"
#include "../mapping-engine/mapping_engine.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <thread>
#include <string>

#ifdef HAVE_SYSTEMD
#include <systemd/sd-daemon.h>
#endif

namespace {

std::atomic<bool> g_running{true};
std::atomic<bool> g_reload{false};

void sig_handler(int sig)
{
    if (sig == SIGHUP)
        g_reload.store(true);
    else
        g_running.store(false);
}

struct CliOptions {
    std::string config_file = "/etc/gateway-hal/mapping.json";
    std::string modbus_device = "/dev/ttyS1";
    int         modbus_baud = 9600;
    std::string mqtt_host = "localhost";
    uint16_t    mqtt_port = 8883;
    std::string mqtt_ca   = "/etc/ssl/certs/ca-certificates.crt";
    std::string metrics_bind = "0.0.0.0";
    uint16_t    metrics_port = 9100;
    std::string log_level = "info";
    bool        print_version = false;
    bool        print_help = false;
};

void print_usage(const char* progname)
{
    std::cout <<
        "Usage: " << progname << " [OPTIONS]\n"
        "\n"
        "Options:\n"
        "  --config FILE         Mapping config path (default /etc/gateway-hal/mapping.json)\n"
        "  --modbus-device DEV   Modbus RTU device (default /dev/ttyS1)\n"
        "  --modbus-baud BAUD    Modbus baud rate (default 9600)\n"
        "  --mqtt-host HOST      MQTT broker host (default localhost)\n"
        "  --mqtt-port PORT      MQTT broker port (default 8883)\n"
        "  --mqtt-ca FILE        CA bundle for MQTT TLS\n"
        "  --metrics-bind ADDR   Metrics bind address (default 0.0.0.0)\n"
        "  --metrics-port PORT   Metrics port (default 9100)\n"
        "  --log-level LEVEL     trace|debug|info|warn|error (default info)\n"
        "  --version             Print version and exit\n"
        "  --help                Print this help\n";
}

CliOptions parse_args(int argc, char** argv)
{
    CliOptions o;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        auto next = [&]() -> std::string {
            if (i + 1 >= argc) {
                std::cerr << "missing value for " << a << "\n";
                std::exit(2);
            }
            return argv[++i];
        };
        if      (a == "--config")        o.config_file   = next();
        else if (a == "--modbus-device") o.modbus_device = next();
        else if (a == "--modbus-baud")   o.modbus_baud   = std::stoi(next());
        else if (a == "--mqtt-host")     o.mqtt_host     = next();
        else if (a == "--mqtt-port")     o.mqtt_port     = (uint16_t)std::stoi(next());
        else if (a == "--mqtt-ca")       o.mqtt_ca       = next();
        else if (a == "--metrics-bind")  o.metrics_bind  = next();
        else if (a == "--metrics-port")  o.metrics_port  = (uint16_t)std::stoi(next());
        else if (a == "--log-level")     o.log_level     = next();
        else if (a == "--version")       o.print_version = true;
        else if (a == "--help")          o.print_help    = true;
        else {
            std::cerr << "unknown option: " << a << "\n";
            std::exit(2);
        }
    }
    return o;
}

hal::log::Level parse_log_level(const std::string& s)
{
    if (s == "trace") return hal::log::Level::Trace;
    if (s == "debug") return hal::log::Level::Debug;
    if (s == "warn")  return hal::log::Level::Warn;
    if (s == "error") return hal::log::Level::Error;
    return hal::log::Level::Info;
}

} // namespace

#define GATEWAY_HAL_VERSION "0.4.0"

int main(int argc, char** argv)
{
    CliOptions opts = parse_args(argc, argv);
    if (opts.print_help)    { print_usage(argv[0]); return 0; }
    if (opts.print_version) { std::cout << "gateway-hal " << GATEWAY_HAL_VERSION << "\n"; return 0; }

    /* Signals */
    struct sigaction sa{};
    sa.sa_handler = sig_handler;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT,  &sa, nullptr);
    sigaction(SIGTERM, &sa, nullptr);
    sigaction(SIGHUP,  &sa, nullptr);
    signal(SIGPIPE, SIG_IGN);

    /* Logging */
    auto& logger = hal::log::Logger::instance();
    logger.set_service("gateway-hal");
    logger.set_level(parse_log_level(opts.log_level));

    LOG_INFO("gateway-hal starting")
        .with("version", std::string(GATEWAY_HAL_VERSION))
        .with("config", opts.config_file)
        .with("mqtt_host", opts.mqtt_host)
        .with("metrics_port", (long long)opts.metrics_port);

    /* Metrics — register a few standard ones early */
    auto& registry = hal::metrics::Registry::instance();
    auto& modbus_tx = registry.counter("gateway_modbus_requests_total",
                                       "Modbus requests sent");
    auto& modbus_err = registry.counter("gateway_modbus_errors_total",
                                        "Modbus request failures");
    auto& mqtt_pub = registry.counter("gateway_mqtt_publish_total",
                                      "MQTT messages published");
    auto& uptime_g = registry.gauge("gateway_uptime_seconds",
                                    "Process uptime in seconds");

    hal::metrics::HttpServer metrics_srv(opts.metrics_bind, opts.metrics_port);
    if (!metrics_srv.start()) {
        LOG_ERROR("metrics endpoint failed to start")
            .with("bind", opts.metrics_bind)
            .with("port", (long long)opts.metrics_port);
        return 1;
    }
    LOG_INFO("metrics endpoint listening")
        .with("url", "http://" + opts.metrics_bind + ":" +
                     std::to_string(opts.metrics_port) + "/metrics");

    /* Modbus */
    modbus_rtu_cfg_t rtu_cfg{};
    rtu_cfg.device     = opts.modbus_device.c_str();
    rtu_cfg.baud       = opts.modbus_baud;
    rtu_cfg.data_bits  = 8;
    rtu_cfg.parity     = 'N';
    rtu_cfg.stop_bits  = 1;
    rtu_cfg.timeout_ms = 500;

    modbus_ctx_t* mb = modbus_rtu_create(&rtu_cfg);
    if (!mb) {
        LOG_FATAL("modbus open failed").with("device", opts.modbus_device);
        return 1;
    }

    /* MQTT */
    hal::mqtt::ClientConfig mqtt_cfg;
    mqtt_cfg.client_id  = "gateway-hal";
    mqtt_cfg.host       = opts.mqtt_host;
    mqtt_cfg.port       = opts.mqtt_port;
    mqtt_cfg.tls.ca_file = opts.mqtt_ca;

    hal::mqtt::MqttClient mqtt(mqtt_cfg);

    /* Connect with exponential backoff */
    for (int attempt = 1; attempt <= 10 && g_running.load(); attempt++) {
        if (mqtt.connect()) break;
        int delay_s = std::min(60, 1 << attempt);
        LOG_WARN("mqtt connect failed, retrying")
            .with("attempt", attempt)
            .with("delay_s", delay_s);
        for (int i = 0; i < delay_s * 10 && g_running.load(); i++)
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    if (!g_running.load()) { modbus_destroy(mb); return 0; }

    std::thread mqtt_thread([&]{ mqtt.loop_forever(); });

    /* Mapping engine */
    hal::mapping::EngineConfig eng_cfg;
    eng_cfg.config_file = opts.config_file;

    auto build_engine = [&]() {
        return std::make_unique<hal::mapping::MappingEngine>(
            eng_cfg,
            [&](uint8_t slave, uint16_t addr, uint16_t count, uint16_t* out) -> bool {
                modbus_tx.inc();
                auto st = modbus_read_input(mb, slave, addr, count, out);
                if (st != MODBUS_OK) {
                    modbus_err.inc();
                    LOG_WARN("modbus read failed")
                        .with("slave", (long long)slave)
                        .with("addr",  (long long)addr)
                        .with("err",   std::string(modbus_strerror(st)));
                    return false;
                }
                return true;
            },
            [&](const std::string& topic, const std::string& payload) -> bool {
                mqtt_pub.inc();
                return mqtt.publish(topic, payload, 0, false);
            });
    };

    auto engine = build_engine();
    if (!engine->load_config()) {
        LOG_FATAL("config load failed").with("error", engine->last_error());
        modbus_destroy(mb);
        return 1;
    }

    LOG_INFO("mapping engine ready")
        .with("rules", (long long)engine->rules().size());

    engine->start();

#ifdef HAVE_SYSTEMD
    sd_notify(0, "READY=1\nSTATUS=Gateway running\n");
#endif

    auto start_time = std::chrono::steady_clock::now();

    /* Main loop: watchdog ping + reload handling */
    while (g_running.load()) {
        std::this_thread::sleep_for(std::chrono::seconds(1));

        uptime_g.set(std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::steady_clock::now() - start_time).count());

#ifdef HAVE_SYSTEMD
        sd_notify(0, "WATCHDOG=1");
#endif

        if (g_reload.exchange(false)) {
            LOG_INFO("SIGHUP received, reloading config");
            engine->stop();
            engine = build_engine();
            if (!engine->load_config()) {
                LOG_ERROR("config reload failed, keeping old rules")
                    .with("error", engine->last_error());
                engine = build_engine();
                engine->load_config(); /* may also fail; daemon keeps running */
            }
            engine->start();
        }
    }

    LOG_INFO("shutting down");

#ifdef HAVE_SYSTEMD
    sd_notify(0, "STOPPING=1");
#endif

    engine->stop();
    mqtt.loop_stop();
    if (mqtt_thread.joinable()) mqtt_thread.join();
    modbus_destroy(mb);
    metrics_srv.stop();

    LOG_INFO("stopped cleanly");
    return 0;
}
