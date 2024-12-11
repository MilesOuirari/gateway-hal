#pragma once

#include <cstdint>
#include <string>
#include <functional>
#include <memory>

namespace hal {
namespace mqtt {

struct TlsConfig {
    std::string ca_file;
    std::string cert_file;
    std::string key_file;
    bool        verify_peer = true;
};

struct ClientConfig {
    std::string client_id;
    std::string host;
    uint16_t    port         = 8883;
    uint32_t    keepalive_s  = 60;
    uint32_t    connect_timeout_ms = 5000;
    bool        clean_session = true;
    TlsConfig   tls;
};

using MessageCallback = std::function<void(const std::string& topic,
                                           const std::string& payload)>;

class MqttClient {
public:
    explicit MqttClient(const ClientConfig& cfg);
    ~MqttClient();

    MqttClient(const MqttClient&)            = delete;
    MqttClient& operator=(const MqttClient&) = delete;

    bool connect();
    void disconnect();
    bool is_connected() const;

    bool publish(const std::string& topic, const std::string& payload,
                 int qos = 0, bool retain = false);

    bool subscribe(const std::string& topic, int qos,
                   MessageCallback cb);

    void unsubscribe(const std::string& topic);

    /* Blocking loop — call from a dedicated thread */
    void loop_forever();
    void loop_stop();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace mqtt
} // namespace hal
