#include "can_socket.h"

#include <net/if.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <linux/can.h>
#include <linux/can/raw.h>
#include <unistd.h>
#include <cstring>
#include <cerrno>
#include <thread>
#include <atomic>
#include <cstdio>

namespace hal {
namespace can {

struct CanSocket::Impl {
    std::string      iface;
    int              fd       = -1;
    std::atomic<bool> rx_run{false};
    std::thread      rx_thread;
};

CanSocket::CanSocket(const std::string& iface)
    : impl_(new Impl{iface})
{}

CanSocket::~CanSocket()
{
    stop_rx();
    close();
    delete impl_;
}

bool CanSocket::open()
{
    impl_->fd = socket(PF_CAN, SOCK_RAW, CAN_RAW);
    if (impl_->fd < 0) return false;

    struct ifreq ifr;
    std::strncpy(ifr.ifr_name, impl_->iface.c_str(), IFNAMSIZ - 1);
    if (ioctl(impl_->fd, SIOCGIFINDEX, &ifr) < 0) {
        ::close(impl_->fd);
        impl_->fd = -1;
        return false;
    }

    struct sockaddr_can addr{};
    addr.can_family  = AF_CAN;
    addr.can_ifindex = ifr.ifr_ifindex;

    if (bind(impl_->fd, reinterpret_cast<struct sockaddr*>(&addr),
             sizeof(addr)) < 0) {
        ::close(impl_->fd);
        impl_->fd = -1;
        return false;
    }
    return true;
}

void CanSocket::close()
{
    if (impl_->fd >= 0) {
        ::close(impl_->fd);
        impl_->fd = -1;
    }
}

bool CanSocket::send(const CanFrame& frame)
{
    struct can_frame cf{};
    cf.can_id  = frame.id;
    if (frame.is_extended) cf.can_id |= CAN_EFF_FLAG;
    if (frame.is_rtr)      cf.can_id |= CAN_RTR_FLAG;
    cf.can_dlc = frame.dlc;
    std::memcpy(cf.data, frame.data, frame.dlc);

    return write(impl_->fd, &cf, sizeof(cf)) == sizeof(cf);
}

bool CanSocket::receive(CanFrame& out, uint32_t timeout_ms)
{
    fd_set rfds;
    FD_ZERO(&rfds);
    FD_SET(impl_->fd, &rfds);
    struct timeval tv{ (long)(timeout_ms / 1000),
                       (long)((timeout_ms % 1000) * 1000) };
    if (select(impl_->fd + 1, &rfds, nullptr, nullptr, &tv) <= 0)
        return false;

    struct can_frame cf{};
    if (read(impl_->fd, &cf, sizeof(cf)) != sizeof(cf)) return false;

    out.id          = cf.can_id & CAN_EFF_MASK;
    out.dlc         = cf.can_dlc;
    out.is_extended = (cf.can_id & CAN_EFF_FLAG) != 0;
    out.is_rtr      = (cf.can_id & CAN_RTR_FLAG) != 0;
    std::memcpy(out.data, cf.data, cf.can_dlc);
    return true;
}

void CanSocket::start_rx(FrameCallback cb)
{
    impl_->rx_run.store(true);
    impl_->rx_thread = std::thread([this, cb = std::move(cb)]() {
        CanFrame f;
        while (impl_->rx_run.load()) {
            if (receive(f, 100))
                cb(f);
        }
    });
}

void CanSocket::stop_rx()
{
    impl_->rx_run.store(false);
    if (impl_->rx_thread.joinable())
        impl_->rx_thread.join();
}

bool CanSocket::add_filter(uint32_t id, uint32_t mask)
{
    struct can_filter cf{ id, mask };
    return setsockopt(impl_->fd, SOL_CAN_RAW, CAN_RAW_FILTER,
                      &cf, sizeof(cf)) == 0;
}

void CanSocket::clear_filters()
{
    setsockopt(impl_->fd, SOL_CAN_RAW, CAN_RAW_FILTER, nullptr, 0);
}

bool CanSocket::set_bitrate(uint32_t /*bitrate_bps*/)
{
    /* Use `ip link set canX type can bitrate <N>` before opening socket.
       Runtime bitrate change requires the interface to be down. */
    return true;
}

} // namespace can
} // namespace hal
