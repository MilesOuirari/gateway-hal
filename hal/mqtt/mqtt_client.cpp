#include "mqtt_client.h"

#include <mosquitto.h>
#include <atomic>
#include <mutex>
#include <unordered_map>
#include <stdexcept>
#include <cstring>

namespace hal {
namespace mqtt {

struct MqttClient::Impl {
    ClientConfig                                   cfg;
    mosquitto                                     *mosq    = nullptr;
    std::atomic<bool>                              connected{false};
    std::atomic<bool>                              running{false};
    std::mutex                                     subs_mu;
    std::unordered_map<std::string, MessageCallback> subs;

    static void on_connect(mosquitto *, void *ud, int rc) {
        auto *self = static_cast<Impl*>(ud);
        self->connected.store(rc == 0);
    }

    static void on_disconnect(mosquitto *, void *ud, int) {
        static_cast<Impl*>(ud)->connected.store(false);
    }

    static void on_message(mosquitto *, void *ud,
                           const mosquitto_message *msg) {
        auto *self = static_cast<Impl*>(ud);
        std::string topic(msg->topic);
        std::string payload(static_cast<char*>(msg->payload),
                            static_cast<size_t>(msg->payloadlen));

        std::lock_guard<std::mutex> lk(self->subs_mu);
        auto it = self->subs.find(topic);
        if (it != self->subs.end())
            it->second(topic, payload);
    }
};

MqttClient::MqttClient(const ClientConfig& cfg)
    : impl_(std::make_unique<Impl>())
{
    impl_->cfg = cfg;
    mosquitto_lib_init();

    impl_->mosq = mosquitto_new(cfg.client_id.c_str(),
                                cfg.clean_session, impl_.get());
    if (!impl_->mosq)
        throw std::runtime_error("mosquitto_new failed");

    mosquitto_connect_callback_set(impl_->mosq, Impl::on_connect);
    mosquitto_disconnect_callback_set(impl_->mosq, Impl::on_disconnect);
    mosquitto_message_callback_set(impl_->mosq, Impl::on_message);

    if (!cfg.tls.ca_file.empty()) {
        int rc = mosquitto_tls_set(
            impl_->mosq,
            cfg.tls.ca_file.c_str(),
            nullptr,
            cfg.tls.cert_file.empty() ? nullptr : cfg.tls.cert_file.c_str(),
            cfg.tls.key_file.empty()  ? nullptr : cfg.tls.key_file.c_str(),
            nullptr);
        if (rc != MOSQ_ERR_SUCCESS)
            throw std::runtime_error(std::string("TLS setup failed: ") +
                                     mosquitto_strerror(rc));

        mosquitto_tls_opts_set(impl_->mosq,
                               cfg.tls.verify_peer ? 1 : 0,
                               nullptr, nullptr);
    }
}

MqttClient::~MqttClient()
{
    loop_stop();
    disconnect();
    if (impl_->mosq) {
        mosquitto_destroy(impl_->mosq);
        impl_->mosq = nullptr;
    }
    mosquitto_lib_cleanup();
}

bool MqttClient::connect()
{
    int rc = mosquitto_connect(impl_->mosq,
                               impl_->cfg.host.c_str(),
                               impl_->cfg.port,
                               (int)impl_->cfg.keepalive_s);
    return rc == MOSQ_ERR_SUCCESS;
}

void MqttClient::disconnect()
{
    if (impl_->mosq)
        mosquitto_disconnect(impl_->mosq);
    impl_->connected.store(false);
}

bool MqttClient::is_connected() const
{
    return impl_->connected.load();
}

bool MqttClient::publish(const std::string& topic, const std::string& payload,
                         int qos, bool retain)
{
    int rc = mosquitto_publish(
        impl_->mosq, nullptr,
        topic.c_str(),
        (int)payload.size(),
        payload.data(),
        qos, retain);
    return rc == MOSQ_ERR_SUCCESS;
}

bool MqttClient::subscribe(const std::string& topic, int qos,
                            MessageCallback cb)
{
    {
        std::lock_guard<std::mutex> lk(impl_->subs_mu);
        impl_->subs[topic] = std::move(cb);
    }
    int rc = mosquitto_subscribe(impl_->mosq, nullptr, topic.c_str(), qos);
    return rc == MOSQ_ERR_SUCCESS;
}

void MqttClient::unsubscribe(const std::string& topic)
{
    mosquitto_unsubscribe(impl_->mosq, nullptr, topic.c_str());
    std::lock_guard<std::mutex> lk(impl_->subs_mu);
    impl_->subs.erase(topic);
}

void MqttClient::loop_forever()
{
    impl_->running.store(true);
    mosquitto_loop_forever(impl_->mosq, -1, 1);
    impl_->running.store(false);
}

void MqttClient::loop_stop()
{
    if (impl_->running.load() && impl_->mosq)
        mosquitto_loop_stop(impl_->mosq, true);
}

} // namespace mqtt
} // namespace hal
