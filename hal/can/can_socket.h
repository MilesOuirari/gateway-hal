#pragma once

#include <cstdint>
#include <string>
#include <functional>

namespace hal {
namespace can {

struct CanFrame {
    uint32_t id;
    uint8_t  dlc;
    uint8_t  data[8];
    bool     is_extended = false;
    bool     is_rtr      = false;
};

using FrameCallback = std::function<void(const CanFrame&)>;

class CanSocket {
public:
    explicit CanSocket(const std::string& iface);
    ~CanSocket();

    CanSocket(const CanSocket&)            = delete;
    CanSocket& operator=(const CanSocket&) = delete;

    bool open();
    void close();

    bool send(const CanFrame& frame);
    bool receive(CanFrame& frame, uint32_t timeout_ms = 100);

    /* Non-blocking receive loop — calls cb for each frame */
    void start_rx(FrameCallback cb);
    void stop_rx();

    bool set_bitrate(uint32_t bitrate_bps);
    bool add_filter(uint32_t id, uint32_t mask);
    void clear_filters();

private:
    struct Impl;
    Impl *impl_;
};

} // namespace can
} // namespace hal
